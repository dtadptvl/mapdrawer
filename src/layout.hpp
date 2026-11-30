#pragma once

#include "types.hpp"

namespace md {

// Computes the centered multi-line layout maximizing readable glyph size within
// `targetRect` (supporting bounded vertical expansion and one-word-per-line wrapping
// when practical), cleans near-collinear intermediate vertices while preserving corners,
// orders strokes in top-to-bottom left-to-right reading order per word and glyph, and
// clamps all vertices strictly inside `targetRect`. Both preview rendering and live
// input execution consume the resulting DrawingPlan.
DrawingPlan planDrawing(const std::wstring& rawText,
                        const ScreenRect& targetRect,
                        GlyphSet glyphSet = GlyphSet::Reference1014,
                        GlyphLod glyphLod = GlyphLod::Original,
                        bool optimizeStrokeDirection = false);

DrawingPlan planDrawing(const std::wstring& rawText,
                        const ScreenRect& targetRect,
                        const TimingConfig& timing);

} // namespace md
