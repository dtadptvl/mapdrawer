#pragma once

#include "types.hpp"
#include <atomic>

namespace md {

struct DrawStats {
    bool completed = false;
    bool abortedFocusLost = false;
    double elapsedMs = 0.0;
    size_t strokesDrawn = 0;
    size_t inputEventsSent = 0;
};

// Executes the planned drawing strokes on the Dota 2 minimap via SendInput.
// Aborts immediately if Dota 2 loses foreground focus or `abortFlag` becomes true.
// Always releases simulated mouse/Ctrl state and restores the cursor on completion.
DrawStats executeDrawingPlan(const DrawingPlan& plan,
                               const TimingConfig& timing,
                               std::atomic<bool>& abortFlag,
                               bool restoreCursorOnAbort = false);

// Helper exposed for coordinate round-trip testing.
void screenPixelToVirtualAbsolute(int px, int py, int32_t& outAx, int32_t& outAy);

} // namespace md
