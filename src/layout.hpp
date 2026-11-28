#pragma once

#include "types.hpp"

namespace md {

// Computes the centered multi-line layout maximizing readable glyph size within
// `targetRect`, simplifies/merges/orders strokes to minimize mouse travel and
// press/release overhead, and clamps all vertices strictly inside `targetRect`.
// Both preview rendering and live input execution consume the resulting DrawingPlan.
DrawingPlan planDrawing(const std::wstring& rawText, const ScreenRect& targetRect);

} // namespace md
