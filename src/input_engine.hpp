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
    bool unsafeTransition = false;
    double elapsedMs = 0.0;
    double moveElapsedMs = 0.0;
    double dwellElapsedMs = 0.0;
    double transitionElapsedMs = 0.0;
    double cruiseElapsedMs = 0.0;
    double cruiseInkPx = 0.0;
    double actualStraightPxPerSec = 0.0;
    double averageDrawPxPerSec = 0.0;
    size_t strokesDrawn = 0;
    size_t inputEventsSent = 0;
    size_t failedInputEvents = 0;
};

struct ExecutionEstimate {
    double durationMs = 0.0;           // Effective expected wall-clock duration (models 15.625 ms ticks for Legacy109Gtc)
    double nominalDurationMs = 0.0;    // Raw sum of nominal millisecond parameters
    double moveDurationMs = 0.0;       // Time spent stepping between stroke vertices
    double dwellDurationMs = 0.0;      // Time spent paused at corners, bevels, reversals, endpoints
    double transitionDurationMs = 0.0; // Initial settle + pen-up/down + Ctrl transitions + final settle
    double cruiseDurationMs = 0.0;     // Straight-run cruise waiting time
    double cruiseInkPx = 0.0;          // Ink pixels covered during straight cruise steps
    double nominalCruisePxPerSec = 0.0;    // Configured nominal straight velocity
    double expectedStraightPxPerSec = 0.0; // Expected effective straight velocity
    double averageDrawPxPerSec = 0.0;      // Average ink speed across move + dwell phases
    size_t inputEvents = 0;
    size_t moveEvents = 0;
    size_t keyEvents = 0;
    size_t mouseButtonEvents = 0;
};

// Executes the planned drawing strokes on the Dota 2 minimap via SendInput.
// Aborts immediately if Dota 2 loses foreground focus, `abortFlag` becomes true,
// SendInput rejects/partially submits input, or a production stroke start is unsafe.
// Always releases simulated mouse/Ctrl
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

struct ScheduledInputEvent {
    double timestampMs = 0.0;
    INPUT input{};
    int px = 0;
    int py = 0;
};

// Same deterministic schedule trace with simulated QPC/GTC timestamps for offline sampling evaluation.
std::vector<ScheduledInputEvent> collectScheduledEventsForTest(const DrawingPlan& plan,
                                                               const TimingConfig& timing,
                                                               POINT restoreCursorPt,
                                                               bool includeCleanup = true);

// Helper exposed for coordinate round-trip testing.
void screenPixelToVirtualAbsolute(int px, int py, int32_t& outAx, int32_t& outAy);

} // namespace md
