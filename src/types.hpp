#pragma once

#include <array>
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
    Targeted1019 = 1,  // 1.0.19 targeted fidelity paths (2-stroke 'A', stronger 'P'/'R'/'?')
    GlyphPrecision = 2 // Experimental 1.0.30 refined glyphs ('Q' extended diagonal tail)
};

enum class TimingProfile {
    Reference1014 = 0,  // Default: verified 1.0.13/1.0.14 acceptable-quality 3px/10ms reference baseline
    Legacy109Exact = 1, // Historical control: exact 1.0.9 GetTickCount 5px/6ms execution implementation
    Quality1014 = 2,    // Historical control: exact 1.0.14 AdaptiveFast (7.5px cruise, mode 3)
    ExpFast400 = 3,     // Reliable uniform dense candidate: 4px/10ms (400px/s) + lean 48/38/22ms transitions
    ExpVel830 = 4,      // Historical control 1.0.18: ~830px/s (5.1px/6ms) cruise + asymmetric decel
    ExpVel830Step8 = 5, // Historical control 1.0.18: ~830px/s (6.7px/8ms, 125Hz) cruise + asymmetric decel
    ExpVel830Safe = 6,  // Historical control 1.0.18: ~830px/s (5.1px/6ms) cruise + 52/42/26ms transitions
    Fidelity1019 = 7,       // 1.0.19 High-Speed Fidelity: short-segment full precision (mode 5) + Targeted1019 glyphs
    Fidelity1019Env = 8,    // 1.0.19 Envelope-only A/B control: mode 5 precision envelope on 1.0.14 glyphs
    Fidelity1020 = 9,        // Legacy 1.0.20 Balanced fallback: Mode 6 landing + dwell + stem retrace (~850 px/s)
    Fidelity1020Land = 10,   // Advanced control 1.0.20: 15px adaptive endpoint landing zone only
    Fidelity1020Dwell = 11,  // Advanced control 1.0.20: 42ms extended endpoint dwell only
    Fidelity1020Retrace = 12,// Legacy Standard Fast: 4.0px stroke-aligned endpoint retrace only (~850 px/s)
    Fidelity1021 = 13,       // Control 1.0.21: Mode 7 localized bevel/corner/spur/crossbar polish + trimmed endpoint dwells
    SamplingRobust = 14,       // Control 1.0.22 / 1.0.24 A: Mode 8 phase-independent corner/bevel/endpoint sampling protection (~850 px/s)
    SamplingStrokeRel = 15,    // Control 1.0.22: Mode 9 QPC stroke-relative timing (~49.5ms origin at LMB down)
    SamplingFast = 16,         // Legacy 1.0.23: Mode 10 Sampling-Aware Fast (known 1.0.23 live regression)
    SamplingRobust1100 = 17,   // 1.0.24 Control B: SamplingRobust + 6.6px/6ms (1100 px/s) cruise only
    SamplingRobust1300 = 18,   // 1.0.24 Control C: SamplingRobust + 7.8px/6ms (1300 px/s) cruise only
    SamplingFastSafeTrans = 19,// Legacy 1.0.25 Balanced (promoted 1.0.24 Profile D): Mode 10 + 1.0.22 Robust transitions (~1583 px/s)
    SamplingFast1800 = 20,     // Default 1.0.26 Balanced: Fast 1800 (Mode 10 + 10.8px/6ms + Robust transitions)
    SamplingFast2000 = 21,     // 1.0.25 Control: Fast 2000 (Mode 10 + 12.0px/6ms + Robust transitions)
    SamplingGeometry = 22,     // Experimental 1.0.26: Geometry-Aware (Mode 11 + exact-vertex protection + Robust transitions)
    Custom = 23,
    SamplingMovementPrecision = 24,
    SamplingEndpointClosurePrecision = 25,
    SamplingMovementFast = 26,
    SamplingMovementOptimized = 27,
    SamplingSpeedOptimized = 28,
    SamplingGlyphPrecision = 29,     // Default 1.0.31/1.0.32 Balanced: promoted 1.0.30 Glyph Precision (Mode 10, 2000 px/s + Q/1 + terminal corner/crossbar precision)
    SamplingScaleAwarePrecision = 30,// Internal 1.0.31 regression control: original Scale-Aware Precision
    SamplingPrecisionEfficiency = 31,
    SamplingHoldCtrlSafe = 32,
    SamplingHoldCtrlFast = 33,
    SamplingActiveVertex = 34,
    SamplingAdaptiveGlyph = 35,
    SamplingTransition30 = 36,
    SamplingActiveVertexFast = 37,
    SamplingForcedLod = 38,
    SamplingClosurePrecision = 39,
    SamplingBevelPrecision = 40,
    SamplingFastStrokeStart = 41,
    SamplingBevelPrecisionV2 = 42,
    SamplingStrokeDirection = 43,
    SamplingFastStrokeStart1035 = 44,
    SamplingResolutionAdaptive = 45,
    SamplingCostAwareLayout = 46,
    SamplingFastStrokeStart21 = 47,
    SamplingAdaptiveFast = 48,
    SamplingLoopClosurePrecision = 49,
    SamplingAdaptiveVertexMotion = 50,
    SamplingQuality = 51,
    SamplingBalanced = 52,
    SamplingFastMode = 53
};

enum class GlyphLod {
    Original,
    Adaptive,
    Forced
};

enum class PrecisionExperiment {
    None = 0,
    Movement = 1,
    EndpointClosure = 2,
    MovementOptimized = 3,
    GlyphPrecision = 4,
    ScaleAwarePrecision = 5,
    PrecisionEfficiency = 6
};

struct TimingConfig {
    int version = 45;
    ExecutionMode executionMode = ExecutionMode::ScheduleQpc;
    PrecisionExperiment precisionExperiment = PrecisionExperiment::None;
    TimingProfile profile = TimingProfile::Reference1014;
    TimingProfile appliedProfile = TimingProfile::Reference1014;
    GlyphSet glyphSet = GlyphSet::Reference1014;
    int interpolationMode = 2; // 0..7 preserved; 8 = SamplingRobust, 9 = SamplingStrokeRel, 10 = SamplingFast, 11 = SamplingGeometry
    bool holdCtrlThroughout = false;
    int holdCtrlMoveToPressMs = -1;
    bool activeVertexProtection = false;
    bool reduceActiveVertexDwell = false;
    bool closurePrecision = false;
    bool loopClosurePrecision = false;
    bool adaptiveVertexMotion = false;
    bool closureAccountingAudit = false;
    bool selectiveQualityPrecision = false;
    bool fastSelectivePrecision = false;
    bool bevelPrecision = false;
    bool bevelPrecisionV2 = false;
    bool strokeDirectionOptimization = false;
    bool resolutionAdaptive = false;
    bool costAwareLayout = false;
    GlyphLod glyphLod = GlyphLod::Original;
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
    double cornerCosThreshold = 0.35; // sharp corner cosA threshold (< 0.48 catches stretched 'S' bends cleanly in mode 7)
    double minPrecisionSegPx = 0.0;   // floor for short-segment precision ceiling in mode 7 (0 = dynamic boundary-only)
    double shortApproachStepPx = 3.8; // interior step on short precision segments in mode 7
    int shortApproachStepMs = 9;      // interior step interval on short precision segments in mode 7
    int bevelPauseMs = 35;
    int cornerPauseMs = 40;
    int reversalPauseMs = 40;
    int endDwellMs = 40;
    double endLandingZonePx = 8.0;     // dedicated terminal endpoint landing shoulder in mode 6
    double endCoreZonePx = 4.0;        // dedicated terminal endpoint inner core zone in mode 6
    double endApproachStepPx = 3.8;    // terminal approach shoulder step in mode 6
    int endApproachStepMs = 9;         // terminal approach shoulder interval in mode 6
    double endRetracePx = 0.0;         // optional backtrack distance along terminal segment (0 = disabled)
    double endRetraceStepPx = 2.0;     // retrace step size along existing stroke geometry
    int endRetraceStepMs = 10;         // delay between multi-step retrace moves
    int endRetracePreDwellMs = 18;     // stationary hold at endpoint before retracing
    int endRetracePostDwellMs = 12;    // stationary hold after retrace before LEFTUP
    double endRetraceMinSegPx = 18.0;  // minimum terminal segment length eligible for retrace
    bool endRetraceIndependentOnly = false; // restrict retrace to 2-vertex straight strokes
    bool selectiveSeamRetrace = false; // skip heavy retrace/preSplit on closed seam-overlap stubs (mode 10)
    int seamEndDwellMs = 20;           // compact closure hold on seam-overlap stubs when selectiveSeamRetrace is true
    double startTakeoffStepPx = 0.0;   // optional stroke-start core step ceiling (0 = use endpointStepPx)
    int startTakeoffStepMs = 0;        // optional stroke-start core step wait (0 = use endpointStepMs)
    int vertexPreSplitMs = 0;          // pre-arrival pause (ms) just before final <=2.3px landing step (mode 8-10)
    int cornerBudgetMs = 45;           // target near-vertex residence budget for sharp corners (mode 8; +4 reversal)
    int bevelBudgetMs = 29;            // target near-vertex residence budget for polygon bevels (mode 8)
    int endBudgetMs = 50;              // target terminal endpoint residence budget (mode 8)
    double strokePeriodMs = 49.5;      // candidate stroke-relative sampling period anchored at LEFTDOWN (mode 9)
    double strokePhaseMarginMs = 6.5;  // timing margin past stroke-relative sample boundary (mode 9)
    int releaseGapMs = 15;
    int postReleaseSettleMs = 45;
    int finalSettleMs = 30;
    int waitModifiersMs = 150;
};

using EmojiPins = std::array<std::string, 6>;

struct AppConfig {
    CalibrationData calib;
    TimingConfig timing;
    EmojiPins emojiPins;
};

struct DrawingPlan {
    std::vector<std::wstring> lines;
    std::vector<Stroke> strokes; // in absolute target pixel coordinates
    ScreenRect targetRect;
    double glyphHeightPx = 0.0;
    double glyphWidthScalePx = 0.0;
    double totalInkPx = 0.0;
    double totalTravelPx = 0.0;
    std::vector<char> strokeGlyphs;
};

} // namespace md
