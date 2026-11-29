#include "lab_pipeline.hpp"
#include "lab_experiments.hpp"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <set>

namespace fs = std::filesystem;

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 2;
    const fs::path root(argv[1]);
    const std::wstring mode(argv[2]);
    lab::SessionExportMeta m;
    m.targetRect = {0, 0, 200, 200};
    const bool targeted = mode == L"targeted" || mode == L"pilot-fail" || mode == L"quality-fail" || mode == L"no-capture";
    m.baseConfig.experiment = targeted ? lab::ExperimentId::SamplingEvidenceCheck : lab::ExperimentId::AutoResearchSuite;
    if (!targeted) m.baseConfig.repetitions = 4;
    std::atomic<bool> cancel{false};
    lab::LabSessionLogger logger;
    auto rejected = lab::runResearchSession(m, root.wstring(), false, cancel, logger);
    auto uncalibrated = lab::runResearchSession(m, root.wstring(), true, cancel, logger);
    if (rejected.finishedAll || uncalibrated.finishedAll || !rejected.sessionDir.empty() ||
        !uncalibrated.sessionDir.empty() || !logger.rows().empty() || fs::exists(root)) return 3;
    auto plan = lab::buildExperimentBatch(m.baseConfig, m.targetRect);
    std::set<std::string> groups;
    std::set<int> ids;
    int order = 0;
    for (const auto& t : plan) {
        groups.insert(t.experimentId);
        ids.insert(t.trialId);
        if (t.batchOrderIndex != order++ || t.events.empty() || !t.captureScreenshot) return 4;
        double previous = -1.0;
        for (const auto& event : t.events) {
            if (event.scheduledOffsetUs < previous) return 4;
            previous = event.scheduledOffsetUs;
        }
        if (t.events.back().ctrlState || t.events.back().lmbState) return 4;
    }
    if (targeted) {
        if (groups.size() != 1 || !groups.count("SAMPLING_ZIGZAG")) return 4;
    } else {
        for (auto g : {"EXP_A_CONST_VEL", "EXP_B_TIME_VS_DIST", "EXP_C_ZIGZAG", "EXP_D_ENDPOINT", "EXP_E_TRANSITIONS", "EXP_F_SUSTAINED"}) if (!groups.count(g)) return 4;
    }
    if (plan.size() != (targeted ? 40u : 138u) || ids.size() != plan.size()) return 5;
    lab::CapturedImage image;
    image.width = image.height = 200;
    image.bgra.resize(200 * 200 * 4);
    for (size_t i = 0; i < image.bgra.size(); i += 4) {
        const auto v = static_cast<uint8_t>(32 + (i / 4 % 13) * 4);
        image.bgra[i] = image.bgra[i+1] = image.bgra[i+2] = v;
        image.bgra[i+3] = 255;
    }
    image.capturedOk = true;
    lab::evaluateImageValidity(image);
    int preFrames = 0, posts = 0;
    const lab::TrialSpec* lastStroke = nullptr;
    auto capture = [&](const lab::TrialSpec* trial) {
        if (mode == L"invalid" || mode == L"no-capture") return lab::CapturedImage{};
        auto img = image;
        img.method = "SyntheticFixture";
        img.qpcTimestamp = lab::nowQpcTicks();
        bool residual = false;
        if (!trial) {
            const int pre = preFrames++;
            if (targeted && posts == 1 && pre <= 7 && lastStroke) {
                trial = lastStroke;
                residual = true;
            } else {
                return img;
            }
        } else {
            lastStroke = trial;
            ++posts;
            if ((mode == L"pilot-fail" && posts == 1) || (mode == L"quality-fail" && posts >= 3)) return img;
        }
        for (const auto& stroke : trial->intendedStrokes) {
            for (size_t i = 1; i < stroke.size(); ++i) {
                const auto a = stroke[i-1], b = stroke[i];
                const int steps = 1 + static_cast<int>(std::hypot(b.x - a.x, b.y - a.y));
                for (int j = 0; j <= steps; ++j) {
                    const double f = static_cast<double>(j) / steps;
                    const int x = static_cast<int>(std::lround(a.x + f * (b.x - a.x)));
                    const int y = static_cast<int>(std::lround(a.y + f * (b.y - a.y)));
                    if (x >= 0 && y >= 0 && x < img.width && y < img.height) {
                        const auto p = static_cast<size_t>(y * img.width + x) * 4;
                        img.bgra[p] = targeted ? (residual ? 150 : 226) : 255;
                        img.bgra[p+1] = targeted ? (residual ? 90 : 106) : 255;
                        img.bgra[p+2] = targeted ? 52 : 255;
                    }
                }
            }
        }
        lab::evaluateImageValidity(img);
        return img;
    };
    cancel = true;
    auto cancelled = lab::runFixtureSession(m, root.wstring(), cancel, logger, capture);
    cancel = false;
    auto unfocused = lab::runFixtureSession(m, root.wstring(), cancel, logger, capture, {}, [] { return false; });
    if (!cancelled.abortedByUser || !unfocused.abortedFocusLost || fs::exists(root) || !logger.rows().empty()) return 7;
    bool foreground = true;
    auto progress = [&](const lab::BatchRunProgress& p) {
        if (p.completedTrials == 1) { cancel = mode == L"cancel"; foreground = mode != L"focus"; }
    };
    auto s = lab::runFixtureSession(m, root.wstring(), cancel, logger, capture, progress, [&] { return foreground; });
    std::cout << s.message << ", " << s.completedTrials << '/' << plan.size() << " trials\n";
    const bool complete = mode == L"full" || mode == L"invalid" || mode == L"targeted";
    if (!fs::is_regular_file(s.zipPath) || s.finishedAll != complete || s.abortedByUser != (mode == L"cancel") || s.abortedFocusLost != (mode == L"focus")) return 6;
    const int expected = complete ? static_cast<int>(plan.size()) : mode == L"quality-fail" ? 2 : targeted ? 0 : 1;
    return s.completedTrials != expected || (logger.rows().empty() != (mode == L"no-capture"));
}
