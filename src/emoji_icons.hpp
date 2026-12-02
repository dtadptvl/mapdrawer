#pragma once

namespace Gdiplus { class Graphics; }
namespace md {
bool drawEmojiIcon(Gdiplus::Graphics& g, int emoji, int x, int y, int size);
bool emojiIconHasColor(int emoji);
bool emojiIconHasInk(int emoji);
void shutdownEmojiIcons();
} // namespace md
