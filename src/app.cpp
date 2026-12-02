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
constexpr UINT WM_APP_INPUT_KEY = WM_APP + 5;
constexpr UINT WM_APP_CALIB_UPDATE = WM_APP + 8;
constexpr UINT WM_APP_DRAW_FINISHED = WM_APP + 9;
constexpr UINT WM_APP_FOREGROUND_PING = WM_APP + 10;
constexpr UINT WM_APP_HOTKEY_DRAW = WM_APP + 11;
constexpr UINT WM_APP_HOTKEY_CALIBRATE = WM_APP + 12;
constexpr UINT WM_APP_INPUT_POINTER = WM_APP + 13;

// Values below this range represent an ordinary decoded UTF-16 character.
enum PickerKey : WPARAM {
    PickerConfirm=0x10000, PickerCancel, PickerBackspace, PickerWordBackspace, PickerClear,
    PickerLeft, PickerUp, PickerRight, PickerDown
};

constexpr int HOTKEY_DRAW = 1;
constexpr int HOTKEY_CALIBRATE = 2;

constexpr UINT_PTR TIMER_HINT_AUTOHIDE = 1;
constexpr UINT_PTR TIMER_INPUT_CARET = 3;
constexpr UINT_PTR TIMER_HOOK_UNINSTALL = 4;

constexpr UINT MENU_RESET_CALIB = 1001;
constexpr UINT MENU_EXIT = 1002;
constexpr UINT MENU_PROFILE_QUALITY = 1059;
constexpr UINT MENU_PROFILE_BALANCED = 1060;
constexpr UINT MENU_PROFILE_FAST = 1061;

struct ProfileMenuEntry {
    UINT id;
    TimingProfile profile;
    const wchar_t* label;
    bool separatorAfter;
};

constexpr ProfileMenuEntry kStandardProfileMenuEntries[] = {
    {MENU_PROFILE_QUALITY, TimingProfile::SamplingQuality, L"Quality — Best Precision", false},
    {MENU_PROFILE_BALANCED, TimingProfile::SamplingBalanced, L"Balanced — Best Overall", false},
    {MENU_PROFILE_FAST, TimingProfile::SamplingFastMode, L"Fast — Maximum Speed", false},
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

bool sameDrawRect(const ScreenRect& a,const ScreenRect& b) {
    return a.left==b.left && a.top==b.top && a.right==b.right && a.bottom==b.bottom;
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
                    if (m_inputOpen) {
                        closeInputDialog(false);
                    }
                    return true;
                }
            }
            return false;
        };
        tryApplyFrom(kStandardProfileMenuEntries, std::size(kStandardProfileMenuEntries));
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
        if (m_inputOpen) closeInputDialog(false);
        return;
    }
    if (m_inputOpen) {
        const auto cal=resolveCalibratedRect(m_cfg.calib,r);
        if (fg!=m_inputTarget || !cal.isValid(36)) closeInputDialog(false);
        else m_inputOverlay.updatePlacement(cal,r);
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
    m_calibrating = false;
    uninstallMouseHookIfIdle();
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
    if (m_inputOpen || !isDotaForeground() || m_isDrawing.load(std::memory_order_relaxed)) {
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
    m_inputTarget = fg;
    ++m_inputSession;
    m_inputText.clear();
    installKeyboardHook();
    m_pickerEnter.begin((GetAsyncKeyState(VK_RETURN)&0x8000)!=0);
    installMouseHook();
    m_inputOverlay.beginSession(m_cfg.emojiPins,m_mouseHook!=nullptr);
    m_inputOverlay.showForMinimap(calRect, dotaClient, m_inputText, m_cfg.timing);
    SetTimer(m_hwnd, TIMER_INPUT_CARET, 500, nullptr);
}

void Application::closeInputDialog(bool submit, bool submitEmoji) {
    if (!m_inputOpen) {
        return;
    }
    DrawingPlan previewPlan;
    if (submit) {
        if (m_inputOverlay.isEditing() || m_inputOverlay.isEmoji()!=submitEmoji) return;
        if (submitEmoji && (m_pickerClicks.pending() || (GetAsyncKeyState(VK_LBUTTON)&0x8000))) return;
        HWND fg=nullptr;
        if (isDotaForeground(&fg) && fg==m_inputTarget) {
            const auto dotaClient=getWindowClientScreenRect(fg);
            const auto cal=resolveCalibratedRect(m_cfg.calib,dotaClient);
            if (cal.isValid(36)) {
                if (!m_inputOverlay.matchesPlacement(cal,dotaClient)) {
                    // Present the updated preview. Require a new confirmation.
                    m_inputOverlay.updatePlacement(cal,dotaClient);
                    return;
                }
                previewPlan=m_inputOverlay.cachedPlan();
            }
        }
    }
    m_inputOpen = false;
    m_inputTarget = nullptr;
    ++m_inputSession;
    KillTimer(m_hwnd, TIMER_INPUT_CARET);
    m_inputOverlay.hide();
    uninstallMouseHookIfIdle();
    m_inputText.clear();

    // Keep keyboard hook alive briefly until swallowed Enter/Esc keyup passes
    m_hookReleaseDeadline = GetTickCount() + 260;
    SetTimer(m_hwnd, TIMER_HOOK_UNINSTALL, 40, nullptr);

    if (!previewPlan.strokes.empty()) {
        executeDrawAsync(std::move(previewPlan));
        return;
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
    const auto calibration=m_cfg.calib;
    const HWND drawTarget=GetForegroundWindow();
    HWND notifyWnd = m_hwnd;
    m_drawThread = std::thread([this, plan = std::move(plan), timing, notifyWnd,calibration,drawTarget]() {
        HWND fg=nullptr;
        if (isDotaForeground(&fg) && fg==drawTarget &&
            sameDrawRect(plan.targetRect,resolveCalibratedRect(calibration,getWindowClientScreenRect(fg)))) {
            executeDrawingPlan(plan, timing, m_abortDraw, false);
        }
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
        // Retain an owned Enter until its matching release. Don't poll while
        // it is held: the up event posts the cleanup message below.
        if (m_swallowKeyUp[VK_RETURN]) {
            KillTimer(m_hwnd,TIMER_HOOK_UNINSTALL);
            return;
        }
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
            m_pickerEnter.release();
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

void Application::uninstallMouseHookIfIdle() {
    if (!m_inputOpen && !m_calibrating && !m_pickerClicks.pending()) uninstallMouseHook();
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
    if (nCode < 0 || (!app.m_calibrating && !app.m_inputOpen && !app.m_pickerClicks.pending())) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
    if (!shouldProcessMouseHookEvent(*ms)) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    unsigned button=5;
    bool down=false;
    switch (wParam) {
    case WM_LBUTTONDOWN: down=true; [[fallthrough]];
    case WM_LBUTTONUP: button=0; break;
    case WM_RBUTTONDOWN: down=true; [[fallthrough]];
    case WM_RBUTTONUP: button=1; break;
    case WM_MBUTTONDOWN: down=true; [[fallthrough]];
    case WM_MBUTTONUP: button=2; break;
    case WM_XBUTTONDOWN: down=true; [[fallthrough]];
    case WM_XBUTTONUP: button=HIWORD(ms->mouseData)==XBUTTON1 ? 3u : 4u; break;
    default: break;
    }
    if (app.m_inputOpen || app.m_pickerClicks.pending()) {
        const bool wheel=wParam==WM_MOUSEWHEEL || wParam==WM_MOUSEHWHEEL;
        if (button<5 || wheel) {
            const bool inside=app.m_inputOpen && GetForegroundWindow()==app.m_inputTarget &&
                app.m_inputOverlay.containsPoint(ms->pt) &&
                GetAncestor(WindowFromPoint(ms->pt),GA_ROOT)==app.m_inputTarget;
            if (wheel && inside) return 1;
            const int hit=inside ? app.m_inputOverlay.hitAction(ms->pt) : NoAction;
            const auto result=app.m_pickerClicks.handle(button,down,inside,hit,app.m_inputSession);
            if (result.consume) {
                if (!down) PostMessageW(app.m_hwnd,WM_APP_INPUT_POINTER,
                    static_cast<WPARAM>(result.activate),static_cast<LPARAM>(app.m_inputSession));
                return 1;
            }
        }
    }
    if (!app.m_calibrating) return CallNextHookEx(nullptr,nCode,wParam,lParam);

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
    if (isUp && vk==VK_RETURN) app.m_pickerEnter.release();

    if (isModifierKey(vk) && (isDown || isUp)) {
        app.m_modTracker.onHookKeyEvent(vk, isDown);
    }

    // Always consume matching KEYUP for any KEYDOWN we consumed, even right after dialog closes
    if (isUp && vk < 256 && app.m_swallowKeyUp[vk]) {
        app.m_swallowKeyUp[vk] = false;
        PostMessageW(app.m_hwnd, WM_APP_FOREGROUND_PING, 0, 0);
        return 1;
    }
    if (isDown && vk==VK_RETURN && app.m_swallowKeyUp[VK_RETURN] && !app.m_inputOpen) return 1;

    if (!app.m_calibrating && !app.m_inputOpen && !app.m_hotkeyFallbackHook) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    if (!isDotaInputSafeForHook()) {
        if (app.m_calibrating) PostMessageW(app.m_hwnd, WM_APP_CALIB_CANCEL, 0, 0);
        if (app.m_inputOpen) PostMessageW(app.m_hwnd, WM_APP_INPUT_KEY, PickerCancel, app.m_inputSession);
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
            if (app.m_pickerEnter.press()) PostMessageW(app.m_hwnd, WM_APP_HOTKEY_DRAW, 0, 0);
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

        auto postKey=[&](WPARAM key) -> LRESULT {
            if (vk < 256) app.m_swallowKeyUp[vk] = true;
            PostMessageW(app.m_hwnd,WM_APP_INPUT_KEY,key,app.m_inputSession);
            return 1;
        };
        if (vk == VK_RETURN) {
            const bool previouslyDown=(GetAsyncKeyState(VK_RETURN)&0x8000)!=0;
            app.m_swallowKeyUp[VK_RETURN]=true;
            return app.m_pickerEnter.press(ctrlDown && shiftDown,previouslyDown) ? postKey(PickerConfirm) : 1;
        }
        if (vk==VK_ESCAPE) return postKey(PickerCancel);
        if (vk==VK_BACK) return postKey(ctrlDown ? PickerWordBackspace : PickerBackspace);
        if (ctrlDown && (vk=='U' || vk==VK_DELETE)) return postKey(PickerClear);
        if (vk>=VK_LEFT && vk<=VK_DOWN) return postKey(PickerLeft+(vk-VK_LEFT));
        if (vk==VK_SPACE) return postKey(L' ');

        // Translate virtual key (including VK_PACKET / zero-scancode remote input) using Dota's layout
        HWND fg = GetForegroundWindow();
        DWORD tid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
        HKL layout = GetKeyboardLayout(tid);
        const bool capsLockOn = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
        const wchar_t outCh = decodeSupportedKeyboardChar(
            vk, kb->scanCode, shiftDown, ctrlDown, altDown, capsLockOn, layout);

        if (outCh!=0) return postKey(static_cast<WPARAM>(outCh));

        // Swallow all printable, Unicode-packet, numeric, OEM, and navigation keys so typing never hits Dota
        const bool isTypingOrNav =
            vk == VK_PACKET ||
            (vk >= '0' && vk <= '9') ||
            (vk >= 'A' && vk <= 'Z') ||
            (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) ||
            (vk >= VK_OEM_1 && vk <= VK_OEM_8) ||
            vk == VK_OEM_102 || vk == VK_TAB ||
            vk == VK_HOME || vk == VK_END || vk == VK_PRIOR || vk == VK_NEXT ||
            vk == VK_INSERT || vk == VK_DELETE;
        if (isTypingOrNav) {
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

    case WM_APP_INPUT_KEY:
        if (!app.m_inputOpen || static_cast<uint32_t>(lParam)!=app.m_inputSession) return 0;
        if (wParam==PickerCancel) { app.closeInputDialog(false); return 0; }
        if (GetForegroundWindow()!=app.m_inputTarget) return 0;
        if (wParam==PickerConfirm) {
            const auto confirmation=app.m_inputOverlay.confirmFocus();
            if (confirmation!=InputConfirmation::None)
                app.closeInputDialog(true,confirmation==InputConfirmation::Emoji);
            return 0;
        }
        if (wParam>=PickerLeft && wParam<=PickerDown) {
            app.m_inputOverlay.moveFocus(static_cast<UINT>(VK_LEFT+wParam-PickerLeft));
            return 0;
        }
        if (wParam==PickerWordBackspace) {
            while (!app.m_inputText.empty() && app.m_inputText.back()==L' ') app.m_inputText.pop_back();
            while (!app.m_inputText.empty() && app.m_inputText.back()!=L' ') app.m_inputText.pop_back();
        } else if (wParam==PickerBackspace) {
            if (!app.m_inputText.empty()) app.m_inputText.pop_back();
        } else if (wParam==PickerClear) {
            app.m_inputText.clear();
        } else if (wParam>0 && wParam<0x10000) {
            if (app.m_inputText.size()<120) app.m_inputText.push_back(static_cast<wchar_t>(wParam));
        } else return 0;
        app.m_inputOverlay.updateText(app.m_inputText);
        return 0;

    case WM_APP_INPUT_POINTER:
        if (app.m_inputOpen && wParam!=NoAction && static_cast<uint32_t>(lParam)==app.m_inputSession &&
            GetForegroundWindow()==app.m_inputTarget) {
            const int action=static_cast<int>(wParam);
            if (action==ConfirmDraw) {
                app.closeInputDialog(true,true);
            } else if (app.m_inputOverlay.applyAction(action)) {
                const auto pins=app.m_inputOverlay.pins();
                if (saveEmojiPins(pins)) app.m_cfg.emojiPins=pins;
                else app.m_inputOverlay.revertPins(app.m_cfg.emojiPins);
            }
        }
        app.uninstallMouseHookIfIdle();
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
