#pragma once

#include "types.hpp"

namespace md {

// Returns the geometric glyph definition for an ASCII character (automatically folds
// lowercase ASCII to uppercase), or nullptr if unsupported.
const GlyphDef* getGlyph(wchar_t ch, GlyphSet glyphSet = GlyphSet::Reference1014);
const GlyphDef& getAdaptiveGlyph(const GlyphDef& glyph, double renderedWidthPx, double renderedHeightPx, bool force);

// Uppercases ASCII and filters/normalizes input to printable supported text.
std::wstring normalizeInputText(const std::wstring& raw);

// Returns true if the character is a supported printable glyph or space.
bool isSupportedInputChar(wchar_t ch);

} // namespace md
