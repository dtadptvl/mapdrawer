#pragma once

#include "input_engine.hpp"
#include "emoji.hpp"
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
enum InputAction : int {
    NoAction = 0, TextField = 1, MoreEmojis = 2, EditPins = 3, ResetPins = 4, ConfirmDraw = 5,
    FirstPin = 10, FirstEmoji = 32
};
enum class InputConfirmation { None, Text, Emoji };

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
    void beginSession(const EmojiPins& pins, bool mouseAvailable);
    void updatePlacement(const ScreenRect& calRect, const ScreenRect& dotaBounds);
    bool matchesPlacement(const ScreenRect& calRect, const ScreenRect& dotaBounds) const;
    bool containsPoint(POINT pt) const;
    int hitAction(POINT pt) const;
    bool applyAction(int action);
    void moveFocus(UINT arrow);
    InputConfirmation confirmFocus();
    int focusedAction() const { return m_focus; }
    bool libraryOpen() const { return m_library; }
    void revertPins(const EmojiPins& pins);
    bool isEmoji() const { return selectedEmoji() != kNoEmoji; }
    bool isEditing() const { return m_editing; }
    const EmojiPins& pins() const { return m_pins; }

    // Returns the cached DrawingPlan used for the preview, allowing live execution
    // to reuse the exact same geometry without recomputing if targetRect matches.
    const DrawingPlan& cachedPlan() const { return m_cachedPlan; }
    size_t planComputeCountForTest() const { return m_planComputeCount; }

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void ensurePlanUpToDate();
    int selectedEmoji() const;
    void setFocus(int action);
    void rebuildLayout();
    void render();

    HWND m_hwnd = nullptr;
    bool m_visible = false;
    bool m_caretOn = true;
    ScreenRect m_calRect{};
    ScreenRect m_dotaBounds{};
    ScreenRect m_dialogRect{};
    std::wstring m_text;
    TimingConfig m_timing{};
    bool m_mouseAvailable = true;
    bool m_library = false;
    bool m_editing = false;
    bool m_pinSaveError = false;
    int m_pinSlot = -1;
    int m_focus = TextField;
    int m_previewTop = 119;
    std::array<ScreenRect, FirstEmoji + kEmojiCount> m_actionRects{};
    EmojiPins m_pins = defaultEmojiPins();

    bool m_planValid = false;
    std::wstring m_cachedText;
    ScreenRect m_cachedCalRect{};
    DrawingPlan m_cachedPlan{};
    ExecutionEstimate m_cachedEst{};
    size_t m_planComputeCount = 0;

    LayeredSurface m_surface;
};

} // namespace md
