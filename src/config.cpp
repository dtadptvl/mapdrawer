#include "config.hpp"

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

TimingConfig readNumericTimingFields(const std::wstring& path, TimingConfig base) {
    base.interpolationMode = std::clamp(getIniInt(L"Timing", L"InterpolationMode", base.interpolationMode, path), 0, 3);
    base.holdCtrlThroughout = (getIniInt(L"Timing", L"HoldCtrlThroughout", base.holdCtrlThroughout ? 1 : 0, path) != 0);
    base.initialSettleMs = std::clamp(getIniInt(L"Timing", L"InitialSettleMs", base.initialSettleMs, path), 5, 300);
    base.ctrlSettleMs = std::clamp(getIniInt(L"Timing", L"CtrlSettleMs", base.ctrlSettleMs, path), 1, 150);
    base.prePressSettleMs = std::clamp(getIniInt(L"Timing", L"PrePressSettleMs", base.prePressSettleMs, path), 1, 150);
    base.postPressSettleMs = std::clamp(getIniInt(L"Timing", L"PostPressSettleMs", base.postPressSettleMs, path), 1, 150);
    base.moveStepMs = std::clamp(getIniInt(L"Timing", L"MoveStepMs", base.moveStepMs, path), 0, 50);
    base.moveStepPx = std::clamp(getIniDouble(L"Timing", L"MoveStepPx", base.moveStepPx, path), 1.0, 100.0);
    base.cruiseStepPx = std::clamp(getIniDouble(L"Timing", L"CruiseStepPx", base.cruiseStepPx, path), 1.5, 40.0);
    base.nearCornerStepPx = std::clamp(getIniDouble(L"Timing", L"NearCornerStepPx", base.nearCornerStepPx, path), 1.0, 20.0);
    base.cornerStepPx = std::clamp(getIniDouble(L"Timing", L"CornerStepPx", base.cornerStepPx, path), 1.0, 20.0);
    base.reversalStepPx = std::clamp(getIniDouble(L"Timing", L"ReversalStepPx", base.reversalStepPx, path), 1.0, 20.0);
    base.reversalStepMs = std::clamp(getIniInt(L"Timing", L"ReversalStepMs", base.reversalStepMs, path), 1, 50);
    base.endpointStepPx = std::clamp(getIniDouble(L"Timing", L"EndpointStepPx", base.endpointStepPx, path), 1.0, 20.0);
    base.precisionZonePx = std::clamp(getIniDouble(L"Timing", L"PrecisionZonePx", base.precisionZonePx, path), 2.0, 30.0);
    base.bevelPauseMs = std::clamp(getIniInt(L"Timing", L"BevelPauseMs", base.bevelPauseMs, path), 0, 100);
    base.cornerPauseMs = std::clamp(getIniInt(L"Timing", L"CornerPauseMs", base.cornerPauseMs, path), 0, 100);
    base.reversalPauseMs = std::clamp(getIniInt(L"Timing", L"ReversalPauseMs", base.reversalPauseMs, path), 0, 100);
    base.endDwellMs = std::clamp(getIniInt(L"Timing", L"EndDwellMs", base.endDwellMs, path), 0, 100);
    base.releaseGapMs = std::clamp(getIniInt(L"Timing", L"ReleaseGapMs", base.releaseGapMs, path), 0, 50);
    base.postReleaseSettleMs = std::clamp(getIniInt(L"Timing", L"PostReleaseSettleMs", base.postReleaseSettleMs, path), 2, 150);
    base.finalSettleMs = std::clamp(getIniInt(L"Timing", L"FinalSettleMs", base.finalSettleMs, path), 1, 150);
    base.waitModifiersMs = std::clamp(getIniInt(L"Timing", L"WaitModifiersMs", base.waitModifiersMs, path), 0, 500);
    return base;
}

} // namespace

const wchar_t* timingProfileKeyName(TimingProfile profile) {
    switch (profile) {
    case TimingProfile::Reference:        return L"Reference";
    case TimingProfile::AdaptiveVelocity: return L"AdaptiveVelocity";
    case TimingProfile::AdaptiveFast:     return L"AdaptiveFast";
    case TimingProfile::AdaptiveHoldCtrl: return L"AdaptiveHoldCtrl";
    case TimingProfile::Speed:            return L"Speed";
    case TimingProfile::Custom:           return L"Custom";
    }
    return L"Reference";
}

TimingProfile parseTimingProfileName(const std::wstring& name) {
    if (equalsInsensitive(name, L"AdaptiveVelocity")) return TimingProfile::AdaptiveVelocity;
    if (equalsInsensitive(name, L"AdaptiveFast")) return TimingProfile::AdaptiveFast;
    if (equalsInsensitive(name, L"AdaptiveHoldCtrl")) return TimingProfile::AdaptiveHoldCtrl;
    if (equalsInsensitive(name, L"Speed")) return TimingProfile::Speed;
    if (equalsInsensitive(name, L"Custom")) return TimingProfile::Custom;
    return TimingProfile::Reference;
}

TimingConfig makeTimingPreset(TimingProfile profile) {
    TimingConfig cfg; // starts at verified Reference default (Version=14)
    if (profile == TimingProfile::Reference || profile == TimingProfile::Custom) {
        cfg.profile = profile;
        cfg.appliedProfile = profile;
        return cfg;
    }

    if (profile == TimingProfile::Speed) {
        // V15 high-speed practical communication profile prioritizing total message completion time.
        cfg.profile = TimingProfile::Speed;
        cfg.appliedProfile = TimingProfile::Speed;
        cfg.interpolationMode = 3;
        cfg.holdCtrlThroughout = false;
        cfg.initialSettleMs = 28;
        cfg.ctrlSettleMs = 10;
        cfg.prePressSettleMs = 12;
        cfg.postPressSettleMs = 12;
        cfg.moveStepMs = 8;
        cfg.moveStepPx = 4.0;
        cfg.cruiseStepPx = 10.5;
        cfg.nearCornerStepPx = 4.5;
        cfg.cornerStepPx = 3.5;
        cfg.reversalStepPx = 3.0;
        cfg.reversalStepMs = 10;
        cfg.endpointStepPx = 3.5;
        cfg.precisionZonePx = 3.5;
        cfg.bevelPauseMs = 4;
        cfg.cornerPauseMs = 8;
        cfg.reversalPauseMs = 12;
        cfg.endDwellMs = 10;
        cfg.releaseGapMs = 4;
        cfg.postReleaseSettleMs = 16;
        cfg.finalSettleMs = 8;
        cfg.waitModifiersMs = 150;
        return cfg;
    }

    if (profile == TimingProfile::AdaptiveVelocity) {
        // Isolates geometry-aware adaptive velocity while retaining Reference dwells & transitions.
        cfg.profile = TimingProfile::AdaptiveVelocity;
        cfg.appliedProfile = TimingProfile::AdaptiveVelocity;
        cfg.interpolationMode = 3;
        cfg.cruiseStepPx = 6.0;
        return cfg;
    }

    // Shared adaptive geometry & tightened dwells for AdaptiveFast / AdaptiveHoldCtrl.
    cfg.interpolationMode = 3;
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

    if (profile == TimingProfile::AdaptiveHoldCtrl) {
        // Isolates continuous Ctrl holding on top of AdaptiveFast.
        cfg.profile = TimingProfile::AdaptiveHoldCtrl;
        cfg.appliedProfile = TimingProfile::AdaptiveHoldCtrl;
        cfg.holdCtrlThroughout = true;
        cfg.ctrlSettleMs = 16;
        cfg.postReleaseSettleMs = 28;
        return cfg;
    }

    cfg.profile = TimingProfile::AdaptiveFast;
    cfg.appliedProfile = TimingProfile::AdaptiveFast;
    cfg.holdCtrlThroughout = false;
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

    const int timingVersion = getIniInt(L"Timing", L"Version", 1, path);
    if (timingVersion >= 13) {
        const std::wstring profStr = getIniString(L"Timing", L"Profile", L"", path);
        const std::wstring appliedStr = getIniString(L"Timing", L"AppliedProfile", L"", path);

        if (!profStr.empty() && !appliedStr.empty()) {
            const TimingProfile requested = parseTimingProfileName(profStr);
            const TimingProfile applied = parseTimingProfileName(appliedStr);
            if (requested != TimingProfile::Custom && requested != applied) {
                // User edited Profile= in config.ini: apply the newly chosen preset cleanly.
                applyTimingPreset(cfg.timing, requested);
                cfg.timing.version = std::max(cfg.timing.version, timingVersion);
                if (cfg.calib.valid) {
                    saveConfig(cfg);
                }
                return cfg;
            }
            cfg.timing = readNumericTimingFields(path, makeTimingPreset(requested));
            cfg.timing.version = std::max(14, timingVersion);
            cfg.timing.profile = requested;
            cfg.timing.appliedProfile = applied;
        } else {
            // Preserve existing manually verified V13/V14 timing settings verbatim without overwriting them.
            cfg.timing = readNumericTimingFields(path, makeTimingPreset(TimingProfile::Reference));
            cfg.timing.version = timingVersion;
            cfg.timing.profile = profStr.empty() ? TimingProfile::Reference : parseTimingProfileName(profStr);
            cfg.timing.appliedProfile = cfg.timing.profile;
        }
    } else if (cfg.calib.valid) {
        // Migrate pre-V13 profiles to the verified Reference configuration while preserving calibration.
        saveConfig(cfg);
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
    writeIniInt(L"Timing", L"InterpolationMode", cfg.timing.interpolationMode, path);
    writeIniInt(L"Timing", L"HoldCtrlThroughout", cfg.timing.holdCtrlThroughout ? 1 : 0, path);
    writeIniInt(L"Timing", L"InitialSettleMs", cfg.timing.initialSettleMs, path);
    writeIniInt(L"Timing", L"CtrlSettleMs", cfg.timing.ctrlSettleMs, path);
    writeIniInt(L"Timing", L"PrePressSettleMs", cfg.timing.prePressSettleMs, path);
    writeIniInt(L"Timing", L"PostPressSettleMs", cfg.timing.postPressSettleMs, path);
    writeIniInt(L"Timing", L"MoveStepMs", cfg.timing.moveStepMs, path);
    writeIniDouble(L"Timing", L"MoveStepPx", cfg.timing.moveStepPx, path);
    writeIniDouble(L"Timing", L"CruiseStepPx", cfg.timing.cruiseStepPx, path);
    writeIniDouble(L"Timing", L"NearCornerStepPx", cfg.timing.nearCornerStepPx, path);
    writeIniDouble(L"Timing", L"CornerStepPx", cfg.timing.cornerStepPx, path);
    writeIniDouble(L"Timing", L"ReversalStepPx", cfg.timing.reversalStepPx, path);
    writeIniInt(L"Timing", L"ReversalStepMs", cfg.timing.reversalStepMs, path);
    writeIniDouble(L"Timing", L"EndpointStepPx", cfg.timing.endpointStepPx, path);
    writeIniDouble(L"Timing", L"PrecisionZonePx", cfg.timing.precisionZonePx, path);
    writeIniInt(L"Timing", L"BevelPauseMs", cfg.timing.bevelPauseMs, path);
    writeIniInt(L"Timing", L"CornerPauseMs", cfg.timing.cornerPauseMs, path);
    writeIniInt(L"Timing", L"ReversalPauseMs", cfg.timing.reversalPauseMs, path);
    writeIniInt(L"Timing", L"EndDwellMs", cfg.timing.endDwellMs, path);
    writeIniInt(L"Timing", L"ReleaseGapMs", cfg.timing.releaseGapMs, path);
    writeIniInt(L"Timing", L"PostReleaseSettleMs", cfg.timing.postReleaseSettleMs, path);
    writeIniInt(L"Timing", L"FinalSettleMs", cfg.timing.finalSettleMs, path);
    writeIniInt(L"Timing", L"WaitModifiersMs", cfg.timing.waitModifiersMs, path);

    return true;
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
