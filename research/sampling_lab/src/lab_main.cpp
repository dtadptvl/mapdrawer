#include "lab_app.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <objidl.h>
#include <gdiplus.h>

namespace {

void enablePerMonitorDpiV2() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        using Fn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
        auto fn = reinterpret_cast<Fn>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (fn && fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
            return;
        }
    }
    SetProcessDPIAware();
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    enablePerMonitorDpiV2();

    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\Dota2MinimapDrawer_SamplingLab_SingleInstance");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (mutex) {
            CloseHandle(mutex);
        }
        return 0;
    }

    HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    INITCOMMONCONTROLSEX icex{};
    icex.dwSize = sizeof(icex);
    icex.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icex);

    ULONG_PTR gdiToken = 0;
    Gdiplus::GdiplusStartupInput gdiIn;
    const auto graphics = Gdiplus::GdiplusStartup(&gdiToken, &gdiIn, nullptr);
    int rc = 1;
    if (graphics == Gdiplus::Ok) {
        rc = lab::LabApplication::instance().run(hInstance);
        Gdiplus::GdiplusShutdown(gdiToken);
    } else {
        MessageBoxW(nullptr, L"Could not initialize Windows graphics.", L"MapDrawer Sampling Lab", MB_OK | MB_ICONERROR);
    }
    if (SUCCEEDED(comHr)) {
        CoUninitialize();
    }
    CloseHandle(mutex);
    return rc;
}
