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

enum class ExecutionMode {
    ScheduleQpc = 0,   // High-resolution QPC scheduler and dense/adaptive stepping
    Legacy109Gtc = 1   // Exact historical 1.0.9 GetTickCount() scheduler and step/dwell logic
};

enum class GlyphSet {
    Reference1014 = 0, // Historical 1.0.14 glyph paths (including 1-stroke 'A')
    Targeted1019 = 1   // 1.0.19 targeted fidelity paths (2-stroke 'A', stronger 'P'/'R'/'?')
};

enum class TimingProfile {
    Reference1014 = 0,  // Default: verified 1.0.13/1.0.14 acceptable-quality 3px/10ms reference baseline
    Legacy109Exact = 1, // Historical control: exact 1.0.9 GetTickCount 5px/6ms execution implementation
    Quality1014 = 2,    // Historical control: exact 1.0.14 AdaptiveFast (7.5px cruise, mode 3)
    ExpFast400 = 3,     // Reliable uniform dense candidate: 4px/10ms (400px/s) + lean 48/38/22ms transitions
    ExpVel830 = 4,      // Historical control 1.0.18: ~830px/s (5.1px/6ms) cruise + asymmetric decel
    ExpVel830Step8 = 5, // Historical control 1.0.18: ~830px/s (6.7px/8ms, 125Hz) cruise + asymmetric decel
    ExpVel830Safe = 6,  // Historical control 1.0.18: ~830px/s (5.1px/6ms) cruise + 52/42/26ms transitions
    Fidelity1019 = 7,   // 1.0.19 High-Speed Fidelity: short-segment full precision (mode 5) + Targeted1019 glyphs
    Fidelity1019Env = 8,// 1.0.19 Envelope-only A/B control: mode 5 precision envelope on 1.0.14 glyphs
    Custom = 9
};

struct TimingConfig {
    int version = 19;
    ExecutionMode executionMode = ExecutionMode::ScheduleQpc;
    TimingProfile profile = TimingProfile::Reference1014;
    TimingProfile appliedProfile = TimingProfile::Reference1014;
    GlyphSet glyphSet = GlyphSet::Reference1014;
    int interpolationMode = 2; // 0 = sparse, 1 = vertex-only, 2 = dense (Reference), 3 = 1.0.14 adaptive, 4 = 1.0.18 envelope, 5 = 1.0.19 precision envelope
    bool holdCtrlThroughout = false;
    int initialSettleMs = 70;
    int ctrlSettleMs = 35;
    int prePressSettleMs = 35;
    int postPressSettleMs = 40;
    int moveStepMs = 10;
    double moveStepPx = 3.0;         // fixed hop ceiling for dense/sparse/legacy modes
    double cruiseStepPx = 6.5;       // long straight segment step in adaptive/envelope modes
    double approachStepPx = 3.8;     // shoulder corner/end approach step in mode 4 (~422 px/s)
    int approachStepMs = 9;          // shoulder approach interval in mode 4
    double nearCornerStepPx = 3.0;   // bevel zone step
    int bevelStepMs = 8;             // bevel interval in mode 4
    double cornerStepPx = 2.5;       // sharp corner zone step
    int cornerStepMs = 10;           // sharp corner zone interval in mode 4
    double reversalStepPx = 2.0;     // reversal zone step
    int reversalStepMs = 12;         // reversal zone interval
    double endpointStepPx = 2.5;     // start takeoff & endpoint landing step
    int endpointStepMs = 10;         // start takeoff & endpoint landing interval in mode 4
    double precisionZonePx = 4.5;    // corner/endpoint core deceleration zone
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
