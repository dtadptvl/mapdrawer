#pragma once

#include "lab_config.hpp"
#include "lab_executor.hpp"
#include "lab_experiments.hpp"
#include "hook_input.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <mutex>
#include <thread>

namespace lab {

class LabApplication {
public:
    static LabApplication& instance();

    int run(HINSTANCE hInstance);

private:
    LabApplication() = default;
    ~LabApplication();
    LabApplication(const LabApplication&) = delete;
    LabApplication& operator=(const LabApplication&) = delete;

    static LRESULT CALLBACK mainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK calibOverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK lowLevelKeyProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK lowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam);

    void createControls(HWND hwnd);
    void populateUiFromSettings();
    void readSettingsFromUi();
    void updatePreview();
    void updateCalibrationStatusLabel();
    void appendLog(const std::wstring& line);

    void onCalibrateClicked();
    void finishCalibration(bool accept);
    void onValidateSchedulerClicked();
    void onQuickStartClicked();
    void onRunBatch(bool dryRun, bool triggeredFromHotkey);
    void onCancelClicked();
    void onBrowseOutputDir();
    void onOpenOutputDir();

    void handleProgressMessage(const BatchRunProgress& p);
    void handleCompletionMessage();
    void renderPreviewCanvas(HDC hdc, const RECT& rc);
    void renderCalibrationOverlay();

    HINSTANCE m_hInst = nullptr;
    HWND m_hwnd = nullptr;
    HWND m_dashboard = nullptr;
    static INT_PTR CALLBACK dashboardProc(HWND, UINT, WPARAM, LPARAM);
    void refreshReport();
    void importReplay();
    std::wstring m_reportDir, m_zip;
    ULONGLONG m_armUntil = 0;
    ExperimentId m_nextResearch = ExperimentId::SamplingEvidenceCheck;
    bool m_lostFocus = false;
    HWND m_target = nullptr;
    bool m_live = false;
    bool m_importing = false;
    bool m_closePending = false;
    bool m_hotkey = false;
    HWINEVENTHOOK m_focusHook = nullptr;
    static void CALLBACK foregroundChanged(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
    void checkFocus(HWND hwnd);
    void stop();
    void close();
    void refreshControls();
    HWND m_calibOverlay = nullptr;
    HFONT m_font = nullptr;
    HFONT m_boldFont = nullptr;
    HHOOK m_keyHook = nullptr;
    HHOOK m_mouseHook = nullptr;

    LabAppSettings m_settings{};
    SchedulerValidationReport m_lastSchedCheck{};

    // Worker & synchronization state
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_cancelFlag{false};
    std::atomic<bool> m_calibrating{false};
    bool m_calibDragging = false;
    POINT m_calibStart{0, 0};
    POINT m_calibCur{0, 0};
    md::ScreenRect m_calibClientBounds{};

    std::thread m_worker;
    std::mutex m_stateMutex;
    BatchRunProgress m_latestProgress{};
    BatchExecutionSummary m_lastSummary{};
    std::vector<TrialSpec> m_previewTrials;
    md::ScreenRect m_previewRect{0, 0, 240, 240};
    bool m_suppressUiEvents = false;
};

} // namespace lab
