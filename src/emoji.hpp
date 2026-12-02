#pragma once

#include "types.hpp"
#include <array>
#include <string_view>

namespace md {

constexpr int kEmojiCount = 30;
constexpr int kNoEmoji = -1;

struct EmojiDef {
    const char* id;
    const wchar_t* icon;
    const wchar_t* name;
    std::vector<Stroke> paths;
    double fill;
};

const std::array<EmojiDef, kEmojiCount>& emojiCatalog();
int emojiIndex(std::string_view id);
const EmojiPins& defaultEmojiPins();
EmojiPins normalizeEmojiPins(const EmojiPins& saved);
bool replaceEmojiPin(EmojiPins& pins, size_t slot, int emoji);
DrawingPlan planEmoji(int emoji, const ScreenRect& minimap);

} // namespace md
