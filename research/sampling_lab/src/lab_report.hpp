#pragma once
#include "lab_logger.hpp"
#include "lab_visual.hpp"
namespace lab {
bool writeResearchReport(const std::wstring&, const LabSessionLogger&, const std::vector<VisualTrialMetrics>&, std::string&);
bool importResearchReplay(const std::wstring&, const std::wstring&, std::string&);
bool packageResearchSession(const std::wstring&, const std::wstring&, std::string&);
}
