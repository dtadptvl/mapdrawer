#include "lab_app.hpp"
#include "lab_pipeline.hpp"
#include "lab_report.hpp"

#include "config.hpp"
#include "dota_window.hpp"
#include "hook_input.hpp"

#include <objidl.h>
#include <gdiplus.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <sstream>

namespace fs = std::filesystem;

namespace lab {

namespace {

constexpr wchar_t kMainClassName[] = L"MapDrawerSamplingLabWindow";
constexpr wchar_t kCalibClassName[] = L"MapDrawerSamplingLabCalibOverlay";

constexpr UINT WM_APP_PROGRESS = WM_APP + 101;
constexpr UINT WM_APP_DONE = WM_APP + 102;
constexpr int kStartHotkey = 510;
constexpr UINT kDashboardTimer = 511;
enum DashboardId { CalibStatus = 201, Calibrate, TimerStatus, Validate, ConfirmLobby,
                   RunAll, Cancel, Advanced, RunStatus, Results, LatestReport, ImportReplay, ReportStatus };
constexpr UINT WM_APP_CANCEL_HOTKEY = WM_APP + 104;
constexpr UINT WM_APP_CALIB_DONE = WM_APP + 105;

// Control IDs
enum CtrlId : int {
    IDC_BTN_CALIBRATE = 1001,
    IDC_BTN_CLEAR_CALIB,
    IDC_LBL_CALIB_STATUS,
    IDC_CBO_EXPERIMENT,
    IDC_CBO_ORIENTATION,
    IDC_CHK_REVERSE,
    IDC_CHK_STAGGER,
    IDC_EDT_STROKE_LEN,
    IDC_CBO_SPACING_MODE,
    IDC_EDT_VELOCITY,
    IDC_EDT_INTERVAL,
    IDC_EDT_DISP,
    IDC_CHK_EMIT_DUP,
    IDC_CBO_EXPB_MODE,
    IDC_CBO_ZIG_SHAPE,
    IDC_EDT_ZIG_SPACING,
    IDC_EDT_ZIG_AMP,
    IDC_EDT_ZIG_VTX_IV,
    IDC_EDT_ZIG_VTX_DWELL,
    IDC_EDT_ZIG_CYCLES,
    IDC_CBO_ENDPOINT_MODE,
    IDC_EDT_END_DWELL,
    IDC_EDT_LANDING_PX,
    IDC_EDT_RETRACE_PX,
    IDC_EDT_CTRL_DOWN,
    IDC_EDT_LMB_DOWN,
    IDC_EDT_INIT_MOVE,
    IDC_EDT_FINAL_LMB_UP,
    IDC_EDT_LMB_CTRL_UP,
    IDC_EDT_PENUP_MOVE,
    IDC_EDT_STROKE_GAP,
    IDC_EDT_PARALLEL_CNT,
    IDC_CHK_HOLD_CTRL,
    IDC_EDT_SUSTAINED_CNT,
    IDC_EDT_SUSTAINED_REST,
    IDC_EDT_REPS,
    IDC_EDT_TRIAL_PAUSE,
    IDC_EDT_SEED,
    IDC_CHK_RAND_ORDER,
    IDC_CHK_RAND_PHASE,
    IDC_EDT_MAX_PHASE,
    IDC_CBO_SWEEP_PARAM,
    IDC_EDT_SWEEP_VALUES,
    IDC_EDT_FPS,
    IDC_CBO_LOBBY,
    IDC_EDT_LATENCY,
    IDC_CBO_WIN_MODE,
    IDC_CBO_TRANSPORT,
    IDC_CBO_OBSERVER,
    IDC_EDT_ENV_NOTES,
    IDC_EDT_OUTPUT_DIR,
    IDC_BTN_BROWSE_OUT,
    IDC_BTN_OPEN_OUT,
    IDC_BTN_VALIDATE_QPC,
    IDC_BTN_QUICK_START,
    IDC_BTN_DRY_RUN,
    IDC_BTN_RUN_LIVE,
    IDC_BTN_CANCEL,
    IDC_PREVIEW_CANVAS,
    IDC_LBL_SUMMARY,
    IDC_EDT_LOG
};

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring fmtDoubleW(double v, int prec = 2) {
    std::wostringstream ss;
    ss << std::fixed << std::setprecision(prec) << v;
    std::wstring s = ss.str();
    if (s.find(L'.') != std::wstring::npos) {
        while (!s.empty() && s.back() == L'0') s.pop_back();
        if (!s.empty() && s.back() == L'.') s.pop_back();
    }
    return s;
}

double readEditDouble(HWND parent, int id, double fallback) {
    wchar_t buf[128]{};
    GetDlgItemTextW(parent, id, buf, 128);
    if (buf[0] == L'\0') return fallback;
    wchar_t* end = nullptr;
    double v = std::wcstod(buf, &end);
    return (end != buf && *end == L'\0' && std::isfinite(v) && std::abs(v) <= 1e6) ? v : fallback;
}

int readEditInt(HWND parent, int id, int fallback) {
    return static_cast<int>(std::llround(readEditDouble(parent, id, static_cast<double>(fallback))));
}

uint64_t readEditUint64(HWND parent, int id, uint64_t fallback) {
    wchar_t buf[128]{};
    GetDlgItemTextW(parent, id, buf, 128);
    if (buf[0] == L'\0') return fallback;
    wchar_t* end = nullptr;
    unsigned long long v = std::wcstoull(buf, &end, 10);
    return (end != buf) ? static_cast<uint64_t>(v) : fallback;
}

std::wstring readEditText(HWND parent, int id) {
    wchar_t buf[1024]{};
    GetDlgItemTextW(parent, id, buf, 1024);
    return buf;
}

void setEditText(HWND parent, int id, const std::wstring& txt) {
    SetDlgItemTextW(parent, id, txt.c_str());
}

void addComboItem(HWND combo, const wchar_t* text) {
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text));
}

int getComboSel(HWND parent, int id, int fallback = 0) {
    LRESULT idx = SendDlgItemMessageW(parent, id, CB_GETCURSEL, 0, 0);
    return (idx == CB_ERR) ? fallback : static_cast<int>(idx);
}

void setComboSel(HWND parent, int id, int idx) {
    SendDlgItemMessageW(parent, id, CB_SETCURSEL, static_cast<WPARAM>(idx), 0);
}

bool getChecked(HWND parent, int id) {
    return SendDlgItemMessageW(parent, id, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

void setChecked(HWND parent, int id, bool on) {
    SendDlgItemMessageW(parent, id, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
}

std::string makeRunIdUtc(std::string& outStartedUtc) {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm gmt{};
    gmtime_s(&gmt, &tt);
    char idBuf[64]{};
    std::snprintf(idBuf, sizeof(idBuf), "lab_%04d%02d%02d_%02d%02d%02d",
                  gmt.tm_year + 1900, gmt.tm_mon + 1, gmt.tm_mday,
                  gmt.tm_hour, gmt.tm_min, gmt.tm_sec);
    char isoBuf[64]{};
    std::snprintf(isoBuf, sizeof(isoBuf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  gmt.tm_year + 1900, gmt.tm_mon + 1, gmt.tm_mday,
                  gmt.tm_hour, gmt.tm_min, gmt.tm_sec);
    outStartedUtc = isoBuf;
    return idBuf;
}

} // namespace

LabApplication& LabApplication::instance() {
    static LabApplication app;
    return app;
}

LabApplication::~LabApplication() {
    m_cancelFlag.store(true);
    if (m_worker.joinable()) {
        m_worker.join();
    }
    if (m_focusHook) UnhookWinEvent(m_focusHook);
    if (m_keyHook) UnhookWindowsHookEx(m_keyHook);
    if (m_mouseHook) UnhookWindowsHookEx(m_mouseHook);
    if (m_calibOverlay) DestroyWindow(m_calibOverlay);
    if (m_font) DeleteObject(m_font);
    if (m_boldFont) DeleteObject(m_boldFont);
}

int LabApplication::run(HINSTANCE hInstance) {
    m_hInst = hInstance;
    m_settings = loadLabSettings();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &LabApplication::mainWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kMainClassName;
    if (!RegisterClassExW(&wc)) {
        return 1;
    }

    WNDCLASSEXW oc{};
    oc.cbSize = sizeof(oc);
    oc.lpfnWndProc = &LabApplication::calibOverlayWndProc;
    oc.hInstance = hInstance;
    oc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    oc.lpszClassName = kCalibClassName;
    RegisterClassExW(&oc);

    m_font = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                         DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    m_boldFont = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    m_hwnd = CreateWindowExW(
        0,
        kMainClassName,
         L"MapDrawer Sampling Lab 0.3.1 - Advanced Mode",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT,
        1040, 790,
        nullptr, nullptr, hInstance, this);
    if (!m_hwnd) {
        return 1;
    }

    m_calibOverlay = CreateWindowExW(
        WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        kCalibClassName, L"", WS_POPUP,
        0, 0, 100, 100, nullptr, nullptr, hInstance, this);

    m_keyHook = SetWindowsHookExW(WH_KEYBOARD_LL, &LabApplication::lowLevelKeyProc, hInstance, 0);
    m_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, &LabApplication::lowLevelMouseProc, hInstance, 0);

    m_dashboard = CreateDialogParamW(hInstance, MAKEINTRESOURCEW(200), nullptr, dashboardProc, 0);
    if (!m_dashboard) return 1;
    m_focusHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, foregroundChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    if (!m_focusHook || !m_keyHook || !m_mouseHook) {
        SetDlgItemTextW(m_dashboard, RunStatus, L"Windows input/focus monitoring unavailable. Live runs disabled.");
    }
    SetTimer(m_dashboard, kDashboardTimer, 250, nullptr);
    ShowWindow(m_dashboard, SW_SHOW);
    refreshControls();
    updateCalibrationStatusLabel();
    refreshReport();
    SendMessageW(m_dashboard, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(LoadIconW(hInstance, MAKEINTRESOURCEW(101))));

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (IsWindowVisible(m_dashboard) && IsDialogMessageW(m_dashboard, &msg)) continue;
        if (IsWindowVisible(m_hwnd) && IsDialogMessageW(m_hwnd, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK LabApplication::lowLevelKeyProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && lParam) {
        const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        auto& app = LabApplication::instance();
        if (md::shouldProcessKeyboardHookEvent(*kb)) {
            if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
                if ((kb->vkCode == VK_ESCAPE || kb->vkCode == VK_F10) &&
                    (app.m_calibrating || app.m_live || app.m_armUntil)) {
                    app.m_cancelFlag.store(true, std::memory_order_release);
                    PostMessageW(app.m_hwnd, WM_APP_CANCEL_HOTKEY, 0, 0);
                    return 1;
                }
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK LabApplication::lowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && lParam) {
        const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        auto& app = LabApplication::instance();
        if (app.m_calibrating.load(std::memory_order_acquire) && !app.m_cancelFlag.load() &&
            GetForegroundWindow() == app.m_target && md::shouldProcessMouseHookEvent(*ms)) {
            if (wParam == WM_LBUTTONDOWN) {
                app.m_calibDragging = true;
                app.m_calibStart = ms->pt;
                app.m_calibCur = ms->pt;
                app.renderCalibrationOverlay();
                return 1;
            }
            if (wParam == WM_MOUSEMOVE && app.m_calibDragging) {
                app.m_calibCur = ms->pt;
                app.renderCalibrationOverlay();
            }
            if (wParam == WM_LBUTTONUP && app.m_calibDragging) {
                app.m_calibCur = ms->pt;
                app.m_calibDragging = false;
                app.finishCalibration(true);
                return 1;
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK LabApplication::calibOverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void LabApplication::createControls(HWND hwnd) {
    auto makeLbl = [&](int x, int y, int w, int h, const wchar_t* text, int id = 0) -> HWND {
        HWND c = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE,
                                 x, y, w, h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_hInst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
        return c;
    };
    auto makeGrp = [&](int x, int y, int w, int h, const wchar_t* title) -> HWND {
        HWND c = CreateWindowExW(0, L"BUTTON", title, WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                                 x, y, w, h, hwnd, nullptr, m_hInst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(m_boldFont), TRUE);
        return c;
    };
    auto makeEdt = [&](int x, int y, int w, int h, int id, DWORD extra = 0) -> HWND {
        HWND c = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | extra,
                                 x, y, w, h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_hInst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
        return c;
    };
    auto makeCbo = [&](int x, int y, int w, int h, int id) -> HWND {
        HWND c = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                                 x, y, w, h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_hInst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
        return c;
    };
    auto makeBtn = [&](int x, int y, int w, int h, const wchar_t* text, int id) -> HWND {
        HWND c = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                 x, y, w, h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_hInst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
        return c;
    };
    auto makeChk = [&](int x, int y, int w, int h, const wchar_t* text, int id) -> HWND {
        HWND c = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                 x, y, w, h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_hInst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
        return c;
    };

    // --- Column 1 (Controls, x=12..640) ---
    makeGrp(12, 8, 630, 56, L"Minimap Calibration (Read-only fallback from MapDrawer config.ini; saved separately)");
    makeBtn(24, 28, 125, 26, L"Calibrate in Dota 2", IDC_BTN_CALIBRATE);
    makeBtn(155, 28, 70, 26, L"Clear", IDC_BTN_CLEAR_CALIB);
    makeLbl(234, 32, 398, 22, L"Status: Not calibrated", IDC_LBL_CALIB_STATUS);

    makeGrp(12, 70, 630, 122, L"Experiment Selection & Base Schedule (Raw deterministic, no hidden envelopes)");
    makeLbl(24, 92, 76, 20, L"Experiment:");
    HWND cboExp = makeCbo(102, 89, 250, 240, IDC_CBO_EXPERIMENT);
    addComboItem(cboExp, L"Exp A: Constant Velocity Line");
    addComboItem(cboExp, L"Exp B: Time vs Distance Sweep");
    addComboItem(cboExp, L"Exp C: Zigzag Frequency Sweep");
    addComboItem(cboExp, L"Exp D: Endpoint Registration");
    addComboItem(cboExp, L"Exp E: Stroke Init & Termination");
    addComboItem(cboExp, L"Exp F: Sustained Drawing Behavior");
    addComboItem(cboExp, L"Exp G: Environment Benchmark");
    addComboItem(cboExp, L"Quick-Start Research Matrix (~45s)");
    addComboItem(cboExp, L"Full Empirical Matrix (20x Reps)");
    addComboItem(cboExp, L"Comprehensive Suite (v0.2)");
    addComboItem(cboExp, L"Sampling Interval Identification (534 trials)");
    addComboItem(cboExp, L"Sampling Evidence Check (40 trials)");

    makeLbl(364, 92, 68, 20, L"Orientation:");
    HWND cboOri = makeCbo(432, 89, 108, 160, IDC_CBO_ORIENTATION);
    addComboItem(cboOri, L"Horizontal");
    addComboItem(cboOri, L"Vertical");
    addComboItem(cboOri, L"Diag Down-Right");
    addComboItem(cboOri, L"Diag Up-Right");
    makeChk(548, 91, 82, 20, L"Reverse", IDC_CHK_REVERSE);

    makeLbl(24, 122, 84, 20, L"Spacing Mode:");
    HWND cboSpc = makeCbo(108, 119, 152, 120, IDC_CBO_SPACING_MODE);
    addComboItem(cboSpc, L"Vel + Interval");
    addComboItem(cboSpc, L"Disp + Interval");
    addComboItem(cboSpc, L"Vel + Disp");
    makeLbl(270, 122, 58, 20, L"Len (px):");
    makeEdt(328, 119, 52, 22, IDC_EDT_STROKE_LEN);
    makeLbl(388, 122, 60, 20, L"Vel (px/s):");
    makeEdt(450, 119, 56, 22, IDC_EDT_VELOCITY);
    makeLbl(514, 122, 64, 20, L"Intvl (ms):");
    makeEdt(578, 119, 52, 22, IDC_EDT_INTERVAL);

    makeLbl(24, 152, 62, 20, L"Disp (px):");
    makeEdt(88, 149, 50, 22, IDC_EDT_DISP);
    makeChk(150, 151, 140, 20, L"Emit Duplicate Coords", IDC_CHK_EMIT_DUP);
    makeChk(300, 151, 160, 20, L"Stagger Lanes Across Trials", IDC_CHK_STAGGER);

    makeGrp(12, 198, 630, 128, L"Exp B / C (Zigzag) / D (Endpoint) Geometry & Mode");
    makeLbl(24, 222, 74, 20, L"Exp B Mode:");
    HWND cboB = makeCbo(100, 219, 165, 100, IDC_CBO_EXPB_MODE);
    addComboItem(cboB, L"Const Vel, Vary Interval");
    addComboItem(cboB, L"Const Disp, Vary Interval");
    makeLbl(276, 222, 66, 20, L"Zig Shape:");
    HWND cboZ = makeCbo(344, 219, 96, 100, IDC_CBO_ZIG_SHAPE);
    addComboItem(cboZ, L"Triangular");
    addComboItem(cboZ, L"Sawtooth");
    makeLbl(450, 222, 50, 20, L"Cycles:");
    makeEdt(504, 219, 40, 22, IDC_EDT_ZIG_CYCLES);

    makeLbl(24, 250, 62, 20, L"Zig Spc:");
    makeEdt(86, 247, 46, 22, IDC_EDT_ZIG_SPACING);
    makeLbl(140, 250, 56, 20, L"Zig Amp:");
    makeEdt(196, 247, 46, 22, IDC_EDT_ZIG_AMP);
    makeLbl(250, 250, 68, 20, L"Vtx Int (ms):");
    makeEdt(322, 247, 48, 22, IDC_EDT_ZIG_VTX_IV);
    makeLbl(380, 250, 74, 20, L"Vtx Dwell:");
    makeEdt(456, 247, 48, 22, IDC_EDT_ZIG_VTX_DWELL);

    makeLbl(24, 282, 74, 20, L"End Mode:");
    HWND cboEnd = makeCbo(100, 279, 175, 180, IDC_CBO_ENDPOINT_MODE);
    addComboItem(cboEnd, L"Immediate Release");
    addComboItem(cboEnd, L"Stationary Dwell");
    addComboItem(cboEnd, L"Landing Zone");
    addComboItem(cboEnd, L"Retrace");
    addComboItem(cboEnd, L"Retrace (Matched Dur)");
    addComboItem(cboEnd, L"Repeat Identical Coords");
    makeLbl(284, 282, 68, 20, L"End Dwell:");
    makeEdt(352, 279, 46, 22, IDC_EDT_END_DWELL);
    makeLbl(406, 282, 60, 20, L"Land (px):");
    makeEdt(468, 279, 46, 22, IDC_EDT_LANDING_PX);
    makeLbl(522, 282, 60, 20, L"Retr (px):");
    makeEdt(584, 279, 46, 22, IDC_EDT_RETRACE_PX);

    makeGrp(12, 332, 630, 108, L"Exp E (Stroke Transitions ms) & Exp F (Sustained Drawing)");
    makeLbl(24, 354, 60, 20, L"CtrlDown:");
    makeEdt(84, 351, 44, 22, IDC_EDT_CTRL_DOWN);
    makeLbl(134, 354, 62, 20, L"LMBDown:");
    makeEdt(196, 351, 44, 22, IDC_EDT_LMB_DOWN);
    makeLbl(246, 354, 58, 20, L"InitMove:");
    makeEdt(304, 351, 44, 22, IDC_EDT_INIT_MOVE);
    makeLbl(354, 354, 70, 20, L"End->LmbUp:");
    makeEdt(426, 351, 44, 22, IDC_EDT_FINAL_LMB_UP);
    makeLbl(478, 354, 68, 20, L"Lmb->CtrlUp:");
    makeEdt(550, 351, 44, 22, IDC_EDT_LMB_CTRL_UP);

    makeLbl(24, 382, 64, 20, L"PenUpMv:");
    makeEdt(90, 379, 44, 22, IDC_EDT_PENUP_MOVE);
    makeLbl(142, 382, 66, 20, L"StrokeGap:");
    makeEdt(210, 379, 46, 22, IDC_EDT_STROKE_GAP);
    makeLbl(264, 382, 54, 20, L"Parallel:");
    makeEdt(318, 379, 36, 22, IDC_EDT_PARALLEL_CNT);
    makeChk(362, 381, 134, 20, L"Hold Ctrl Throughout", IDC_CHK_HOLD_CTRL);

    makeLbl(24, 410, 74, 20, L"Sustained N:");
    makeEdt(100, 407, 46, 22, IDC_EDT_SUSTAINED_CNT);
    makeLbl(156, 410, 74, 20, L"Rest (ms):");
    makeEdt(232, 407, 52, 22, IDC_EDT_SUSTAINED_REST);

    makeGrp(12, 446, 630, 96, L"Batch, Randomization & Single-Variable Parameter Sweep");
    makeLbl(24, 468, 40, 20, L"Reps:");
    makeEdt(64, 465, 42, 22, IDC_EDT_REPS);
    makeLbl(114, 468, 64, 20, L"Pause (ms):");
    makeEdt(180, 465, 48, 22, IDC_EDT_TRIAL_PAUSE);
    makeLbl(236, 468, 40, 20, L"Seed:");
    makeEdt(276, 465, 86, 22, IDC_EDT_SEED);
    makeChk(370, 467, 92, 20, L"Rand Order", IDC_CHK_RAND_ORDER);
    makeChk(464, 467, 86, 20, L"Rand Phase", IDC_CHK_RAND_PHASE);
    makeEdt(552, 465, 46, 22, IDC_EDT_MAX_PHASE);
    makeLbl(602, 468, 32, 20, L"ms");

    makeLbl(24, 502, 74, 20, L"Sweep Var:");
    HWND cboSw = makeCbo(100, 499, 175, 240, IDC_CBO_SWEEP_PARAM);
    addComboItem(cboSw, L"(None - single condition)");
    addComboItem(cboSw, L"Velocity (px/s)");
    addComboItem(cboSw, L"Event Interval (ms)");
    addComboItem(cboSw, L"Event Disp (px)");
    addComboItem(cboSw, L"Zigzag Vtx Interval (ms)");
    addComboItem(cboSw, L"Endpoint Dwell (ms)");
    addComboItem(cboSw, L"Landing Zone (px)");
    addComboItem(cboSw, L"Retrace Dist (px)");
    addComboItem(cboSw, L"Ctrl Down Settle (ms)");
    addComboItem(cboSw, L"LMB Down Settle (ms)");
    addComboItem(cboSw, L"Initial Move Delay (ms)");
    addComboItem(cboSw, L"Final Move -> LMB Up (ms)");
    addComboItem(cboSw, L"LMB Up -> Ctrl Up (ms)");
    addComboItem(cboSw, L"Pen-Up Move Delay (ms)");
    addComboItem(cboSw, L"Inter-Stroke Gap (ms)");
    addComboItem(cboSw, L"Sustained Stroke Count");
    makeLbl(284, 502, 54, 20, L"Values:");
    makeEdt(340, 499, 290, 22, IDC_EDT_SWEEP_VALUES);

    makeGrp(12, 548, 630, 96, L"Experiment G Environment Metadata");
    makeLbl(24, 570, 34, 20, L"FPS:");
    makeEdt(60, 567, 46, 22, IDC_EDT_FPS);
    makeLbl(114, 570, 48, 20, L"Lobby:");
    HWND cboLob = makeCbo(164, 567, 130, 80, IDC_CBO_LOBBY);
    addComboItem(cboLob, L"Local Host");
    addComboItem(cboLob, L"Hosted Private Lobby");
    makeLbl(304, 570, 56, 20, L"Ping(ms):");
    makeEdt(362, 567, 46, 22, IDC_EDT_LATENCY);
    makeLbl(416, 570, 54, 20, L"Window:");
    HWND cboWin = makeCbo(472, 567, 158, 100, IDC_CBO_WIN_MODE);
    addComboItem(cboWin, L"Borderless");
    addComboItem(cboWin, L"Fullscreen");
    addComboItem(cboWin, L"Windowed");

    makeLbl(24, 602, 64, 20, L"Transport:");
    HWND cboTr = makeCbo(90, 599, 92, 100, IDC_CBO_TRANSPORT);
    addComboItem(cboTr, L"Local");
    addComboItem(cboTr, L"Parsec");
    addComboItem(cboTr, L"DeskIn");
    makeLbl(192, 602, 64, 20, L"Observer:");
    HWND cboObs = makeCbo(256, 599, 136, 100, IDC_CBO_OBSERVER);
    addComboItem(cboObs, L"Drawer");
    addComboItem(cboObs, L"Teammate Observer");
    addComboItem(cboObs, L"Replay SourceTV");
    makeLbl(400, 602, 42, 20, L"Notes:");
    makeEdt(444, 599, 186, 22, IDC_EDT_ENV_NOTES);

    makeGrp(12, 650, 630, 96, L"Output Directory & Execution Controls (Global Start: Ctrl+Alt+F9 | Stop: Esc / F10)");
    makeLbl(24, 672, 64, 20, L"Output Dir:");
    makeEdt(90, 669, 398, 22, IDC_EDT_OUTPUT_DIR);
    makeBtn(494, 668, 66, 24, L"Browse...", IDC_BTN_BROWSE_OUT);
    makeBtn(564, 668, 66, 24, L"Open", IDC_BTN_OPEN_OUT);

    makeBtn(24, 704, 120, 28, L"Validate QPC Timer", IDC_BTN_VALIDATE_QPC);
    makeBtn(150, 704, 130, 28, L"Quick-Start (~45s)", IDC_BTN_QUICK_START);
    makeBtn(286, 704, 110, 28, L"Dry-Run Logs", IDC_BTN_DRY_RUN);
    makeBtn(402, 704, 120, 28, L"Back", IDC_BTN_RUN_LIVE);
    makeBtn(528, 704, 102, 28, L"Cancel / Stop", IDC_BTN_CANCEL);
    EnableWindow(GetDlgItem(hwnd, IDC_BTN_CANCEL), FALSE);

    // --- Column 2 (Preview & Log, x=654..1020) ---
    makeGrp(654, 8, 366, 372, L"Pattern Preview (Intended Geometry Only)");
    CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                    666, 30, 342, 340, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PREVIEW_CANVAS)),
                    m_hInst, nullptr);

    makeGrp(654, 386, 366, 94, L"Planned Batch Summary");
    makeLbl(666, 406, 342, 66, L"Ready.", IDC_LBL_SUMMARY);

    makeGrp(654, 486, 366, 260, L"Session Log & Export Paths");
    HWND edtLog = makeEdt(666, 506, 342, 230, IDC_EDT_LOG,
                          ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL);
    (void)edtLog;
}

void LabApplication::populateUiFromSettings() {
    m_suppressUiEvents = true;
    const auto& e = m_settings.exp;
    setComboSel(m_hwnd, IDC_CBO_EXPERIMENT, static_cast<int>(e.experiment));
    setComboSel(m_hwnd, IDC_CBO_ORIENTATION, static_cast<int>(e.orientation));
    setChecked(m_hwnd, IDC_CHK_REVERSE, e.reverseDirection);
    setChecked(m_hwnd, IDC_CHK_STAGGER, e.staggerLanesAcrossTrials);
    setComboSel(m_hwnd, IDC_CBO_SPACING_MODE, static_cast<int>(e.spacingMode));
    setEditText(m_hwnd, IDC_EDT_STROKE_LEN, fmtDoubleW(e.strokeLengthPx, 1));
    setEditText(m_hwnd, IDC_EDT_VELOCITY, fmtDoubleW(e.velocityPxPerSec, 1));
    setEditText(m_hwnd, IDC_EDT_INTERVAL, fmtDoubleW(e.eventIntervalMs, 2));
    setEditText(m_hwnd, IDC_EDT_DISP, fmtDoubleW(e.eventDisplacementPx, 2));
    setChecked(m_hwnd, IDC_CHK_EMIT_DUP, e.emitDuplicateCoords);

    setComboSel(m_hwnd, IDC_CBO_EXPB_MODE, static_cast<int>(e.expBMode));
    setComboSel(m_hwnd, IDC_CBO_ZIG_SHAPE, static_cast<int>(e.zigzagShape));
    setEditText(m_hwnd, IDC_EDT_ZIG_CYCLES, std::to_wstring(e.zigzagCycles));
    setEditText(m_hwnd, IDC_EDT_ZIG_SPACING, fmtDoubleW(e.zigzagSpacingPx, 1));
    setEditText(m_hwnd, IDC_EDT_ZIG_AMP, fmtDoubleW(e.zigzagAmplitudePx, 1));
    setEditText(m_hwnd, IDC_EDT_ZIG_VTX_IV, fmtDoubleW(e.zigzagVertexIntervalMs, 2));
    setEditText(m_hwnd, IDC_EDT_ZIG_VTX_DWELL, fmtDoubleW(e.vertexDwellMs, 1));

    setComboSel(m_hwnd, IDC_CBO_ENDPOINT_MODE, static_cast<int>(e.endpointMode));
    setEditText(m_hwnd, IDC_EDT_END_DWELL, fmtDoubleW(e.endpointDwellMs, 1));
    setEditText(m_hwnd, IDC_EDT_LANDING_PX, fmtDoubleW(e.landingZonePx, 1));
    setEditText(m_hwnd, IDC_EDT_RETRACE_PX, fmtDoubleW(e.retraceDistPx, 1));

    setEditText(m_hwnd, IDC_EDT_CTRL_DOWN, fmtDoubleW(e.ctrlDownSettleMs, 1));
    setEditText(m_hwnd, IDC_EDT_LMB_DOWN, fmtDoubleW(e.lmbDownSettleMs, 1));
    setEditText(m_hwnd, IDC_EDT_INIT_MOVE, fmtDoubleW(e.initialMoveDelayMs, 1));
    setEditText(m_hwnd, IDC_EDT_FINAL_LMB_UP, fmtDoubleW(e.finalMoveToLmbUpMs, 1));
    setEditText(m_hwnd, IDC_EDT_LMB_CTRL_UP, fmtDoubleW(e.lmbUpToCtrlUpMs, 1));
    setEditText(m_hwnd, IDC_EDT_PENUP_MOVE, fmtDoubleW(e.penUpMoveDelayMs, 1));
    setEditText(m_hwnd, IDC_EDT_STROKE_GAP, fmtDoubleW(e.interStrokeGapMs, 1));
    setEditText(m_hwnd, IDC_EDT_PARALLEL_CNT, std::to_wstring(e.parallelStrokeCount));
    setChecked(m_hwnd, IDC_CHK_HOLD_CTRL, e.holdCtrlThroughout);
    setEditText(m_hwnd, IDC_EDT_SUSTAINED_CNT, std::to_wstring(e.sustainedStrokeCount));
    setEditText(m_hwnd, IDC_EDT_SUSTAINED_REST, fmtDoubleW(e.sustainedRestMs, 1));

    setEditText(m_hwnd, IDC_EDT_REPS, std::to_wstring(e.repetitions));
    setEditText(m_hwnd, IDC_EDT_TRIAL_PAUSE, std::to_wstring(e.interTrialPauseMs));
    setEditText(m_hwnd, IDC_EDT_SEED, std::to_wstring(e.seed));
    setChecked(m_hwnd, IDC_CHK_RAND_ORDER, e.randomizeOrder);
    setChecked(m_hwnd, IDC_CHK_RAND_PHASE, e.randomizePhaseOffset);
    setEditText(m_hwnd, IDC_EDT_MAX_PHASE, fmtDoubleW(e.maxPhaseOffsetMs, 2));
    setComboSel(m_hwnd, IDC_CBO_SWEEP_PARAM, static_cast<int>(e.sweepParam));
    {
        std::wstring swTxt;
        const auto vals = e.customSweepValues.empty() ? defaultSweepValues(e.experiment, e.sweepParam) : e.customSweepValues;
        for (size_t i = 0; i < vals.size(); ++i) {
            if (i > 0) swTxt += L", ";
            swTxt += fmtDoubleW(vals[i], 2);
        }
        setEditText(m_hwnd, IDC_EDT_SWEEP_VALUES, swTxt);
    }

    setEditText(m_hwnd, IDC_EDT_FPS, std::to_wstring(m_settings.env.targetFps));
    setComboSel(m_hwnd, IDC_CBO_LOBBY, static_cast<int>(m_settings.env.lobbyType));
    setEditText(m_hwnd, IDC_EDT_LATENCY, std::to_wstring(m_settings.env.networkLatencyMs));
    setComboSel(m_hwnd, IDC_CBO_WIN_MODE, static_cast<int>(m_settings.env.windowMode));
    setComboSel(m_hwnd, IDC_CBO_TRANSPORT, static_cast<int>(m_settings.env.inputTransport));
    setComboSel(m_hwnd, IDC_CBO_OBSERVER, static_cast<int>(m_settings.env.observerPerspective));
    setEditText(m_hwnd, IDC_EDT_ENV_NOTES, utf8ToWide(m_settings.env.notes));
    setEditText(m_hwnd, IDC_EDT_OUTPUT_DIR, e.outputDir);
    m_suppressUiEvents = false;
}

void LabApplication::readSettingsFromUi() {
    auto& e = m_settings.exp;
    e.experiment = static_cast<ExperimentId>(getComboSel(m_hwnd, IDC_CBO_EXPERIMENT));
    e.orientation = static_cast<Orientation>(getComboSel(m_hwnd, IDC_CBO_ORIENTATION));
    e.reverseDirection = getChecked(m_hwnd, IDC_CHK_REVERSE);
    e.staggerLanesAcrossTrials = getChecked(m_hwnd, IDC_CHK_STAGGER);
    e.spacingMode = static_cast<ScheduleSpacingMode>(getComboSel(m_hwnd, IDC_CBO_SPACING_MODE));
    e.strokeLengthPx = readEditDouble(m_hwnd, IDC_EDT_STROKE_LEN, e.strokeLengthPx);
    e.velocityPxPerSec = readEditDouble(m_hwnd, IDC_EDT_VELOCITY, e.velocityPxPerSec);
    e.eventIntervalMs = readEditDouble(m_hwnd, IDC_EDT_INTERVAL, e.eventIntervalMs);
    e.eventDisplacementPx = readEditDouble(m_hwnd, IDC_EDT_DISP, e.eventDisplacementPx);
    e.emitDuplicateCoords = getChecked(m_hwnd, IDC_CHK_EMIT_DUP);

    e.expBMode = static_cast<ExpBSubMode>(getComboSel(m_hwnd, IDC_CBO_EXPB_MODE));
    e.zigzagShape = static_cast<ZigzagWaveShape>(getComboSel(m_hwnd, IDC_CBO_ZIG_SHAPE));
    e.zigzagCycles = std::max(1, readEditInt(m_hwnd, IDC_EDT_ZIG_CYCLES, e.zigzagCycles));
    e.zigzagSpacingPx = readEditDouble(m_hwnd, IDC_EDT_ZIG_SPACING, e.zigzagSpacingPx);
    e.zigzagAmplitudePx = readEditDouble(m_hwnd, IDC_EDT_ZIG_AMP, e.zigzagAmplitudePx);
    e.zigzagVertexIntervalMs = readEditDouble(m_hwnd, IDC_EDT_ZIG_VTX_IV, e.zigzagVertexIntervalMs);
    e.vertexDwellMs = readEditDouble(m_hwnd, IDC_EDT_ZIG_VTX_DWELL, e.vertexDwellMs);

    e.endpointMode = static_cast<EndpointMode>(getComboSel(m_hwnd, IDC_CBO_ENDPOINT_MODE));
    e.endpointDwellMs = readEditDouble(m_hwnd, IDC_EDT_END_DWELL, e.endpointDwellMs);
    e.landingZonePx = readEditDouble(m_hwnd, IDC_EDT_LANDING_PX, e.landingZonePx);
    e.retraceDistPx = readEditDouble(m_hwnd, IDC_EDT_RETRACE_PX, e.retraceDistPx);

    e.ctrlDownSettleMs = readEditDouble(m_hwnd, IDC_EDT_CTRL_DOWN, e.ctrlDownSettleMs);
    e.lmbDownSettleMs = readEditDouble(m_hwnd, IDC_EDT_LMB_DOWN, e.lmbDownSettleMs);
    e.initialMoveDelayMs = readEditDouble(m_hwnd, IDC_EDT_INIT_MOVE, e.initialMoveDelayMs);
    e.finalMoveToLmbUpMs = readEditDouble(m_hwnd, IDC_EDT_FINAL_LMB_UP, e.finalMoveToLmbUpMs);
    e.lmbUpToCtrlUpMs = readEditDouble(m_hwnd, IDC_EDT_LMB_CTRL_UP, e.lmbUpToCtrlUpMs);
    e.penUpMoveDelayMs = readEditDouble(m_hwnd, IDC_EDT_PENUP_MOVE, e.penUpMoveDelayMs);
    e.interStrokeGapMs = readEditDouble(m_hwnd, IDC_EDT_STROKE_GAP, e.interStrokeGapMs);
    e.parallelStrokeCount = std::max(2, readEditInt(m_hwnd, IDC_EDT_PARALLEL_CNT, e.parallelStrokeCount));
    e.holdCtrlThroughout = getChecked(m_hwnd, IDC_CHK_HOLD_CTRL);
    e.sustainedStrokeCount = std::max(2, readEditInt(m_hwnd, IDC_EDT_SUSTAINED_CNT, e.sustainedStrokeCount));
    e.sustainedRestMs = readEditDouble(m_hwnd, IDC_EDT_SUSTAINED_REST, e.sustainedRestMs);

    e.repetitions = std::clamp(readEditInt(m_hwnd, IDC_EDT_REPS, e.repetitions), 1, 100);
    e.interTrialPauseMs = std::max(0, readEditInt(m_hwnd, IDC_EDT_TRIAL_PAUSE, e.interTrialPauseMs));
    e.seed = readEditUint64(m_hwnd, IDC_EDT_SEED, e.seed);
    e.randomizeOrder = getChecked(m_hwnd, IDC_CHK_RAND_ORDER);
    e.randomizePhaseOffset = getChecked(m_hwnd, IDC_CHK_RAND_PHASE);
    e.maxPhaseOffsetMs = std::max(0.0, readEditDouble(m_hwnd, IDC_EDT_MAX_PHASE, e.maxPhaseOffsetMs));
    e.sweepParam = static_cast<SweepParameter>(getComboSel(m_hwnd, IDC_CBO_SWEEP_PARAM));
    e.customSweepValues = parseSweepValueList(readEditText(m_hwnd, IDC_EDT_SWEEP_VALUES));

    e.outputDir = readEditText(m_hwnd, IDC_EDT_OUTPUT_DIR);
    if (e.outputDir.empty()) {
        e.outputDir = getDefaultOutputDir();
    }

    m_settings.env.targetFps = std::max(1, readEditInt(m_hwnd, IDC_EDT_FPS, m_settings.env.targetFps));
    m_settings.env.lobbyType = static_cast<LobbyType>(getComboSel(m_hwnd, IDC_CBO_LOBBY));
    m_settings.env.networkLatencyMs = std::max(0, readEditInt(m_hwnd, IDC_EDT_LATENCY, m_settings.env.networkLatencyMs));
    m_settings.env.windowMode = static_cast<WindowMode>(getComboSel(m_hwnd, IDC_CBO_WIN_MODE));
    m_settings.env.inputTransport = static_cast<InputTransport>(getComboSel(m_hwnd, IDC_CBO_TRANSPORT));
    m_settings.env.observerPerspective = static_cast<ObserverPerspective>(getComboSel(m_hwnd, IDC_CBO_OBSERVER));
    m_settings.env.notes = wideToUtf8(readEditText(m_hwnd, IDC_EDT_ENV_NOTES));
}

void LabApplication::updateCalibrationStatusLabel() {
    std::wostringstream ss;
    HWND dota = md::findDotaMainWindow();
    md::ScreenRect client = dota ? md::getWindowClientScreenRect(dota) : md::ScreenRect{};
    bool hasClient = (dota != nullptr && client.isValid(64));

    if (m_settings.calib.valid) {
        md::ScreenRect resolved = hasClient
            ? md::resolveCalibratedRect(m_settings.calib, client)
            : md::ScreenRect{
                0, 0,
                std::max(120, static_cast<int>(std::llround(m_settings.calib.widthRatio * std::max(720, m_settings.calib.refClientHeight)))),
                std::max(120, static_cast<int>(std::llround(m_settings.calib.heightRatio * std::max(720, m_settings.calib.refClientHeight))))};
        ss << L"Calibrated (" << (m_settings.calib.side == md::MinimapSide::Left ? L"Left" : L"Right")
           << L"): " << resolved.width() << L"x" << resolved.height() << L" px";
        if (hasClient) {
            ss << L" | Dota2: " << client.width() << L"x" << client.height();
        } else {
            ss << L" | Dota 2 window not active (preview synthetic rect)";
        }
    } else {
        ss << L"Not calibrated! Run 'Calibrate in Dota 2' (or use synthetic 240x240 for Dry-Run).";
    }
    SetDlgItemTextW(m_hwnd, IDC_LBL_CALIB_STATUS, ss.str().c_str());
    const auto text = m_settings.calib.valid
        ? L"Minimap calibration: saved (" + std::to_wstring(m_settings.calib.refClientHeight) + L" px reference height)"
        : L"Minimap calibration: required";
    SetDlgItemTextW(m_dashboard, CalibStatus, text.c_str());
}

void LabApplication::updatePreview() {
    readSettingsFromUi();
    updateCalibrationStatusLabel();

    md::ScreenRect previewRect{0, 0, 240, 240};
    if (m_settings.calib.valid) {
        const int w = std::max(120, static_cast<int>(std::llround(m_settings.calib.widthRatio * std::max(720, m_settings.calib.refClientHeight))));
        const int h = std::max(120, static_cast<int>(std::llround(m_settings.calib.heightRatio * std::max(720, m_settings.calib.refClientHeight))));
        previewRect = {0, 0, w, h};
    }

    m_previewRect = previewRect;
    m_previewTrials = buildExperimentBatch(m_settings.exp, previewRect);

    size_t totalEv = 0;
    double totalDrawMs = 0.0;
    for (const auto& t : m_previewTrials) {
        totalEv += t.events.size();
        totalDrawMs += t.totalScheduledDurationMs + m_settings.exp.interTrialPauseMs;
    }

    std::wostringstream ss;
    ss << L"Mode: " << utf8ToWide(experimentShortName(m_settings.exp.experiment)) << L"\r\n"
       << L"Trials: " << m_previewTrials.size()
       << L" | Total scheduled events: " << totalEv << L"\r\n"
       << L"Estimated batch runtime: " << fmtDoubleW(totalDrawMs / 1000.0, 1) << L" s"
       << L" | Preview box: " << previewRect.width() << L"x" << previewRect.height() << L" px";
    SetDlgItemTextW(m_hwnd, IDC_LBL_SUMMARY, ss.str().c_str());

    InvalidateRect(GetDlgItem(m_hwnd, IDC_PREVIEW_CANVAS), nullptr, TRUE);
}

void LabApplication::appendLog(const std::wstring& line) {
    HWND hLog = GetDlgItem(m_hwnd, IDC_EDT_LOG);
    if (!hLog) return;
    int len = GetWindowTextLengthW(hLog);
    SendMessageW(hLog, EM_SETSEL, static_cast<WPARAM>(len), static_cast<LPARAM>(len));
    std::wstring full = line + L"\r\n";
    SendMessageW(hLog, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(full.c_str()));
}

void LabApplication::renderPreviewCanvas(HDC hdc, const RECT& rc) {
    const int cw = rc.right - rc.left;
    const int ch = rc.bottom - rc.top;
    Gdiplus::Bitmap backBmp(cw, ch, PixelFormat32bppARGB);
    Gdiplus::Graphics g(&backBmp);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.Clear(Gdiplus::Color(255, 22, 26, 33));

    const float pad = 22.0f;
    const float topBanner = 24.0f;
    const float botBanner = 22.0f;
    const float availW = std::max(20.0f, static_cast<float>(cw) - 2.0f * pad);
    const float availH = std::max(20.0f, static_cast<float>(ch) - topBanner - botBanner - 16.0f);
    const float pw = static_cast<float>(std::max(1, m_previewRect.width()));
    const float ph = static_cast<float>(std::max(1, m_previewRect.height()));
    const float scale = std::min(availW / pw, availH / ph);
    const float ox = 0.5f * (static_cast<float>(cw) - pw * scale);
    const float oy = topBanner + 0.5f * (availH - ph * scale) + 6.0f;

    // Minimap boundary + safe 14px inset margin
    Gdiplus::Pen borderPen(Gdiplus::Color(255, 90, 105, 130), 1.5f);
    g.DrawRectangle(&borderPen, ox, oy, pw * scale, ph * scale);

    Gdiplus::Pen safePen(Gdiplus::Color(150, 80, 140, 100), 1.0f);
    safePen.SetDashStyle(Gdiplus::DashStyleDash);
    const float inset = 14.0f * scale;
    g.DrawRectangle(&safePen, ox + inset, oy + inset, std::max(4.0f, pw * scale - 2.0f * inset),
                    std::max(4.0f, ph * scale - 2.0f * inset));

    auto mapPt = [&](const md::Vec2& p) -> Gdiplus::PointF {
        return {ox + static_cast<float>(p.x - m_previewRect.left) * scale,
                oy + static_cast<float>(p.y - m_previewRect.top) * scale};
    };

    // Faint preview of first up to 7 trials in batch so multi-lane staggering is visible
    Gdiplus::Pen faintPen(Gdiplus::Color(70, 160, 200, 255), 1.25f);
    const size_t maxShown = std::min<size_t>(m_previewTrials.size(), 7);
    for (size_t i = 1; i < maxShown; ++i) {
        for (const auto& s : m_previewTrials[i].intendedStrokes) {
            if (s.size() < 2) continue;
            std::vector<Gdiplus::PointF> pts;
            pts.reserve(s.size());
            for (const auto& v : s) pts.push_back(mapPt(v));
            g.DrawLines(&faintPen, pts.data(), static_cast<INT>(pts.size()));
        }
    }

    // Highlight condition #0 (or trial #0) in bright cyan + start/vertex/end markers
    if (!m_previewTrials.empty()) {
        const auto& t0 = m_previewTrials[0];
        Gdiplus::Pen travelPen(Gdiplus::Color(120, 220, 140, 60), 1.0f);
        travelPen.SetDashStyle(Gdiplus::DashStyleDot);
        Gdiplus::Pen primaryPen(Gdiplus::Color(255, 80, 225, 255), 2.2f);
        Gdiplus::SolidBrush startBrush(Gdiplus::Color(255, 80, 235, 110));
        Gdiplus::SolidBrush endBrush(Gdiplus::Color(255, 245, 95, 95));
        Gdiplus::SolidBrush vtxBrush(Gdiplus::Color(255, 255, 215, 70));

        for (size_t si = 0; si < t0.intendedStrokes.size(); ++si) {
            const auto& s = t0.intendedStrokes[si];
            if (s.empty()) continue;
            if (si > 0 && !t0.intendedStrokes[si - 1].empty()) {
                Gdiplus::PointF prevEnd = mapPt(t0.intendedStrokes[si - 1].back());
                Gdiplus::PointF curStart = mapPt(s.front());
                g.DrawLine(&travelPen, prevEnd, curStart);
            }
            if (s.size() >= 2) {
                std::vector<Gdiplus::PointF> pts;
                pts.reserve(s.size());
                for (const auto& v : s) pts.push_back(mapPt(v));
                g.DrawLines(&primaryPen, pts.data(), static_cast<INT>(pts.size()));
            }
            Gdiplus::PointF pStart = mapPt(s.front());
            Gdiplus::PointF pEnd = mapPt(s.back());
            g.FillEllipse(&startBrush, pStart.X - 3.5f, pStart.Y - 3.5f, 7.0f, 7.0f);
            g.FillRectangle(&endBrush, pEnd.X - 3.0f, pEnd.Y - 3.0f, 6.0f, 6.0f);
        }
        for (const auto& v : t0.intendedVertices) {
            if (v.role == "vertex_peak" || v.role == "vertex_trough") {
                Gdiplus::PointF pv = mapPt({v.intendedX, v.intendedY});
                g.FillEllipse(&vtxBrush, pv.X - 2.5f, pv.Y - 2.5f, 5.0f, 5.0f);
            }
        }
    }

    Gdiplus::Font font(L"Segoe UI", 9.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush warnBrush(Gdiplus::Color(255, 255, 210, 90));
    Gdiplus::SolidBrush legendBrush(Gdiplus::Color(210, 195, 205, 220));
    g.DrawString(L"INTENDED GEOMETRY ONLY (NOT GAME RENDERED OUTPUT)", -1, &font, Gdiplus::PointF(8.0f, 5.0f), &warnBrush);
    g.DrawString(L"Green=Start | Red=End | Yellow=Vertex | Orange dashed=Pen-Up", -1, &font,
                 Gdiplus::PointF(8.0f, static_cast<float>(ch) - 18.0f), &legendBrush);

    Gdiplus::Graphics screenG(hdc);
    screenG.DrawImage(&backBmp, 0, 0);
}

void LabApplication::renderCalibrationOverlay() {
    if (!m_calibOverlay || !m_calibrating.load()) return;
    const int w = std::max(1, m_calibClientBounds.width());
    const int h = std::max(1, m_calibClientBounds.height());

    HDC screenDc = GetDC(nullptr);
    HDC memDc = CreateCompatibleDC(screenDc);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!screenDc || !memDc || !dib) {
        if (dib) DeleteObject(dib);
        if (memDc) DeleteDC(memDc);
        if (screenDc) ReleaseDC(nullptr, screenDc);
        return;
    }
    HGDIOBJ oldBmp = SelectObject(memDc, dib);

    {
        Gdiplus::Graphics g(memDc);
        g.Clear(Gdiplus::Color(90, 10, 15, 24));
        Gdiplus::Font hdrFont(L"Segoe UI", 16.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush hdrBrush(Gdiplus::Color(255, 255, 240, 130));
        g.DrawString(L"SAMPLING LAB CALIBRATION: Left-drag across Dota 2 minimap (ESC to cancel)",
                     -1, &hdrFont, Gdiplus::PointF(24.0f, 24.0f), &hdrBrush);

        if (m_calibDragging) {
            const int x0 = std::min(m_calibStart.x, m_calibCur.x) - m_calibClientBounds.left;
            const int y0 = std::min(m_calibStart.y, m_calibCur.y) - m_calibClientBounds.top;
            const int x1 = std::max(m_calibStart.x, m_calibCur.x) - m_calibClientBounds.left;
            const int y1 = std::max(m_calibStart.y, m_calibCur.y) - m_calibClientBounds.top;
            const int sw = std::max(1, x1 - x0);
            const int sh = std::max(1, y1 - y0);

            Gdiplus::SolidBrush fillBrush(Gdiplus::Color(70, 50, 220, 120));
            Gdiplus::Pen pen(Gdiplus::Color(255, 70, 255, 140), 2.0f);
            g.FillRectangle(&fillBrush, x0, y0, sw, sh);
            g.DrawRectangle(&pen, x0, y0, sw, sh);

            wchar_t dimBuf[64]{};
            std::swprintf(dimBuf, 64, L"%d x %d px", sw, sh);
            g.DrawString(dimBuf, -1, &hdrFont, Gdiplus::PointF(static_cast<float>(x0), static_cast<float>(std::max(0, y0 - 24))), &hdrBrush);
        }
    }

    SIZE sz{w, h};
    POINT ptSrc{0, 0};
    POINT ptDst{m_calibClientBounds.left, m_calibClientBounds.top};
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(m_calibOverlay, screenDc, &ptDst, &sz, memDc, &ptSrc, 0, &bf, ULW_ALPHA);

    SelectObject(memDc, oldBmp);
    DeleteObject(dib);
    DeleteDC(memDc);
    ReleaseDC(nullptr, screenDc);
}

void LabApplication::onCalibrateClicked() {
    if (m_running.load()) return;
    HWND dota = md::findDotaMainWindow();
    m_calibClientBounds = dota ? md::getWindowClientScreenRect(dota) : md::ScreenRect{};
    if (!dota || !m_calibClientBounds.isValid(64)) {
        appendLog(L"[Calibration] Dota 2 window not found. Open Dota 2 first (private lobby / demo hero).");
        MessageBoxW(m_hwnd,
                    L"Dota 2 window not found.\nLaunch Dota 2 in a private lobby/demo first, or reuse existing MapDrawer calibration if already saved.",
                    L"Sampling Lab Calibration", MB_OK | MB_ICONINFORMATION);
        return;
    }

    if (!m_calibOverlay || !m_mouseHook || !m_keyHook || !m_focusHook ||
        (!SetForegroundWindow(dota) && GetForegroundWindow() != dota) || GetForegroundWindow() != dota) {
        SetDlgItemTextW(m_dashboard, RunStatus, L"Could not focus Dota 2 for calibration.");
        return;
    }
    m_target = dota;
    m_cancelFlag.store(false);
    SetDlgItemTextW(m_dashboard, RunStatus, L"Drag the minimap bounds in Dota 2. Esc cancels.");
    m_calibDragging = false;
    m_calibrating.store(true, std::memory_order_release);
    checkFocus(dota);
    ShowWindow(m_calibOverlay, SW_SHOWNA);
    renderCalibrationOverlay();
    refreshControls();
    appendLog(L"[Calibration] Drag a box over the Dota 2 minimap (ESC cancels).");
}

void LabApplication::finishCalibration(bool accept) {
    m_calibrating.store(false, std::memory_order_release);
    if (m_calibOverlay) {
        ShowWindow(m_calibOverlay, SW_HIDE);
    }
    if (!accept) {
        appendLog(L"[Calibration] Cancelled.");
        return;
    }

    md::ScreenRect sel{
        std::min(m_calibStart.x, m_calibCur.x),
        std::min(m_calibStart.y, m_calibCur.y),
        std::max(m_calibStart.x, m_calibCur.x),
        std::max(m_calibStart.y, m_calibCur.y)
    };
    md::CalibrationData newCal = md::createCalibrationFromSelection(sel, m_calibClientBounds);
    if (!newCal.valid || sel.left < m_calibClientBounds.left || sel.top < m_calibClientBounds.top ||
        sel.right > m_calibClientBounds.right || sel.bottom > m_calibClientBounds.bottom) {
        SetDlgItemTextW(m_dashboard, RunStatus, L"Invalid minimap selection. Drag within the Dota 2 client.");
        refreshControls();
        return;
    }
    const auto oldCal = m_settings.calib;
    m_settings.calib = newCal;
    if (!saveLabSettings(m_settings)) {
        m_settings.calib = oldCal;
        SetDlgItemTextW(m_dashboard, RunStatus, L"Could not save minimap calibration.");
        refreshControls();
        return;
    }
    if (m_hwnd) {
        PostMessageW(m_hwnd, WM_APP_CALIB_DONE, 0, 0);
    }
}

void LabApplication::onValidateSchedulerClicked() {
    appendLog(L"[QPC] Validating OS QueryPerformanceCounter timer accuracy (60x @ 10 ms, zero input)...");
    m_lastSchedCheck = validateQpcSchedulerPrecision(10.0, 60);
    std::wostringstream ss;
    ss << L"[QPC] freq=" << m_lastSchedCheck.qpcFrequencyHz
       << L" Hz | mean_err=" << fmtDoubleW(m_lastSchedCheck.meanErrorUs, 1)
       << L" us | P50=" << fmtDoubleW(m_lastSchedCheck.p50AbsErrorUs, 1)
       << L" us | P95=" << fmtDoubleW(m_lastSchedCheck.p95AbsErrorUs, 1)
       << L" us | Max=" << fmtDoubleW(m_lastSchedCheck.maxAbsErrorUs, 1) << L" us";
    appendLog(ss.str());
    const auto status = L"Timer: p95 error " + fmtDoubleW(m_lastSchedCheck.p95AbsErrorUs, 1) + L" us";
    SetDlgItemTextW(m_dashboard, TimerStatus, status.c_str());
}

void LabApplication::onQuickStartClicked() {
    if (m_running.load()) return;
    m_suppressUiEvents = true;
    setComboSel(m_hwnd, IDC_CBO_EXPERIMENT, static_cast<int>(ExperimentId::QuickStartMatrix));
    setComboSel(m_hwnd, IDC_CBO_SWEEP_PARAM, static_cast<int>(SweepParameter::None));
    setEditText(m_hwnd, IDC_EDT_SWEEP_VALUES, L"");
    setEditText(m_hwnd, IDC_EDT_REPS, L"3");
    m_suppressUiEvents = false;
    updatePreview();
    saveLabSettings(m_settings);
    appendLog(L"[QuickStart] Selected Quick-Start Research Matrix (~45s). Focus Dota 2 lobby and press Ctrl+Alt+F9 to run (or click Dry-Run Logs to test export).");
}

void LabApplication::onRunBatch(bool dryRun, bool triggeredFromHotkey) {
    if (m_running || m_calibrating || m_closePending) return;
    if (!dryRun && (!triggeredFromHotkey || !getChecked(m_dashboard, ConfirmLobby) ||
                    !m_focusHook || !m_keyHook || !m_hotkey)) return;
    readSettingsFromUi();
    saveLabSettings(m_settings);

    md::ScreenRect targetRect{0, 0, 240, 240};
    md::ScreenRect dotaClient{0, 0, 1920, 1080};

    if (!dryRun) {
        HWND dota = nullptr;
        if (!md::isDotaForeground(&dota)) {
            appendLog(triggeredFromHotkey
                ? L"[Hotkey Ignored] Focus Dota 2 before pressing Ctrl+Alt+F9."
                : L"[Blocked] Dota 2 must have foreground focus to start live OS input! Focus Dota 2 and press Ctrl+Alt+F9.");
            if (!triggeredFromHotkey) {
                MessageBoxW(m_hwnd,
                            L"Dota 2 does not currently have foreground focus.\nSwitch to Dota 2 (private lobby) and press Ctrl + Alt + F9 to begin.",
                            L"Focus Required", MB_OK | MB_ICONINFORMATION);
            }
            return;
        }
        m_target = dota;
        dotaClient = md::getWindowClientScreenRect(dota);
        if (!dotaClient.isValid(64)) {
            appendLog(L"[Error] Failed reading Dota 2 client rect.");
            return;
        }
        if (!m_settings.calib.valid) {
            SetDlgItemTextW(m_dashboard, RunStatus, L"Calibrate the minimap before starting.");
            appendLog(L"[Blocked] Minimap not calibrated yet! Click 'Calibrate in Dota 2' first.");
            return;
        }
        targetRect = md::resolveCalibratedRect(m_settings.calib, dotaClient);
        if (!targetRect.isValid(48) || targetRect.left < dotaClient.left || targetRect.top < dotaClient.top ||
            targetRect.right > dotaClient.right || targetRect.bottom > dotaClient.bottom) {
            SetDlgItemTextW(m_dashboard, RunStatus, L"The minimap calibration no longer fits the Dota 2 client. Recalibrate.");
            appendLog(L"[Error] Resolved minimap rect is invalid/too small.");
            return;
        }
    } else if (m_settings.calib.valid) {
        const int w = std::max(120, static_cast<int>(std::llround(m_settings.calib.widthRatio * std::max(720, m_settings.calib.refClientHeight))));
        const int h = std::max(120, static_cast<int>(std::llround(m_settings.calib.heightRatio * std::max(720, m_settings.calib.refClientHeight))));
        targetRect = {100, 700, 100 + w, 700 + h};
    }

    auto config = m_settings.exp;
    if (!dryRun) {
        if (m_nextResearch == ExperimentId::SamplingEvidenceCheck) {
            const auto output = config.outputDir;
            const auto seed = config.seed;
            config = ExperimentConfig{};
            config.outputDir = output;
            config.seed = seed;
            config.repetitions = 5;
        }
        config.experiment = m_nextResearch;
        m_nextResearch = ExperimentId::SamplingEvidenceCheck;
    }
    const auto trials = dryRun ? buildExperimentBatch(config, targetRect) : std::vector<TrialSpec>{};
    if (dryRun && trials.empty()) {
        appendLog(L"[Error] Batch has 0 trials.");
        return;
    }

    SessionExportMeta meta;
    meta.runId = makeRunIdUtc(meta.startedUtc);
    meta.calibration = m_settings.calib;
    meta.targetRect = targetRect;
    meta.environment = m_settings.env;
    meta.environment.minimapWidthPx = targetRect.width();
    meta.environment.minimapHeightPx = targetRect.height();
    meta.environment.displayWidthPx = dotaClient.width();
    meta.environment.displayHeightPx = dotaClient.height();
    meta.baseConfig = config;
    meta.schedulerCheck = m_lastSchedCheck;

    const std::wstring outDir = m_settings.exp.outputDir;
    const bool requireFocus = !dryRun;

    if (m_worker.joinable()) {
        m_worker.join();
    }
    m_cancelFlag.store(false, std::memory_order_release);
    m_running.store(true, std::memory_order_release);
    m_live = !dryRun;
    m_armUntil = 0;
    m_lostFocus = false;
    if (m_hotkey) {
        UnregisterHotKey(m_hwnd, kStartHotkey);
        m_hotkey = false;
    }
    SetDlgItemTextW(m_dashboard, RunStatus, dryRun ? L"Running offline dry run..." : L"Starting research session...\r\nValidating timer and capturing baseline.");
    refreshControls();

    EnableWindow(GetDlgItem(m_hwnd, IDC_BTN_RUN_LIVE), FALSE);
    EnableWindow(GetDlgItem(m_hwnd, IDC_BTN_DRY_RUN), FALSE);
    EnableWindow(GetDlgItem(m_hwnd, IDC_BTN_QUICK_START), FALSE);
    EnableWindow(GetDlgItem(m_hwnd, IDC_BTN_CANCEL), TRUE);

    appendLog(dryRun
        ? L"[Run] Starting instant Dry-Run log verification (no OS input)..."
        : L"[Run] Starting live Dota 2 batch (press ESC or F10 anytime to abort & release inputs)...");

    m_worker = std::thread([this, trials, meta, outDir, requireFocus, dryRun, triggeredFromHotkey, target = m_target]() {
        bool ready = dryRun;
        const auto progress = [this](const BatchRunProgress& p) {
            {
                std::lock_guard<std::mutex> lk(m_stateMutex);
                m_latestProgress = p;
            }
            PostMessageW(m_hwnd, WM_APP_PROGRESS, 0, 0);
        };
        if (!dryRun && triggeredFromHotkey) {
            // Ensure physical trigger hotkey/modifiers (Alt/F9/Ctrl) are released before SendInput begins.
            for (int w = 0; w < 60 && !m_cancelFlag.load(std::memory_order_acquire); ++w) {
                const bool altDown = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
                const bool f9Down = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
                const bool ctrlDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                if (GetForegroundWindow() != target) break;
                if (!altDown && !f9Down && !ctrlDown && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
                    ready = true;
                    break;
                }
                Sleep(10);
            }
        }
        LabSessionLogger logger;
        BatchExecutionSummary sum;
        if (!ready || m_cancelFlag.load() || (!dryRun && GetForegroundWindow() != target)) {
            sum.message = "Start cancelled: keep Dota focused and release the hotkey and mouse button.";
        } else if (dryRun) {
            sum = executeExperimentBatch(trials, meta, outDir, m_cancelFlag, requireFocus, true, logger, progress);
        } else {
            sum = runResearchSession(meta, outDir, true, m_cancelFlag, logger, progress, target);
        }
        {
            std::lock_guard<std::mutex> lk(m_stateMutex);
            m_lastSummary = std::move(sum);
        }
        if (m_hwnd) {
            PostMessageW(m_hwnd, WM_APP_DONE, 0, 0);
        }
    });
}

void LabApplication::onCancelClicked() {
    stop();
}

void LabApplication::stop() {
    m_cancelFlag.store(true, std::memory_order_release);
    m_armUntil = 0;
    if (m_calibrating) finishCalibration(false);
    if (m_live || !m_running) setChecked(m_dashboard, ConfirmLobby, false);
    if (!m_importing) {
        SetDlgItemTextW(m_dashboard, RunStatus, m_running ? L"Stopping..." : L"Cancelled.");
    }
    refreshControls();
}

void LabApplication::close() {
    stop();
    if (m_running) {
        m_closePending = true;
        refreshControls();
        return;
    }
    readSettingsFromUi();
    saveLabSettings(m_settings);
    if (m_dashboard) DestroyWindow(m_dashboard);
    DestroyWindow(m_hwnd);
}

void CALLBACK LabApplication::foregroundChanged(HWINEVENTHOOK, DWORD, HWND hwnd, LONG, LONG, DWORD, DWORD) {
    instance().checkFocus(hwnd);
}

void LabApplication::checkFocus(HWND hwnd) {
    if (!m_dashboard) return;
    const bool leftTarget = (m_live || m_calibrating) && hwnd != m_target;
    if (leftTarget && !m_cancelFlag.exchange(true)) {
        m_lostFocus = m_live;
        stop();
        SetDlgItemTextW(m_dashboard, RunStatus, L"Dota 2 lost focus. Stopping.");
    }
    const bool wanted = !m_running && !m_calibrating && !m_closePending &&
                        m_focusHook && m_keyHook && getChecked(m_dashboard, ConfirmLobby) && md::isDotaForeground();
    if (wanted && !m_hotkey) {
        m_hotkey = RegisterHotKey(m_hwnd, kStartHotkey, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F9) != FALSE;
        if (!m_hotkey) SetDlgItemTextW(m_dashboard, RunStatus, L"Ctrl+Alt+F9 is unavailable (another app may own it).");
    } else if (!wanted && m_hotkey) {
        UnregisterHotKey(m_hwnd, kStartHotkey);
        m_hotkey = false;
    }
}

void LabApplication::refreshControls() {
    if (!m_dashboard) return;
    const bool idle = !m_running && !m_calibrating && !m_closePending;
    for (int id : {Calibrate, Validate, ConfirmLobby, RunAll, Advanced, Results})
        EnableWindow(GetDlgItem(m_dashboard, id), idle);
    EnableWindow(GetDlgItem(m_dashboard, Cancel), (m_running && !m_cancelFlag && !m_importing) || m_calibrating || m_armUntil);
    for (int id : {LatestReport, ImportReplay})
        EnableWindow(GetDlgItem(m_dashboard, id), idle && !m_reportDir.empty());
    EnableWindow(m_hwnd, idle);
}

void LabApplication::onBrowseOutputDir() {
    BROWSEINFOW bi{};
    bi.hwndOwner = m_hwnd;
    bi.lpszTitle = L"Select Sampling Lab output folder for CSV & JSON traces";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        wchar_t path[MAX_PATH]{};
        if (SHGetPathFromIDListW(pidl, path)) {
            setEditText(m_hwnd, IDC_EDT_OUTPUT_DIR, path);
            readSettingsFromUi();
            saveLabSettings(m_settings);
        }
        CoTaskMemFree(pidl);
    }
}

void LabApplication::onOpenOutputDir() {
    readSettingsFromUi();
    std::error_code ec;
    fs::create_directories(m_settings.exp.outputDir, ec);
    const HWND owner = IsWindowVisible(m_hwnd) ? m_hwnd : m_dashboard;
    if (ec || reinterpret_cast<INT_PTR>(ShellExecuteW(owner, L"open", m_settings.exp.outputDir.c_str(), nullptr, nullptr, SW_SHOWDEFAULT)) <= 32) {
        SetDlgItemTextW(m_dashboard, RunStatus, L"Could not open the results folder.");
        appendLog(L"[Error] Could not open the results folder.");
    }
}

void LabApplication::handleProgressMessage(const BatchRunProgress& p) {
    std::wostringstream ss;
    ss << L"Running trial " << (p.completedTrials + 1) << L" / " << p.totalTrials
       << L"\r\n" << utf8ToWide(p.currentLabel);
    SetDlgItemTextW(m_hwnd, IDC_LBL_SUMMARY, ss.str().c_str());
    if (!m_cancelFlag) {
        ss << L" | ETA: ";
        if (p.estimatedRemainingSeconds > 0)
            ss << L"~" << fmtDoubleW(std::ceil(p.estimatedRemainingSeconds), 0) << L" s";
        else
            ss << L"estimating";
        SetDlgItemTextW(m_dashboard, RunStatus, ss.str().c_str());
    }
}

void LabApplication::handleCompletionMessage() {
    if (m_worker.joinable()) {
        m_worker.join();
    }
    m_running.store(false, std::memory_order_release);

    EnableWindow(GetDlgItem(m_hwnd, IDC_BTN_RUN_LIVE), TRUE);
    EnableWindow(GetDlgItem(m_hwnd, IDC_BTN_DRY_RUN), TRUE);
    EnableWindow(GetDlgItem(m_hwnd, IDC_BTN_QUICK_START), TRUE);
    EnableWindow(GetDlgItem(m_hwnd, IDC_BTN_CANCEL), FALSE);

    BatchExecutionSummary sum;
    {
        std::lock_guard<std::mutex> lk(m_stateMutex);
        sum = m_lastSummary;
    }

    m_live = false;
    m_importing = false;
    if (sum.schedulerCheck.qpcFrequencyHz > 0) {
        m_lastSchedCheck = sum.schedulerCheck;
        const auto timer = L"Timer: p95 error " + fmtDoubleW(sum.schedulerCheck.p95AbsErrorUs, 1) + L" us";
        SetDlgItemTextW(m_dashboard, TimerStatus, timer.c_str());
    }
    std::wstring status = m_lostFocus && !sum.finishedAll ? L"Stopped: Dota 2 lost focus." : utf8ToWide(sum.message);
    if (sum.completedTrials) status += L"\r\nTrials completed: " + std::to_wstring(sum.completedTrials);
    if (sum.abortedFocusLost) setChecked(m_dashboard, ConfirmLobby, false);
    SetDlgItemTextW(m_dashboard, RunStatus, status.c_str());
    refreshReport();
    refreshControls();
    if (m_closePending) {
        close();
        return;
    }
    checkFocus(GetForegroundWindow());
    appendLog(L"[Done] " + utf8ToWide(sum.message));
    appendLog(L"  Completed trials: " + std::to_wstring(sum.completedTrials) +
              L", Failed/Aborted: " + std::to_wstring(sum.failedTrials) +
              L", Events logged: " + std::to_wstring(sum.totalEventsLogged));
    if (!sum.csvPath.empty()) {
        appendLog(L"  CSV:  " + sum.csvPath);
    }
    if (!sum.jsonPath.empty()) {
        appendLog(L"  JSON: " + sum.jsonPath);
    }
    updatePreview();
}

void LabApplication::refreshReport() {
    m_reportDir.clear();
    m_zip.clear();
    std::error_code ec;
    fs::file_time_type newest = fs::file_time_type::min();
    for (fs::directory_iterator it(m_settings.exp.outputDir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code itemError;
        const auto name = it->path().filename().wstring();
        if ((name.rfind(L"SamplingLab_Results_", 0) != 0 && name.rfind(L"research_", 0) != 0) ||
            !it->is_directory(itemError)) continue;
        const auto report = it->path() / L"SUMMARY.md";
        const auto time = fs::last_write_time(report, itemError);
        if (!itemError && time >= newest) {
            newest = time;
            m_reportDir = it->path().wstring();
            m_zip = m_reportDir + L".zip";
        }
    }
    const auto text = m_reportDir.empty() ? L"No research report yet."
        : L"Latest: " + fs::path(m_reportDir).filename().wstring() + L" / SUMMARY.md";
    SetDlgItemTextW(m_dashboard, ReportStatus, text.c_str());
    refreshControls();
}

void LabApplication::importReplay() {
    if (m_running || m_calibrating || m_reportDir.empty()) return;
    std::wstring path(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = m_dashboard;
    dialog.lpstrFilter = L"Dota 2 replays (*.dem)\0*.dem\0";
    dialog.lpstrFile = path.data();
    dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) {
        if (CommDlgExtendedError()) SetDlgItemTextW(m_dashboard, RunStatus, L"Could not open the replay picker.");
        return;
    }
    path.resize(std::wcslen(path.c_str()));
    m_running = true;
    m_importing = true;
    m_lostFocus = false;
    m_armUntil = 0;
    refreshControls();
    SetDlgItemTextW(m_dashboard, RunStatus, L"Importing replay into latest research session...");
    m_worker = std::thread([this, path, dir = m_reportDir, zip = m_zip] {
        BatchExecutionSummary sum;
        std::string error;
        try {
            if (importResearchReplay(dir, path, error)) {
                if (packageResearchSession(dir, zip, error)) {
                    sum.message = "Replay imported; report and archive updated.";
                    sum.zipPath = zip;
                } else {
                    sum.message = "Replay imported, but archive not updated: " + error;
                }
            } else {
                sum.message = "Replay import failed: " + error;
            }
        } catch (const std::exception& e) {
            sum.message = e.what();
        }
        {
            std::lock_guard<std::mutex> lock(m_stateMutex);
            m_lastSummary = std::move(sum);
        }
        PostMessageW(m_hwnd, WM_APP_DONE, 0, 0);
    });
}

INT_PTR CALLBACK LabApplication::dashboardProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM) {
    auto& app = instance();
    switch (message) {
    case WM_TIMER:
        if (wParam != kDashboardTimer) return FALSE;
        if (app.m_armUntil && GetTickCount64() >= app.m_armUntil) app.stop();
        if (app.m_calibrating || app.m_live) app.checkFocus(GetForegroundWindow());
        return TRUE;
    case WM_CLOSE:
        app.close();
        return TRUE;
    case WM_COMMAND:
        if (HIWORD(wParam) != BN_CLICKED && LOWORD(wParam) != IDCANCEL) return FALSE;
        switch (LOWORD(wParam)) {
        case Calibrate: app.onCalibrateClicked(); break;
        case Validate: app.onValidateSchedulerClicked(); break;
        case ConfirmLobby:
            app.m_armUntil = 0;
            app.checkFocus(GetForegroundWindow());
            app.refreshControls();
            SetDlgItemTextW(hwnd, RunStatus, getChecked(hwnd, ConfirmLobby)
                ? L"Ready. Focus Dota 2 and press Ctrl+Alt+F9." : L"Private-lobby confirmation cleared.");
            break;
        case RunAll:
            if (app.m_running || app.m_calibrating) return TRUE;
            if (!getChecked(hwnd, ConfirmLobby)) {
                SetDlgItemTextW(hwnd, RunStatus, L"Confirm that you are in a private lobby or local demo.");
                SetFocus(GetDlgItem(hwnd, ConfirmLobby));
                break;
            }
            if (!app.m_settings.calib.valid || !app.m_focusHook || !app.m_keyHook) {
                SetDlgItemTextW(hwnd, RunStatus, L"Minimap calibration and Windows input monitoring are required.");
                break;
            }
            app.m_armUntil = GetTickCount64() + 30000;
            app.refreshControls();
            SetDlgItemTextW(hwnd, RunStatus, L"Focus Dota 2 and press Ctrl+Alt+F9. Nothing runs until the hotkey.");
            break;
        case Cancel:
        case IDCANCEL:
            if (app.m_running || app.m_calibrating || app.m_armUntil) app.stop();
            else if (LOWORD(wParam) == IDCANCEL) app.close();
            break;
        case Advanced:
            ShowWindow(hwnd, SW_HIDE);
            ShowWindow(app.m_hwnd, SW_SHOW);
            SetForegroundWindow(app.m_hwnd);
            break;
        case Results: app.onOpenOutputDir(); break;
        case LatestReport: {
            if (app.m_reportDir.empty()) break;
            const auto path = (fs::path(app.m_reportDir) / L"SUMMARY.md").wstring();
            const auto args = L"\"" + path + L"\"";
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd, L"open", L"notepad.exe", args.c_str(), nullptr, SW_SHOWNORMAL)) <= 32)
                SetDlgItemTextW(hwnd, RunStatus, L"Could not open SUMMARY.md.");
            break;
        }
        case ImportReplay: app.importReplay(); break;
        default: return FALSE;
        }
        return TRUE;
    }
    return FALSE;
}

LRESULT CALLBACK LabApplication::mainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto& app = LabApplication::instance();

    switch (msg) {
        case WM_CREATE: {
            app.m_hwnd = hwnd;
            app.createControls(hwnd);
            app.populateUiFromSettings();
            app.updatePreview();
            app.appendLog(L"MapDrawer Sampling Lab initialized.");
            app.appendLog(L"Global Start Hotkey (Dota 2 focused): Ctrl + Alt + F9 | Emergency Stop: ESC or F10");
            return 0;
        }
        case WM_DRAWITEM: {
            const auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
            if (dis && dis->CtlID == IDC_PREVIEW_CANVAS) {
                app.renderPreviewCanvas(dis->hDC, dis->rcItem);
                return TRUE;
            }
            break;
        }
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);
            if (!app.m_suppressUiEvents) {
                if (id == IDC_CBO_SWEEP_PARAM && code == CBN_SELCHANGE) {
                    app.readSettingsFromUi();
                    const auto defVals = defaultSweepValues(app.m_settings.exp.experiment, app.m_settings.exp.sweepParam);
                    std::wstring swTxt;
                    for (size_t i = 0; i < defVals.size(); ++i) {
                        if (i > 0) swTxt += L", ";
                        swTxt += fmtDoubleW(defVals[i], 2);
                    }
                    app.m_suppressUiEvents = true;
                    setEditText(hwnd, IDC_EDT_SWEEP_VALUES, swTxt);
                    app.m_suppressUiEvents = false;
                    app.updatePreview();
                    return 0;
                }
                if ((code == CBN_SELCHANGE || code == BN_CLICKED || code == EN_KILLFOCUS) &&
                    id != IDC_EDT_LOG && id < IDC_BTN_CALIBRATE) {
                    app.updatePreview();
                } else if ((id >= IDC_CBO_EXPERIMENT && id <= IDC_EDT_ENV_NOTES) &&
                           (code == CBN_SELCHANGE || code == BN_CLICKED)) {
                    app.updatePreview();
                }
            }

            switch (id) {
                case IDC_BTN_CALIBRATE: app.onCalibrateClicked(); return 0;
                case IDC_BTN_CLEAR_CALIB:
                    app.m_settings.calib = md::CalibrationData{};
                    saveLabSettings(app.m_settings);
                    app.updatePreview();
                    app.appendLog(L"[Calibration] Cleared.");
                    return 0;
                case IDC_BTN_VALIDATE_QPC: app.onValidateSchedulerClicked(); return 0;
                case IDC_BTN_QUICK_START: app.onQuickStartClicked(); return 0;
                case IDC_BTN_DRY_RUN: app.onRunBatch(true, false); return 0;
                case IDC_BTN_RUN_LIVE: {
                    const auto selected = static_cast<ExperimentId>(getComboSel(hwnd, IDC_CBO_EXPERIMENT));
                    app.m_nextResearch = selected == ExperimentId::AutoResearchSuite || selected == ExperimentId::SamplingIdentification
                        ? selected : ExperimentId::SamplingEvidenceCheck;
                    SendMessageW(hwnd, WM_CLOSE, 0, 0);
                    SetDlgItemTextW(app.m_dashboard, RunStatus, app.m_nextResearch != ExperimentId::SamplingEvidenceCheck
                        ? L"Extended suite selected for the next run. Focus Dota 2 and press Ctrl+Alt+F9."
                        : L"40-trial evidence check selected. Focus Dota 2 and press Ctrl+Alt+F9.");
                    return 0;
                }
                case IDC_BTN_CANCEL: app.onCancelClicked(); return 0;
                case IDC_BTN_BROWSE_OUT: app.onBrowseOutputDir(); return 0;
                case IDC_BTN_OPEN_OUT: app.onOpenOutputDir(); return 0;
            }
            break;
        }
        case WM_APP_PROGRESS: {
            BatchRunProgress p;
            {
                std::lock_guard<std::mutex> lk(app.m_stateMutex);
                p = app.m_latestProgress;
            }
            app.handleProgressMessage(p);
            return 0;
        }
        case WM_APP_DONE:
            app.handleCompletionMessage();
            return 0;
        case WM_HOTKEY:
            if (wParam == kStartHotkey) app.onRunBatch(false, true);
            return 0;
        case WM_APP_CANCEL_HOTKEY:
            app.stop();
            return 0;
        case WM_APP_CALIB_DONE:
            app.updatePreview();
            app.refreshControls();
            SetDlgItemTextW(app.m_dashboard, RunStatus, L"Minimap calibration saved.");
            app.appendLog(L"[Calibration] Saved successfully to sampling_lab_config.ini.");
            return 0;
        case WM_CLOSE:
            app.readSettingsFromUi();
            saveLabSettings(app.m_settings);
            ShowWindow(hwnd, SW_HIDE);
            ShowWindow(app.m_dashboard, SW_SHOW);
            app.refreshReport();
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace lab
