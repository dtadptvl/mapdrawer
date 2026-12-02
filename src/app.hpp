#pragma once

#include "config.hpp"
#include "hook_input.hpp"
#include "overlay_windows.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <string>
#include <thread>

namespace md {

class Application {
public:
    static Application& instance();

    int run(HINSTANCE hInst, bool testSkipDotaCheck = false);

private:
    Application() = default;
    ~Application();

    static LRESULT CALLBACK mainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static void CALLBACK winEventProc(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                      LONG idObject, LONG idChild, DWORD dwEventThread, DWORD dwmsEventTime);
    static LRESULT CALLBACK lowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK lowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam);

    bool init(HINSTANCE hInst);
    void shutdown();

    void registerTrayIcon();
    void removeTrayIcon();
    void showTrayContextMenu();

    void updateHotkeysForForeground(bool dotaFocused);
    void handleForegroundChanged();
    void handleDotaLocationChanged();

    void beginCalibration();
    void finishCalibration(bool accepted, POINT startPt, POINT endPt);
    void cancelCalibration();

    void openInputDialog();
    void closeInputDialog(bool submit, bool submitEmoji = false);
    void executeDrawAsync(DrawingPlan plan);

    void installKeyboardHook();
    void uninstallKeyboardHookIfIdle();
    void installMouseHook();
    void uninstallMouseHook();
    void uninstallMouseHookIfIdle();

    void showStartupHintIfNeeded();
    void updatePersistentStatusOverlay();

    HINSTANCE m_hInst = nullptr;
    HWND m_hwnd = nullptr;
    HICON m_trayIcon = nullptr;
    UINT m_taskbarCreatedMsg = 0;

    HWINEVENTHOOK m_fgHook = nullptr;
    HWINEVENTHOOK m_locHook = nullptr;
    HHOOK m_kbHook = nullptr;
    HHOOK m_mouseHook = nullptr;

    AppConfig m_cfg;

    HintOverlay m_hintOverlay;
    CalibrationOverlay m_calibOverlay;
    ConfirmationOverlay m_confirmOverlay;
    InputOverlay m_inputOverlay;

    bool m_hotkeysRegistered = false;
    bool m_drawHotkeyRegistered = false;
    bool m_calibHotkeyRegistered = false;
    bool m_hotkeyFallbackHook = false;
    bool m_dotaFocused = false;
    bool m_calibrating = false;
    bool m_calibDragging = false;
    POINT m_calibStart{0, 0};
    POINT m_calibCurrent{0, 0};
    ScreenRect m_calibDotaRect{};

    bool m_inputOpen = false;
    HWND m_inputTarget = nullptr;
    uint32_t m_inputSession = 0;
    PickerClickGuard m_pickerClicks;
    PickerEnterGate m_pickerEnter;
    std::wstring m_inputText;
    bool m_swallowKeyUp[256] = {};
    ModifierTracker m_modTracker;
    DWORD m_hookReleaseDeadline = 0;

    std::atomic<bool> m_isDrawing{false};
    std::atomic<bool> m_abortDraw{false};
    std::thread m_drawThread;
};

} // namespace md
