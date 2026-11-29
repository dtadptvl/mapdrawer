#include "lab_pipeline.hpp"
#include "lab_report.hpp"
#include "lab_experiments.hpp"
#include "lab_visual.hpp"
#include "dota_window.hpp"
#include "config.hpp"
#include <cstdio>
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <locale>
#include <filesystem>
#include <fstream>
#include <map>
#include <numeric>
#include <stdexcept>

namespace lab {
namespace fs = std::filesystem;
using Capture = std::function<CapturedImage(const TrialSpec*)>;
static BatchExecutionSummary session(SessionExportMeta meta, const std::wstring& root, bool confirmed,
    std::atomic<bool>& cancel, LabSessionLogger& logger, const ProgressCallback& progress, const Capture* fixture,
    const std::function<bool()>& focused, HWND expectedForeground) {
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
            if (!md::isDotaForeground(&hwnd) || (expectedForeground && hwnd != expectedForeground)) {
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
        const bool shortBatch = meta.baseConfig.experiment == ExperimentId::SamplingEvidenceCheck;
        const bool targeted = meta.baseConfig.experiment == ExperimentId::SamplingIdentification;
        const bool requireVisual = shortBatch || targeted;
        constexpr int pilotCount = 2;
        const size_t firstMeasured = requireVisual ? pilotCount : 0;
        const size_t planned = trials.size();
        if (requireVisual) {
            auto pilot = [&](double interval, int id) {
                const auto sample = std::find_if(trials.begin(), trials.end(), [&](const TrialSpec& t) {
                    return t.experimentId == "SAMPLING_ZIGZAG" && t.sweepValue == interval;
                });
                if (sample == trials.end()) throw std::runtime_error("missing_capture_validation_schedule");
                auto spec = *sample;
                spec.experimentId = "SAMPLING_CAPTURE_VALIDATION";
                spec.conditionLabel = "Fade and capture validation";
                spec.trialId = spec.batchOrderIndex = id;
                return spec;
            };
            auto first = pilot(60.0, -2), second = pilot(38.0, -1);
            trials.insert(trials.begin(), {std::move(first), std::move(second)});
        }
        const auto estimatedRows = [](size_t total, const TrialSpec& trial) { return total + trial.events.size() + 2; };
        logger.reserveEvents(std::accumulate(trials.begin(), trials.end(), size_t{0}, estimatedRows));
        std::vector<VisualTrialMetrics> metrics;
        metrics.reserve(trials.size());
        auto snap = [&](const TrialSpec* t) {
            guard();
            auto img = fixture ? (*fixture)(t) : captureScreenRect(rect, hwnd);
            guard();
            if (img.invalidReason == "capture_focus_lost") throw std::runtime_error("focus_lost");
            return img;
        };
        auto save = [&](const CapturedImage& img, const fs::path& name) {
            if (!saveImagePngToFile(img,(dir/name).wstring())) throw std::runtime_error("Cannot save " + name.string());
        };
        std::ofstream captureTimes(dir / "capture_timestamps.csv");
        captureTimes << "frame,qpc_ticks,captured,valid,method,invalid_reason\n";
        auto csvText = [](std::ostream& stream, const std::string& value) {
            stream << '"';
            for (const auto c : value) { if (c == '"') stream << '"'; stream << c; }
            stream << '"';
        };
        auto evidence = [&](const CapturedImage& image, const std::string& name) {
            captureTimes << name << ',' << image.qpcTimestamp << ',' << image.capturedOk << ',' << image.validContent << ',';
            csvText(captureTimes, image.method); captureTimes << ',';
            csvText(captureTimes, image.invalidReason); captureTimes << '\n';
            if (image.capturedOk && image.hasPixels()) save(image, name + ".png");
        };
        std::ofstream clearLog(dir / "clearing_attempts.csv");
        clearLog.imbue(std::locale::classic());
        clearLog << std::setprecision(8)
                 << "trial_id,experiment_id,attempt,wait_before_ms,frame,qpc_ticks,status,residual_pixels,corridor_coverage,max_run_px,changed_fraction,reason\n";
        constexpr std::array<int, 3> retryWaitMs{750, 1500, 3000};
        constexpr int legacyGroupFadeMs = 5500;
        constexpr int postDelayMs = 35;
        int fadeWaitMs = 0, pilotsCompleted = 0, usableTrials = 0, rejectedTrials = 0, consecutiveUnreliable = 0;
        std::ofstream fadeLog;
        if (requireVisual) {
            fadeLog.open(dir / "fade_validation.csv");
            if (!fadeLog) throw std::runtime_error("Cannot save fade validation diagnostics");
            fadeLog << "frame,elapsed_ms,residual_pixels,corridor_coverage,status\n";
        }
        auto pauseBefore = [&](size_t i) {
            if (i == 0) return 0;
            if (requireVisual) return i == 1 ? 0 : std::max(fadeWaitMs, trials[i].params.interTrialPauseMs);
            const auto& next = trials[i];
            const bool separateLane = meta.baseConfig.experiment == ExperimentId::AutoResearchSuite &&
                next.clearGroupId == trials[i - 1].clearGroupId;
            return targeted || separateLane ? next.params.interTrialPauseMs : std::max(legacyGroupFadeMs, next.params.interTrialPauseMs);
        };
        auto remainingMs = [&](size_t i) {
            double ms = 0.0;
            for (size_t j = i; j < trials.size(); ++j)
                ms += trials[j].totalScheduledDurationMs + pauseBefore(j) + postDelayMs;
            return ms;
        };
        ScopedTimerPeriodGuard timer(1);
        try {
            guard();
            if (!fixture && (!timer.active || meta.schedulerCheck.p95AbsErrorUs >= 2000 || meta.schedulerCheck.maxAbsErrorUs >= 10000))
                throw std::runtime_error("QPC scheduling validation outside tolerance; no input sent");
            const auto clean = snap(nullptr);
            evidence(clean, "baseline");
            if (requireVisual && (!clean.capturedOk || !clean.validContent))
                throw std::runtime_error("capture_validation_failed_invalid_baseline");
            int lastGroup = -1;
            double fixtureClockUs = 0.0, totalExtraWaitMs = 0.0;
            const size_t initialCount = trials.size();
            restore = !fixture && GetCursorPos(&cursor);
            for (size_t i=0; i<trials.size(); ++i) {
                const auto& t = trials[i];
                const bool pilot = i < firstMeasured;
                const auto label = pilot ? t.conditionLabel : t.experimentId + ": " + t.conditionLabel;
                const double avgExtraWaitMs = i == 0 ? 0.0 : totalExtraWaitMs / static_cast<double>(i);
                const double futureRetryMs = avgExtraWaitMs * static_cast<double>(trials.size() - i - 1);
                const double estimateMs = remainingMs(i) + futureRetryMs;
                if (progress) progress({s.completedTrials, static_cast<int>(trials.size() - firstMeasured), label, estimateMs / 1000.0});
                guard();
                auto pause = [&](int ms) {
                    if (!fixture && !sleepInterruptibleMs(ms, cancel, true, meta.qpcFrequencyHz, reason, hwnd)) throw std::runtime_error(reason);
                    if (fixture) fixtureClockUs += 1000.0 * ms;
                    guard();
                };
                lastGroup = t.clearGroupId;
                const auto stem = pilot ? "validation_" + std::to_string(i + 1) : "trial_" + std::to_string(t.trialId);
                std::ofstream svg(dir/(stem+"_intended.svg"));
                svg << generateIntendedReferenceSvg({t},rect,t.experimentId); svg.close();
                if (!svg) throw std::runtime_error("Cannot save intended SVG");
                save(renderIntendedReferencePng({t},rect,L"Intended"),stem+"_intended.png");
                CapturedImage pre;
                ResidualInkMetrics residual;
                int attempts = 0, extraWaitMs = 0, waitMs = pauseBefore(i);
                const auto recordClearing = [&](const std::string& name, const char* status) {
                    clearLog << t.trialId << ','; csvText(clearLog, t.experimentId);
                    clearLog << ',' << attempts << ',' << waitMs << ',' << name << ',' << pre.qpcTimestamp << ',' << status << ','
                             << residual.residualInkPixels << ',' << residual.corridorCoverageRatio << ',' << residual.maxContaminatedRunPx
                             << ',' << residual.changedPixelFraction << ',';
                    csvText(clearLog, residual.invalidReason); clearLog << '\n';
                };
                for (;;) {
                    pause(waitMs);
                    ++attempts;
                    pre = snap(nullptr);
                    CapturedImage residualOverlay;
                    residual = evaluateResidualInk(t, rect, pre, clean, &residualOverlay);
                    const bool clear = residual.evaluable && !residual.contaminationDetected;
                    const bool retry = ((!requireVisual && residual.contaminationDetected) || residual.invalidReason == "unstable_baseline") &&
                                        static_cast<size_t>(attempts) <= (requireVisual ? 1 : retryWaitMs.size());
                    const auto name = retry ? stem + "_clear_attempt_" + std::to_string(attempts) : stem + "_pre";
                    recordClearing(name, clear ? "clear" : retry ? "retry" :
                        requireVisual ? (residual.evaluable ? "subtract_residual" : "invalid") : "timing_only");
                    evidence(pre, name);
                    if (residual.contaminationDetected && residualOverlay.hasPixels()) save(residualOverlay, name + "_residual_overlay.png");
                    if (!retry) break;
                    waitMs = retryWaitMs[static_cast<size_t>(attempts - 1)];
                    extraWaitMs += waitMs;
                    if (progress) progress({s.completedTrials, static_cast<int>(trials.size() - firstMeasured), label + " (waiting for clear minimap)",
                                            (estimateMs - pauseBefore(i) + waitMs) / 1000.0});
                }
                totalExtraWaitMs += extraWaitMs;
                if (requireVisual && !residual.evaluable)
                    throw std::runtime_error("capture_baseline_unreliable: " + residual.invalidReason);
                guard();
                if (!fixture && ((GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU) | GetAsyncKeyState(VK_LBUTTON)) & 0x8000))
                    throw std::runtime_error("physical_modifier_or_button_held");
                attemptedLiveInput = !fixture;
                const double startUs = fixture ? fixtureClockUs : qpcTicksToUs(nowQpcTicks() - origin, meta.qpcFrequencyHz);
                auto r = executeSingleTrial(t, origin, meta.qpcFrequencyHz, startUs, cancel, !fixture, fixture != nullptr, logger, reason, s.inputError, hwnd);
                const bool ok = r.completed;
                const auto endUs = r.endTimestampUs;
                fixtureClockUs = endUs;
                logger.appendTrialResult(std::move(r));
                VisualTrialMetrics visual;
                visual.trialId = t.trialId;
                visual.experimentId = t.experimentId;
                visual.invalidReason = ok ? "post_capture_not_collected" : "dispatch_incomplete";
                visual.clearingAttempts = attempts;
                visual.extraClearingWaitMs = extraWaitMs;
                visual.residualInk = residual;
                visual.baselineContaminationRatio = residual.corridorCoverageRatio;
                visual.contaminationDetected = residual.contaminationDetected;
                metrics.push_back(std::move(visual));
                if (!ok) { if (!pilot) ++s.failedTrials; throw std::runtime_error(reason); }
                if (!pilot) ++s.completedTrials;
                pause(postDelayMs);
                const auto after = snap(&t);
                evidence(after, stem + "_post");
                CapturedImage overlay;
                const double delay = fixture || !after.capturedOk ? 0.0 : (qpcTicksToUs(after.qpcTimestamp-origin,meta.qpcFrequencyHz)-endUs)/1000.0;
                auto measured = evaluateVisualTrial(t, rect, after, &pre, &clean, delay, &overlay, requireVisual);
                measured.clearingAttempts = attempts;
                measured.extraClearingWaitMs = extraWaitMs;
                measured.residualInk = residual;
                measured.baselineContaminationRatio = residual.corridorCoverageRatio;
                metrics.back() = std::move(measured);
                if (overlay.capturedOk) save(overlay, stem + "_overlay.png");
                if (requireVisual) {
                    const auto& resultVisual = metrics.back();
                    const bool usable = resultVisual.captureValid && !resultVisual.contaminationDetected && resultVisual.centerlinePixels >= 12;
                    if (pilot) {
                        if (!usable) throw std::runtime_error("capture_validation_failed: " +
                            (resultVisual.invalidReason.empty() ? std::string("insufficient_new_ink") : resultVisual.invalidReason));
                        ++pilotsCompleted;
                        if (i == 0) {
                            const double originMs = endUs / 1000.0;
                            constexpr std::array<int, 9> fadeProbesMs{1000, 2000, 3500, 5000, 6500, 8000, 10000, 12500, 15000};
                            int previousMs = 0;
                            for (const auto probeMs : fadeProbesMs) {
                                const double elapsedMs = fixture ? previousMs : qpcTicksToUs(nowQpcTicks() - origin, meta.qpcFrequencyHz) / 1000.0 - originMs;
                                if (progress) progress({0, static_cast<int>(planned), "Measuring minimap stroke fade", (remainingMs(firstMeasured) + 15000 - probeMs) / 1000.0});
                                pause(std::max(0, probeMs - static_cast<int>(elapsedMs)));
                                const auto frame = snap(nullptr);
                                const auto check = evaluateResidualInk(t, rect, frame, clean);
                                const auto name = "fade_probe_" + std::to_string(probeMs);
                                evidence(frame, name);
                                const double actualMs = fixture ? probeMs : qpcTicksToUs(frame.qpcTimestamp - origin, meta.qpcFrequencyHz) / 1000.0 - originMs;
                                fadeLog << name << ',' << actualMs << ',' << check.residualInkPixels << ',' << check.corridorCoverageRatio << ','
                                        << (!check.evaluable ? "invalid" : check.contaminationDetected ? "residual" : "clear") << '\n';
                                if (check.evaluable && !check.contaminationDetected) {
                                    fadeWaitMs = std::clamp(static_cast<int>(std::ceil(actualMs)) + 150, 450, 16000);
                                    break;
                                }
                                previousMs = probeMs;
                            }
                            if (fadeWaitMs == 0) {
                                fadeWaitMs = 15000;
                                fadeLog << "clearing_bound,15000,,,subtraction_required\n";
                            }
                        }
                    } else if (usable) {
                        ++usableTrials;
                        consecutiveUnreliable = 0;
                    } else {
                        ++rejectedTrials;
                        ++consecutiveUnreliable;
                        fadeWaitMs = std::min(16000, fadeWaitMs + 1000);
                        if (resultVisual.invalidReason.empty()) metrics.back().invalidReason = "insufficient_new_ink";
                        metrics.back().captureValid = false;
                        if (consecutiveUnreliable >= 2 || (shortBatch && rejectedTrials > 2))
                            throw std::runtime_error("capture_quality_gate_failed");
                    }
                }
                if (!fixture && i + 1 == initialCount && (targeted || meta.baseConfig.experiment == ExperimentId::AutoResearchSuite)) {
                    const std::string family = targeted ? "SAMPLING_ZIGZAG" : "EXP_C_ZIGZAG";
                    std::map<double, std::vector<double>> observations;
                    for (size_t j = firstMeasured; j < initialCount; ++j) {
                        if (trials[j].experimentId != family) continue;
                        auto& values = observations[trials[j].params.zigzagVertexIntervalMs];
                        const auto& v = metrics[j];
                        if (v.captureValid && !v.contaminationDetected && !v.fadeWarning && v.retainedVertexPct >= 0)
                            values.push_back(v.retainedVertexPct);
                    }
                    double lower = 0.0, upper = 0.0, bestSeparation = 0.0;
                    double previousPeriod = 0.0, previousUpperPct = 100.0;
                    for (const auto& [period, values] : observations) {
                        if (values.size() < 3) {
                            previousPeriod = 0.0;
                            continue;
                        }
                        const double n = static_cast<double>(values.size());
                        const double mean = std::accumulate(values.begin(), values.end(), 0.0) / n;
                        double squaredError = 0.0;
                        for (const auto v : values) squaredError += (v - mean) * (v - mean);
                        const double margin = 2.0 * std::sqrt(squaredError / (n * (n - 1.0)));
                        const double lowerPct = mean - margin;
                        if (previousPeriod > 0.0 && previousUpperPct < 80.0 && lowerPct >= 80.0 &&
                            lowerPct - previousUpperPct > bestSeparation) {
                            lower = previousPeriod;
                            upper = period;
                            bestSeparation = lowerPct - previousUpperPct;
                        }
                        previousPeriod = period;
                        previousUpperPct = mean + margin;
                    }
                    if (lower > 0.0) {
                        auto more = buildAdaptiveExpCRefinementTrials(meta.baseConfig, rect, lower, upper, t.trialId + 1, lastGroup + 1, targeted ? 4 : 2);
                        for (auto& extra : more) {
                            extra.batchOrderIndex = static_cast<int>(trials.size());
                            trials.push_back(std::move(extra));
                        }
                    }
                }
            }
        } catch (const std::exception& e) {
            reason = e.what(); s.abortedByUser |= reason == "cancelled_by_user"; s.abortedFocusLost |= reason == "focus_lost";
        }
        if (attemptedLiveInput && restore && !s.abortedFocusLost && GetForegroundWindow() == hwnd) SetCursorPos(cursor.x, cursor.y);
        s.skippedTrials = static_cast<int>(trials.size() - firstMeasured) - s.completedTrials - s.failedTrials;
        s.totalEventsLogged = logger.rows().size();
        captureTimes.close();
        clearLog.close();
        if (requireVisual) fadeLog.close();
        if (!captureTimes || !clearLog || (requireVisual && !fadeLog)) throw std::runtime_error("Cannot write capture or clearing provenance");
        std::ofstream status(dir / "session_status.txt");
        status << "completed=" << s.completedTrials << '\n' << "failed=" << s.failedTrials << '\n'
               << "skipped=" << s.skippedTrials << '\n' << "interruption=" << reason << '\n';
        if (requireVisual) status << "validation_passed=" << pilotsCompleted << '/' << pilotCount << '\n'
                                  << "usable_trials=" << usableTrials << '\n' << "rejected_trials=" << rejectedTrials << '\n'
                                  << "clearing_wait_ms=" << fadeWaitMs << '\n';
        status.close();
        if (!status) throw std::runtime_error("Cannot write session status");
        std::string error;
        if (!logger.exportFiles(s.sessionDir,s.csvPath,s.jsonPath,error) || !writeResearchReport(s.sessionDir,logger,metrics,error)) throw std::runtime_error(error);
        const auto zip = dir.wstring()+L".zip";
        if (!packageResearchSession(s.sessionDir,zip,error)) throw std::runtime_error(error);
        s.zipPath = zip;
        s.finishedAll = reason.empty() && planned > 0 && static_cast<size_t>(s.completedTrials)==trials.size()-firstMeasured;
        s.message = s.finishedAll ? "Research session packaged." : "Partial session: " + reason;
    } catch (const std::exception& e) { s.message = e.what(); }
    return s;
}
BatchExecutionSummary runResearchSession(const SessionExportMeta& m,const std::wstring& d,bool confirmed,std::atomic<bool>& c,LabSessionLogger& l,const ProgressCallback& p,HWND expectedForeground) { return session(m,d,confirmed,c,l,p,nullptr,{},expectedForeground); }
BatchExecutionSummary runFixtureSession(const SessionExportMeta& m,const std::wstring& d,std::atomic<bool>& c,LabSessionLogger& l,const Capture& f,const ProgressCallback& p,const std::function<bool()>& focused) { return session(m,d,true,c,l,p,&f,focused,nullptr); }
}
