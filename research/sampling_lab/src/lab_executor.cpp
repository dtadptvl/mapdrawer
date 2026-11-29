#include "lab_executor.hpp"

#include "dota_window.hpp"
#include "hook_input.hpp"
#include "input_engine.hpp"

#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lab {

namespace {

struct ScopedTimerPeriod {
    explicit ScopedTimerPeriod(UINT ms) : periodMs(ms) {
        active = (timeBeginPeriod(periodMs) == TIMERR_NOERROR);
    }
    ~ScopedTimerPeriod() {
        if (active) {
            timeEndPeriod(periodMs);
        }
    }
    ScopedTimerPeriod(const ScopedTimerPeriod&) = delete;
    ScopedTimerPeriod& operator=(const ScopedTimerPeriod&) = delete;

    UINT periodMs = 1;
    bool active = false;
};

double ticksToUs(int64_t ticks, int64_t freq) {
    return (static_cast<double>(ticks) * 1000000.0) / static_cast<double>(freq);
}

int64_t nowQpc() {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

int64_t queryQpcFreq() {
    LARGE_INTEGER li{};
    QueryPerformanceFrequency(&li);
    return li.QuadPart > 0 ? li.QuadPart : 10000000LL;
}

// Hybrid Sleep(1) + QPC spin-wait. Returns false immediately if cancelled or focus lost.
bool waitUntilQpc(int64_t targetTick,
                  int64_t freq,
                  std::atomic<bool>& cancelFlag,
                  bool checkFocus,
                  std::string& abortReason) {
    for (;;) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            abortReason = "cancelled_by_user";
            return false;
        }
        if (checkFocus && !md::isDotaForeground()) {
            abortReason = "focus_lost";
            return false;
        }
        const int64_t cur = nowQpc();
        if (cur >= targetTick) {
            return true;
        }
        const double remMs = (static_cast<double>(targetTick - cur) * 1000.0) / static_cast<double>(freq);
        if (remMs > 2.2) {
            Sleep(1);
        } else if (remMs > 0.15) {
            SwitchToThread();
        }
    }
}

bool sleepInterruptibleMs(int ms,
                          std::atomic<bool>& cancelFlag,
                          bool checkFocus,
                          int64_t freq,
                          std::string& abortReason) {
    if (ms <= 0) return true;
    const int64_t target = nowQpc() + static_cast<int64_t>((static_cast<double>(ms) / 1000.0) * static_cast<double>(freq));
    return waitUntilQpc(target, freq, cancelFlag, checkFocus, abortReason);
}

double percentileSortedVec(const std::vector<double>& v, double p) {
    if (v.empty()) return 0.0;
    const double idx = std::max(0.0, std::min(1.0, p)) * static_cast<double>(v.size() - 1);
    const size_t lo = static_cast<size_t>(std::floor(idx));
    const size_t hi = std::min(v.size() - 1, lo + 1);
    const double frac = idx - static_cast<double>(lo);
    return v[lo] * (1.0 - frac) + v[hi] * frac;
}

} // namespace

SchedulerValidationReport validateQpcSchedulerPrecision(double intervalMs, int samples) {
    SchedulerValidationReport rep;
    const int64_t freq = queryQpcFreq();
    rep.qpcFrequencyHz = freq;
    rep.targetIntervalMs = std::max(1.0, intervalMs);
    rep.sampleCount = std::max(5, std::min(500, samples));

    ScopedTimerPeriod timerRes(1);
    std::atomic<bool> dummyCancel{false};
    std::string unusedReason;

    const int64_t stepTicks = static_cast<int64_t>((rep.targetIntervalMs / 1000.0) * static_cast<double>(freq));
    const int64_t tStart = nowQpc();

    std::vector<double> absErrs;
    absErrs.reserve(static_cast<size_t>(rep.sampleCount));
    double errSum = 0.0;

    for (int i = 1; i <= rep.sampleCount; ++i) {
        const int64_t scheduledTick = tStart + static_cast<int64_t>(i) * stepTicks;
        waitUntilQpc(scheduledTick, freq, dummyCancel, false, unusedReason);
        const int64_t actualTick = nowQpc();
        const double errUs = ticksToUs(actualTick - scheduledTick, freq);
        rep.errorsUs.push_back(errUs);
        const double ae = std::abs(errUs);
        absErrs.push_back(ae);
        errSum += errUs;
        rep.maxAbsErrorUs = std::max(rep.maxAbsErrorUs, ae);
    }

    std::sort(absErrs.begin(), absErrs.end());
    rep.meanErrorUs = errSum / static_cast<double>(rep.sampleCount);
    rep.p50AbsErrorUs = percentileSortedVec(absErrs, 0.50);
    rep.p95AbsErrorUs = percentileSortedVec(absErrs, 0.95);
    rep.p99AbsErrorUs = percentileSortedVec(absErrs, 0.99);
    return rep;
}

void emergencyReleaseInputs(POINT* restoreCursorPt,
                            bool emitLogRows,
                            LabSessionLogger* logger,
                            const std::string& expId,
                            int trialId,
                            double tBaseUs) {
    INPUT rel[2]{};
    rel[0] = md::makeTaggedMouseInput(MOUSEEVENTF_LEFTUP);
    rel[1] = md::makeTaggedKeyInput(VK_LCONTROL, true);
    const UINT sentLmb = SendInput(1, &rel[0], sizeof(INPUT));
    const UINT sentCtrl = SendInput(1, &rel[1], sizeof(INPUT));

    if (emitLogRows && logger != nullptr) {
        for (int i = 0; i < 2; ++i) {
            LoggedEventRow row;
            row.experimentId = expId;
            row.trialId = trialId;
            row.strokeId = -1;
            row.eventId = -1 - i;
            row.eventType = (i == 0) ? LabEventType::EmergencyLmbUp : LabEventType::EmergencyCtrlUp;
            row.scheduledTimestampUs = tBaseUs;
            row.actualTimestampUs = tBaseUs;
            row.postSendTimestampUs = tBaseUs;
            row.ctrlState = 0;
            row.lmbState = 0;
            row.sendInputResult = (i == 0) ? static_cast<long>(sentLmb) : static_cast<long>(sentCtrl);
            row.pointRole = "emergency_cleanup";
            row.trialAborted = 1;
            logger->appendEvent(std::move(row));
        }
    }

    if (restoreCursorPt != nullptr) {
        int32_t ax = 0, ay = 0;
        md::screenPixelToVirtualAbsolute(restoreCursorPt->x, restoreCursorPt->y, ax, ay);
        INPUT mov = md::makeTaggedMouseInput(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK, ax, ay);
        SendInput(1, &mov, sizeof(INPUT));
    }
}

BatchExecutionSummary executeExperimentBatch(const std::vector<TrialSpec>& trials,
                                             const SessionExportMeta& initialMeta,
                                             const std::wstring& outputDir,
                                             std::atomic<bool>& cancelFlag,
                                             bool requireDotaFocus,
                                             bool dryRunInstant,
                                             LabSessionLogger& outLogger,
                                             const std::function<void(const BatchRunProgress&)>& progressCb) {
    BatchExecutionSummary summary;
    const int64_t freq = queryQpcFreq();

    SessionExportMeta meta = initialMeta;
    meta.qpcFrequencyHz = freq;
    if (!dryRunInstant && meta.schedulerCheck.sampleCount == 0) {
        meta.schedulerCheck = validateQpcSchedulerPrecision(10.0, 40);
    }
    outLogger.reset(meta);

    size_t totalEvEstimate = 0;
    for (const auto& t : trials) {
        totalEvEstimate += t.events.size();
    }
    outLogger.reserveEvents(totalEvEstimate + trials.size() * 2 + 16);

    ScopedTimerPeriod timerRes(dryRunInstant ? 16 : 1);

    POINT origCursor{0, 0};
    bool haveCursor = (!dryRunInstant && GetCursorPos(&origCursor) != FALSE);

    const int64_t batchOriginTick = nowQpc();
    double simClockUs = 0.0;

    for (size_t ti = 0; ti < trials.size(); ++ti) {
        const TrialSpec& spec = trials[ti];
        if (progressCb) {
            progressCb({static_cast<int>(ti), static_cast<int>(trials.size()), spec.experimentId + " (" + spec.conditionLabel + ")"});
        }

        const size_t trialRowStart = outLogger.rows().size();
        const double trialStartUs = dryRunInstant
            ? simClockUs
            : ticksToUs(nowQpc() - batchOriginTick, freq);
        const int64_t trialOriginTick = dryRunInstant ? 0 : nowQpc();

        bool trialCompleted = true;
        std::string abortReason;

        bool hasPrevPos = false;
        int prevMoveX = 0;
        int prevMoveY = 0;
        bool hasPrevMoveTime = false;
        double prevMoveActualUs = 0.0;

        bool activeCtrl = false;
        bool activeLmb = false;

        for (size_t ei = 0; ei < spec.events.size(); ++ei) {
            const ScheduledEvent& ev = spec.events[ei];
            const double scheduledSessionUs = trialStartUs + ev.scheduledOffsetUs;

            if (!dryRunInstant) {
                const int64_t targetTick = trialOriginTick +
                    static_cast<int64_t>((ev.scheduledOffsetUs / 1000000.0) * static_cast<double>(freq));
                if (!waitUntilQpc(targetTick, freq, cancelFlag, requireDotaFocus, abortReason)) {
                    trialCompleted = false;
                    break;
                }
            }

            if (cancelFlag.load(std::memory_order_acquire)) {
                trialCompleted = false;
                abortReason = "cancelled_by_user";
                break;
            }
            if (!dryRunInstant && requireDotaFocus && !md::isDotaForeground()) {
                trialCompleted = false;
                abortReason = "focus_lost";
                break;
            }

            const bool isMoveEvent = (ev.type == LabEventType::MovePenUp ||
                                      ev.type == LabEventType::MoveDraw ||
                                      ev.type == LabEventType::MoveRepeatCoord ||
                                      ev.type == LabEventType::MoveRetrace ||
                                      ev.type == LabEventType::MoveLanding);
            const bool isDuplicate = (hasPrevPos && ev.screenX == prevMoveX && ev.screenY == prevMoveY && isMoveEvent);
            const bool shouldSuppressDuplicate = isDuplicate && !spec.params.emitDuplicateCoords &&
                                                 (ev.type != LabEventType::MovePenUp);

            int32_t ax = 0, ay = 0;
            md::screenPixelToVirtualAbsolute(ev.screenX, ev.screenY, ax, ay);

            const double preSendUs = dryRunInstant
                ? scheduledSessionUs
                : ticksToUs(nowQpc() - batchOriginTick, freq);
            long sendResult = 0;

            if (ev.emitOsInput && !shouldSuppressDuplicate) {
                if (dryRunInstant) {
                    sendResult = -1; // instant unit-test simulation marker
                } else {
                    INPUT in{};
                    switch (ev.type) {
                        case LabEventType::CtrlDown:
                            in = md::makeTaggedKeyInput(VK_LCONTROL, false);
                            break;
                        case LabEventType::CtrlUp:
                        case LabEventType::EmergencyCtrlUp:
                            in = md::makeTaggedKeyInput(VK_LCONTROL, true);
                            break;
                        case LabEventType::LmbDown:
                            in = md::makeTaggedMouseInput(MOUSEEVENTF_LEFTDOWN);
                            break;
                        case LabEventType::LmbUp:
                        case LabEventType::EmergencyLmbUp:
                            in = md::makeTaggedMouseInput(MOUSEEVENTF_LEFTUP);
                            break;
                        case LabEventType::MovePenUp:
                        case LabEventType::MoveDraw:
                        case LabEventType::MoveRepeatCoord:
                        case LabEventType::MoveRetrace:
                        case LabEventType::MoveLanding:
                        case LabEventType::RestoreCursor:
                            in = md::makeTaggedMouseInput(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK, ax, ay);
                            break;
                        case LabEventType::DwellNoop:
                            break;
                    }
                    sendResult = static_cast<long>(SendInput(1, &in, sizeof(INPUT)));
                    if (sendResult != 1) {
                        const double postFailUs = ticksToUs(nowQpc() - batchOriginTick, freq);
                        LoggedEventRow row;
                        row.experimentId = spec.experimentId;
                        row.trialId = spec.trialId;
                        row.strokeId = ev.strokeId;
                        row.eventId = ev.eventId;
                        row.eventType = ev.type;
                        row.scheduledTimestampUs = scheduledSessionUs;
                        row.actualTimestampUs = preSendUs;
                        row.postSendTimestampUs = postFailUs;
                        row.screenX = ev.screenX;
                        row.screenY = ev.screenY;
                        row.absoluteX = ax;
                        row.absoluteY = ay;
                        row.ctrlState = ev.ctrlState ? 1 : 0;
                        row.lmbState = ev.lmbState ? 1 : 0;
                        row.sendInputResult = sendResult;
                        row.schedulingJitterUs = preSendUs - scheduledSessionUs;
                        row.intendedX = ev.intendedX;
                        row.intendedY = ev.intendedY;
                        row.roundingErrorPx = std::hypot(static_cast<double>(ev.screenX) - ev.intendedX,
                                                         static_cast<double>(ev.screenY) - ev.intendedY);
                        row.pointRole = ev.pointRole;
                        row.phaseOffsetMs = spec.phaseOffsetMs;
                        row.batchOrderIndex = spec.batchOrderIndex;
                        row.trialAborted = 1;
                        outLogger.appendEvent(std::move(row));

                        trialCompleted = false;
                        abortReason = "sendinput_failed";
                        summary.inputError = true;
                        break;
                    }
                }
            }

            const double postSendUs = dryRunInstant
                ? scheduledSessionUs
                : ticksToUs(nowQpc() - batchOriginTick, freq);

            activeCtrl = ev.ctrlState;
            activeLmb = ev.lmbState;

            int dx = 0;
            int dy = 0;
            double dispPx = 0.0;
            double ivUs = 0.0;
            double velPxS = 0.0;

            if (isMoveEvent) {
                if (hasPrevPos && !shouldSuppressDuplicate) {
                    dx = ev.screenX - prevMoveX;
                    dy = ev.screenY - prevMoveY;
                    dispPx = std::hypot(static_cast<double>(dx), static_cast<double>(dy));
                }
                if (hasPrevMoveTime && !shouldSuppressDuplicate) {
                    ivUs = std::max(0.0, preSendUs - prevMoveActualUs);
                    if (ivUs > 1.0 && dispPx > 0.0) {
                        velPxS = (dispPx * 1000000.0) / ivUs;
                    }
                }
                if (!shouldSuppressDuplicate) {
                    prevMoveX = ev.screenX;
                    prevMoveY = ev.screenY;
                    prevMoveActualUs = preSendUs;
                    hasPrevPos = true;
                    hasPrevMoveTime = true;
                }
            }

            LoggedEventRow row;
            row.experimentId = spec.experimentId;
            row.trialId = spec.trialId;
            row.strokeId = ev.strokeId;
            row.eventId = ev.eventId;
            row.eventType = ev.type;
            row.scheduledTimestampUs = scheduledSessionUs;
            row.actualTimestampUs = preSendUs;
            row.postSendTimestampUs = postSendUs;
            row.screenX = ev.screenX;
            row.screenY = ev.screenY;
            row.absoluteX = ax;
            row.absoluteY = ay;
            row.deltaX = dx;
            row.deltaY = dy;
            row.ctrlState = ev.ctrlState ? 1 : 0;
            row.lmbState = ev.lmbState ? 1 : 0;
            row.sendInputResult = sendResult;
            row.schedulingJitterUs = preSendUs - scheduledSessionUs;
            row.actualIntervalUs = ivUs;
            row.actualDisplacementPx = dispPx;
            row.actualVelocityPxS = velPxS;
            row.intendedX = ev.intendedX;
            row.intendedY = ev.intendedY;
            row.roundingErrorPx = std::hypot(static_cast<double>(ev.screenX) - ev.intendedX,
                                             static_cast<double>(ev.screenY) - ev.intendedY);
            row.duplicateCoord = isDuplicate ? 1 : 0;
            row.suppressedDuplicate = shouldSuppressDuplicate ? 1 : 0;
            row.pointRole = ev.pointRole;
            row.phaseOffsetMs = spec.phaseOffsetMs;
            row.batchOrderIndex = spec.batchOrderIndex;
            row.trialAborted = 0;
            outLogger.appendEvent(std::move(row));
        }

        if (!trialCompleted && !dryRunInstant && (activeCtrl || activeLmb)) {
            const double cleanupUs = ticksToUs(nowQpc() - batchOriginTick, freq);
            emergencyReleaseInputs(nullptr, true, &outLogger, spec.experimentId, spec.trialId, cleanupUs);
        }

        const double trialEndUs = dryRunInstant
            ? (trialStartUs + spec.totalScheduledDurationMs * 1000.0)
            : ticksToUs(nowQpc() - batchOriginTick, freq);
        simClockUs = trialEndUs + std::max(0, spec.params.interTrialPauseMs) * 1000.0;

        TrialResult res = LabSessionLogger::finalizeTrialStats(
            spec,
            outLogger.mutableRows(),
            trialRowStart,
            outLogger.rows().size(),
            trialCompleted,
            abortReason,
            trialStartUs,
            trialEndUs);
        outLogger.appendTrialResult(std::move(res));

        if (trialCompleted) {
            ++summary.completedTrials;
        } else {
            ++summary.failedTrials;
            if (abortReason == "cancelled_by_user") summary.abortedByUser = true;
            else if (abortReason == "focus_lost") summary.abortedFocusLost = true;
            break; // Never silently continue a batch after focus loss / user stop / OS send failure
        }

        if (!dryRunInstant && ti + 1 < trials.size() && spec.params.interTrialPauseMs > 0) {
            std::string pauseAbort;
            if (!sleepInterruptibleMs(spec.params.interTrialPauseMs, cancelFlag, requireDotaFocus, freq, pauseAbort)) {
                if (pauseAbort == "cancelled_by_user") summary.abortedByUser = true;
                else if (pauseAbort == "focus_lost") summary.abortedFocusLost = true;
                break;
            }
        }
    }

    if (!dryRunInstant && haveCursor) {
        emergencyReleaseInputs(&origCursor, false);
    }

    summary.finishedAll = (summary.completedTrials == static_cast<int>(trials.size()));
    summary.totalEventsLogged = outLogger.rows().size();

    if (progressCb) {
        progressCb({summary.completedTrials, static_cast<int>(trials.size()), "Exporting CSV and JSON logs..."});
    }

    std::string exportErr;
    if (!outLogger.exportFiles(outputDir, summary.csvPath, summary.jsonPath, exportErr)) {
        summary.message = "Completed trials, but log export failed: " + exportErr;
    } else if (summary.abortedByUser) {
        summary.message = "Aborted by user; partial trace exported.";
    } else if (summary.abortedFocusLost) {
        summary.message = "Aborted: Dota 2 lost focus; partial trace exported.";
    } else if (summary.inputError) {
        summary.message = "Aborted: SendInput returned error; partial trace exported.";
    } else {
        summary.message = "Completed all " + std::to_string(summary.completedTrials) + " trials cleanly.";
    }
    return summary;
}

} // namespace lab
