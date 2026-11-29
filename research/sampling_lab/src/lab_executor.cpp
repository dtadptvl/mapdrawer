#include "lab_executor.hpp"

#include "dota_window.hpp"
#include "hook_input.hpp"
#include "input_engine.hpp"

#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lab {

int64_t queryQpcFrequency() {
    LARGE_INTEGER li{};
    QueryPerformanceFrequency(&li);
    return li.QuadPart > 0 ? li.QuadPart : 10000000LL;
}

int64_t nowQpcTicks() {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

double qpcTicksToUs(int64_t ticks, int64_t freq) {
    return (static_cast<double>(ticks) * 1000000.0) / static_cast<double>(freq);
}

ScopedTimerPeriodGuard::ScopedTimerPeriodGuard(UINT ms) : periodMs(ms) {
    active = (timeBeginPeriod(periodMs) == TIMERR_NOERROR);
}

ScopedTimerPeriodGuard::~ScopedTimerPeriodGuard() {
    if (active) {
        timeEndPeriod(periodMs);
    }
}

namespace {

// Hybrid Sleep(1) + QPC spin-wait. Returns false immediately if cancelled or focus lost.
bool waitUntilQpc(int64_t targetTick,
                  int64_t freq,
                  std::atomic<bool>& cancelFlag,
                  bool checkFocus,
                  std::string& abortReason,
                  HWND expectedForeground = nullptr) {
    for (;;) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            abortReason = "cancelled_by_user";
            return false;
        }
        if (checkFocus && !(expectedForeground ? GetForegroundWindow() == expectedForeground : md::isDotaForeground())) {
            abortReason = "focus_lost";
            return false;
        }
        const int64_t cur = nowQpcTicks();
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

double percentileSortedVec(const std::vector<double>& v, double p) {
    if (v.empty()) return 0.0;
    const double idx = std::max(0.0, std::min(1.0, p)) * static_cast<double>(v.size() - 1);
    const size_t lo = static_cast<size_t>(std::floor(idx));
    const size_t hi = std::min(v.size() - 1, lo + 1);
    const double frac = idx - static_cast<double>(lo);
    return v[lo] * (1.0 - frac) + v[hi] * frac;
}

} // namespace

bool sleepInterruptibleMs(int ms,
                          std::atomic<bool>& cancelFlag,
                          bool checkFocus,
                          int64_t freq,
                          std::string& abortReason,
                          HWND expectedForeground) {
    if (ms <= 0) return true;
    const int64_t target = nowQpcTicks() + static_cast<int64_t>((static_cast<double>(ms) / 1000.0) * static_cast<double>(freq));
    return waitUntilQpc(target, freq, cancelFlag, checkFocus, abortReason, expectedForeground);
}

SchedulerValidationReport validateQpcSchedulerPrecision(double intervalMs, int samples) {
    SchedulerValidationReport rep;
    const int64_t freq = queryQpcFrequency();
    rep.qpcFrequencyHz = freq;
    rep.targetIntervalMs = std::max(1.0, intervalMs);
    rep.sampleCount = std::max(5, std::min(500, samples));

    ScopedTimerPeriodGuard timerRes(1);
    std::atomic<bool> dummyCancel{false};
    std::string unusedReason;

    const int64_t stepTicks = static_cast<int64_t>((rep.targetIntervalMs / 1000.0) * static_cast<double>(freq));
    const int64_t tStart = nowQpcTicks();

    std::vector<double> absErrs;
    absErrs.reserve(static_cast<size_t>(rep.sampleCount));
    double errSum = 0.0;

    for (int i = 1; i <= rep.sampleCount; ++i) {
        const int64_t scheduledTick = tStart + static_cast<int64_t>(i) * stepTicks;
        waitUntilQpc(scheduledTick, freq, dummyCancel, false, unusedReason);
        const int64_t actualTick = nowQpcTicks();
        const double errUs = qpcTicksToUs(actualTick - scheduledTick, freq);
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

static bool releaseOwnedInputs(bool& lmb, bool& ctrl, LabSessionLogger* logger = nullptr,
                               const TrialSpec* spec = nullptr, double elapsedUs = 0) {
    bool* held[] = {&lmb, &ctrl};
    INPUT release[] = {md::makeTaggedMouseInput(MOUSEEVENTF_LEFTUP), md::makeTaggedKeyInput(VK_LCONTROL, true)};
    for (int i = 0; i < 2; ++i) {
        if (!*held[i]) continue;
        const auto sent = SendInput(1, &release[i], sizeof(INPUT));
        if (sent == 1) *held[i] = false;
        if (logger && spec) {
            LoggedEventRow row;
            row.experimentId = spec->experimentId;
            row.trialId = spec->trialId;
            row.strokeId = -1;
            row.eventId = -1 - i;
            row.eventType = (i == 0) ? LabEventType::EmergencyLmbUp : LabEventType::EmergencyCtrlUp;
            row.scheduledTimestampUs = elapsedUs;
            row.actualTimestampUs = elapsedUs;
            row.postSendTimestampUs = elapsedUs;
            row.ctrlState = ctrl ? 1 : 0;
            row.lmbState = lmb ? 1 : 0;
            row.sendInputResult = static_cast<long>(sent);
            row.pointRole = "emergency_cleanup";
            row.trialAborted = 1;
            logger->appendEvent(std::move(row));
        }
    }

    return !lmb && !ctrl;
}

TrialResult executeSingleTrial(const TrialSpec& spec,
                               int64_t batchOriginTick,
                               int64_t freq,
                               double trialStartUs,
                               std::atomic<bool>& cancelFlag,
                               bool requireDotaFocus,
                               bool dryRunInstant,
                               LabSessionLogger& outLogger,
                               std::string& outAbortReason,
                               bool& outInputError,
                               HWND expectedForeground) {
    outAbortReason.clear();
    outInputError = false;

    const size_t trialRowStart = outLogger.rows().size();
    const int64_t trialOriginTick = dryRunInstant ? 0 : nowQpcTicks();
    if (!dryRunInstant) trialStartUs = qpcTicksToUs(trialOriginTick - batchOriginTick, freq);
    bool trialCompleted = true;

    bool hasPrevPos = false;
    int prevMoveX = 0;
    int prevMoveY = 0;
    bool hasPrevMoveTime = false;
    double prevMoveActualUs = 0.0;
    bool activeCtrl = false;
    bool activeLmb = false;
    struct ReleaseOnExit {
        bool& lmb;
        bool& ctrl;
        ~ReleaseOnExit() { releaseOwnedInputs(lmb, ctrl); }
    } cleanup{activeLmb, activeCtrl};

    for (size_t ei = 0; ei < spec.events.size(); ++ei) {
        const ScheduledEvent& ev = spec.events[ei];
        const double scheduledSessionUs = trialStartUs + ev.scheduledOffsetUs;

        if (!dryRunInstant) {
            const int64_t targetTick = trialOriginTick +
                static_cast<int64_t>((ev.scheduledOffsetUs / 1000000.0) * static_cast<double>(freq));
            if (!waitUntilQpc(targetTick, freq, cancelFlag, requireDotaFocus, outAbortReason, expectedForeground)) {
                trialCompleted = false;
                break;
            }
        }

        if (cancelFlag.load(std::memory_order_acquire)) {
            trialCompleted = false;
            outAbortReason = "cancelled_by_user";
            break;
        }
        if (!dryRunInstant && requireDotaFocus && !(expectedForeground ? GetForegroundWindow() == expectedForeground : md::isDotaForeground())) {
            trialCompleted = false;
            outAbortReason = "focus_lost";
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
            : qpcTicksToUs(nowQpcTicks() - batchOriginTick, freq);
        long sendResult = 0;

        if (ev.emitOsInput && !shouldSuppressDuplicate) {
            if (dryRunInstant) {
                sendResult = -1;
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
                if (cancelFlag.load(std::memory_order_acquire) || (requireDotaFocus && expectedForeground && GetForegroundWindow() != expectedForeground)) {
                    trialCompleted = false;
                    outAbortReason = cancelFlag.load(std::memory_order_acquire) ? "cancelled_by_user" : "focus_lost";
                    break;
                }
                sendResult = static_cast<long>(SendInput(1, &in, sizeof(INPUT)));
                if (sendResult == 1) {
                    if (ev.type == LabEventType::CtrlDown) activeCtrl = true;
                    if (ev.type == LabEventType::CtrlUp || ev.type == LabEventType::EmergencyCtrlUp) activeCtrl = false;
                    if (ev.type == LabEventType::LmbDown) activeLmb = true;
                    if (ev.type == LabEventType::LmbUp || ev.type == LabEventType::EmergencyLmbUp) activeLmb = false;
                }
                if (sendResult != 1) {
                    const double postFailUs = qpcTicksToUs(nowQpcTicks() - batchOriginTick, freq);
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
                    outAbortReason = "sendinput_failed";
                    outInputError = true;
                    break;
                }
            }
        }

        const double postSendUs = dryRunInstant
            ? scheduledSessionUs
            : qpcTicksToUs(nowQpcTicks() - batchOriginTick, freq);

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

    if (activeCtrl || activeLmb) {
        const double cleanupUs = qpcTicksToUs(nowQpcTicks() - batchOriginTick, freq);
        if (!releaseOwnedInputs(activeLmb, activeCtrl, &outLogger, &spec, cleanupUs)) outInputError = true;
        if (trialCompleted) {
            trialCompleted = false;
            outAbortReason = "unbalanced_input_schedule";
        }
    }

    const double trialEndUs = dryRunInstant
        ? (trialStartUs + spec.totalScheduledDurationMs * 1000.0)
        : qpcTicksToUs(nowQpcTicks() - batchOriginTick, freq);

    return LabSessionLogger::finalizeTrialStats(
        spec,
        outLogger.mutableRows(),
        trialRowStart,
        outLogger.rows().size(),
        trialCompleted,
        outAbortReason,
        trialStartUs,
        trialEndUs);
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
    if (!dryRunInstant) {
        summary.message = "Live input requires the confirmed private-lobby research session.";
        summary.skippedTrials = static_cast<int>(trials.size());
        return summary;
    }
    const int64_t freq = queryQpcFrequency();

    SessionExportMeta meta = initialMeta;
    meta.qpcFrequencyHz = freq;
    outLogger.reset(meta);

    size_t totalEvEstimate = 0;
    for (const auto& t : trials) {
        totalEvEstimate += t.events.size();
    }
    outLogger.reserveEvents(totalEvEstimate + trials.size() * 2 + 16);

    double simClockUs = 0.0;

    for (size_t ti = 0; ti < trials.size(); ++ti) {
        const TrialSpec& spec = trials[ti];
        if (progressCb) {
            progressCb({static_cast<int>(ti), static_cast<int>(trials.size()), spec.experimentId + " (" + spec.conditionLabel + ")"});
        }

        std::string abortReason;
        bool inputErr = false;
        TrialResult res = executeSingleTrial(
            spec, 0, freq, simClockUs, cancelFlag,
            requireDotaFocus, true, outLogger, abortReason, inputErr);
        const bool trialCompleted = res.completed;
        const double trialEndUs = res.endTimestampUs;
        if (inputErr) summary.inputError = true;
        outLogger.appendTrialResult(std::move(res));

        simClockUs = trialEndUs + std::max(0, spec.params.interTrialPauseMs) * 1000.0;

        if (trialCompleted) {
            ++summary.completedTrials;
        } else {
            ++summary.failedTrials;
            if (abortReason == "cancelled_by_user") summary.abortedByUser = true;
            else if (abortReason == "focus_lost") summary.abortedFocusLost = true;
            break;
        }

    }

    summary.skippedTrials = static_cast<int>(trials.size()) - summary.completedTrials - summary.failedTrials;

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
