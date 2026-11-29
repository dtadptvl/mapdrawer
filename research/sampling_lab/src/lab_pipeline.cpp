#include "lab_pipeline.hpp"
#include "lab_report.hpp"
#include "lab_experiments.hpp"
#include "lab_visual.hpp"
#include "dota_window.hpp"
#include "config.hpp"
#include <cstdio>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <numeric>
#include <stdexcept>

namespace lab {
namespace fs = std::filesystem;
using Capture = std::function<CapturedImage(const TrialSpec*)>;
static BatchExecutionSummary session(SessionExportMeta meta, const std::wstring& root, bool confirmed,
    std::atomic<bool>& cancel, LabSessionLogger& logger, const ProgressCallback& progress, const Capture* fixture, const std::function<bool()>& focused) {
    BatchExecutionSummary s;
    std::string reason;
    POINT cursor{};
    bool restore = false;
    bool attemptedLiveInput = false;
    try {
        if (!confirmed || root.empty() || (fixture ? !meta.targetRect.isValid() : !meta.calibration.valid))
            throw std::runtime_error("Confirm private lobby and calibrate minimap before running.");
        HWND hwnd = nullptr;
        md::ScreenRect client{};
        if (!fixture) {
            if (!md::isDotaForeground(&hwnd)) {
                s.abortedFocusLost = true;
                throw std::runtime_error("focus_lost");
            }
            client = md::getWindowClientScreenRect(hwnd);
            meta.targetRect = md::resolveCalibratedRect(meta.calibration, client);
        }
        const auto rect = meta.targetRect;
        if (!rect.isValid()) throw std::runtime_error("Calibration outside Dota client");
        meta.environment.minimapWidthPx = rect.width();
        meta.environment.minimapHeightPx = rect.height();
        auto guard = [&] {
            if (fixture ? (focused && !focused()) : GetForegroundWindow() != hwnd) {
                s.abortedFocusLost = true;
                throw std::runtime_error("focus_lost");
            }
            if (cancel.load()) {
                s.abortedByUser = true;
                throw std::runtime_error("cancelled_by_user");
            }
            if (!fixture) {
                const auto current = md::getWindowClientScreenRect(hwnd);
                if (current.left != client.left || current.top != client.top || current.right != client.right || current.bottom != client.bottom)
                    throw std::runtime_error("dota_client_rect_changed");
            }
        };
        guard();
        meta.qpcFrequencyHz = queryQpcFrequency();
        const auto origin = nowQpcTicks();
        SYSTEMTIME utc{};
        GetSystemTime(&utc);
        char timestamp[32]{};
        std::snprintf(timestamp, sizeof(timestamp), "%04d%02d%02d_%02d%02d%02d_%03dZ",
            +utc.wYear, +utc.wMonth, +utc.wDay, +utc.wHour, +utc.wMinute, +utc.wSecond, +utc.wMilliseconds);
        meta.runId = "SamplingLab_Results_" + std::string(timestamp);
        if (meta.startedUtc.empty()) {
            std::snprintf(timestamp, sizeof(timestamp), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",
                +utc.wYear, +utc.wMonth, +utc.wDay, +utc.wHour, +utc.wMinute, +utc.wSecond, +utc.wMilliseconds);
            meta.startedUtc = timestamp;
        }
        if (fixture) meta.environment.notes = "SYNTHETIC OFFLINE FIXTURE; no OS input. " + meta.environment.notes;
        if (!fixture && progress) progress({0, 0, "Validating QPC timer", 0.4});
        if (!fixture) meta.schedulerCheck = validateQpcSchedulerPrecision(10, 40);
        s.schedulerCheck = meta.schedulerCheck;
        logger.reset(meta);
        fs::create_directories(root);
        fs::path dir = fs::path(root) / meta.runId;
        if (!fs::create_directory(dir)) throw std::runtime_error("Session path collision");
        s.sessionDir = dir.wstring();
        auto trials = buildExperimentBatch(meta.baseConfig, rect);
        const auto estimatedRows = [](size_t total, const TrialSpec& trial) { return total + trial.events.size() + 2; };
        logger.reserveEvents(std::accumulate(trials.begin(), trials.end(), size_t{0}, estimatedRows));
        std::vector<VisualTrialMetrics> metrics;
        metrics.reserve(trials.size());
        auto snap = [&](const TrialSpec* t) {
            guard();
            auto img = fixture ? (*fixture)(t) : captureScreenRect(rect);
            guard();
            return img;
        };
        auto save = [&](const CapturedImage& img, const fs::path& name) {
            if (!saveImagePngToFile(img,(dir/name).wstring())) throw std::runtime_error("Cannot save " + name.string());
        };
        std::ofstream captureTimes(dir / "capture_timestamps.csv");
        captureTimes << "frame,qpc_ticks,captured,valid\n";
        auto evidence = [&](const CapturedImage& image, const std::string& name) {
            captureTimes << name << ',' << image.qpcTimestamp << ',' << image.capturedOk << ',' << image.validContent << '\n';
            if (image.capturedOk) save(image, name + ".png");
        };
        constexpr int groupFadeMs = 5500;
        constexpr int postDelayMs = 35;
        auto pauseBefore = [&](size_t i) {
            if (i == 0) return 0;
            const auto& next = trials[i];
            const bool separateLane = meta.baseConfig.experiment == ExperimentId::AutoResearchSuite &&
                next.clearGroupId == trials[i - 1].clearGroupId;
            return separateLane ? next.params.interTrialPauseMs : std::max(groupFadeMs, next.params.interTrialPauseMs);
        };
        ScopedTimerPeriodGuard timer(1);
        try {
            guard();
            if (!fixture && (!timer.active || meta.schedulerCheck.p95AbsErrorUs >= 2000 || meta.schedulerCheck.maxAbsErrorUs >= 10000))
                throw std::runtime_error("QPC scheduling validation outside tolerance; no input sent");
            const auto clean = snap(nullptr);
            evidence(clean, "baseline");
            int lastGroup = -1;
            double fixtureClockUs = 0;
            const size_t initialCount = trials.size();
            restore = !fixture && GetCursorPos(&cursor);
            for (size_t i=0; i<trials.size(); ++i) {
                const auto& t = trials[i];
                if (progress) {
                    double remainingMs = 0;
                    for (size_t j = i; j < trials.size(); ++j)
                        remainingMs += trials[j].totalScheduledDurationMs + pauseBefore(j) + postDelayMs;
                    progress({s.completedTrials, static_cast<int>(trials.size()), t.experimentId + ": " + t.conditionLabel, remainingMs / 1000.0});
                }
                guard();
                auto pause = [&](int ms) {
                    if (!fixture && !sleepInterruptibleMs(ms, cancel, true, meta.qpcFrequencyHz, reason, hwnd)) throw std::runtime_error(reason);
                    guard();
                };
                pause(pauseBefore(i));
                lastGroup = t.clearGroupId;
                const auto pre = snap(nullptr);
                auto stem = "trial_" + std::to_string(t.trialId);
                evidence(pre, stem + "_pre");
                guard();
                if (!fixture && ((GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU) | GetAsyncKeyState(VK_LBUTTON)) & 0x8000))
                    throw std::runtime_error("physical_modifier_or_button_held");
                attemptedLiveInput = !fixture;
                const double startUs = fixture ? fixtureClockUs + 1000.0 * pauseBefore(i) : qpcTicksToUs(nowQpcTicks() - origin, meta.qpcFrequencyHz);
                auto r = executeSingleTrial(t, origin, meta.qpcFrequencyHz, startUs, cancel, !fixture, fixture != nullptr, logger, reason, s.inputError, hwnd);
                const bool ok = r.completed;
                const auto endUs = r.endTimestampUs;
                fixtureClockUs = endUs + 1000.0 * postDelayMs;
                logger.appendTrialResult(std::move(r));
                if (!ok) { ++s.failedTrials; throw std::runtime_error(reason); }
                ++s.completedTrials;
                pause(postDelayMs);
                const auto after = snap(&t);
                evidence(after, stem + "_post");
                CapturedImage overlay;
                const double delay = fixture || !after.capturedOk ? 0.0 : (qpcTicksToUs(after.qpcTimestamp-origin,meta.qpcFrequencyHz)-endUs)/1000.0;
                metrics.push_back(evaluateVisualTrial(t,rect,after,&pre,&clean,delay,&overlay));
                if (overlay.capturedOk) save(overlay,stem+"_overlay.png");
                std::ofstream svg(dir/(stem+"_intended.svg"));
                svg << generateIntendedReferenceSvg({t},rect,t.experimentId); svg.close();
                if (!svg) throw std::runtime_error("Cannot save intended SVG");
                save(renderIntendedReferencePng({t},rect,L"Intended"),stem+"_intended.png");
                if (i + 1 == initialCount && meta.baseConfig.experiment == ExperimentId::AutoResearchSuite) {
                    std::map<double,std::vector<double>> observations;
                    for (size_t j = 0; j < metrics.size(); ++j) {
                        const auto& v = metrics[j];
                        if (v.experimentId == "EXP_C_ZIGZAG" && v.captureValid && !v.contaminationDetected && !v.fadeWarning && v.retainedVertexPct >= 0)
                            observations[trials[j].params.zigzagVertexIntervalMs].push_back(v.retainedVertexPct);
                    }
                    double previous = 0;
                    bool previouslyPassed = false;
                    for (const auto& item : observations) {
                        const auto& values = item.second;
                        const bool passed = std::accumulate(values.begin(),values.end(),0.0) / static_cast<double>(values.size()) >= 80.0;
                        if (previous > 0 && !previouslyPassed && passed) {
                            auto more = buildAdaptiveExpCRefinementTrials(meta.baseConfig,rect,previous,item.first,t.trialId+1,lastGroup+1);
                            for (auto& extra : more) { extra.batchOrderIndex = static_cast<int>(trials.size()); trials.push_back(std::move(extra)); }
                            break;
                        }
                        previous = item.first;
                        previouslyPassed = passed;
                    }
                }
            }
        } catch (const std::exception& e) {
            reason = e.what(); s.abortedByUser |= reason == "cancelled_by_user"; s.abortedFocusLost |= reason == "focus_lost";
        }
        if (attemptedLiveInput && restore && !s.abortedFocusLost && GetForegroundWindow() == hwnd) SetCursorPos(cursor.x, cursor.y);
        s.skippedTrials = static_cast<int>(trials.size()) - s.completedTrials - s.failedTrials;
        s.totalEventsLogged = logger.rows().size();
        captureTimes.close();
        if (!captureTimes) throw std::runtime_error("Cannot write capture timestamps");
        std::ofstream status(dir / "session_status.txt");
        status << "completed=" << s.completedTrials << '\n' << "failed=" << s.failedTrials << '\n'
               << "skipped=" << s.skippedTrials << '\n' << "interruption=" << reason << '\n';
        status.close();
        if (!status) throw std::runtime_error("Cannot write session status");
        std::string error;
        if (!logger.exportFiles(s.sessionDir,s.csvPath,s.jsonPath,error) || !writeResearchReport(s.sessionDir,logger,metrics,error)) throw std::runtime_error(error);
        const auto zip = dir.wstring()+L".zip";
        if (!packageResearchSession(s.sessionDir,zip,error)) throw std::runtime_error(error);
        s.zipPath = zip;
        s.finishedAll = reason.empty() && !trials.empty() && static_cast<size_t>(s.completedTrials)==trials.size();
        s.message = s.finishedAll ? "Research session packaged." : "Partial session: " + reason;
    } catch (const std::exception& e) { s.message = e.what(); }
    return s;
}
BatchExecutionSummary runResearchSession(const SessionExportMeta& m,const std::wstring& d,bool confirmed,std::atomic<bool>& c,LabSessionLogger& l,const ProgressCallback& p) { return session(m,d,confirmed,c,l,p,nullptr,{}); }
BatchExecutionSummary runFixtureSession(const SessionExportMeta& m,const std::wstring& d,std::atomic<bool>& c,LabSessionLogger& l,const Capture& f,const ProgressCallback& p,const std::function<bool()>& focused) { return session(m,d,true,c,l,p,&f,focused); }
}
