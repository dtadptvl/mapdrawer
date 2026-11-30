#pragma once

#include "input_engine.hpp"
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

// Reusable ARGB32 top-down DIB surface for UpdateLayeredWindow overlays.
struct LayeredSurface {
    HDC memDc = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ oldBmp = nullptr;
    void* bits = nullptr;
    int width = 0;
    int height = 0;

    bool ensureSize(int w, int h);
    void clearPixels();
    void commit(HWND hwnd, int x, int y) const;
    void cleanup();

    LayeredSurface() = default;
    ~LayeredSurface();
    LayeredSurface(const LayeredSurface&) = delete;
    LayeredSurface& operator=(const LayeredSurface&) = delete;
};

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
    LayeredSurface m_surface;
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
    LayeredSurface m_surface;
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
    LayeredSurface m_surface;
};

// Renders the non-activating text input dialog with live cached vector stroke preview
// and exact execution duration estimate.
class InputOverlay {
public:
    bool create(HINSTANCE hInst);
    void destroy();
    void showForMinimap(const ScreenRect& calRect,
                        const ScreenRect& dotaBounds,
                        const std::wstring& text,
                        const TimingConfig& timing = TimingConfig{});
    void updateText(const std::wstring& text);
    void toggleCaret();
    void hide();
    bool isVisible() const;

    // Returns the cached DrawingPlan used for the preview, allowing live execution
    // to reuse the exact same geometry without recomputing if targetRect matches.
    const DrawingPlan& cachedPlan() const { return m_cachedPlan; }
    size_t planComputeCountForTest() const { return m_planComputeCount; }

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void ensurePlanUpToDate();
    void render();

    HWND m_hwnd = nullptr;
    bool m_visible = false;
    bool m_caretOn = true;
    ScreenRect m_calRect{};
    ScreenRect m_dotaBounds{};
    ScreenRect m_dialogRect{};
    std::wstring m_text;
    TimingConfig m_timing{};

    bool m_planValid = false;
    std::wstring m_cachedText;
    ScreenRect m_cachedCalRect{};
    GlyphSet m_cachedGlyphSet = GlyphSet::Reference1014;
    GlyphLod m_cachedGlyphLod = GlyphLod::Original;
    bool m_cachedOptimizeStrokeDirection = false;
    bool m_cachedCostAwareLayout = false;
    DrawingPlan m_cachedPlan{};
    ExecutionEstimate m_cachedEst{};
    size_t m_planComputeCount = 0;

    LayeredSurface m_surface;
};

} // namespace md
