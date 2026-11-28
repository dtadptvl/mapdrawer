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

} // namespace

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
    if (timingVersion >= cfg.timing.version) {
        cfg.timing.version = timingVersion;
        cfg.timing.interpolationMode = std::clamp(getIniInt(L"Timing", L"InterpolationMode", cfg.timing.interpolationMode, path), 0, 2);
        cfg.timing.holdCtrlThroughout = (getIniInt(L"Timing", L"HoldCtrlThroughout", cfg.timing.holdCtrlThroughout ? 1 : 0, path) != 0);
        cfg.timing.initialSettleMs = std::clamp(getIniInt(L"Timing", L"InitialSettleMs", cfg.timing.initialSettleMs, path), 5, 300);
        cfg.timing.ctrlSettleMs = std::clamp(getIniInt(L"Timing", L"CtrlSettleMs", cfg.timing.ctrlSettleMs, path), 1, 150);
        cfg.timing.prePressSettleMs = std::clamp(getIniInt(L"Timing", L"PrePressSettleMs", cfg.timing.prePressSettleMs, path), 1, 150);
        cfg.timing.postPressSettleMs = std::clamp(getIniInt(L"Timing", L"PostPressSettleMs", cfg.timing.postPressSettleMs, path), 1, 150);
        cfg.timing.moveStepMs = std::clamp(getIniInt(L"Timing", L"MoveStepMs", cfg.timing.moveStepMs, path), 0, 50);
        cfg.timing.moveStepPx = std::clamp(getIniDouble(L"Timing", L"MoveStepPx", cfg.timing.moveStepPx, path), 1.0, 100.0);
        cfg.timing.bevelPauseMs = std::clamp(getIniInt(L"Timing", L"BevelPauseMs", cfg.timing.bevelPauseMs, path), 0, 100);
        cfg.timing.cornerPauseMs = std::clamp(getIniInt(L"Timing", L"CornerPauseMs", cfg.timing.cornerPauseMs, path), 0, 100);
        cfg.timing.reversalPauseMs = std::clamp(getIniInt(L"Timing", L"ReversalPauseMs", cfg.timing.reversalPauseMs, path), 0, 100);
        cfg.timing.endDwellMs = std::clamp(getIniInt(L"Timing", L"EndDwellMs", cfg.timing.endDwellMs, path), 0, 100);
        cfg.timing.releaseGapMs = std::clamp(getIniInt(L"Timing", L"ReleaseGapMs", cfg.timing.releaseGapMs, path), 0, 50);
        cfg.timing.postReleaseSettleMs = std::clamp(getIniInt(L"Timing", L"PostReleaseSettleMs", cfg.timing.postReleaseSettleMs, path), 2, 150);
        cfg.timing.finalSettleMs = std::clamp(getIniInt(L"Timing", L"FinalSettleMs", cfg.timing.finalSettleMs, path), 1, 150);
        cfg.timing.waitModifiersMs = std::clamp(getIniInt(L"Timing", L"WaitModifiersMs", cfg.timing.waitModifiersMs, path), 0, 500);
    } else if (cfg.calib.valid) {
        // Migrate older timing profiles to reliable v13 defaults while preserving calibration.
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
    writeIniInt(L"Timing", L"InterpolationMode", cfg.timing.interpolationMode, path);
    writeIniInt(L"Timing", L"HoldCtrlThroughout", cfg.timing.holdCtrlThroughout ? 1 : 0, path);
    writeIniInt(L"Timing", L"InitialSettleMs", cfg.timing.initialSettleMs, path);
    writeIniInt(L"Timing", L"CtrlSettleMs", cfg.timing.ctrlSettleMs, path);
    writeIniInt(L"Timing", L"PrePressSettleMs", cfg.timing.prePressSettleMs, path);
    writeIniInt(L"Timing", L"PostPressSettleMs", cfg.timing.postPressSettleMs, path);
    writeIniInt(L"Timing", L"MoveStepMs", cfg.timing.moveStepMs, path);
    writeIniDouble(L"Timing", L"MoveStepPx", cfg.timing.moveStepPx, path);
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
