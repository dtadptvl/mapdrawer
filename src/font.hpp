#pragma once

#include "types.hpp"

namespace md {

// Returns the single-stroke geometric glyph definition for an ASCII character
// (automatically folds lowercase ASCII to uppercase), or nullptr if unsupported.
const GlyphDef* getGlyph(wchar_t ch);

// Uppercases ASCII and filters/normalizes input to printable supported text.
std::wstring normalizeInputText(const std::wstring& raw);

// Returns true if the character is a supported printable glyph or space.
bool isSupportedInputChar(wchar_t ch);

} // namespace md
