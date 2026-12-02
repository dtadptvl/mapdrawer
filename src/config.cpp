#include "config.hpp"
#include "emoji.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>

namespace md {
namespace {

std::wstring getIniString(const wchar_t* section, const wchar_t* key, const wchar_t* def, const std::wstring& path) {
    wchar_t buf[256] = {};
    GetPrivateProfileStringW(section, key, def, buf, 256, path.c_str());
    return buf;
}

double getIniDouble(const wchar_t* section, const wchar_t* key, double def, const std::wstring& path) {
    std::wstring s = getIniString(section, key, L"", path);
    if (s.empty()) {
        return def;
    }
    wchar_t* end = nullptr;
    double v = wcstod(s.c_str(), &end);
    if (end == s.c_str() || !std::isfinite(v)) {
        return def;
    }
    return v;
}

int getIniInt(const wchar_t* section, const wchar_t* key, int def, const std::wstring& path) {
    return static_cast<int>(GetPrivateProfileIntW(section, key, def, path.c_str()));
}

void writeIniDouble(const wchar_t* section, const wchar_t* key, double val, const std::wstring& path) {
    wchar_t buf[64] = {};
    swprintf_s(buf, L"%.6f", val);
    WritePrivateProfileStringW(section, key, buf, path.c_str());
}

void writeIniInt(const wchar_t* section, const wchar_t* key, int val, const std::wstring& path) {
    wchar_t buf[32] = {};
    swprintf_s(buf, L"%d", val);
    WritePrivateProfileStringW(section, key, buf, path.c_str());
}

void ensureParentDir(const std::wstring& filePath) {
    size_t pos = filePath.find_last_of(L"\\/");
    if (pos != std::wstring::npos) {
        CreateDirectoryW(filePath.substr(0, pos).c_str(), nullptr);
    }
}

bool equalsInsensitive(const std::wstring& a, const wchar_t* b) {
    return _wcsicmp(a.c_str(), b) == 0;
}

constexpr TimingProfile kStableProfile = TimingProfile::SamplingClosurePrecision;
constexpr TimingProfile kDefaultProfile = TimingProfile::SamplingBalanced;

bool isCurrentExperiment(TimingProfile profile) {
    return profile == TimingProfile::SamplingQuality ||
           profile == TimingProfile::SamplingBalanced ||
           profile == TimingProfile::SamplingFastMode;
}

} // namespace

const wchar_t* timingProfileKeyName(TimingProfile profile) {
    switch (profile) {
    case TimingProfile::Reference1014:      return L"Reference1014";
    case TimingProfile::Legacy109Exact:     return L"Legacy109Exact";
    case TimingProfile::Quality1014:        return L"Quality1014";
    case TimingProfile::ExpFast400:         return L"ExpFast400";
    case TimingProfile::ExpVel830:          return L"ExpVel830";
    case TimingProfile::ExpVel830Step8:     return L"ExpVel830Step8";
    case TimingProfile::ExpVel830Safe:      return L"ExpVel830Safe";
    case TimingProfile::Fidelity1019:       return L"Fidelity1019";
    case TimingProfile::Fidelity1019Env:    return L"Fidelity1019Env";
    case TimingProfile::Fidelity1020:       return L"Fidelity1020";
    case TimingProfile::Fidelity1020Land:   return L"Fidelity1020Land";
    case TimingProfile::Fidelity1020Dwell:  return L"Fidelity1020Dwell";
    case TimingProfile::Fidelity1020Retrace:return L"Fidelity1020Retrace";
    case TimingProfile::Fidelity1021:       return L"Fidelity1021";
    case TimingProfile::SamplingRobust:       return L"SamplingRobust";
    case TimingProfile::SamplingStrokeRel:    return L"SamplingStrokeRel";
    case TimingProfile::SamplingFast:         return L"SamplingFast";
    case TimingProfile::SamplingRobust1100:   return L"SamplingRobust1100";
    case TimingProfile::SamplingRobust1300:   return L"SamplingRobust1300";
    case TimingProfile::SamplingFastSafeTrans:return L"SamplingFastSafeTrans";
    case TimingProfile::SamplingFast1800:     return L"SamplingFast1800";
    case TimingProfile::SamplingFast2000:     return L"SamplingFast2000";
    case TimingProfile::SamplingGeometry:     return L"SamplingGeometry";
    case TimingProfile::SamplingMovementPrecision: return L"SamplingMovementPrecision";
    case TimingProfile::SamplingEndpointClosurePrecision: return L"SamplingEndpointClosurePrecision";
    case TimingProfile::SamplingMovementFast: return L"SamplingMovementFast";
    case TimingProfile::SamplingMovementOptimized: return L"SamplingMovementOptimized";
    case TimingProfile::SamplingSpeedOptimized: return L"SamplingSpeedOptimized";
    case TimingProfile::SamplingGlyphPrecision: return L"SamplingGlyphPrecision";
    case TimingProfile::SamplingScaleAwarePrecision: return L"SamplingScaleAwarePrecision";
    case TimingProfile::SamplingPrecisionEfficiency: return L"SamplingPrecisionEfficiency";
    case TimingProfile::SamplingHoldCtrlSafe: return L"SamplingHoldCtrlSafe";
    case TimingProfile::SamplingHoldCtrlFast: return L"SamplingHoldCtrlFast";
    case TimingProfile::SamplingActiveVertex: return L"SamplingActiveVertex";
    case TimingProfile::SamplingAdaptiveGlyph: return L"SamplingAdaptiveGlyph";
    case TimingProfile::SamplingTransition30: return L"SamplingTransition30";
    case TimingProfile::SamplingActiveVertexFast: return L"SamplingActiveVertexFast";
    case TimingProfile::SamplingForcedLod: return L"SamplingForcedLod";
    case TimingProfile::SamplingClosurePrecision: return L"SamplingClosurePrecision";
    case TimingProfile::SamplingBevelPrecision: return L"SamplingBevelPrecision";
    case TimingProfile::SamplingFastStrokeStart: return L"SamplingFastStrokeStart";
    case TimingProfile::SamplingBevelPrecisionV2: return L"SamplingBevelPrecisionV2";
    case TimingProfile::SamplingStrokeDirection: return L"SamplingStrokeDirection";
    case TimingProfile::SamplingFastStrokeStart1035: return L"SamplingFastStrokeStart1035";
    case TimingProfile::SamplingResolutionAdaptive: return L"SamplingResolutionAdaptive";
    case TimingProfile::SamplingCostAwareLayout: return L"SamplingCostAwareLayout";
    case TimingProfile::SamplingFastStrokeStart21: return L"SamplingFastStrokeStart21";
    case TimingProfile::SamplingAdaptiveFast: return L"SamplingAdaptiveFast";
    case TimingProfile::SamplingLoopClosurePrecision: return L"SamplingLoopClosurePrecision";
    case TimingProfile::SamplingAdaptiveVertexMotion: return L"SamplingAdaptiveVertexMotion";
    case TimingProfile::SamplingQuality:      return L"SamplingQuality";
    case TimingProfile::SamplingBalanced:     return L"SamplingBalanced";
    case TimingProfile::SamplingFastMode:     return L"SamplingFastMode";
    case TimingProfile::Custom:               return L"Custom";
    }
    return L"Reference1014";
}

TimingProfile parseTimingProfileName(const std::wstring& name) {
    if (equalsInsensitive(name, L"Reference1014") ||
        equalsInsensitive(name, L"Reference") ||
        equalsInsensitive(name, L"HighQuality")) {
        return TimingProfile::Reference1014;
    }
    if (equalsInsensitive(name, L"Legacy109Exact") ||
        equalsInsensitive(name, L"Legacy109") ||
        equalsInsensitive(name, L"1.0.9")) {
        return TimingProfile::Legacy109Exact;
    }
    if (equalsInsensitive(name, L"Quality1014") ||
        equalsInsensitive(name, L"AdaptiveFast") ||
        equalsInsensitive(name, L"AdaptiveVelocity")) {
        return TimingProfile::Quality1014;
    }
    if (equalsInsensitive(name, L"ExpFast400")) {
        return TimingProfile::ExpFast400;
    }
    if (equalsInsensitive(name, L"ExpVel830")) {
        return TimingProfile::ExpVel830;
    }
    if (equalsInsensitive(name, L"ExpVel830Step8")) {
        return TimingProfile::ExpVel830Step8;
    }
    if (equalsInsensitive(name, L"ExpVel830Safe")) {
        return TimingProfile::ExpVel830Safe;
    }
    if (equalsInsensitive(name, L"Fidelity1019")) {
        return TimingProfile::Fidelity1019;
    }
    if (equalsInsensitive(name, L"Fidelity1019Env")) {
        return TimingProfile::Fidelity1019Env;
    }
    if (equalsInsensitive(name, L"Fidelity1020") ||
        equalsInsensitive(name, L"Balanced1020") ||
        equalsInsensitive(name, L"LegacyBalanced")) {
        return TimingProfile::Fidelity1020;
    }
    if (equalsInsensitive(name, L"Fidelity1020Land")) {
        return TimingProfile::Fidelity1020Land;
    }
    if (equalsInsensitive(name, L"Fidelity1020Dwell")) {
        return TimingProfile::Fidelity1020Dwell;
    }
    if (equalsInsensitive(name, L"Fidelity1020Retrace") || equalsInsensitive(name, L"Fast")) {
        return TimingProfile::Fidelity1020Retrace;
    }
    if (equalsInsensitive(name, L"Fidelity1021")) {
        return TimingProfile::Fidelity1021;
    }
    if (equalsInsensitive(name, L"SamplingRobust") ||
        equalsInsensitive(name, L"SamplingAwareRobust") ||
        equalsInsensitive(name, L"Robust1022")) {
        return TimingProfile::SamplingRobust;
    }
    if (equalsInsensitive(name, L"SamplingStrokeRel") ||
        equalsInsensitive(name, L"SamplingAwareStrokeRel") ||
        equalsInsensitive(name, L"StrokeRelative1022") ||
        equalsInsensitive(name, L"StrokeRel1022")) {
        return TimingProfile::SamplingStrokeRel;
    }
    if (equalsInsensitive(name, L"SamplingFast") ||
        equalsInsensitive(name, L"SamplingAwareFast") ||
        equalsInsensitive(name, L"Fast1023")) {
        return TimingProfile::SamplingFast;
    }
    if (equalsInsensitive(name, L"SamplingRobust1100") ||
        equalsInsensitive(name, L"Robust1100")) {
        return TimingProfile::SamplingRobust1100;
    }
    if (equalsInsensitive(name, L"SamplingRobust1300") ||
        equalsInsensitive(name, L"Robust1300")) {
        return TimingProfile::SamplingRobust1300;
    }
    if (equalsInsensitive(name, L"SamplingFastSafeTrans") ||
        equalsInsensitive(name, L"FastTransFix") ||
        equalsInsensitive(name, L"SamplingFastTransFix") ||
        equalsInsensitive(name, L"Balanced1025")) {
        return TimingProfile::SamplingFastSafeTrans;
    }
    if (equalsInsensitive(name, L"SamplingFast1800") ||
        equalsInsensitive(name, L"Fast1800")) {
        return TimingProfile::SamplingFast1800;
    }
    if (equalsInsensitive(name, L"SamplingFast2000") ||
        equalsInsensitive(name, L"Fast2000")) {
        return TimingProfile::SamplingFast2000;
    }
    if (equalsInsensitive(name, L"SamplingGeometry") ||
        equalsInsensitive(name, L"GeometryAware") ||
        equalsInsensitive(name, L"Geom1026") ||
        equalsInsensitive(name, L"SamplingAwareGeometry")) {
        return TimingProfile::SamplingGeometry;
    }
    if (equalsInsensitive(name, L"SamplingMovementPrecision")) {
        return TimingProfile::SamplingMovementPrecision;
    }
    if (equalsInsensitive(name, L"SamplingMovementFast") ||
        equalsInsensitive(name, L"SamplingSpeedOptimized") || equalsInsensitive(name, L"SpeedOptimized")) {
        return TimingProfile::SamplingMovementFast;
    }
    if (equalsInsensitive(name, L"SamplingMovementOptimized")) {
        return TimingProfile::SamplingMovementOptimized;
    }
    if (equalsInsensitive(name, L"Balanced") ||
        equalsInsensitive(name, L"SamplingGlyphPrecision") || equalsInsensitive(name, L"GlyphPrecision")) {
        return TimingProfile::SamplingGlyphPrecision;
    }
    if (equalsInsensitive(name, L"SamplingScaleAwarePrecision") ||
        equalsInsensitive(name, L"ScaleAwarePrecision") ||
        equalsInsensitive(name, L"ScaleAware")) {
        return TimingProfile::SamplingScaleAwarePrecision;
    }
    if (equalsInsensitive(name, L"SamplingPrecisionEfficiency") ||
        equalsInsensitive(name, L"PrecisionEfficiency")) {
        return TimingProfile::SamplingPrecisionEfficiency;
    }
    if (equalsInsensitive(name, L"Stable")) {
        return kStableProfile;
    }
    for (const auto profile : {TimingProfile::SamplingHoldCtrlSafe, TimingProfile::SamplingHoldCtrlFast,
                               TimingProfile::SamplingActiveVertex, TimingProfile::SamplingAdaptiveGlyph,
                               TimingProfile::SamplingTransition30, TimingProfile::SamplingActiveVertexFast,
                               TimingProfile::SamplingForcedLod, TimingProfile::SamplingClosurePrecision,
                               TimingProfile::SamplingBevelPrecision, TimingProfile::SamplingFastStrokeStart,
                               TimingProfile::SamplingBevelPrecisionV2, TimingProfile::SamplingStrokeDirection,
                               TimingProfile::SamplingFastStrokeStart1035, TimingProfile::SamplingResolutionAdaptive,
                               TimingProfile::SamplingCostAwareLayout, TimingProfile::SamplingFastStrokeStart21,
                               TimingProfile::SamplingAdaptiveFast, TimingProfile::SamplingLoopClosurePrecision,
                               TimingProfile::SamplingAdaptiveVertexMotion, TimingProfile::SamplingQuality,
                               TimingProfile::SamplingBalanced, TimingProfile::SamplingFastMode}) {
        if (equalsInsensitive(name, timingProfileKeyName(profile))) {
            return profile;
        }
    }
    if (equalsInsensitive(name, L"SamplingEndpointClosurePrecision")) {
        return TimingProfile::SamplingEndpointClosurePrecision;
    }
    if (equalsInsensitive(name, L"Custom")) {
        return TimingProfile::Custom;
    }
    // Deprecated 1.0.15/1.0.16/1.0.17 intermediate names fall back safely to Reference1014.
    return TimingProfile::Reference1014;
}

TimingConfig makeVelocityEnvelopePreset(TimingProfile profile,
                                        double cruiseStepPx,
                                        int moveStepMs,
                                        bool extraSafeTransitions) {
    TimingConfig cfg;
    cfg.executionMode = ExecutionMode::ScheduleQpc;
    cfg.profile = profile;
    cfg.appliedProfile = profile;
    cfg.interpolationMode = 4; // 1.0.18 asymmetric velocity envelope
    cfg.holdCtrlThroughout = false;
    cfg.moveStepPx = cruiseStepPx;
    cfg.moveStepMs = moveStepMs;
    cfg.cruiseStepPx = cruiseStepPx;
    cfg.approachStepPx = 3.8;
    cfg.approachStepMs = 9;
    cfg.nearCornerStepPx = 3.5;
    cfg.bevelStepMs = 8;
    cfg.cornerStepPx = 2.5;
    cfg.cornerStepMs = 10;
    cfg.endpointStepPx = 2.5;
    cfg.endpointStepMs = 10;
    cfg.reversalStepPx = 2.0;
    cfg.reversalStepMs = 10;
    cfg.precisionZonePx = 4.0;

    if (extraSafeTransitions) {
        cfg.initialSettleMs = 60;
        cfg.releaseGapMs = 14;        // 52 ms strictly before cursor move
        cfg.postReleaseSettleMs = 38;
        cfg.prePressSettleMs = 24;    // 42 ms after move before LEFTDOWN
        cfg.ctrlSettleMs = 18;
        cfg.postPressSettleMs = 26;
        cfg.bevelPauseMs = 10;
        cfg.cornerPauseMs = 22;
        cfg.reversalPauseMs = 26;
        cfg.endDwellMs = 22;
        cfg.finalSettleMs = 15;
    } else {
        cfg.initialSettleMs = 50;
        cfg.releaseGapMs = 10;        // 46 ms strictly before cursor move (> 30Hz Dota tick)
        cfg.postReleaseSettleMs = 36;
        cfg.prePressSettleMs = 20;    // 34 ms after move before LEFTDOWN
        cfg.ctrlSettleMs = 14;
        cfg.postPressSettleMs = 20;
        cfg.bevelPauseMs = 8;
        cfg.cornerPauseMs = 18;
        cfg.reversalPauseMs = 24;
        cfg.endDwellMs = 20;
        cfg.finalSettleMs = 12;
    }
    cfg.waitModifiersMs = 150;
    return cfg;
}

TimingConfig makeTimingPreset(TimingProfile profile) {
    TimingConfig cfg; // starts at verified 1.0.14 Reference1014 default (Version=18)
    if (profile == TimingProfile::Reference1014 || profile == TimingProfile::Custom) {
        cfg.profile = profile;
        cfg.appliedProfile = profile;
        return cfg;
    }

    if (profile == TimingProfile::SamplingMovementPrecision ||
        profile == TimingProfile::SamplingEndpointClosurePrecision) {
        cfg = makeTimingPreset(TimingProfile::SamplingFast1800);
        cfg.profile = profile;
        cfg.appliedProfile = profile;
        cfg.precisionExperiment = profile == TimingProfile::SamplingMovementPrecision
                                      ? PrecisionExperiment::Movement
                                      : PrecisionExperiment::EndpointClosure;
        return cfg;
    }

    if (profile == TimingProfile::SamplingSpeedOptimized) {
        // Obsolete 1.0.29 Speed Optimized maps to canonical Balanced.
        return makeTimingPreset(TimingProfile::SamplingGlyphPrecision);
    }

    if (profile == TimingProfile::SamplingGlyphPrecision) {
        cfg = makeTimingPreset(TimingProfile::SamplingMovementFast);
        cfg.profile = cfg.appliedProfile = profile;
        cfg.precisionExperiment = PrecisionExperiment::GlyphPrecision;
        cfg.glyphSet = GlyphSet::GlyphPrecision;
        return cfg;
    }

    if (profile >= TimingProfile::SamplingHoldCtrlSafe && profile <= TimingProfile::SamplingAdaptiveGlyph) {
        cfg = makeTimingPreset(TimingProfile::SamplingGlyphPrecision);
        cfg.profile = cfg.appliedProfile = profile;
        cfg.holdCtrlThroughout = profile == TimingProfile::SamplingHoldCtrlSafe ||
                                 profile == TimingProfile::SamplingHoldCtrlFast;
        if (profile == TimingProfile::SamplingHoldCtrlFast) cfg.holdCtrlMoveToPressMs = cfg.prePressSettleMs;
        cfg.activeVertexProtection = profile == TimingProfile::SamplingActiveVertex;
        if (profile == TimingProfile::SamplingAdaptiveGlyph) cfg.glyphLod = GlyphLod::Adaptive;
        return cfg;
    }

    if (profile >= TimingProfile::SamplingTransition30 && profile <= TimingProfile::SamplingForcedLod) {
        cfg = makeTimingPreset(TimingProfile::SamplingActiveVertex);
        cfg.profile = cfg.appliedProfile = profile;
        if (profile == TimingProfile::SamplingTransition30) {
            cfg.holdCtrlThroughout = true;
            cfg.holdCtrlMoveToPressMs = 30;
        }
        cfg.reduceActiveVertexDwell = profile == TimingProfile::SamplingActiveVertexFast;
        if (profile == TimingProfile::SamplingForcedLod) cfg.glyphLod = GlyphLod::Forced;
        return cfg;
    }

    if (profile == TimingProfile::SamplingClosurePrecision ||
        profile == TimingProfile::SamplingBevelPrecision ||
        profile == TimingProfile::SamplingFastStrokeStart1035) {
        cfg = makeTimingPreset(TimingProfile::SamplingActiveVertexFast);
        cfg.profile = cfg.appliedProfile = profile;
        cfg.closurePrecision = profile == TimingProfile::SamplingClosurePrecision;
        cfg.bevelPrecision = profile == TimingProfile::SamplingBevelPrecision;
        if (profile == TimingProfile::SamplingFastStrokeStart1035) cfg.postPressSettleMs = 18;
        return cfg;
    }

    if (profile == TimingProfile::SamplingBevelPrecisionV2 ||
        profile == TimingProfile::SamplingStrokeDirection ||
        profile == TimingProfile::SamplingFastStrokeStart) {
        cfg = makeTimingPreset(kStableProfile);
        cfg.profile = cfg.appliedProfile = profile;
        if (profile == TimingProfile::SamplingBevelPrecisionV2) {
            cfg.bevelPrecision = true;
            cfg.bevelPrecisionV2 = true;
        } else if (profile == TimingProfile::SamplingStrokeDirection) {
            cfg.strokeDirectionOptimization = true;
        } else {
            cfg.postPressSettleMs = 18;
        }
        return cfg;
    }

    if (profile == TimingProfile::SamplingResolutionAdaptive ||
        profile == TimingProfile::SamplingCostAwareLayout ||
        profile == TimingProfile::SamplingFastStrokeStart21) {
        cfg = makeTimingPreset(kStableProfile);
        cfg.profile = cfg.appliedProfile = profile;
        cfg.resolutionAdaptive = profile == TimingProfile::SamplingResolutionAdaptive;
        cfg.costAwareLayout = profile == TimingProfile::SamplingCostAwareLayout;
        if (profile == TimingProfile::SamplingFastStrokeStart21) {
            cfg.postPressSettleMs = 21;
        }
        return cfg;
    }

    if (profile == TimingProfile::SamplingAdaptiveFast) {
        cfg = makeTimingPreset(kStableProfile);
        cfg.profile = cfg.appliedProfile = profile;
        cfg.resolutionAdaptive = true;
        cfg.costAwareLayout = false;
        cfg.postPressSettleMs = 21;
        return cfg;
    }

    if (profile == TimingProfile::SamplingLoopClosurePrecision ||
        profile == TimingProfile::SamplingAdaptiveVertexMotion) {
        cfg = makeTimingPreset(kStableProfile);
        cfg.profile = cfg.appliedProfile = profile;
        cfg.loopClosurePrecision = (profile == TimingProfile::SamplingLoopClosurePrecision);
        cfg.adaptiveVertexMotion = (profile == TimingProfile::SamplingAdaptiveVertexMotion);
        return cfg;
    }

    if (profile == TimingProfile::SamplingBalanced) {
        cfg = makeTimingPreset(TimingProfile::SamplingLoopClosurePrecision);
        cfg.profile = cfg.appliedProfile = TimingProfile::SamplingBalanced;
        cfg.closureAccountingAudit = true;
        return cfg;
    }

    if (profile == TimingProfile::SamplingQuality) {
        cfg = makeTimingPreset(TimingProfile::SamplingBalanced);
        cfg.profile = cfg.appliedProfile = TimingProfile::SamplingQuality;
        cfg.reduceActiveVertexDwell = false;
        cfg.selectiveQualityPrecision = true;
        cfg.cruiseStepPx = 9.8;
        cfg.moveStepMs = 6;
        cfg.minPrecisionSegPx = 22.0;
        cfg.approachStepPx = 4.6;
        cfg.approachStepMs = 7;
        cfg.shortApproachStepPx = 3.2;
        cfg.shortApproachStepMs = 8;
        cfg.nearCornerStepPx = 2.6;
        cfg.bevelStepMs = 9;
        cfg.endLandingZonePx = 8.5;
        cfg.endCoreZonePx = 3.2;
        cfg.endApproachStepPx = 4.5;
        cfg.endApproachStepMs = 7;
        cfg.endRetracePx = 2.0;
        cfg.cornerBudgetMs = 54;
        cfg.bevelBudgetMs = 42;
        cfg.endBudgetMs = 60;
        return cfg;
    }

    if (profile == TimingProfile::SamplingFastMode) {
        cfg = makeTimingPreset(TimingProfile::SamplingBalanced);
        cfg.profile = cfg.appliedProfile = TimingProfile::SamplingFastMode;
        cfg.postPressSettleMs = 21;
        cfg.costAwareLayout = true;
        cfg.fastSelectivePrecision = true;
        cfg.approachStepPx = 6.5;
        cfg.approachStepMs = 6;
        cfg.shortApproachStepPx = 5.0;
        cfg.shortApproachStepMs = 6;
        cfg.nearCornerStepPx = 3.8;
        cfg.bevelStepMs = 6;
        cfg.cornerStepPx = 2.4;
        cfg.cornerStepMs = 6;
        cfg.endpointStepPx = 2.4;
        cfg.endpointStepMs = 6;
        cfg.startTakeoffStepPx = 2.0;
        cfg.startTakeoffStepMs = 10;
        cfg.minPrecisionSegPx = 17.0;
        cfg.endLandingZonePx = 6.0;
        cfg.endCoreZonePx = 2.4;
        cfg.endApproachStepPx = 7.0;
        cfg.endApproachStepMs = 6;
        cfg.endRetracePx = 1.8;
        cfg.endRetraceStepMs = 6;
        cfg.seamEndDwellMs = 14;
        cfg.vertexPreSplitMs = 10;
        cfg.cornerBudgetMs = 50;
        cfg.bevelBudgetMs = 33;
        cfg.endBudgetMs = 51;
        return cfg;
    }

    if (profile == TimingProfile::SamplingScaleAwarePrecision) {
        cfg = makeTimingPreset(TimingProfile::SamplingGlyphPrecision);
        cfg.profile = cfg.appliedProfile = profile;
        cfg.precisionExperiment = PrecisionExperiment::ScaleAwarePrecision;
        return cfg;
    }

    if (profile == TimingProfile::SamplingPrecisionEfficiency) {
        cfg = makeTimingPreset(TimingProfile::SamplingGlyphPrecision);
        cfg.profile = cfg.appliedProfile = profile;
        cfg.precisionExperiment = PrecisionExperiment::PrecisionEfficiency;
        return cfg;
    }

    if (profile == TimingProfile::SamplingMovementFast || profile == TimingProfile::SamplingMovementOptimized) {
        cfg = makeTimingPreset(TimingProfile::SamplingMovementPrecision);
        cfg.profile = cfg.appliedProfile = profile;
        if (profile == TimingProfile::SamplingMovementFast) {
            cfg.cruiseStepPx = 12.0;
        } else {
            cfg.precisionExperiment = PrecisionExperiment::MovementOptimized;
        }
        return cfg;
    }

    if (profile == TimingProfile::Legacy109Exact) {
        // Exact historical 1.0.9 execution control: GetTickCount() scheduler + 1.0.9 step/dwell rules.
        cfg.executionMode = ExecutionMode::Legacy109Gtc;
        cfg.profile = TimingProfile::Legacy109Exact;
        cfg.appliedProfile = TimingProfile::Legacy109Exact;
        cfg.interpolationMode = 2;
        cfg.holdCtrlThroughout = false;
        cfg.initialSettleMs = 60;
        cfg.ctrlSettleMs = 7;
        cfg.prePressSettleMs = 12;
        cfg.postPressSettleMs = 10;
        cfg.moveStepMs = 6;
        cfg.moveStepPx = 5.0;
        cfg.bevelPauseMs = 6;
        cfg.cornerPauseMs = 14;
        cfg.reversalPauseMs = 14;
        cfg.endDwellMs = 14;
        cfg.releaseGapMs = 3;
        cfg.postReleaseSettleMs = 24;
        cfg.finalSettleMs = 10;
        cfg.waitModifiersMs = 150;
        return cfg;
    }

    if (profile == TimingProfile::ExpFast400) {
        // Uniform 4.0px/10ms (400px/s) dense fallback candidate with verified 48/38/22ms transitions.
        cfg.executionMode = ExecutionMode::ScheduleQpc;
        cfg.profile = TimingProfile::ExpFast400;
        cfg.appliedProfile = TimingProfile::ExpFast400;
        cfg.interpolationMode = 2;
        cfg.holdCtrlThroughout = false;
        cfg.initialSettleMs = 50;
        cfg.releaseGapMs = 12;
        cfg.postReleaseSettleMs = 36;
        cfg.prePressSettleMs = 22;
        cfg.ctrlSettleMs = 16;
        cfg.postPressSettleMs = 22;
        cfg.moveStepPx = 4.0;
        cfg.moveStepMs = 10;
        cfg.bevelPauseMs = 12;
        cfg.cornerPauseMs = 18;
        cfg.reversalPauseMs = 20;
        cfg.endDwellMs = 18;
        cfg.finalSettleMs = 15;
        cfg.waitModifiersMs = 150;
        return cfg;
    }

    if (profile == TimingProfile::ExpVel830) {
        return makeVelocityEnvelopePreset(TimingProfile::ExpVel830, 5.1, 6, false);
    }

    if (profile == TimingProfile::ExpVel830Step8) {
        return makeVelocityEnvelopePreset(TimingProfile::ExpVel830Step8, 6.7, 8, false);
    }

    if (profile == TimingProfile::ExpVel830Safe) {
        return makeVelocityEnvelopePreset(TimingProfile::ExpVel830Safe, 5.1, 6, true);
    }

    if (profile == TimingProfile::Fidelity1019 ||
        profile == TimingProfile::Fidelity1019Env ||
        profile == TimingProfile::Fidelity1020 ||
        profile == TimingProfile::Fidelity1020Land ||
        profile == TimingProfile::Fidelity1020Dwell ||
        profile == TimingProfile::Fidelity1020Retrace ||
        profile == TimingProfile::Fidelity1021 ||
        profile == TimingProfile::SamplingRobust ||
        profile == TimingProfile::SamplingRobust1100 ||
        profile == TimingProfile::SamplingRobust1300 ||
        profile == TimingProfile::SamplingStrokeRel ||
        profile == TimingProfile::SamplingFast ||
        profile == TimingProfile::SamplingFastSafeTrans ||
        profile == TimingProfile::SamplingFast1800 ||
        profile == TimingProfile::SamplingFast2000 ||
        profile == TimingProfile::SamplingGeometry) {
        const bool isRobustFamily = (profile == TimingProfile::SamplingRobust ||
                                     profile == TimingProfile::SamplingRobust1100 ||
                                     profile == TimingProfile::SamplingRobust1300);
        const bool isGeometryAware = (profile == TimingProfile::SamplingGeometry);
        const bool isFastEngine = (profile == TimingProfile::SamplingFast ||
                                   profile == TimingProfile::SamplingFastSafeTrans ||
                                   profile == TimingProfile::SamplingFast1800 ||
                                   profile == TimingProfile::SamplingFast2000 ||
                                   isGeometryAware);
        double cruiseStep = 5.1;
        if (profile == TimingProfile::SamplingFast1800) {
            cruiseStep = 10.8;
        } else if (profile == TimingProfile::SamplingFast2000 || isGeometryAware) {
            cruiseStep = 12.0;
        } else if (isFastEngine) {
            cruiseStep = 9.5;
        } else if (profile == TimingProfile::SamplingRobust1100) {
            cruiseStep = 6.6;
        } else if (profile == TimingProfile::SamplingRobust1300) {
            cruiseStep = 7.8;
        }
        cfg = makeVelocityEnvelopePreset(profile, cruiseStep, 6, false);
        cfg.interpolationMode = (profile == TimingProfile::Fidelity1019 || profile == TimingProfile::Fidelity1019Env)
                                    ? 5
                                    : (profile == TimingProfile::Fidelity1021
                                           ? 7
                                           : (isRobustFamily
                                                  ? 8
                                                  : (profile == TimingProfile::SamplingStrokeRel
                                                         ? 9
                                                         : (isGeometryAware ? 11 : (isFastEngine ? 10 : 6)))));
        cfg.glyphSet = (profile == TimingProfile::Fidelity1019Env) ? GlyphSet::Reference1014 : GlyphSet::Targeted1019;
        cfg.nearCornerStepPx = 3.0;
        cfg.bevelStepMs = 9;
        cfg.reversalStepPx = 2.0;
        cfg.reversalStepMs = 12;
        cfg.precisionZonePx = 4.5;
        cfg.initialSettleMs = 52;
        cfg.releaseGapMs = 11;
        cfg.postReleaseSettleMs = 38;
        cfg.prePressSettleMs = 22;
        cfg.ctrlSettleMs = 15;
        cfg.postPressSettleMs = 22;
        cfg.bevelPauseMs = 15;
        cfg.cornerPauseMs = 24;
        cfg.reversalPauseMs = 28;
        cfg.endDwellMs = 25;
        cfg.finalSettleMs = 14;

        if (profile == TimingProfile::Fidelity1020Land) {
            cfg.endLandingZonePx = 15.0;
            cfg.endCoreZonePx = 7.5;
            cfg.endApproachStepPx = 3.2;
            cfg.endApproachStepMs = 10;
            cfg.endpointStepPx = 2.1;
            cfg.endpointStepMs = 11;
        } else if (profile == TimingProfile::Fidelity1020Dwell) {
            cfg.endDwellMs = 42;
        } else if (profile == TimingProfile::Fidelity1020Retrace) {
            cfg.endRetracePx = 4.0;
            cfg.endRetraceStepPx = 2.0;
            cfg.endRetraceStepMs = 10;
            cfg.endRetracePreDwellMs = 18;
            cfg.endRetracePostDwellMs = 12;
            cfg.endRetraceMinSegPx = 18.0;
            cfg.endRetraceIndependentOnly = false;
        } else if (profile == TimingProfile::Fidelity1020) {
            cfg.endLandingZonePx = 14.0;
            cfg.endCoreZonePx = 7.0;
            cfg.endApproachStepPx = 3.3;
            cfg.endApproachStepMs = 10;
            cfg.endpointStepPx = 2.2;
            cfg.endpointStepMs = 11;
            cfg.endDwellMs = 36;
            cfg.endRetracePx = 3.5;
            cfg.endRetraceStepPx = 1.8;
            cfg.endRetraceStepMs = 10;
            cfg.endRetracePreDwellMs = 20;
            cfg.endRetracePostDwellMs = 12;
            cfg.endRetraceMinSegPx = 18.0;
            cfg.endRetraceIndependentOnly = true;
        } else if (profile == TimingProfile::Fidelity1021) {
            cfg.endLandingZonePx = 14.0;
            cfg.endCoreZonePx = 7.0;
            cfg.endApproachStepPx = 3.3;
            cfg.endApproachStepMs = 10;
            cfg.endpointStepPx = 2.2;
            cfg.endpointStepMs = 11;
            // Localized B/D/R/S/G & short crossbar polish paid for by trimming redundant stationary endpoint dwells.
            cfg.cornerCosThreshold = 0.48;
            cfg.minPrecisionSegPx = 20.0;
            cfg.shortApproachStepPx = 3.2;
            cfg.shortApproachStepMs = 9;
            cfg.bevelStepMs = 9;
            cfg.bevelPauseMs = 17;
            cfg.cornerPauseMs = 26;
            cfg.endDwellMs = 30;
            cfg.endRetracePx = 3.5;
            cfg.endRetraceStepPx = 1.8;
            cfg.endRetraceStepMs = 10;
            cfg.endRetracePreDwellMs = 14;
            cfg.endRetracePostDwellMs = 8;
            cfg.endRetraceMinSegPx = 14.0;
            cfg.endRetraceIndependentOnly = true;
        } else if (isRobustFamily ||
                   profile == TimingProfile::SamplingStrokeRel) {
            cfg.cornerCosThreshold = 0.48;
            cfg.minPrecisionSegPx = 21.0;
            cfg.shortApproachStepPx = 3.2;
            cfg.shortApproachStepMs = 9;
            cfg.cornerStepPx = 2.2;
            cfg.cornerStepMs = 10;
            cfg.endLandingZonePx = 14.0;
            cfg.endCoreZonePx = 7.0;
            cfg.endApproachStepPx = 3.3;
            cfg.endApproachStepMs = 10;
            cfg.endpointStepPx = 2.1;
            cfg.endpointStepMs = 11;
            cfg.endRetracePx = 2.0;
            cfg.endRetraceStepPx = 2.0;
            cfg.endRetraceStepMs = 9;
            cfg.endRetraceMinSegPx = 6.5;
            cfg.endRetraceIndependentOnly = false;
            cfg.releaseGapMs = 12;
            cfg.postReleaseSettleMs = 36;
            cfg.bevelPauseMs = 16;
            cfg.cornerPauseMs = 26;
            cfg.reversalPauseMs = 30;
            cfg.endDwellMs = 32;
            cfg.strokePeriodMs = 49.5;
            cfg.strokePhaseMarginMs = 6.5;
            if (isRobustFamily) {
                cfg.postPressSettleMs = 24;
                cfg.vertexPreSplitMs = 13;
                cfg.cornerBudgetMs = 45;
                cfg.bevelBudgetMs = 29;
                cfg.endBudgetMs = 50;
            } else {
                cfg.postPressSettleMs = 21;
                cfg.vertexPreSplitMs = 10;
            }
        } else if (isFastEngine) {
            cfg.cornerCosThreshold = 0.48;
            cfg.minPrecisionSegPx = 18.0;
            cfg.approachStepPx = 5.5;
            cfg.approachStepMs = 7;
            cfg.shortApproachStepPx = 3.8;
            cfg.shortApproachStepMs = 8;
            cfg.nearCornerStepPx = 3.2;
            cfg.bevelStepMs = 8;
            cfg.cornerStepPx = 2.1;
            cfg.cornerStepMs = 8;
            cfg.reversalStepPx = 2.0;
            cfg.reversalStepMs = 8;
            cfg.endLandingZonePx = 7.0;
            cfg.endCoreZonePx = 2.8;
            cfg.endApproachStepPx = 5.5;
            cfg.endApproachStepMs = 7;
            cfg.endpointStepPx = 2.1;
            cfg.endpointStepMs = 8;
            cfg.startTakeoffStepPx = 2.0;
            cfg.startTakeoffStepMs = 10;
            cfg.endRetracePx = 2.0;
            cfg.endRetraceStepPx = 2.0;
            cfg.endRetraceStepMs = 9;
            cfg.endRetraceMinSegPx = 4.5;
            cfg.endRetraceIndependentOnly = false;
            cfg.selectiveSeamRetrace = true;
            cfg.seamEndDwellMs = 15;
            cfg.vertexPreSplitMs = 10;
            cfg.cornerBudgetMs = 51;
            cfg.bevelBudgetMs = 38;
            cfg.endBudgetMs = 56;
            cfg.initialSettleMs = 36;
            cfg.releaseGapMs = 12;
            cfg.postReleaseSettleMs = 36;
            cfg.prePressSettleMs = 9;
            cfg.ctrlSettleMs = 8;
            cfg.postPressSettleMs = 23;
            cfg.finalSettleMs = 8;
            cfg.bevelPauseMs = 12;
            cfg.cornerPauseMs = 20;
            cfg.reversalPauseMs = 24;
            cfg.endDwellMs = 28;
            if (profile != TimingProfile::SamplingFast) {
                // Promoted 1.0.25/1.0.26 Balanced & Fast 1800/2000/Geometry: preserve validated 1.0.22 Robust transitions.
                cfg.initialSettleMs = 52;
                cfg.releaseGapMs = 12;
                cfg.postReleaseSettleMs = 36;
                cfg.prePressSettleMs = 22;
                cfg.ctrlSettleMs = 15;
                cfg.postPressSettleMs = 24;
                cfg.finalSettleMs = 14;
            }
            if (isGeometryAware) {
                // 1.0.26 Geometry-Aware Mode 11: shift wasted off-vertex preSplit stall directly onto exact vertices,
                // keep dense S/P/E/G chains at controlled precision speeds, and run 2000 px/s on open straight runs.
                cfg.minPrecisionSegPx = 19.0;
                cfg.shortApproachStepPx = 4.8;
                cfg.shortApproachStepMs = 6;
                cfg.nearCornerStepPx = 2.4;
                cfg.bevelStepMs = 6;
                cfg.cornerStepPx = 2.2;
                cfg.cornerStepMs = 6;
                cfg.endpointStepPx = 2.2;
                cfg.endpointStepMs = 6;
                cfg.startTakeoffStepPx = 2.2;
                cfg.startTakeoffStepMs = 6;
                cfg.seamEndDwellMs = 14;
                cfg.vertexPreSplitMs = 0;
                cfg.cornerBudgetMs = 40;
                cfg.bevelBudgetMs = 29;
                cfg.endBudgetMs = 43;
                cfg.endRetraceStepMs = 8;
            }
        }
        return cfg;
    }

    // Quality1014: exact historical 1.0.14 AdaptiveFast control.
    cfg.executionMode = ExecutionMode::ScheduleQpc;
    cfg.profile = TimingProfile::Quality1014;
    cfg.appliedProfile = TimingProfile::Quality1014;
    cfg.interpolationMode = 3;
    cfg.holdCtrlThroughout = false;
    cfg.initialSettleMs = 45;
    cfg.ctrlSettleMs = 14;
    cfg.prePressSettleMs = 16;
    cfg.postPressSettleMs = 18;
    cfg.moveStepMs = 10;
    cfg.moveStepPx = 3.0;
    cfg.cruiseStepPx = 7.5;
    cfg.nearCornerStepPx = 3.0;
    cfg.cornerStepPx = 2.5;
    cfg.reversalStepPx = 2.0;
    cfg.reversalStepMs = 12;
    cfg.endpointStepPx = 2.5;
    cfg.precisionZonePx = 4.5;
    cfg.bevelPauseMs = 10;
    cfg.cornerPauseMs = 14;
    cfg.reversalPauseMs = 18;
    cfg.endDwellMs = 16;
    cfg.releaseGapMs = 6;
    cfg.postReleaseSettleMs = 22;
    cfg.finalSettleMs = 12;
    cfg.waitModifiersMs = 150;
    return cfg;
}

void applyTimingPreset(TimingConfig& timing, TimingProfile profile) {
    timing = makeTimingPreset(profile);
}

std::wstring getConfigFilePath() {
    wchar_t buf[MAX_PATH] = {};
    DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    std::wstring base;
    if (len > 0 && len < MAX_PATH) {
        base = buf;
    } else {
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        base = buf;
        size_t pos = base.find_last_of(L"\\/");
        if (pos != std::wstring::npos) {
            base.resize(pos);
        }
    }
    return base + L"\\Dota2MinimapDrawer\\config.ini";
}

AppConfig loadConfig() {
    AppConfig cfg;
    const std::wstring path = getConfigFilePath();
    const std::wstring rawPins = getIniString(L"Emoji", L"Pins", L"", path);
    size_t pinStart = 0;
    for (auto& pin : cfg.emojiPins) {
        if (pinStart > rawPins.size()) break;
        const size_t end = rawPins.find(L',', pinStart);
        const auto token = rawPins.substr(pinStart, end == std::wstring::npos ? end : end - pinStart);
        if (std::all_of(token.begin(), token.end(), [](wchar_t c) { return c >= 32 && c <= 126; })) {
            for (const wchar_t c : token) pin.push_back(static_cast<char>(c));
        }
        if (end == std::wstring::npos) break;
        pinStart = end + 1;
    }
    const bool needsSmirkMigration=std::find(cfg.emojiPins.begin(),cfg.emojiPins.end(),"smirk")!=cfg.emojiPins.end();
    cfg.emojiPins = normalizeEmojiPins(cfg.emojiPins);
    if (needsSmirkMigration) saveEmojiPins(cfg.emojiPins);

    int valid = getIniInt(L"Calibration", L"Valid", 0, path);
    if (valid == 1) {
        int side = getIniInt(L"Calibration", L"Side", 0, path);
        cfg.calib.side = (side == 1) ? MinimapSide::Right : MinimapSide::Left;
        cfg.calib.marginHorizRatio = getIniDouble(L"Calibration", L"MarginHorizRatio", -1.0, path);
        cfg.calib.marginBottomRatio = getIniDouble(L"Calibration", L"MarginBottomRatio", -1.0, path);
        cfg.calib.widthRatio = getIniDouble(L"Calibration", L"WidthRatio", 0.0, path);
        cfg.calib.heightRatio = getIniDouble(L"Calibration", L"HeightRatio", 0.0, path);
        cfg.calib.refClientWidth = getIniInt(L"Calibration", L"RefWidth", 0, path);
        cfg.calib.refClientHeight = getIniInt(L"Calibration", L"RefHeight", 0, path);

        if (cfg.calib.marginHorizRatio >= 0.0 && cfg.calib.marginBottomRatio >= 0.0 &&
            cfg.calib.widthRatio >= 0.05 && cfg.calib.widthRatio <= 0.85 &&
            cfg.calib.heightRatio >= 0.05 && cfg.calib.heightRatio <= 0.85) {
            cfg.calib.valid = true;
        }
    }

    const int timingVersion = getIniInt(L"Timing", L"Version", 0, path);
    const std::wstring profileName = getIniString(L"Timing", L"Profile", L"SamplingBalanced", path);
    const TimingProfile storedProfile = parseTimingProfileName(profileName);
    // The three production profiles have stable names since Version=40.
    const TimingProfile profile = timingVersion >= 40 && isCurrentExperiment(storedProfile)
                                      ? storedProfile
                                      : kDefaultProfile;
    applyTimingPreset(cfg.timing, profile);
    if (timingVersion != cfg.timing.version || storedProfile != profile ||
        !equalsInsensitive(profileName, timingProfileKeyName(profile)) ||
        !equalsInsensitive(getIniString(L"Timing", L"AppliedProfile", L"", path), timingProfileKeyName(profile))) {
        ensureParentDir(path);
        writeIniInt(L"Timing", L"Version", cfg.timing.version, path);
        WritePrivateProfileStringW(L"Timing", L"Profile", timingProfileKeyName(cfg.timing.profile), path.c_str());
        WritePrivateProfileStringW(L"Timing", L"AppliedProfile", timingProfileKeyName(cfg.timing.appliedProfile), path.c_str());
    }
    return cfg;
}

bool saveConfig(const AppConfig& cfg) {
    const std::wstring path = getConfigFilePath();
    ensureParentDir(path);

    writeIniInt(L"Calibration", L"Valid", cfg.calib.valid ? 1 : 0, path);
    writeIniInt(L"Calibration", L"Side", cfg.calib.side == MinimapSide::Right ? 1 : 0, path);
    writeIniDouble(L"Calibration", L"MarginHorizRatio", cfg.calib.marginHorizRatio, path);
    writeIniDouble(L"Calibration", L"MarginBottomRatio", cfg.calib.marginBottomRatio, path);
    writeIniDouble(L"Calibration", L"WidthRatio", cfg.calib.widthRatio, path);
    writeIniDouble(L"Calibration", L"HeightRatio", cfg.calib.heightRatio, path);
    writeIniInt(L"Calibration", L"RefWidth", cfg.calib.refClientWidth, path);
    writeIniInt(L"Calibration", L"RefHeight", cfg.calib.refClientHeight, path);

    writeIniInt(L"Timing", L"Version", cfg.timing.version, path);
    WritePrivateProfileStringW(L"Timing", L"Profile", timingProfileKeyName(cfg.timing.profile), path.c_str());
    WritePrivateProfileStringW(L"Timing", L"AppliedProfile", timingProfileKeyName(cfg.timing.appliedProfile), path.c_str());
    writeIniInt(L"Timing", L"ExecutionMode", static_cast<int>(cfg.timing.executionMode), path);
    writeIniInt(L"Timing", L"GlyphSet", static_cast<int>(cfg.timing.glyphSet), path);
    writeIniInt(L"Timing", L"InterpolationMode", cfg.timing.interpolationMode, path);
    writeIniInt(L"Timing", L"HoldCtrlThroughout", cfg.timing.holdCtrlThroughout ? 1 : 0, path);
    writeIniInt(L"Timing", L"InitialSettleMs", cfg.timing.initialSettleMs, path);
    writeIniInt(L"Timing", L"CtrlSettleMs", cfg.timing.ctrlSettleMs, path);
    writeIniInt(L"Timing", L"PrePressSettleMs", cfg.timing.prePressSettleMs, path);
    writeIniInt(L"Timing", L"PostPressSettleMs", cfg.timing.postPressSettleMs, path);
    writeIniInt(L"Timing", L"MoveStepMs", cfg.timing.moveStepMs, path);
    writeIniDouble(L"Timing", L"MoveStepPx", cfg.timing.moveStepPx, path);
    writeIniDouble(L"Timing", L"CruiseStepPx", cfg.timing.cruiseStepPx, path);
    writeIniDouble(L"Timing", L"ApproachStepPx", cfg.timing.approachStepPx, path);
    writeIniInt(L"Timing", L"ApproachStepMs", cfg.timing.approachStepMs, path);
    writeIniDouble(L"Timing", L"NearCornerStepPx", cfg.timing.nearCornerStepPx, path);
    writeIniInt(L"Timing", L"BevelStepMs", cfg.timing.bevelStepMs, path);
    writeIniDouble(L"Timing", L"CornerStepPx", cfg.timing.cornerStepPx, path);
    writeIniInt(L"Timing", L"CornerStepMs", cfg.timing.cornerStepMs, path);
    writeIniDouble(L"Timing", L"ReversalStepPx", cfg.timing.reversalStepPx, path);
    writeIniInt(L"Timing", L"ReversalStepMs", cfg.timing.reversalStepMs, path);
    writeIniDouble(L"Timing", L"EndpointStepPx", cfg.timing.endpointStepPx, path);
    writeIniInt(L"Timing", L"EndpointStepMs", cfg.timing.endpointStepMs, path);
    writeIniDouble(L"Timing", L"PrecisionZonePx", cfg.timing.precisionZonePx, path);
    writeIniDouble(L"Timing", L"CornerCosThreshold", cfg.timing.cornerCosThreshold, path);
    writeIniDouble(L"Timing", L"MinPrecisionSegPx", cfg.timing.minPrecisionSegPx, path);
    writeIniDouble(L"Timing", L"ShortApproachStepPx", cfg.timing.shortApproachStepPx, path);
    writeIniInt(L"Timing", L"ShortApproachStepMs", cfg.timing.shortApproachStepMs, path);
    writeIniInt(L"Timing", L"BevelPauseMs", cfg.timing.bevelPauseMs, path);
    writeIniInt(L"Timing", L"CornerPauseMs", cfg.timing.cornerPauseMs, path);
    writeIniInt(L"Timing", L"ReversalPauseMs", cfg.timing.reversalPauseMs, path);
    writeIniInt(L"Timing", L"EndDwellMs", cfg.timing.endDwellMs, path);
    writeIniDouble(L"Timing", L"EndLandingZonePx", cfg.timing.endLandingZonePx, path);
    writeIniDouble(L"Timing", L"EndCoreZonePx", cfg.timing.endCoreZonePx, path);
    writeIniDouble(L"Timing", L"EndApproachStepPx", cfg.timing.endApproachStepPx, path);
    writeIniInt(L"Timing", L"EndApproachStepMs", cfg.timing.endApproachStepMs, path);
    writeIniDouble(L"Timing", L"EndRetracePx", cfg.timing.endRetracePx, path);
    writeIniDouble(L"Timing", L"EndRetraceStepPx", cfg.timing.endRetraceStepPx, path);
    writeIniInt(L"Timing", L"EndRetraceStepMs", cfg.timing.endRetraceStepMs, path);
    writeIniInt(L"Timing", L"EndRetracePreDwellMs", cfg.timing.endRetracePreDwellMs, path);
    writeIniInt(L"Timing", L"EndRetracePostDwellMs", cfg.timing.endRetracePostDwellMs, path);
    writeIniDouble(L"Timing", L"EndRetraceMinSegPx", cfg.timing.endRetraceMinSegPx, path);
    writeIniInt(L"Timing", L"EndRetraceIndependentOnly", cfg.timing.endRetraceIndependentOnly ? 1 : 0, path);
    writeIniInt(L"Timing", L"SelectiveSeamRetrace", cfg.timing.selectiveSeamRetrace ? 1 : 0, path);
    writeIniInt(L"Timing", L"SeamEndDwellMs", cfg.timing.seamEndDwellMs, path);
    writeIniDouble(L"Timing", L"StartTakeoffStepPx", cfg.timing.startTakeoffStepPx, path);
    writeIniInt(L"Timing", L"StartTakeoffStepMs", cfg.timing.startTakeoffStepMs, path);
    writeIniInt(L"Timing", L"VertexPreSplitMs", cfg.timing.vertexPreSplitMs, path);
    writeIniInt(L"Timing", L"CornerBudgetMs", cfg.timing.cornerBudgetMs, path);
    writeIniInt(L"Timing", L"BevelBudgetMs", cfg.timing.bevelBudgetMs, path);
    writeIniInt(L"Timing", L"EndBudgetMs", cfg.timing.endBudgetMs, path);
    writeIniDouble(L"Timing", L"StrokePeriodMs", cfg.timing.strokePeriodMs, path);
    writeIniDouble(L"Timing", L"StrokePhaseMarginMs", cfg.timing.strokePhaseMarginMs, path);
    writeIniInt(L"Timing", L"ReleaseGapMs", cfg.timing.releaseGapMs, path);
    writeIniInt(L"Timing", L"PostReleaseSettleMs", cfg.timing.postReleaseSettleMs, path);
    writeIniInt(L"Timing", L"FinalSettleMs", cfg.timing.finalSettleMs, path);
    writeIniInt(L"Timing", L"WaitModifiersMs", cfg.timing.waitModifiersMs, path);

    return true;
}

bool saveEmojiPins(const EmojiPins& pins) {
    const auto path = getConfigFilePath();
    ensureParentDir(path);
    std::wstring serialized;
    for (const auto& pin : normalizeEmojiPins(pins)) {
        if (!serialized.empty()) serialized += L',';
        serialized.append(pin.begin(), pin.end());
    }
    return WritePrivateProfileStringW(L"Emoji", L"Pins", serialized.c_str(), path.c_str()) != FALSE;
}

bool clearCalibration(AppConfig& cfg) {
    cfg.calib = CalibrationData{};
    return saveConfig(cfg);
}

CalibrationData createCalibrationFromSelection(const ScreenRect& selectionScreen,
                                               const ScreenRect& dotaClient) {
    CalibrationData out;
    if (!dotaClient.isValid(200)) {
        return out;
    }

    // Clamp selection strictly inside Dota 2's client area
    ScreenRect clamped{
        std::max(dotaClient.left, std::min(selectionScreen.left, selectionScreen.right)),
        std::max(dotaClient.top, std::min(selectionScreen.top, selectionScreen.bottom)),
        std::min(dotaClient.right, std::max(selectionScreen.left, selectionScreen.right)),
        std::min(dotaClient.bottom, std::max(selectionScreen.top, selectionScreen.bottom))
    };

    if (!clamped.isValid(40)) {
        return out;
    }

    const double ch = static_cast<double>(dotaClient.height());
    const double midX = 0.5 * (clamped.left + clamped.right);
    const double clientMidX = 0.5 * (dotaClient.left + dotaClient.right);

    out.valid = true;
    out.side = (midX >= clientMidX) ? MinimapSide::Right : MinimapSide::Left;
    if (out.side == MinimapSide::Left) {
        out.marginHorizRatio = static_cast<double>(clamped.left - dotaClient.left) / ch;
    } else {
        out.marginHorizRatio = static_cast<double>(dotaClient.right - clamped.right) / ch;
    }
    out.marginBottomRatio = static_cast<double>(dotaClient.bottom - clamped.bottom) / ch;
    out.widthRatio = static_cast<double>(clamped.width()) / ch;
    out.heightRatio = static_cast<double>(clamped.height()) / ch;
    out.refClientWidth = dotaClient.width();
    out.refClientHeight = dotaClient.height();
    return out;
}

ScreenRect resolveCalibratedRect(const CalibrationData& calib, const ScreenRect& dotaClient) {
    if (!calib.valid || !dotaClient.isValid(200)) {
        return ScreenRect{};
    }

    const double ch = static_cast<double>(dotaClient.height());
    const int w = static_cast<int>(std::lround(calib.widthRatio * ch));
    const int h = static_cast<int>(std::lround(calib.heightRatio * ch));
    const int mH = static_cast<int>(std::lround(calib.marginHorizRatio * ch));
    const int mB = static_cast<int>(std::lround(calib.marginBottomRatio * ch));

    ScreenRect r;
    r.bottom = dotaClient.bottom - mB;
    r.top = r.bottom - h;
    if (calib.side == MinimapSide::Left) {
        r.left = dotaClient.left + mH;
        r.right = r.left + w;
    } else {
        r.right = dotaClient.right - mH;
        r.left = r.right - w;
    }

    // Clamp inside current client area and verify remaining region is valid
    r.left = std::max(dotaClient.left, r.left);
    r.top = std::max(dotaClient.top, r.top);
    r.right = std::min(dotaClient.right, r.right);
    r.bottom = std::min(dotaClient.bottom, r.bottom);

    if (!r.isValid(36)) {
        return ScreenRect{};
    }
    return r;
}

} // namespace md
