#pragma once

#include "hook_input.hpp"
#include "types.hpp"
#include <atomic>
#include <vector>

namespace md {

struct DrawStats {
    bool completed = false;
    bool abortedFocusLost = false;
    bool inputSendFailed = false;
    double elapsedMs = 0.0;
    size_t strokesDrawn = 0;
    size_t inputEventsSent = 0;
    size_t failedInputEvents = 0;
};

struct ExecutionEstimate {
    double durationMs = 0.0;
    size_t inputEvents = 0;
};

// Executes the planned drawing strokes on the Dota 2 minimap via SendInput.
// Aborts immediately if Dota 2 loses foreground focus, `abortFlag` becomes true,
// or SendInput rejects/partially submits input. Always releases simulated mouse/Ctrl
// state and restores the cursor on completion.
DrawStats executeDrawingPlan(const DrawingPlan& plan,
                               const TimingConfig& timing,
                               std::atomic<bool>& abortFlag,
                               bool restoreCursorOnAbort = false);

// Computes predicted total drawing time (ms) and exact Win32 input event count
// using the exact same geometry-aware step/dwell rules as `executeDrawingPlan`.
ExecutionEstimate estimateExecution(const DrawingPlan& plan, const TimingConfig& timing);

// Builds the exact Win32 INPUT sequence generated during drawing, emergency cleanup,
// and cursor restoration (without sending OS input), for deterministic tests.
std::vector<INPUT> collectDrawingInputsForTest(const DrawingPlan& plan,
                                               const TimingConfig& timing,
                                               POINT restoreCursorPt,
                                               bool includeCleanup = true);

// Helper exposed for coordinate round-trip testing.
void screenPixelToVirtualAbsolute(int px, int py, int32_t& outAx, int32_t& outAy);

} // namespace md
