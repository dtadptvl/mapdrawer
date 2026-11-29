#pragma once
#include "lab_executor.hpp"
#include "lab_capture.hpp"
namespace lab {
using ProgressCallback = std::function<void(const BatchRunProgress&)>;
BatchExecutionSummary runResearchSession(const SessionExportMeta&, const std::wstring&, bool privateLobbyConfirmed, std::atomic<bool>&, LabSessionLogger&, const ProgressCallback& = {}, HWND expectedForeground = nullptr);
BatchExecutionSummary runFixtureSession(const SessionExportMeta&, const std::wstring&, std::atomic<bool>&, LabSessionLogger&, const std::function<CapturedImage(const TrialSpec*)>& capture, const ProgressCallback& = {}, const std::function<bool()>& focused = {});
}
