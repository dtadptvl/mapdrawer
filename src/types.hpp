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

enum class TimingProfile {
    Reference = 0,
    AdaptiveVelocity = 1,
    AdaptiveFast = 2,
    AdaptiveHoldCtrl = 3,
    Speed = 4,
    Custom = 5
};

struct TimingConfig {
    int version = 14;
    TimingProfile profile = TimingProfile::Reference;
    TimingProfile appliedProfile = TimingProfile::Reference;
    int interpolationMode = 2; // 0 = sparse, 1 = vertex-only, 2 = dense (Reference), 3 = adaptive (V14)
    bool holdCtrlThroughout = false;
    int initialSettleMs = 70;
    int ctrlSettleMs = 35;
    int prePressSettleMs = 35;
    int postPressSettleMs = 40;
    int moveStepMs = 10;
    double moveStepPx = 3.0;         // fixed hop ceiling for dense/sparse modes
    double cruiseStepPx = 6.5;       // long straight segment step in adaptive mode
    double nearCornerStepPx = 3.0;   // bevel zone step in adaptive mode
    double cornerStepPx = 2.5;       // sharp corner zone step in adaptive mode
    double reversalStepPx = 2.0;     // reversal zone step in adaptive mode
    int reversalStepMs = 12;         // reversal zone interval in adaptive mode
    double endpointStepPx = 2.5;     // start takeoff & endpoint approach step in adaptive mode
    double precisionZonePx = 4.5;    // deceleration/takeoff window around important vertices
    int bevelPauseMs = 35;
    int cornerPauseMs = 40;
    int reversalPauseMs = 40;
    int endDwellMs = 40;
    int releaseGapMs = 15;
    int postReleaseSettleMs = 45;
    int finalSettleMs = 30;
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
