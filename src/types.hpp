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
    Balanced1016 = 0,   // Default 1.0.16: 1.0.9 6ms cadence + 1.0.14 adaptive corner/end precision
    Quality1014 = 1,    // 1.0.14 adaptive conservative fallback
    Reference1014 = 2,  // 1.0.13 / 1.0.14 verified manual 3px/10ms reference fallback
    Legacy109 = 3,      // 1.0.9 dense 5px/6ms QPC pacing fallback
    HoldCtrl1016 = 4,   // 1.0.16 balanced + experimental session-long Ctrl hold
    Custom = 5
};

struct TimingConfig {
    int version = 16;
    TimingProfile profile = TimingProfile::Balanced1016;
    TimingProfile appliedProfile = TimingProfile::Balanced1016;
    int interpolationMode = 3; // 0 = sparse, 1 = vertex-only, 2 = dense, 3 = adaptive geometry-aware
    bool holdCtrlThroughout = false;
    int initialSettleMs = 38;
    int ctrlSettleMs = 8;
    int prePressSettleMs = 14;
    int postPressSettleMs = 12;
    int moveStepMs = 6;
    double moveStepPx = 5.0;         // fixed hop ceiling for dense/sparse modes
    double cruiseStepPx = 6.5;       // long straight segment step in adaptive mode
    double nearCornerStepPx = 3.5;   // bevel zone step in adaptive mode
    double cornerStepPx = 2.5;       // sharp corner zone step in adaptive mode
    double reversalStepPx = 2.0;     // reversal zone step in adaptive mode
    int reversalStepMs = 8;          // reversal zone interval in adaptive mode
    double endpointStepPx = 2.5;     // start takeoff & endpoint approach step in adaptive mode
    double precisionZonePx = 4.5;    // deceleration/takeoff window around important vertices
    int bevelPauseMs = 7;
    int cornerPauseMs = 14;
    int reversalPauseMs = 16;
    int endDwellMs = 14;
    int releaseGapMs = 4;
    int postReleaseSettleMs = 22;
    int finalSettleMs = 8;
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
