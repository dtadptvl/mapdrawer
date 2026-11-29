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
};

struct BatchExecutionSummary {
    bool finishedAll = false;
    bool abortedByUser = false;
    bool abortedFocusLost = false;
    bool inputError = false;
    std::string message;
    std::wstring csvPath;
    std::wstring jsonPath;
    int completedTrials = 0;
    int failedTrials = 0;
    size_t totalEventsLogged = 0;
};

// Runs a pure high-resolution QPC scheduler accuracy benchmark without sending ANY OS input.
SchedulerValidationReport validateQpcSchedulerPrecision(double intervalMs = 10.0,
                                                        int samples = 60);

// Releases simulated LMB & Ctrl cleanly (tagged with md::selfInputExtraInfo()) and optionally
// restores cursor position. Safe to call after cancellation or unexpected failures.
void emergencyReleaseInputs(POINT* restoreCursorPt = nullptr,
                            bool emitLogRows = false,
                            LabSessionLogger* logger = nullptr,
                            const std::string& expId = "",
                            int trialId = -1,
                            double tBaseUs = 0.0);

// Executes a batch of trials using QueryPerformanceCounter high-res timing and buffered logging.
// When `dryRunInstant == true`, performs no Win32 SendInput and no sleeping (for deterministic tests).
// When `requireDotaFocus == true`, verifies md::isDotaForeground() before every OS input event.
BatchExecutionSummary executeExperimentBatch(const std::vector<TrialSpec>& trials,
                                             const SessionExportMeta& initialMeta,
                                             const std::wstring& outputDir,
                                             std::atomic<bool>& cancelFlag,
                                             bool requireDotaFocus,
                                             bool dryRunInstant,
                                             LabSessionLogger& outLogger,
                                             const std::function<void(const BatchRunProgress&)>& progressCb = {});

} // namespace lab
