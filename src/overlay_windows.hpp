#pragma once

#include "types.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>

namespace md {

// Initializes/tears down GDI+ once for lightweight layered overlay rendering.
void initOverlayGraphics();
void shutdownOverlayGraphics();

// Renders the non-activating centered hint overlay ("Ctrl + Shift + Del to calibrate").
class HintOverlay {
public:
    bool create(HINSTANCE hInst);
    void destroy();
    void showCenteredIn(const ScreenRect& bounds);
    void hide();
    bool isVisible() const;

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void render(const ScreenRect& bounds);
    HWND m_hwnd = nullptr;
    bool m_visible = false;
};

// Renders the non-activating calibration drag-selection overlay over the Dota 2 client rect.
class CalibrationOverlay {
public:
    bool create(HINSTANCE hInst);
    void destroy();
    void show(const ScreenRect& dotaBounds);
    void updateDrag(const ScreenRect& dotaBounds, bool dragging, POINT startPt, POINT curPt);
    void hide();
    bool isVisible() const;

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void render(const ScreenRect& dotaBounds, bool dragging, POINT startPt, POINT curPt);
    HWND m_hwnd = nullptr;
    bool m_visible = false;
};

// Renders the non-activating persistent two-line status overlay above the calibrated minimap area.
class ConfirmationOverlay {
public:
    bool create(HINSTANCE hInst);
    void destroy();
    void showAboveMinimap(const ScreenRect& calRect, const ScreenRect& dotaBounds);
    void hide();
    bool isVisible() const;

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void render(const ScreenRect& calRect, const ScreenRect& dotaBounds);
    HWND m_hwnd = nullptr;
    bool m_visible = false;
};

// Renders the non-activating text input dialog with live vector stroke preview.
class InputOverlay {
public:
    bool create(HINSTANCE hInst);
    void destroy();
    void showForMinimap(const ScreenRect& calRect, const ScreenRect& dotaBounds, const std::wstring& text);
    void updateText(const std::wstring& text);
    void toggleCaret();
    void hide();
    bool isVisible() const;

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void render();

    HWND m_hwnd = nullptr;
    bool m_visible = false;
    bool m_caretOn = true;
    ScreenRect m_calRect{};
    ScreenRect m_dotaBounds{};
    ScreenRect m_dialogRect{};
    std::wstring m_text;
};

} // namespace md
