#pragma once

#include "lab_logger.hpp"
#include "lab_types.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <functional>
#include <vector>

namespace lab {

struct BatchRunProgress {
    int completedTrials = 0;
    int totalTrials = 0;
    std::string currentLabel;
    double estimatedRemainingSeconds = 0;
};

struct BatchExecutionSummary {
    bool finishedAll = false;
    bool abortedByUser = false;
    bool abortedFocusLost = false;
    bool inputError = false;
    std::string message;
    std::wstring csvPath;
    std::wstring jsonPath;
    std::wstring sessionDir;
    std::wstring zipPath;
    int completedTrials = 0;
    int failedTrials = 0;
    size_t totalEventsLogged = 0;
    SchedulerValidationReport schedulerCheck{};
    int skippedTrials = 0;
};

// Runs a pure high-resolution QPC scheduler accuracy benchmark without sending ANY OS input.
SchedulerValidationReport validateQpcSchedulerPrecision(double intervalMs = 10.0,
                                                        int samples = 60);

// High-resolution QPC timing & OS timer resolution RAII utilities shared with automated pipeline.
struct ScopedTimerPeriodGuard {
    explicit ScopedTimerPeriodGuard(UINT ms);
    ~ScopedTimerPeriodGuard();
    ScopedTimerPeriodGuard(const ScopedTimerPeriodGuard&) = delete;
    ScopedTimerPeriodGuard& operator=(const ScopedTimerPeriodGuard&) = delete;
    UINT periodMs = 1;
    bool active = false;
};

int64_t queryQpcFrequency();
int64_t nowQpcTicks();
double qpcTicksToUs(int64_t ticks, int64_t freq);
bool sleepInterruptibleMs(int ms,
                          std::atomic<bool>& cancelFlag,
                          bool checkFocus,
                          int64_t freq,
                          std::string& abortReason,
                          HWND expectedForeground = nullptr);

// Executes a single trial's scheduled event sequence using high-resolution QPC wait + SendInput.
// Shared core helper for both manual batches and automated visual pipeline.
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
                               HWND expectedForeground = nullptr);

BatchExecutionSummary executeExperimentBatch(const std::vector<TrialSpec>& trials,
                                             const SessionExportMeta& initialMeta,
                                             const std::wstring& outputDir,
                                             std::atomic<bool>& cancelFlag,
                                             bool requireDotaFocus,
                                             bool dryRunInstant,
                                             LabSessionLogger& outLogger,
                                             const std::function<void(const BatchRunProgress&)>& progressCb = {});

} // namespace lab
