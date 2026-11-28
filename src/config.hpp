#pragma once

#include "types.hpp"
#include <string>

namespace md {

std::wstring getConfigFilePath();
AppConfig loadConfig();
bool saveConfig(const AppConfig& cfg);
bool clearCalibration(AppConfig& cfg);

// Converts a user-selected screen rect inside `dotaClient` into normalized
// side/height-anchored calibration data. Returns invalid CalibrationData if too small.
CalibrationData createCalibrationFromSelection(const ScreenRect& selectionScreen,
                                               const ScreenRect& dotaClient);

// Adapts persisted calibration to the current Dota 2 client rect.
// Returns an invalid ScreenRect if calibration is missing or mapped area is invalid.
ScreenRect resolveCalibratedRect(const CalibrationData& calib, const ScreenRect& dotaClient);

} // namespace md
