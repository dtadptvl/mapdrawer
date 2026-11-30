#include "app.hpp"
#include "dota_window.hpp"
#include "font.hpp"
#include "input_engine.hpp"
#include "layout.hpp"
#include "../resources/resource.h"

#include <shellapi.h>
#include <algorithm>
#include <cstdlib>
#include <cwctype>

namespace md {
namespace {

constexpr UINT WM_APP_TRAY = WM_APP + 1;
constexpr UINT WM_APP_EXECUTE_DRAW = WM_APP + 2;
constexpr UINT WM_APP_CALIB_DONE = WM_APP + 3;
constexpr UINT WM_APP_CALIB_CANCEL = WM_APP + 4;
constexpr UINT WM_APP_INPUT_SUBMIT = WM_APP + 5;
constexpr UINT WM_APP_INPUT_CANCEL = WM_APP + 6;
constexpr UINT WM_APP_INPUT_REPAINT = WM_APP + 7;
constexpr UINT WM_APP_CALIB_UPDATE = WM_APP + 8;
constexpr UINT WM_APP_DRAW_FINISHED = WM_APP + 9;
constexpr UINT WM_APP_FOREGROUND_PING = WM_APP + 10;
constexpr UINT WM_APP_HOTKEY_DRAW = WM_APP + 11;
constexpr UINT WM_APP_HOTKEY_CALIBRATE = WM_APP + 12;

constexpr int HOTKEY_DRAW = 1;
constexpr int HOTKEY_CALIBRATE = 2;

constexpr UINT_PTR TIMER_HINT_AUTOHIDE = 1;
constexpr UINT_PTR TIMER_INPUT_CARET = 3;
constexpr UINT_PTR TIMER_HOOK_UNINSTALL = 4;

constexpr UINT MENU_RESET_CALIB = 1001;
constexpr UINT MENU_EXIT = 1002;
constexpr UINT MENU_PROFILE_REFERENCE_1014 = 1010;
constexpr UINT MENU_PROFILE_LEGACY_109_EXACT = 1011;
constexpr UINT MENU_PROFILE_QUALITY_1014 = 1012;
constexpr UINT MENU_PROFILE_EXP_VEL_830 = 1013;
constexpr UINT MENU_PROFILE_EXP_VEL_830_STEP8 = 1014;
constexpr UINT MENU_PROFILE_EXP_VEL_830_SAFE = 1015;
constexpr UINT MENU_PROFILE_EXP_FAST_400 = 1016;
constexpr UINT MENU_PROFILE_FIDELITY_1019 = 1017;
constexpr UINT MENU_PROFILE_FIDELITY_1019_ENV = 1018;
constexpr UINT MENU_PROFILE_FIDELITY_1020 = 1019;
constexpr UINT MENU_PROFILE_FIDELITY_1020_LAND = 1020;
constexpr UINT MENU_PROFILE_FIDELITY_1020_DWELL = 1021;
constexpr UINT MENU_PROFILE_FIDELITY_1020_RETRACE = 1022;
constexpr UINT MENU_PROFILE_FIDELITY_1021 = 1023;
constexpr UINT MENU_PROFILE_SAMPLING_ROBUST = 1024;
constexpr UINT MENU_PROFILE_SAMPLING_STROKE_REL = 1025;
constexpr UINT MENU_PROFILE_SAMPLING_FAST = 1026;
constexpr UINT MENU_PROFILE_SAMPLING_ROBUST_1100 = 1027;
constexpr UINT MENU_PROFILE_SAMPLING_ROBUST_1300 = 1028;
constexpr UINT MENU_PROFILE_SAMPLING_FAST_SAFE_TRANS = 1029;

constexpr UINT MENU_PROFILE_SAMPLING_FAST_1800 = 1030;
constexpr UINT MENU_PROFILE_SAMPLING_FAST_2000 = 1031;
constexpr UINT MENU_PROFILE_SAMPLING_GEOMETRY = 1032;
constexpr UINT MENU_PROFILE_SAMPLING_MOVEMENT_PRECISION = 1033;
constexpr UINT MENU_PROFILE_SAMPLING_ENDPOINT_CLOSURE_PRECISION = 1034;
constexpr UINT MENU_PROFILE_SAMPLING_MOVEMENT_FAST = 1035;
constexpr UINT MENU_PROFILE_SAMPLING_MOVEMENT_OPTIMIZED = 1036;

struct ProfileMenuEntry {
    UINT id;
    TimingProfile profile;
    const wchar_t* label;
    bool separatorAfter;
};

constexpr ProfileMenuEntry kStandardProfileMenuEntries[] = {
    {MENU_PROFILE_SAMPLING_MOVEMENT_PRECISION, TimingProfile::SamplingMovementPrecision, L"Balanced (Movement Precision)", false},
    {MENU_PROFILE_REFERENCE_1014, TimingProfile::Reference1014, L"High Quality (Safe 1.0.14 Reference, 300 px/s)", true},
    {MENU_PROFILE_SAMPLING_MOVEMENT_FAST, TimingProfile::SamplingMovementFast, L"Experimental 1.0.28: Movement Fast", false},
    {MENU_PROFILE_SAMPLING_MOVEMENT_OPTIMIZED, TimingProfile::SamplingMovementOptimized, L"Experimental 1.0.28: Movement Optimized", false},
};

// Historical and superseded A/B controls (including 1.0.25 Balanced/Fast 2000 and 1.0.23 regression baseline) preserved under Advanced / Diagnostics.
constexpr ProfileMenuEntry kAdvancedProfileMenuEntries[] = {
    {MENU_PROFILE_SAMPLING_FAST_1800, TimingProfile::SamplingFast1800, L"Legacy Balanced (1.0.27): Fast 1800", false},
    {MENU_PROFILE_SAMPLING_ENDPOINT_CLOSURE_PRECISION, TimingProfile::SamplingEndpointClosurePrecision, L"Experimental 1.0.27: Endpoint && Closure Precision", false},
    {MENU_PROFILE_SAMPLING_GEOMETRY, TimingProfile::SamplingGeometry, L"1.0.26 Control: Geometry-Aware Mode 11 (Known Live Fidelity Regression)", false},
    {MENU_PROFILE_SAMPLING_FAST_SAFE_TRANS, TimingProfile::SamplingFastSafeTrans, L"Legacy Balanced (1.0.25): Fast 1583 + Robust Transitions", false},
    {MENU_PROFILE_SAMPLING_FAST_2000, TimingProfile::SamplingFast2000, L"1.0.25 Control: Fast 2000 (12.0px/6ms)", true},
    {MENU_PROFILE_FIDELITY_1020, TimingProfile::Fidelity1020, L"Legacy Fallback: 1.0.20 Balanced Combined (~850 px/s)", false},
    {MENU_PROFILE_FIDELITY_1020_RETRACE, TimingProfile::Fidelity1020Retrace, L"Legacy Standard: 1.0.20 Fast Endpoint Retrace (~850 px/s)", true},
    {MENU_PROFILE_SAMPLING_ROBUST, TimingProfile::SamplingRobust, L"1.0.22 / 1.0.24 Control A: Sampling Robust (~850 px/s)", false},
    {MENU_PROFILE_SAMPLING_ROBUST_1100, TimingProfile::SamplingRobust1100, L"1.0.24 Control B: Sampling Robust 1100 (6.6px/6ms)", false},
    {MENU_PROFILE_SAMPLING_ROBUST_1300, TimingProfile::SamplingRobust1300, L"1.0.24 Control C: Sampling Robust 1300 (7.8px/6ms)", false},
    {MENU_PROFILE_SAMPLING_STROKE_REL, TimingProfile::SamplingStrokeRel, L"1.0.22 Control: Sampling-Aware Stroke-Relative (49.5ms)", true},
    {MENU_PROFILE_SAMPLING_FAST, TimingProfile::SamplingFast, L"1.0.23 Control: Sampling-Aware Fast (Known Live Regression)", true},
    {MENU_PROFILE_FIDELITY_1021, TimingProfile::Fidelity1021, L"1.0.21 Control: Refined Fidelity (~850 px/s)", false},
    {MENU_PROFILE_FIDELITY_1020_LAND, TimingProfile::Fidelity1020Land, L"1.0.20 Control: Landing Zone Only (15px, 25ms)", false},
    {MENU_PROFILE_FIDELITY_1020_DWELL, TimingProfile::Fidelity1020Dwell, L"1.0.20 Control: Dwell Only (42ms)", true},
    {MENU_PROFILE_FIDELITY_1019, TimingProfile::Fidelity1019, L"1.0.19 Control: Short-Seg Precision (Fidelity1019)", false},
    {MENU_PROFILE_FIDELITY_1019_ENV, TimingProfile::Fidelity1019Env, L"1.0.19 Control: Envelope Only + 1.0.14 Glyphs", true},
    {MENU_PROFILE_EXP_VEL_830, TimingProfile::ExpVel830, L"1.0.18 Control: 830px/s Adaptive (ExpVel830)", false},
    {MENU_PROFILE_EXP_VEL_830_STEP8, TimingProfile::ExpVel830Step8, L"1.0.18 Control: 830px/s Step-8ms (125Hz)", false},
    {MENU_PROFILE_EXP_VEL_830_SAFE, TimingProfile::ExpVel830Safe, L"1.0.18 Control: 830px/s + 120ms Safe Trans", true},
    {MENU_PROFILE_QUALITY_1014, TimingProfile::Quality1014, L"Historical Control: 1.0.14 Adaptive Fast", false},
    {MENU_PROFILE_LEGACY_109_EXACT, TimingProfile::Legacy109Exact, L"Historical Control: 1.0.9 Exact GTC Engine", false},
    {MENU_PROFILE_EXP_FAST_400, TimingProfile::ExpFast400, L"Fallback Candidate: 400px/s Dense", false},
};

bool isModifierKey(DWORD vk) {
    return vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
           vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
           vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
           vk == VK_LWIN || vk == VK_RWIN;
}

bool isDotaInputSafeForHook() {
    return isDotaForeground();
}

void trimWorkingSetWhenIdle() {
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
}

} // namespace

Application& Application::instance() {
    static Application inst;
    return inst;
}

Application::~Application() {
    shutdown();
}

int Application::run(HINSTANCE hInst, bool /*testSkipDotaCheck*/) {
    if (!init(hInst)) {
        return 1;
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    shutdown();
    return static_cast<int>(msg.wParam);
}

bool Application::init(HINSTANCE hInst) {
    m_hInst = hInst;
    initOverlayGraphics();
    m_cfg = loadConfig();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = &Application::mainWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"Dota2MinimapDrawerMainWnd";
    RegisterClassExW(&wc);

    m_hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        wc.lpszClassName,
        L"Dota 2 Minimap Drawer",
        WS_POPUP,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        hInst,
        nullptr);
    if (!m_hwnd) {
        return false;
    }

    m_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

    // Load embedded multi-res app icon for system tray
    m_trayIcon = static_cast<HICON>(LoadImageW(
        hInst,
        MAKEINTRESOURCEW(IDI_APP_ICON),
        IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),
        GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR));
    if (!m_trayIcon) {
        m_trayIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP_ICON));
    }

    m_hintOverlay.create(hInst);
    m_calibOverlay.create(hInst);
    m_confirmOverlay.create(hInst);
    m_inputOverlay.create(hInst);

    registerTrayIcon();

    m_fgHook = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
        nullptr, &Application::winEventProc,
        0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

    m_locHook = SetWinEventHook(
        EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE,
        nullptr, &Application::winEventProc,
        0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

    handleForegroundChanged();
    showStartupHintIfNeeded();
    return true;
}

void Application::shutdown() {
    m_abortDraw.store(true, std::memory_order_relaxed);
    if (m_drawThread.joinable()) {
        m_drawThread.join();
    }

    uninstallMouseHook();
    if (m_kbHook) {
        UnhookWindowsHookEx(m_kbHook);
        m_kbHook = nullptr;
    }

    if (m_fgHook) {
        UnhookWinEvent(m_fgHook);
        m_fgHook = nullptr;
    }
    if (m_locHook) {
        UnhookWinEvent(m_locHook);
        m_locHook = nullptr;
    }

    updateHotkeysForForeground(false);

    m_hintOverlay.destroy();
    m_calibOverlay.destroy();
    m_confirmOverlay.destroy();
    m_inputOverlay.destroy();

    removeTrayIcon();

    if (m_trayIcon) {
        DestroyIcon(m_trayIcon);
        m_trayIcon = nullptr;
    }
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    shutdownOverlayGraphics();
}

void Application::registerTrayIcon() {
    if (!m_hwnd) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = m_hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = m_trayIcon;
    wcscpy_s(nid.szTip, L"Dota 2 Minimap Drawer");
    Shell_NotifyIconW(NIM_ADD, &nid);
}

void Application::removeTrayIcon() {
    if (!m_hwnd) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = m_hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

void Application::showTrayContextMenu() {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    const wchar_t* status = m_cfg.calib.valid
        ? L"Status: Calibrated (Ctrl+Shift+Enter: Draw)"
        : L"Status: Not calibrated (Ctrl+Shift+Del in Dota 2)";
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, status);

    HMENU profileMenu = CreatePopupMenu();
    if (profileMenu) {
        auto appendEntries = [&](HMENU target, const ProfileMenuEntry* entries, size_t count) {
            for (size_t i = 0; i < count; ++i) {
                UINT flags = MF_STRING | ((m_cfg.timing.profile == entries[i].profile) ? MF_CHECKED : 0);
                AppendMenuW(target, flags, entries[i].id, entries[i].label);
                if (entries[i].separatorAfter) {
                    AppendMenuW(target, MF_SEPARATOR, 0, nullptr);
                }
            }
        };
        appendEntries(profileMenu, kStandardProfileMenuEntries, std::size(kStandardProfileMenuEntries));

        HMENU advMenu = CreatePopupMenu();
        if (advMenu) {
            appendEntries(advMenu, kAdvancedProfileMenuEntries, std::size(kAdvancedProfileMenuEntries));
            AppendMenuW(profileMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(profileMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(advMenu), L"Advanced / Diagnostics");
        }
        if (m_cfg.timing.profile == TimingProfile::Custom) {
            AppendMenuW(profileMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(profileMenu, MF_STRING | MF_CHECKED | MF_GRAYED, 0, L"Custom (config.ini)");
        }
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(profileMenu), L"Timing Profile");
    }

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, MENU_RESET_CALIB, L"Reset Calibration");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, MENU_EXIT, L"Exit");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(m_hwnd);
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                              pt.x, pt.y, 0, m_hwnd, nullptr);
    PostMessageW(m_hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (cmd == MENU_RESET_CALIB) {
        clearCalibration(m_cfg);
        handleForegroundChanged();
        if (!m_dotaFocused) {
            showStartupHintIfNeeded();
        }
    } else if (cmd == MENU_EXIT) {
        PostQuitMessage(0);
    } else {
        auto tryApplyFrom = [&](const ProfileMenuEntry* entries, size_t count) {
            for (size_t i = 0; i < count; ++i) {
                if (cmd == entries[i].id) {
                    applyTimingPreset(m_cfg.timing, entries[i].profile);
                    saveConfig(m_cfg);
                    return true;
                }
            }
            return false;
        };
        if (!tryApplyFrom(kStandardProfileMenuEntries, std::size(kStandardProfileMenuEntries))) {
            tryApplyFrom(kAdvancedProfileMenuEntries, std::size(kAdvancedProfileMenuEntries));
        }
    }
}

void Application::updateHotkeysForForeground(bool dotaFocused) {
    if (!m_hwnd) return;
    if (dotaFocused) {
        if (!m_drawHotkeyRegistered) {
            m_drawHotkeyRegistered =
                RegisterHotKey(m_hwnd, HOTKEY_DRAW, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, VK_RETURN) != 0;
        }
        if (!m_calibHotkeyRegistered) {
            m_calibHotkeyRegistered =
                RegisterHotKey(m_hwnd, HOTKEY_CALIBRATE, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, VK_DELETE) != 0;
        }
        m_hotkeysRegistered = (m_drawHotkeyRegistered || m_calibHotkeyRegistered);
        m_hotkeyFallbackHook = (!m_drawHotkeyRegistered || !m_calibHotkeyRegistered);
        if (m_hotkeyFallbackHook) {
            installKeyboardHook();
        } else {
            uninstallKeyboardHookIfIdle();
        }
    } else {
        if (m_drawHotkeyRegistered) {
            UnregisterHotKey(m_hwnd, HOTKEY_DRAW);
            m_drawHotkeyRegistered = false;
        }
        if (m_calibHotkeyRegistered) {
            UnregisterHotKey(m_hwnd, HOTKEY_CALIBRATE);
            m_calibHotkeyRegistered = false;
        }
        m_hotkeysRegistered = false;
        m_hotkeyFallbackHook = false;
        uninstallKeyboardHookIfIdle();
    }
}

void Application::showStartupHintIfNeeded() {
    if (m_cfg.calib.valid) {
        return;
    }
    if (m_dotaFocused) {
        HWND fg = GetForegroundWindow();
        ScreenRect r = getWindowClientScreenRect(fg);
        if (r.isValid(200)) {
            KillTimer(m_hwnd, TIMER_HINT_AUTOHIDE);
            m_hintOverlay.showCenteredIn(r);
            return;
        }
    }

    // First launch while Dota 2 is not yet focused: display centered on work area
    // briefly so first-launch instructions are immediately visible without lingering forever.
    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    ScreenRect scr{wa.left, wa.top, wa.right, wa.bottom};
    if (scr.isValid(200)) {
        m_hintOverlay.showCenteredIn(scr);
        SetTimer(m_hwnd, TIMER_HINT_AUTOHIDE, 5000, nullptr);
    }
}

void Application::updatePersistentStatusOverlay() {
    if (!m_dotaFocused || !m_cfg.calib.valid || m_calibrating || m_inputOpen ||
        m_isDrawing.load(std::memory_order_relaxed)) {
        m_confirmOverlay.hide();
        return;
    }
    HWND fg = GetForegroundWindow();
    if (!isDotaWindow(fg)) {
        m_confirmOverlay.hide();
        return;
    }
    ScreenRect dotaClient = getWindowClientScreenRect(fg);
    ScreenRect calRect = resolveCalibratedRect(m_cfg.calib, dotaClient);
    if (calRect.isValid(36)) {
        m_confirmOverlay.showAboveMinimap(calRect, dotaClient);
    } else {
        m_confirmOverlay.hide();
    }
}

void Application::handleForegroundChanged() {
    HWND fg = nullptr;
    bool dotaNow = isDotaForeground(&fg);
    m_dotaFocused = dotaNow;
    updateHotkeysForForeground(dotaNow);

    if (!dotaNow) {
        m_abortDraw.store(true, std::memory_order_relaxed);
        if (m_calibrating) {
            cancelCalibration();
        }
        if (m_inputOpen) {
            closeInputDialog(false);
        }
        m_confirmOverlay.hide();
        m_hintOverlay.hide();
        KillTimer(m_hwnd, TIMER_HINT_AUTOHIDE);
        trimWorkingSetWhenIdle();
        return;
    }

    // Dota 2 is foreground
    if (!m_cfg.calib.valid && !m_calibrating) {
        KillTimer(m_hwnd, TIMER_HINT_AUTOHIDE);
        m_confirmOverlay.hide();
        ScreenRect r = getWindowClientScreenRect(fg);
        if (r.isValid(200)) {
            m_hintOverlay.showCenteredIn(r);
        }
    } else {
        updatePersistentStatusOverlay();
    }
}

void Application::handleDotaLocationChanged() {
    if (!m_dotaFocused) {
        return;
    }
    HWND fg = GetForegroundWindow();
    if (!isDotaWindow(fg)) {
        return;
    }
    ScreenRect r = getWindowClientScreenRect(fg);
    if (!r.isValid(200)) {
        return;
    }
    if (m_hintOverlay.isVisible() && !m_cfg.calib.valid) {
        m_hintOverlay.showCenteredIn(r);
    }
    updatePersistentStatusOverlay();
}

void Application::beginCalibration() {
    if (!isDotaForeground() || m_isDrawing.load(std::memory_order_relaxed)) {
        return;
    }
    if (m_inputOpen) {
        closeInputDialog(false);
    }
    m_hintOverlay.hide();
    KillTimer(m_hwnd, TIMER_HINT_AUTOHIDE);
    m_confirmOverlay.hide();

    HWND fg = GetForegroundWindow();
    ScreenRect dotaRect = getWindowClientScreenRect(fg);
    if (!dotaRect.isValid(200)) {
        return;
    }

    m_calibrating = true;
    m_calibDragging = false;
    m_calibDotaRect = dotaRect;
    m_calibOverlay.show(dotaRect);
    installMouseHook();
    installKeyboardHook();
}

void Application::finishCalibration(bool accepted, POINT startPt, POINT endPt) {
    uninstallMouseHook();
    m_calibrating = false;
    m_calibDragging = false;
    m_calibOverlay.hide();
    uninstallKeyboardHookIfIdle();

    if (!accepted || !isDotaForeground()) {
        if (m_dotaFocused) {
            handleForegroundChanged();
        }
        return;
    }

    HWND fg = GetForegroundWindow();
    ScreenRect dotaClient = getWindowClientScreenRect(fg);
    ScreenRect sel{
        std::min(startPt.x, endPt.x),
        std::min(startPt.y, endPt.y),
        std::max(startPt.x, endPt.x),
        std::max(startPt.y, endPt.y)
    };
    CalibrationData calib = createCalibrationFromSelection(sel, dotaClient);
    if (!calib.valid) {
        if (m_dotaFocused) {
            handleForegroundChanged();
        }
        return;
    }

    m_cfg.calib = calib;
    saveConfig(m_cfg);
    updatePersistentStatusOverlay();
}

void Application::cancelCalibration() {
    finishCalibration(false, POINT{0, 0}, POINT{0, 0});
}

void Application::openInputDialog() {
    if (!isDotaForeground() || m_isDrawing.load(std::memory_order_relaxed)) {
        return;
    }
    if (m_calibrating) {
        cancelCalibration();
    }
    m_confirmOverlay.hide();

    HWND fg = GetForegroundWindow();
    ScreenRect dotaClient = getWindowClientScreenRect(fg);
    ScreenRect calRect = resolveCalibratedRect(m_cfg.calib, dotaClient);
    if (!m_cfg.calib.valid || !calRect.isValid(36)) {
        // Cannot execute drawing without valid calibration: show calibration prompt
        if (dotaClient.isValid(200)) {
            m_hintOverlay.showCenteredIn(dotaClient);
        }
        return;
    }

    m_hintOverlay.hide();
    KillTimer(m_hwnd, TIMER_HINT_AUTOHIDE);

    m_inputOpen = true;
    m_inputText.clear();
    m_inputOverlay.showForMinimap(calRect, dotaClient, m_inputText, m_cfg.timing);
    SetTimer(m_hwnd, TIMER_INPUT_CARET, 500, nullptr);
    installKeyboardHook();
}

void Application::closeInputDialog(bool submit) {
    if (!m_inputOpen) {
        return;
    }
    m_inputOpen = false;
    KillTimer(m_hwnd, TIMER_INPUT_CARET);
    DrawingPlan previewPlan = m_inputOverlay.cachedPlan();
    m_inputOverlay.hide();

    std::wstring textToDraw;
    if (submit) {
        textToDraw = normalizeInputText(m_inputText);
    }
    m_inputText.clear();

    // Keep keyboard hook alive briefly until swallowed Enter/Esc keyup passes
    m_hookReleaseDeadline = GetTickCount() + 260;
    SetTimer(m_hwnd, TIMER_HOOK_UNINSTALL, 40, nullptr);

    if (submit && !textToDraw.empty() && isDotaForeground()) {
        HWND fg = GetForegroundWindow();
        ScreenRect dotaClient = getWindowClientScreenRect(fg);
        ScreenRect calRect = resolveCalibratedRect(m_cfg.calib, dotaClient);
        if (calRect.isValid(36)) {
            if (previewPlan.targetRect.left == calRect.left &&
                previewPlan.targetRect.top == calRect.top &&
                previewPlan.targetRect.right == calRect.right &&
                previewPlan.targetRect.bottom == calRect.bottom &&
                !previewPlan.strokes.empty()) {
                executeDrawAsync(std::move(previewPlan));
            } else {
                executeDrawAsync(planDrawing(textToDraw, calRect, m_cfg.timing.glyphSet));
            }
            return;
        }
    }

    updatePersistentStatusOverlay();
}

void Application::executeDrawAsync(DrawingPlan plan) {
    if (m_isDrawing.exchange(true)) {
        return;
    }
    if (m_drawThread.joinable()) {
        m_drawThread.join();
    }

    m_abortDraw.store(false, std::memory_order_relaxed);
    if (plan.strokes.empty()) {
        m_isDrawing.store(false);
        return;
    }

    const TimingConfig timing = m_cfg.timing;
    HWND notifyWnd = m_hwnd;
    m_drawThread = std::thread([this, plan = std::move(plan), timing, notifyWnd]() {
        executeDrawingPlan(plan, timing, m_abortDraw, false);
        m_isDrawing.store(false, std::memory_order_release);
        if (notifyWnd) {
            PostMessageW(notifyWnd, WM_APP_DRAW_FINISHED, 0, 0);
        }
    });
}

void Application::installKeyboardHook() {
    if (!m_kbHook) {
        m_modTracker.reset();
        m_kbHook = SetWindowsHookExW(WH_KEYBOARD_LL, &Application::lowLevelKeyboardProc, m_hInst, 0);
    }
}

void Application::uninstallKeyboardHookIfIdle() {
    if (m_kbHook && !m_hotkeyFallbackHook && !m_inputOpen && !m_calibrating) {
        bool anyPendingUp = false;
        for (bool b : m_swallowKeyUp) {
            if (b) {
                anyPendingUp = true;
                break;
            }
        }
        if (!anyPendingUp || GetTickCount() >= m_hookReleaseDeadline) {
            UnhookWindowsHookEx(m_kbHook);
            m_kbHook = nullptr;
            KillTimer(m_hwnd, TIMER_HOOK_UNINSTALL);
            ZeroMemory(m_swallowKeyUp, sizeof(m_swallowKeyUp));
            m_modTracker.reset();
        }
    }
}

void Application::installMouseHook() {
    if (!m_mouseHook) {
        m_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, &Application::lowLevelMouseProc, m_hInst, 0);
    }
}

void Application::uninstallMouseHook() {
    if (m_mouseHook) {
        UnhookWindowsHookEx(m_mouseHook);
        m_mouseHook = nullptr;
    }
}

void CALLBACK Application::winEventProc(HWINEVENTHOOK /*hook*/, DWORD event, HWND hwnd,
                                      LONG idObject, LONG idChild, DWORD /*dwEventThread*/, DWORD /*dwmsEventTime*/) {
    auto& app = Application::instance();
    if (!app.m_hwnd) return;
    if (event == EVENT_SYSTEM_FOREGROUND) {
        app.handleForegroundChanged();
    } else if (event == EVENT_OBJECT_LOCATIONCHANGE && idObject == OBJID_WINDOW && idChild == CHILDID_SELF) {
        if (app.m_dotaFocused && hwnd == GetForegroundWindow()) {
            app.handleDotaLocationChanged();
        }
    }
}

LRESULT CALLBACK Application::lowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    auto& app = Application::instance();
    if (nCode < 0 || !app.m_calibrating) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
    if (!shouldProcessMouseHookEvent(*ms)) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    if (!isDotaInputSafeForHook()) {
        PostMessageW(app.m_hwnd, WM_APP_CALIB_CANCEL, 0, 0);
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    auto clampToDota = [&](POINT pt) -> POINT {
        pt.x = std::clamp(pt.x, static_cast<LONG>(app.m_calibDotaRect.left),
                          static_cast<LONG>(std::max(app.m_calibDotaRect.left, app.m_calibDotaRect.right - 1)));
        pt.y = std::clamp(pt.y, static_cast<LONG>(app.m_calibDotaRect.top),
                          static_cast<LONG>(std::max(app.m_calibDotaRect.top, app.m_calibDotaRect.bottom - 1)));
        return pt;
    };

    if (wParam == WM_LBUTTONDOWN) {
        app.m_calibDragging = true;
        app.m_calibStart = clampToDota(ms->pt);
        app.m_calibCurrent = app.m_calibStart;
        PostMessageW(app.m_hwnd, WM_APP_CALIB_UPDATE, 0, 0);
        return 1; // swallow click so Dota 2 does not move hero or ping
    }
    if (wParam == WM_MOUSEMOVE) {
        if (app.m_calibDragging) {
            app.m_calibCurrent = clampToDota(ms->pt);
            PostMessageW(app.m_hwnd, WM_APP_CALIB_UPDATE, 0, 0);
        }
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }
    if (wParam == WM_LBUTTONUP) {
        if (app.m_calibDragging) {
            app.m_calibCurrent = clampToDota(ms->pt);
            app.m_calibDragging = false;
            const int bw = std::abs(app.m_calibCurrent.x - app.m_calibStart.x);
            const int bh = std::abs(app.m_calibCurrent.y - app.m_calibStart.y);
            if (bw >= 40 && bh >= 40) {
                PostMessageW(app.m_hwnd, WM_APP_CALIB_DONE, 0, 0);
            } else {
                // Tiny accidental click: reset box so user can drag cleanly
                PostMessageW(app.m_hwnd, WM_APP_CALIB_UPDATE, 0, 0);
            }
            return 1;
        }
    }
    if (wParam == WM_RBUTTONDOWN || wParam == WM_RBUTTONUP) {
        PostMessageW(app.m_hwnd, WM_APP_CALIB_CANCEL, 0, 0);
        return 1;
    }

    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK Application::lowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    auto& app = Application::instance();
    if (nCode < 0) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
    if (!shouldProcessKeyboardHookEvent(*kb)) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    const DWORD vk = kb->vkCode;
    const bool isDown = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
    const bool isUp = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);

    if (isModifierKey(vk) && (isDown || isUp)) {
        app.m_modTracker.onHookKeyEvent(vk, isDown);
    }

    // Always consume matching KEYUP for any KEYDOWN we consumed, even right after dialog closes
    if (isUp && vk < 256 && app.m_swallowKeyUp[vk]) {
        app.m_swallowKeyUp[vk] = false;
        PostMessageW(app.m_hwnd, WM_APP_FOREGROUND_PING, 0, 0);
        return 1;
    }

    if (!app.m_calibrating && !app.m_inputOpen && !app.m_hotkeyFallbackHook) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    if (!isDotaInputSafeForHook()) {
        if (app.m_calibrating) PostMessageW(app.m_hwnd, WM_APP_CALIB_CANCEL, 0, 0);
        if (app.m_inputOpen) PostMessageW(app.m_hwnd, WM_APP_INPUT_CANCEL, 0, 0);
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    // Never block modifier keys themselves or Alt+Tab / Alt+F4 / Alt+Esc
    if (isModifierKey(vk)) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }
    const bool altDown = app.m_modTracker.altDown();
    const bool ctrlDown = app.m_modTracker.ctrlDown();
    const bool shiftDown = app.m_modTracker.shiftDown();
    if (altDown && (vk == VK_TAB || vk == VK_F4 || vk == VK_ESCAPE)) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    // Fallback hotkey detection when RegisterHotKey could not claim one or both hotkeys
    if (app.m_hotkeyFallbackHook && isDown && ctrlDown && shiftDown && !altDown) {
        if (vk == VK_RETURN && !app.m_drawHotkeyRegistered && !app.m_inputOpen) {
            if (vk < 256) app.m_swallowKeyUp[vk] = true;
            PostMessageW(app.m_hwnd, WM_APP_HOTKEY_DRAW, 0, 0);
            return 1;
        }
        if (vk == VK_DELETE && !app.m_calibHotkeyRegistered && !app.m_calibrating) {
            if (vk < 256) app.m_swallowKeyUp[vk] = true;
            PostMessageW(app.m_hwnd, WM_APP_HOTKEY_CALIBRATE, 0, 0);
            return 1;
        }
    }

    if (!app.m_calibrating && !app.m_inputOpen) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    if (app.m_calibrating) {
        if (vk == VK_ESCAPE && isDown) {
            if (vk < 256) app.m_swallowKeyUp[vk] = true;
            PostMessageW(app.m_hwnd, WM_APP_CALIB_CANCEL, 0, 0);
            return 1;
        }
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    // Input dialog is open: intercept typing keys cleanly without leaking to Dota 2
    if (app.m_inputOpen) {
        // Allow Ctrl+Shift+Del hotkey to switch directly to recalibration
        if (ctrlDown && shiftDown && !altDown && vk == VK_DELETE) {
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        if (!isDown) {
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        if (vk == VK_RETURN) {
            if (vk < 256) app.m_swallowKeyUp[vk] = true;
            PostMessageW(app.m_hwnd, WM_APP_INPUT_SUBMIT, 0, 0);
            return 1;
        }
        if (vk == VK_ESCAPE) {
            if (vk < 256) app.m_swallowKeyUp[vk] = true;
            PostMessageW(app.m_hwnd, WM_APP_INPUT_CANCEL, 0, 0);
            return 1;
        }
        if (vk == VK_BACK) {
            if (vk < 256) app.m_swallowKeyUp[vk] = true;
            if (ctrlDown) {
                while (!app.m_inputText.empty() && app.m_inputText.back() == L' ') {
                    app.m_inputText.pop_back();
                }
                while (!app.m_inputText.empty() && app.m_inputText.back() != L' ') {
                    app.m_inputText.pop_back();
                }
            } else if (!app.m_inputText.empty()) {
                app.m_inputText.pop_back();
            }
            PostMessageW(app.m_hwnd, WM_APP_INPUT_REPAINT, 0, 0);
            return 1;
        }
        if (ctrlDown && (vk == 'U' || vk == VK_DELETE)) {
            if (vk < 256) app.m_swallowKeyUp[vk] = true;
            app.m_inputText.clear();
            PostMessageW(app.m_hwnd, WM_APP_INPUT_REPAINT, 0, 0);
            return 1;
        }
        if (vk == VK_SPACE) {
            if (vk < 256) app.m_swallowKeyUp[vk] = true;
            if (app.m_inputText.size() < 120) {
                app.m_inputText.push_back(L' ');
                PostMessageW(app.m_hwnd, WM_APP_INPUT_REPAINT, 0, 0);
            }
            return 1;
        }

        // Translate virtual key (including VK_PACKET / zero-scancode remote input) using Dota's layout
        HWND fg = GetForegroundWindow();
        DWORD tid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
        HKL layout = GetKeyboardLayout(tid);
        const bool capsLockOn = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
        const wchar_t outCh = decodeSupportedKeyboardChar(
            vk, kb->scanCode, shiftDown, ctrlDown, altDown, capsLockOn, layout);

        if (outCh != 0 && app.m_inputText.size() < 120) {
            app.m_inputText.push_back(outCh);
            PostMessageW(app.m_hwnd, WM_APP_INPUT_REPAINT, 0, 0);
        }

        // Swallow all printable, Unicode-packet, numeric, OEM, and navigation keys so typing never hits Dota
        const bool isTypingOrNav =
            vk == VK_PACKET ||
            (vk >= '0' && vk <= '9') ||
            (vk >= 'A' && vk <= 'Z') ||
            (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) ||
            (vk >= VK_OEM_1 && vk <= VK_OEM_8) ||
            vk == VK_OEM_102 || vk == VK_TAB ||
            vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN ||
            vk == VK_HOME || vk == VK_END || vk == VK_PRIOR || vk == VK_NEXT ||
            vk == VK_INSERT || vk == VK_DELETE;
        if (isTypingOrNav || outCh != 0) {
            if (vk < 256) app.m_swallowKeyUp[vk] = true;
            return 1;
        }
    }

    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK Application::mainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto& app = Application::instance();

    if (app.m_taskbarCreatedMsg != 0 && msg == app.m_taskbarCreatedMsg) {
        app.registerTrayIcon();
        return 0;
    }

    switch (msg) {
    case WM_HOTKEY:
        if (wParam == HOTKEY_DRAW) {
            app.openInputDialog();
        } else if (wParam == HOTKEY_CALIBRATE) {
            app.beginCalibration();
        }
        return 0;

    case WM_APP_HOTKEY_DRAW:
        app.openInputDialog();
        return 0;

    case WM_APP_HOTKEY_CALIBRATE:
        app.beginCalibration();
        return 0;

    case WM_APP_TRAY:
        if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
            app.showTrayContextMenu();
        } else if (lParam == WM_LBUTTONDBLCLK) {
            app.showTrayContextMenu();
        }
        return 0;

    case WM_APP_CALIB_UPDATE:
        if (app.m_calibrating) {
            app.m_calibOverlay.updateDrag(app.m_calibDotaRect, app.m_calibDragging,
                                          app.m_calibStart, app.m_calibCurrent);
        }
        return 0;

    case WM_APP_CALIB_DONE:
        if (app.m_calibrating) {
            app.finishCalibration(true, app.m_calibStart, app.m_calibCurrent);
        }
        return 0;

    case WM_APP_CALIB_CANCEL:
        if (app.m_calibrating) {
            app.cancelCalibration();
        }
        return 0;

    case WM_APP_INPUT_SUBMIT:
        app.closeInputDialog(true);
        return 0;

    case WM_APP_INPUT_CANCEL:
        app.closeInputDialog(false);
        return 0;

    case WM_APP_INPUT_REPAINT:
        if (app.m_inputOpen) {
            app.m_inputOverlay.updateText(app.m_inputText);
        }
        return 0;

    case WM_APP_FOREGROUND_PING:
        app.uninstallKeyboardHookIfIdle();
        return 0;

    case WM_APP_DRAW_FINISHED:
        app.updatePersistentStatusOverlay();
        return 0;

    case WM_TIMER:
        if (wParam == TIMER_HINT_AUTOHIDE) {
            KillTimer(hwnd, TIMER_HINT_AUTOHIDE);
            if (!app.m_dotaFocused || app.m_cfg.calib.valid) {
                app.m_hintOverlay.hide();
                trimWorkingSetWhenIdle();
            }
        } else if (wParam == TIMER_INPUT_CARET) {
            if (app.m_inputOpen) {
                app.m_inputOverlay.toggleCaret();
            } else {
                KillTimer(hwnd, TIMER_INPUT_CARET);
            }
        } else if (wParam == TIMER_HOOK_UNINSTALL) {
            app.uninstallKeyboardHookIfIdle();
            if (!app.m_kbHook && !app.m_inputOpen && !app.m_calibrating) {
                trimWorkingSetWhenIdle();
            }
        }
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace md
