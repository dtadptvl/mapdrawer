#pragma once

#include "types.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace md {

// Returns true if `hwnd` belongs to dota2.exe (case-insensitive executable suffix check).
bool isDotaWindow(HWND hwnd);

// Checks the current foreground window; optionally returns its handle.
bool isDotaForeground(HWND* outHwnd = nullptr);

// Finds the main visible Dota 2 window even if not foreground (returns nullptr if none).
HWND findDotaMainWindow();

// Returns the client area in screen coordinates for `hwnd`.
ScreenRect getWindowClientScreenRect(HWND hwnd);

// Sets an override target process name for isolated testing (empty = "dota2.exe").
void setTargetProcessNameForTest(const wchar_t* exeName);

} // namespace md
