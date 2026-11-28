#include "dota_window.hpp"

#include <cwctype>
#include <string>

namespace md {
namespace {

std::wstring g_targetExeName = L"dota2.exe";

// Small thread-safe-friendly cache for foreground window queries on the main/draw thread
HWND g_cachedHwnd = nullptr;
bool g_cachedResult = false;

bool endsWithInsensitive(const wchar_t* str, size_t len, const std::wstring& suffix) {
    if (len < suffix.size()) {
        return false;
    }
    size_t start = len - suffix.size();
    if (start > 0 && str[start - 1] != L'\\' && str[start - 1] != L'/') {
        return false;
    }
    for (size_t i = 0; i < suffix.size(); ++i) {
        if (towlower(str[start + i]) != towlower(suffix[i])) {
            return false;
        }
    }
    return true;
}

bool queryIsTargetProcess(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) {
        return false;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0) {
        return false;
    }
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) {
        return false;
    }
    wchar_t path[1024] = {};
    DWORD size = 1024;
    BOOL ok = QueryFullProcessImageNameW(proc, 0, path, &size);
    CloseHandle(proc);
    if (!ok || size == 0) {
        return false;
    }
    return endsWithInsensitive(path, size, g_targetExeName);
}

} // namespace

void setTargetProcessNameForTest(const wchar_t* exeName) {
    g_targetExeName = (exeName && *exeName) ? exeName : L"dota2.exe";
    g_cachedHwnd = nullptr;
    g_cachedResult = false;
}

bool isDotaWindow(HWND hwnd) {
    if (!hwnd) {
        return false;
    }
    if (hwnd == g_cachedHwnd && IsWindow(hwnd)) {
        return g_cachedResult;
    }
    bool res = queryIsTargetProcess(hwnd);
    g_cachedHwnd = hwnd;
    g_cachedResult = res;
    return res;
}

bool isDotaForeground(HWND* outHwnd) {
    HWND fg = GetForegroundWindow();
    if (outHwnd) {
        *outHwnd = fg;
    }
    if (!fg) {
        return false;
    }
    return isDotaWindow(fg);
}

HWND findDotaMainWindow() {
    struct SearchCtx {
        HWND found = nullptr;
        int bestArea = 0;
    } ctx;

    EnumWindows(
        [](HWND hwnd, LPARAM lParam) -> BOOL {
            if (!IsWindowVisible(hwnd)) {
                return TRUE;
            }
            if (!queryIsTargetProcess(hwnd)) {
                return TRUE;
            }
            ScreenRect cr = getWindowClientScreenRect(hwnd);
            int area = cr.width() * cr.height();
            auto* c = reinterpret_cast<SearchCtx*>(lParam);
            if (cr.isValid(200) && area > c->bestArea) {
                c->bestArea = area;
                c->found = hwnd;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));

    return ctx.found;
}

ScreenRect getWindowClientScreenRect(HWND hwnd) {
    ScreenRect out;
    if (!hwnd || !IsWindow(hwnd) || IsIconic(hwnd)) {
        return out;
    }
    RECT cr{};
    if (!GetClientRect(hwnd, &cr)) {
        return out;
    }
    POINT tl{cr.left, cr.top};
    POINT br{cr.right, cr.bottom};
    if (!ClientToScreen(hwnd, &tl) || !ClientToScreen(hwnd, &br)) {
        return out;
    }
    out.left = tl.x;
    out.top = tl.y;
    out.right = br.x;
    out.bottom = br.y;
    return out;
}

} // namespace md
