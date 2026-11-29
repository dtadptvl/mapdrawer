#pragma once

#include "lab_types.hpp"
#include <string>

namespace lab {

struct LabAppSettings {
    md::CalibrationData calib;
    ExperimentConfig exp;
    EnvironmentMetadata env;
    bool advancedMode = false;
};

// Independent config path: %LOCALAPPDATA%\Dota2MinimapDrawer\sampling_lab_config.ini
// Reads existing MapDrawer config.ini calibration READ-ONLY as fallback so production
// MapDrawer config.ini is never written or altered by the research lab.
std::wstring getLabConfigFilePath();
std::wstring getDefaultOutputDir();
LabAppSettings loadLabSettings();
bool saveLabSettings(const LabAppSettings& settings);

} // namespace lab
