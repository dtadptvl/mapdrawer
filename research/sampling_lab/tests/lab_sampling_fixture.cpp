#ifdef NDEBUG
#undef NDEBUG
#endif

#include "lab_sampling.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string_view>

namespace {

using lab::VisualPoint;
using lab::LabEventType;
using lab::SamplingAnalysis;

enum class Truth { Periodic, Jitter, Displacement, Events };

struct Input {
    double timeMs;
    VisualPoint point;
};

void draw(std::vector<VisualPoint>& observed, const std::vector<VisualPoint>& vertices) {
    observed.push_back(vertices.front());
    for (std::size_t i = 1; i < vertices.size(); ++i) {
        const auto a = vertices[i - 1], b = vertices[i];
        const auto count = static_cast<int>(std::ceil(std::hypot(b.x - a.x, b.y - a.y)));
        for (int p = 1; p <= count; ++p) {
            const double u = static_cast<double>(p) / count;
            observed.push_back({a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u});
        }
    }
}

SamplingAnalysis fixture(Truth truth, int trialCount = 15, bool censorFirst = false) {
    std::vector<lab::TrialResult> trials;
    std::vector<lab::LoggedEventRow> events;
    std::vector<lab::VisualTrialMetrics> visual;
    std::mt19937 rng(918);
    std::uniform_real_distribution<double> jitter(-13.65, 13.65);
    for (int id = 1; id <= trialCount; ++id) {
        const int family = id % 3;
        const double start = 211.0 * id + 1.43 * (id % 7);
        lab::TrialResult trial;
        trial.spec.trialId = id;
        trial.spec.experimentId = family == 0 ? "SAMPLING_ZIGZAG" : family == 1 ? "SAMPLING_IMPULSE" : "fixture-third-pattern";
        trial.spec.sweepParamName = "zigzag_vertex_interval_ms";
        trial.spec.sweepValue = id % 2 == 0 ? 33.33 : 39.0;
        trial.completed = true;
        trials.push_back(trial);
        lab::VisualTrialMetrics v;
        v.trialId = id;
        v.captureValid = true;
        for (int stroke = 0; stroke < (id == 1 ? 2 : 1); ++stroke) {
            const double begin = start + stroke * 510.0;
            std::vector<Input> path{{begin, {27, 45 + 85.0 * stroke}}};
            for (int i = 1; i <= 20; ++i) {
                const double x = 27.0 + i * (family == 1 ? 5.0 : 8.0) + (id % 3) * (i % 5);
                const double y = 45.0 + 85.0 * stroke + ((i + family) % 4 < 2 ? 1.0 : -1.0) * (9.0 + (i % 7) * (family + 1));
                path.push_back({path.back().timeMs + 7.31 + (i * id + family * 3) % 18, {x, y}});
            }
            const double end = path.back().timeMs + (id % 4) * 9.0 + 2.0;
            const auto emit = [&](LabEventType type, Input e, int sent, bool pressed, int suppressed = 0) {
                lab::LoggedEventRow row;
                row.trialId = id;
                row.strokeId = stroke;
                row.eventType = type;
                row.actualTimestampUs = e.timeMs * 1000.0;
                row.postSendTimestampUs = row.actualTimestampUs + 3.0;
                row.scheduledTimestampUs = row.actualTimestampUs + 9000.0 * static_cast<double>(events.size() % 7);
                row.screenX = static_cast<int>(e.point.x);
                row.screenY = static_cast<int>(e.point.y);
                row.intendedX = -999.0;
                row.intendedY = 999.0;
                row.sendInputResult = sent;
                row.ctrlState = 1;
                row.lmbState = pressed ? 1 : 0;
                row.suppressedDuplicate = suppressed;
                events.push_back(row);
            };
            emit(LabEventType::MovePenUp, {begin - 3.0, path.front().point}, 1, false);
            emit(LabEventType::LmbDown, {begin, {999, 999}}, 1, true);
            for (std::size_t i = 1; i < path.size(); ++i) {
                emit(LabEventType::MoveDraw, {path[i].timeMs - 3.0, {-999, -900}}, 0, true, 1);
                emit(LabEventType::MoveDraw, {path[i].timeMs - 2.0, {-999, 900}}, -1, true);
                emit(LabEventType::DwellNoop, {path[i].timeMs - 1.0, {999, -900}}, 1, true);
                emit(LabEventType::MoveDraw, path[i], 1, true);
            }
            emit(LabEventType::LmbUp, {end, {-999, 999}}, 1, false);
            emit(LabEventType::MoveDraw, {end + 1.0, {777, 777}}, 1, true);
            std::vector<VisualPoint> geometry;
            if (truth == Truth::Periodic || truth == Truth::Jitter) {
                const double phase = 39.0 / 8.0;
                for (double at = phase + std::floor((begin - phase) / 39.0) * 39.0; at < end + 39.0; at += 39.0) {
                    const double sample = at + (truth == Truth::Jitter ? jitter(rng) : 0.0);
                    if (sample < begin || sample >= end) continue;
                    const auto e = std::upper_bound(path.begin(), path.end(), sample,
                        [](double time, const Input& m) { return time < m.timeMs; });
                    geometry.push_back(std::prev(e)->point);
                }
            } else {
                geometry.push_back(path.front().point);
                for (const auto& p : path) {
                    if (truth == Truth::Events || std::hypot(geometry.back().x - p.point.x, geometry.back().y - p.point.y) >= 24.0) geometry.push_back(p.point);
                }
            }
            assert(geometry.size() >= 2);
            lab::VisualStrokeMetrics s;
            s.strokeId = stroke;
            if (censorFirst && id == 1) s.missingWholeStroke = true;
            else draw(s.inkCenterline, geometry);
            v.strokes.push_back(std::move(s));
        }
        visual.push_back(std::move(v));
    }
    auto synthetic = trials.front();
    synthetic.spec.trialId = trialCount + 1;
    trials.push_back(synthetic);
    visual.push_back(visual.front());
    visual.back().trialId = synthetic.spec.trialId;
    const auto result = lab::analyzeSampling(trials, events, visual);
    assert(result.observedTrialCount == static_cast<std::size_t>(trialCount));
    assert(result.excludedTrialCount == 1);
    assert(result.patternCount == 3);
    assert(result.overlays.size() == static_cast<std::size_t>(trialCount));
    assert(result.overlays.front().strokes.size() == 2);
    assert(result.overlays.front().split == "pattern_holdout");
    assert(result.periodContrast.size() == 6 && result.periodContrast.back().periodMs == 50.0);
    assert(result.intervalCurve.size() >= 100);
    return result;
}

const lab::SamplingCandidate& candidate(const SamplingAnalysis& a, const char* name) {
    const auto it = std::find_if(a.candidates.begin(), a.candidates.end(), [&](const auto& k) { return k.model == name; });
    assert(it != a.candidates.end());
    assert(it->trialHoldoutRmsePx && it->patternHoldoutRmsePx && it->patternHoldout95Px);
    assert(it->alignmentSensitivityRmsePx && it->renderSensitivityRmsePx && it->noiseSensitivityRmsePx);
    assert(it->postDispatchSensitivityRmsePx);
    return *it;
}

}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--benchmark") {
        const auto run = fixture(Truth::Periodic, 534);
        std::cout << "Analyzed " << run.observedTrialCount << " synthetic paired trials\n";
        return 0;
    }
    const auto period = fixture(Truth::Periodic);
    const auto& fixed = candidate(period, "global-fixed-period");
    assert(std::abs(fixed.periodMs - 39.0) <= 0.25);
    assert(fixed.period95Ms && fixed.period95Ms->low <= 39.0 && fixed.period95Ms->high >= 39.0);
    assert(*fixed.patternHoldoutRmsePx < 2.5);
    assert(*period.periodContrast[2].patternHoldoutRmsePx < *period.periodContrast[0].patternHoldoutRmsePx);
    assert(*fixed.patternHoldoutRmsePx < *candidate(period, "all-movement-events").patternHoldoutRmsePx);
    assert(lab::samplingFindingsJson(period).find("locked-global-33.33ms") != std::string::npos);
    const auto artifacts = std::filesystem::temp_directory_path() / ("sampling-fixture-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto verifyArtifacts = [&]() {
        std::string error;
        if (!lab::writeSamplingArtifacts(artifacts.wstring(), period, error)) return false;
        std::ifstream predictions(artifacts / "MODEL_PREDICTIONS.csv");
        std::string line;
        return std::getline(predictions, line) && line == "split,model,trial_id,stroke_id,point_index,screen_x,screen_y" &&
            std::getline(predictions, line) && line.find("pattern_holdout,global-fixed-period,1,0,0,") == 0 &&
            std::filesystem::file_size(artifacts / "MODEL_COMPARISON.csv") > 1000 &&
            std::filesystem::file_size(artifacts / "MODEL_TRIAL_ERRORS.csv") > 1000 &&
            std::filesystem::file_size(artifacts / "SAMPLING_INTERVAL_CURVES.csv") > 1000 &&
            std::filesystem::file_size(artifacts / "SAMPLING_MODEL_REPORT.md") > 1000 &&
            std::filesystem::file_size(artifacts / "prediction_overlays" / "trial_1.svg") > 1000;
    };
    assert(std::filesystem::create_directory(artifacts));
    const bool artifactsVerified = verifyArtifacts();
    std::filesystem::remove_all(artifacts);
    assert(artifactsVerified);

    const auto distance = fixture(Truth::Displacement);
    const auto& threshold = candidate(distance, "displacement-gate");
    assert(std::abs(threshold.distancePx - 24.0) <= 2.0);
    assert(*threshold.patternHoldoutRmsePx < 2.5);
    assert(*threshold.patternHoldoutRmsePx < *candidate(distance, "global-fixed-period").patternHoldoutRmsePx);

    const auto jittered = fixture(Truth::Jitter);
    const auto& jitter = candidate(jittered, "global-jittered-period");
    assert(jitter.jitterFraction > 0.0);
    assert(std::abs(jitter.periodMs - 39.0) <= 8.0);
    assert(*jitter.patternHoldoutRmsePx < *candidate(jittered, "global-fixed-period").patternHoldoutRmsePx);

    const auto events = fixture(Truth::Events, 15, true);
    const auto& everyEvent = candidate(events, "all-movement-events");
    assert(events.overlays.front().strokes.front().observed.empty());
    assert(everyEvent.trials.front().patternHoldoutRmsePx && *everyEvent.trials.front().patternHoldoutRmsePx > 80.0);
    assert(everyEvent.trials[1].patternHoldoutRmsePx && *everyEvent.trials[1].patternHoldoutRmsePx < 2.5);
    assert(events.conclusion.find("Dota") == std::string::npos);

    const auto empty = lab::analyzeSampling({}, {}, {});
    assert(empty.candidates.empty() && empty.overlays.empty());
    std::cout << "Sampling model fixtures passed\n";
}
