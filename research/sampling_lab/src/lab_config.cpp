#include "lab_config.hpp"

#include "config.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <shlobj.h>
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace lab {

namespace {

std::wstring getAppDataBaseDir() {
    PWSTR rawPath = nullptr;
    std::wstring base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &rawPath)) && rawPath) {
        base = rawPath;
        CoTaskMemFree(rawPath);
    } else {
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        base = fs::path(buf).parent_path().wstring();
    }
    return (fs::path(base) / L"Dota2MinimapDrawer").wstring();
}

int getInt(const wchar_t* sec, const wchar_t* key, int defVal, const wchar_t* path) {
    return static_cast<int>(GetPrivateProfileIntW(sec, key, defVal, path));
}

double getDouble(const wchar_t* sec, const wchar_t* key, double defVal, const wchar_t* path) {
    wchar_t buf[64]{};
    GetPrivateProfileStringW(sec, key, L"", buf, 64, path);
    if (buf[0] == L'\0') return defVal;
    wchar_t* end = nullptr;
    double v = std::wcstod(buf, &end);
    return end != buf && *end == L'\0' && std::isfinite(v) && std::abs(v) <= 10000.0 ? v : defVal;
}

md::CalibrationData readCalibration(const wchar_t* path) {
    constexpr auto section = L"Calibration";
    md::CalibrationData calib;
    if (getInt(section, L"Valid", 0, path) != 1) return calib;
    calib.side = getInt(section, L"Side", 0, path) == 1 ? md::MinimapSide::Right : md::MinimapSide::Left;
    calib.marginHorizRatio = getDouble(section, L"MarginHorizRatio", -1.0, path);
    calib.marginBottomRatio = getDouble(section, L"MarginBottomRatio", -1.0, path);
    calib.widthRatio = getDouble(section, L"WidthRatio", 0.0, path);
    calib.heightRatio = getDouble(section, L"HeightRatio", 0.0, path);
    calib.refClientWidth = getInt(section, L"RefWidth", getInt(section, L"RefClientWidth", 0, path), path);
    calib.refClientHeight = getInt(section, L"RefHeight", getInt(section, L"RefClientHeight", 0, path), path);
    calib.valid = calib.marginHorizRatio >= 0.0 && calib.marginHorizRatio <= 10.0 &&
        calib.marginBottomRatio >= 0.0 && calib.marginBottomRatio <= 1.0 &&
        calib.widthRatio >= 0.05 && calib.widthRatio <= 0.85 &&
        calib.heightRatio >= 0.05 && calib.heightRatio <= 0.85;
    return calib;
}

std::wstring getStr(const wchar_t* sec, const wchar_t* key, const wchar_t* defVal, const wchar_t* path) {
    wchar_t buf[1024]{};
    GetPrivateProfileStringW(sec, key, defVal, buf, 1024, path);
    return buf;
}

void writeInt(const wchar_t* sec, const wchar_t* key, int v, const wchar_t* path) {
    WritePrivateProfileStringW(sec, key, std::to_wstring(v).c_str(), path);
}

void writeDouble(const wchar_t* sec, const wchar_t* key, double v, const wchar_t* path) {
    wchar_t buf[64]{};
    std::swprintf(buf, 64, L"%.6f", v);
    WritePrivateProfileStringW(sec, key, buf, path);
}

} // namespace

std::wstring getLabConfigFilePath() {
    return (fs::path(getAppDataBaseDir()) / L"sampling_lab_config.ini").wstring();
}

std::wstring getDefaultOutputDir() {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    fs::path p = fs::path(exePath).parent_path() / L"sampling_lab_runs";
    return p.wstring();
}

LabAppSettings loadLabSettings() {
    LabAppSettings out;
    out.exp.outputDir = getDefaultOutputDir();

    out.calib = readCalibration(md::getConfigFilePath().c_str());

    const std::wstring path = getLabConfigFilePath();
    if (!fs::exists(path)) {
        return out;
    }

    const wchar_t* p = path.c_str();
    const auto labCalib = readCalibration(p);
    if (labCalib.valid) out.calib = labCalib;

    const int cfgVer = getInt(L"Experiment", L"ConfigVersion", 1, p);
    out.advancedMode = (getInt(L"UI", L"AdvancedMode", 0, p) != 0);
    const int targeted = static_cast<int>(ExperimentId::SamplingEvidenceCheck);
    const int largestValid = cfgVer >= 4 ? targeted : cfgVer >= 3 ? static_cast<int>(ExperimentId::SamplingIdentification) : static_cast<int>(ExperimentId::AutoResearchSuite);
    const int selected = getInt(L"Experiment", L"ExperimentId", targeted, p);
    if (out.advancedMode && cfgVer >= 2 && selected >= 0 && selected <= largestValid)
        out.exp.experiment = static_cast<ExperimentId>(selected);
    out.exp.orientation = static_cast<Orientation>(getInt(L"Experiment", L"Orientation", 0, p));
    out.exp.reverseDirection = (getInt(L"Experiment", L"ReverseDirection", 0, p) != 0);
    out.exp.staggerLanesAcrossTrials = (getInt(L"Experiment", L"StaggerLanes", 1, p) != 0);
    out.exp.strokeLengthPx = getDouble(L"Experiment", L"StrokeLengthPx", 140.0, p);
    out.exp.spacingMode = static_cast<ScheduleSpacingMode>(getInt(L"Experiment", L"SpacingMode", 0, p));
    out.exp.velocityPxPerSec = getDouble(L"Experiment", L"VelocityPxPerSec", 450.0, p);
    out.exp.eventIntervalMs = getDouble(L"Experiment", L"EventIntervalMs", 10.0, p);
    out.exp.eventDisplacementPx = getDouble(L"Experiment", L"EventDisplacementPx", 4.5, p);
    out.exp.emitDuplicateCoords = (getInt(L"Experiment", L"EmitDuplicateCoords", 1, p) != 0);
    out.exp.expBMode = static_cast<ExpBSubMode>(getInt(L"Experiment", L"ExpBSubMode", 0, p));
    out.exp.zigzagShape = static_cast<ZigzagWaveShape>(getInt(L"Experiment", L"ZigzagShape", 0, p));
    out.exp.zigzagSpacingPx = getDouble(L"Experiment", L"ZigzagSpacingPx", 16.0, p);
    out.exp.zigzagAmplitudePx = getDouble(L"Experiment", L"ZigzagAmplitudePx", 36.0, p);
    out.exp.zigzagVertexIntervalMs = getDouble(L"Experiment", L"ZigzagVertexIntervalMs", 20.0, p);
    out.exp.vertexDwellMs = getDouble(L"Experiment", L"VertexDwellMs", 0.0, p);
    out.exp.zigzagCycles = std::clamp(getInt(L"Experiment", L"ZigzagCycles", 4, p), 1, 64);
    out.exp.endpointMode = static_cast<EndpointMode>(getInt(L"Experiment", L"EndpointMode", 1, p));
    out.exp.endpointDwellMs = getDouble(L"Experiment", L"EndpointDwellMs", 40.0, p);
    out.exp.landingZonePx = getDouble(L"Experiment", L"LandingZonePx", 12.0, p);
    out.exp.retraceDistPx = getDouble(L"Experiment", L"RetraceDistPx", 4.0, p);
    out.exp.ctrlDownSettleMs = getDouble(L"Experiment", L"CtrlDownSettleMs", 35.0, p);
    out.exp.lmbDownSettleMs = getDouble(L"Experiment", L"LmbDownSettleMs", 35.0, p);
    out.exp.initialMoveDelayMs = getDouble(L"Experiment", L"InitialMoveDelayMs", 40.0, p);
    out.exp.finalMoveToLmbUpMs = getDouble(L"Experiment", L"FinalMoveToLmbUpMs", 40.0, p);
    out.exp.lmbUpToCtrlUpMs = getDouble(L"Experiment", L"LmbUpToCtrlUpMs", 15.0, p);
    out.exp.penUpMoveDelayMs = getDouble(L"Experiment", L"PenUpMoveDelayMs", 45.0, p);
    out.exp.interStrokeGapMs = getDouble(L"Experiment", L"InterStrokeGapMs", 120.0, p);
    out.exp.holdCtrlThroughout = (getInt(L"Experiment", L"HoldCtrlThroughout", 0, p) != 0);
    out.exp.parallelStrokeCount = std::clamp(getInt(L"Experiment", L"ParallelStrokeCount", 3, p), 1, 64);
    out.exp.sustainedStrokeCount = std::clamp(getInt(L"Experiment", L"SustainedStrokeCount", 12, p), 1, 200);
    out.exp.sustainedRestMs = getDouble(L"Experiment", L"SustainedRestMs", 250.0, p);
    const bool targetedDefault = out.exp.experiment == ExperimentId::SamplingEvidenceCheck || out.exp.experiment == ExperimentId::SamplingIdentification;
    if (cfgVer >= 3 || !targetedDefault) {
        const int defaultRepetitions = targetedDefault ? out.exp.repetitions : 5;
        const double defaultPhaseMs = targetedDefault ? out.exp.maxPhaseOffsetMs : 16.67;
        out.exp.repetitions = std::clamp(getInt(L"Experiment", L"Repetitions", defaultRepetitions, p), 1, 100);
        out.exp.randomizeOrder = (getInt(L"Experiment", L"RandomizeOrder", 1, p) != 0);
        out.exp.randomizePhaseOffset = (getInt(L"Experiment", L"RandomizePhaseOffset", 1, p) != 0);
        out.exp.maxPhaseOffsetMs = std::clamp(getDouble(L"Experiment", L"MaxPhaseOffsetMs", defaultPhaseMs, p), 0.0, 200.0);
    }
    out.exp.interTrialPauseMs = std::clamp(getInt(L"Experiment", L"InterTrialPauseMs", 450, p), 0, 60000);
    const auto seed = getStr(L"Experiment", L"Seed", L"", p);
    if (!seed.empty() && seed.find_first_not_of(L"0123456789") == std::wstring::npos) {
        try { out.exp.seed = std::stoull(seed); } catch (const std::out_of_range&) {}
    }
    out.exp.sweepParam = static_cast<SweepParameter>(getInt(L"Experiment", L"SweepParam", 0, p));

    const std::wstring customSweep = getStr(L"Experiment", L"CustomSweepValues", L"", p);
    out.exp.customSweepValues = parseSweepValueList(customSweep);

    const std::wstring outDir = getStr(L"Experiment", L"OutputDir", out.exp.outputDir.c_str(), p);
    if (!outDir.empty()) {
        out.exp.outputDir = outDir;
    }

    out.env.targetFps = getInt(L"Environment", L"TargetFps", 60, p);
    out.env.lobbyType = static_cast<LobbyType>(getInt(L"Environment", L"LobbyType", 0, p));
    out.env.networkLatencyMs = getInt(L"Environment", L"NetworkLatencyMs", 0, p);
    out.env.windowMode = static_cast<WindowMode>(getInt(L"Environment", L"WindowMode", 0, p));
    out.env.inputTransport = static_cast<InputTransport>(getInt(L"Environment", L"InputTransport", 0, p));
    out.env.observerPerspective = static_cast<ObserverPerspective>(getInt(L"Environment", L"ObserverPerspective", 0, p));
    return out;
}

bool saveLabSettings(const LabAppSettings& settings) {
    const std::wstring path = getLabConfigFilePath();
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    if (ec) return false;

    const wchar_t* p = path.c_str();
    writeInt(L"Calibration", L"Valid", settings.calib.valid ? 1 : 0, p);
    writeInt(L"Calibration", L"Side", settings.calib.side == md::MinimapSide::Right ? 1 : 0, p);
    writeDouble(L"Calibration", L"MarginHorizRatio", settings.calib.marginHorizRatio, p);
    writeDouble(L"Calibration", L"MarginBottomRatio", settings.calib.marginBottomRatio, p);
    writeDouble(L"Calibration", L"WidthRatio", settings.calib.widthRatio, p);
    writeDouble(L"Calibration", L"HeightRatio", settings.calib.heightRatio, p);
    writeInt(L"Calibration", L"RefClientWidth", settings.calib.refClientWidth, p);
    writeInt(L"Calibration", L"RefClientHeight", settings.calib.refClientHeight, p);

    writeInt(L"UI", L"AdvancedMode", settings.advancedMode ? 1 : 0, p);
    writeInt(L"Experiment", L"ConfigVersion", 4, p);
    writeInt(L"Experiment", L"ExperimentId", static_cast<int>(settings.exp.experiment), p);
    writeInt(L"Experiment", L"Orientation", static_cast<int>(settings.exp.orientation), p);
    writeInt(L"Experiment", L"ReverseDirection", settings.exp.reverseDirection ? 1 : 0, p);
    writeInt(L"Experiment", L"StaggerLanes", settings.exp.staggerLanesAcrossTrials ? 1 : 0, p);
    writeDouble(L"Experiment", L"StrokeLengthPx", settings.exp.strokeLengthPx, p);
    writeInt(L"Experiment", L"SpacingMode", static_cast<int>(settings.exp.spacingMode), p);
    writeDouble(L"Experiment", L"VelocityPxPerSec", settings.exp.velocityPxPerSec, p);
    writeDouble(L"Experiment", L"EventIntervalMs", settings.exp.eventIntervalMs, p);
    writeDouble(L"Experiment", L"EventDisplacementPx", settings.exp.eventDisplacementPx, p);
    writeInt(L"Experiment", L"EmitDuplicateCoords", settings.exp.emitDuplicateCoords ? 1 : 0, p);
    writeInt(L"Experiment", L"ExpBSubMode", static_cast<int>(settings.exp.expBMode), p);
    writeInt(L"Experiment", L"ZigzagShape", static_cast<int>(settings.exp.zigzagShape), p);
    writeDouble(L"Experiment", L"ZigzagSpacingPx", settings.exp.zigzagSpacingPx, p);
    writeDouble(L"Experiment", L"ZigzagAmplitudePx", settings.exp.zigzagAmplitudePx, p);
    writeDouble(L"Experiment", L"ZigzagVertexIntervalMs", settings.exp.zigzagVertexIntervalMs, p);
    writeDouble(L"Experiment", L"VertexDwellMs", settings.exp.vertexDwellMs, p);
    writeInt(L"Experiment", L"ZigzagCycles", settings.exp.zigzagCycles, p);
    writeInt(L"Experiment", L"EndpointMode", static_cast<int>(settings.exp.endpointMode), p);
    writeDouble(L"Experiment", L"EndpointDwellMs", settings.exp.endpointDwellMs, p);
    writeDouble(L"Experiment", L"LandingZonePx", settings.exp.landingZonePx, p);
    writeDouble(L"Experiment", L"RetraceDistPx", settings.exp.retraceDistPx, p);
    writeDouble(L"Experiment", L"CtrlDownSettleMs", settings.exp.ctrlDownSettleMs, p);
    writeDouble(L"Experiment", L"LmbDownSettleMs", settings.exp.lmbDownSettleMs, p);
    writeDouble(L"Experiment", L"InitialMoveDelayMs", settings.exp.initialMoveDelayMs, p);
    writeDouble(L"Experiment", L"FinalMoveToLmbUpMs", settings.exp.finalMoveToLmbUpMs, p);
    writeDouble(L"Experiment", L"LmbUpToCtrlUpMs", settings.exp.lmbUpToCtrlUpMs, p);
    writeDouble(L"Experiment", L"PenUpMoveDelayMs", settings.exp.penUpMoveDelayMs, p);
    writeDouble(L"Experiment", L"InterStrokeGapMs", settings.exp.interStrokeGapMs, p);
    writeInt(L"Experiment", L"HoldCtrlThroughout", settings.exp.holdCtrlThroughout ? 1 : 0, p);
    writeInt(L"Experiment", L"ParallelStrokeCount", settings.exp.parallelStrokeCount, p);
    writeInt(L"Experiment", L"SustainedStrokeCount", settings.exp.sustainedStrokeCount, p);
    writeDouble(L"Experiment", L"SustainedRestMs", settings.exp.sustainedRestMs, p);
    writeInt(L"Experiment", L"Repetitions", settings.exp.repetitions, p);
    writeInt(L"Experiment", L"InterTrialPauseMs", settings.exp.interTrialPauseMs, p);
    writeInt(L"Experiment", L"RandomizeOrder", settings.exp.randomizeOrder ? 1 : 0, p);
    writeInt(L"Experiment", L"RandomizePhaseOffset", settings.exp.randomizePhaseOffset ? 1 : 0, p);
    writeDouble(L"Experiment", L"MaxPhaseOffsetMs", settings.exp.maxPhaseOffsetMs, p);
    WritePrivateProfileStringW(L"Experiment", L"Seed", std::to_wstring(settings.exp.seed).c_str(), p);
    writeInt(L"Experiment", L"SweepParam", static_cast<int>(settings.exp.sweepParam), p);
    {
        std::wostringstream sw;
        for (size_t i = 0; i < settings.exp.customSweepValues.size(); ++i) {
            if (i > 0) sw << L", ";
            sw << settings.exp.customSweepValues[i];
        }
        WritePrivateProfileStringW(L"Experiment", L"CustomSweepValues", sw.str().c_str(), p);
    }
    WritePrivateProfileStringW(L"Experiment", L"OutputDir", settings.exp.outputDir.c_str(), p);

    writeInt(L"Environment", L"TargetFps", settings.env.targetFps, p);
    writeInt(L"Environment", L"LobbyType", static_cast<int>(settings.env.lobbyType), p);
    writeInt(L"Environment", L"NetworkLatencyMs", settings.env.networkLatencyMs, p);
    writeInt(L"Environment", L"WindowMode", static_cast<int>(settings.env.windowMode), p);
    writeInt(L"Environment", L"InputTransport", static_cast<int>(settings.env.inputTransport), p);
    writeInt(L"Environment", L"ObserverPerspective", static_cast<int>(settings.env.observerPerspective), p);
    return true;
}

} // namespace lab
