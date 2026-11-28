#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace md {

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};

using Stroke = std::vector<Vec2>;

struct GlyphDef {
    char ch = 0;
    double width = 0.0;
    std::vector<Stroke> strokes;
};

struct ScreenRect {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    int width() const { return right - left; }
    int height() const { return bottom - top; }
    bool isValid(int minDim = 32) const {
        return width() >= minDim && height() >= minDim;
    }
};

enum class MinimapSide {
    Left = 0,
    Right = 1
};

struct CalibrationData {
    bool valid = false;
    MinimapSide side = MinimapSide::Left;
    // Anchored to bottom-left (Left) or bottom-right (Right), scaled by client height
    // so HUD proportions survive aspect-ratio and resolution changes cleanly.
    double marginHorizRatio = 0.0;
    double marginBottomRatio = 0.0;
    double widthRatio = 0.0;
    double heightRatio = 0.0;
    int refClientWidth = 0;
    int refClientHeight = 0;
};

struct TimingConfig {
    int version = 13;
    int interpolationMode = 0; // 0 = sparse geometry-aware, 1 = vertex-only, 2 = dense
    bool holdCtrlThroughout = true;
    int initialSettleMs = 45;
    int ctrlSettleMs = 8;
    int prePressSettleMs = 20;
    int postPressSettleMs = 24;
    int moveStepMs = 8;
    double moveStepPx = 18.0; // sparse intermediate hop ceiling along long straight edges
    int bevelPauseMs = 14;
    int cornerPauseMs = 24;
    int reversalPauseMs = 28;
    int endDwellMs = 28;
    int releaseGapMs = 4;
    int postReleaseSettleMs = 36;
    int finalSettleMs = 12;
    int waitModifiersMs = 150;
};

struct AppConfig {
    CalibrationData calib;
    TimingConfig timing;
};

struct DrawingPlan {
    std::vector<std::wstring> lines;
    std::vector<Stroke> strokes; // in absolute target pixel coordinates
    ScreenRect targetRect;
    double glyphHeightPx = 0.0;
    double glyphWidthScalePx = 0.0;
    double totalInkPx = 0.0;
    double totalTravelPx = 0.0;
};

} // namespace md
