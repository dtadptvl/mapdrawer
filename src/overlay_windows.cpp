#include "overlay_windows.hpp"
#include "emoji_icons.hpp"
#include "layout.hpp"

#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace md {
namespace {

ULONG_PTR g_gdiplusToken = 0;

constexpr DWORD kOverlayExStyle =
    WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED;

bool sameRect(const ScreenRect& a, const ScreenRect& b) {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

void addRoundedRectPath(Gdiplus::GraphicsPath& path, Gdiplus::REAL x, Gdiplus::REAL y,
                        Gdiplus::REAL w, Gdiplus::REAL h, Gdiplus::REAL r) {
    Gdiplus::REAL d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    if (d <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void fillAndStrokeRounded(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
                          Gdiplus::REAL w, Gdiplus::REAL h, Gdiplus::REAL r,
                          const Gdiplus::Color& fill, const Gdiplus::Color& border,
                          Gdiplus::REAL borderWidth = 1.5f) {
    Gdiplus::GraphicsPath path;
    addRoundedRectPath(path, x, y, w, h, r);
    Gdiplus::SolidBrush brush(fill);
    g.FillPath(&brush, &path);
    if (borderWidth > 0.0f && border.GetAlpha() > 0) {
        Gdiplus::Pen pen(border, borderWidth);
        g.DrawPath(&pen, &path);
    }
}

HWND createLayeredOverlayWindow(HINSTANCE hInst, const wchar_t* clsName, WNDPROC proc) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = proc;
    wc.hInstance = hInst;
    wc.lpszClassName = clsName;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    return CreateWindowExW(
        kOverlayExStyle,
        clsName,
        L"",
        WS_POPUP,
        0, 0, 10, 10,
        nullptr,
        nullptr,
        hInst,
        nullptr);
}

LRESULT defaultOverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    if (msg == WM_NCHITTEST) {
        return HTTRANSPARENT;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void showTopmostNoActivate(HWND hwnd) {
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

} // namespace

// ---------------- LayeredSurface ----------------

bool LayeredSurface::ensureSize(int w, int h) {
    if (w <= 0 || h <= 0) {
        return false;
    }
    if (memDc && dib && bits && width == w && height == h) {
        clearPixels();
        return true;
    }

    cleanup();
    width = w;
    height = h;
    HDC screenDc = GetDC(nullptr);
    memDc = CreateCompatibleDC(screenDc);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    dib = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screenDc);
    if (!memDc || !dib || !bits) {
        cleanup();
        return false;
    }
    oldBmp = SelectObject(memDc, dib);
    clearPixels();
    return true;
}

void LayeredSurface::clearPixels() {
    if (bits && width > 0 && height > 0) {
        ZeroMemory(bits, static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    }
}

void LayeredSurface::commit(HWND hwnd, int x, int y) const {
    if (!hwnd || !memDc) {
        return;
    }
    POINT dst{x, y};
    SIZE sz{width, height};
    POINT src{0, 0};
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd, nullptr, &dst, &sz, memDc, &src, 0, &bf, ULW_ALPHA);
}

void LayeredSurface::cleanup() {
    if (memDc && oldBmp) {
        SelectObject(memDc, oldBmp);
        oldBmp = nullptr;
    }
    if (dib) {
        DeleteObject(dib);
        dib = nullptr;
    }
    if (memDc) {
        DeleteDC(memDc);
        memDc = nullptr;
    }
    bits = nullptr;
    width = 0;
    height = 0;
}

LayeredSurface::~LayeredSurface() {
    cleanup();
}

void initOverlayGraphics() {
    if (g_gdiplusToken == 0) {
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&g_gdiplusToken, &input, nullptr);
    }
}

void shutdownOverlayGraphics() {
    if (g_gdiplusToken != 0) {
        Gdiplus::GdiplusShutdown(g_gdiplusToken);
        g_gdiplusToken = 0;
    }
}

// ---------------- HintOverlay ----------------

LRESULT CALLBACK HintOverlay::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    return defaultOverlayWndProc(hwnd, msg, wParam, lParam);
}

bool HintOverlay::create(HINSTANCE hInst) {
    if (m_hwnd) return true;
    m_hwnd = createLayeredOverlayWindow(hInst, L"MD_HintOverlay", &HintOverlay::wndProc);
    return m_hwnd != nullptr;
}

void HintOverlay::destroy() {
    m_surface.cleanup();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    m_visible = false;
}

void HintOverlay::showCenteredIn(const ScreenRect& bounds) {
    if (!m_hwnd) return;
    render(bounds);
    showTopmostNoActivate(m_hwnd);
    m_visible = true;
}

void HintOverlay::hide() {
    if (m_hwnd && m_visible) {
        ShowWindow(m_hwnd, SW_HIDE);
    }
    m_visible = false;
    m_surface.cleanup();
}

bool HintOverlay::isVisible() const { return m_visible; }

void HintOverlay::render(const ScreenRect& bounds) {
    const int w = std::min(std::max(240, bounds.width() - 24), 380);
    const int h = 58;
    const int x = bounds.left + (bounds.width() - w) / 2;
    const int y = bounds.top + (bounds.height() - h) / 2;

    if (!m_surface.ensureSize(w, h)) return;

    Gdiplus::Graphics g(m_surface.memDc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    fillAndStrokeRounded(
        g, 1.5f, 1.5f, static_cast<Gdiplus::REAL>(w - 3), static_cast<Gdiplus::REAL>(h - 3), 10.0f,
        Gdiplus::Color(225, 16, 20, 26),
        Gdiplus::Color(230, 212, 168, 67),
        1.5f);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font font(&ff, 14.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush textBrush(Gdiplus::Color(255, 242, 246, 252));
    Gdiplus::StringFormat sf;
    sf.SetAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::RectF rf(0.0f, 0.0f, static_cast<Gdiplus::REAL>(w), static_cast<Gdiplus::REAL>(h));
    g.DrawString(L"Ctrl + Shift + Del to calibrate", -1, &font, rf, &sf, &textBrush);

    m_surface.commit(m_hwnd, x, y);
}

// ---------------- CalibrationOverlay ----------------

LRESULT CALLBACK CalibrationOverlay::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    return defaultOverlayWndProc(hwnd, msg, wParam, lParam);
}

bool CalibrationOverlay::create(HINSTANCE hInst) {
    if (m_hwnd) return true;
    m_hwnd = createLayeredOverlayWindow(hInst, L"MD_CalibOverlay", &CalibrationOverlay::wndProc);
    return m_hwnd != nullptr;
}

void CalibrationOverlay::destroy() {
    m_surface.cleanup();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    m_visible = false;
}

void CalibrationOverlay::show(const ScreenRect& dotaBounds) {
    if (!m_hwnd || !dotaBounds.isValid(100)) return;
    render(dotaBounds, false, POINT{0, 0}, POINT{0, 0});
    showTopmostNoActivate(m_hwnd);
    m_visible = true;
}

void CalibrationOverlay::updateDrag(const ScreenRect& dotaBounds, bool dragging, POINT startPt, POINT curPt) {
    if (!m_hwnd || !dotaBounds.isValid(100)) return;
    render(dotaBounds, dragging, startPt, curPt);
    if (!m_visible) {
        showTopmostNoActivate(m_hwnd);
        m_visible = true;
    }
}

void CalibrationOverlay::hide() {
    if (m_hwnd && m_visible) {
        ShowWindow(m_hwnd, SW_HIDE);
    }
    m_visible = false;
    m_surface.cleanup();
}

bool CalibrationOverlay::isVisible() const { return m_visible; }

void CalibrationOverlay::render(const ScreenRect& dotaBounds, bool dragging, POINT startPt, POINT curPt) {
    const int w = dotaBounds.width();
    const int h = dotaBounds.height();
    if (!m_surface.ensureSize(w, h)) return;

    Gdiplus::Graphics g(m_surface.memDc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    const Gdiplus::Color scrimColor(115, 8, 11, 16);
    Gdiplus::SolidBrush scrimBrush(scrimColor);

    int sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0;
    bool hasRect = false;
    if (dragging) {
        sx0 = std::clamp(static_cast<int>(std::min(startPt.x, curPt.x) - dotaBounds.left), 0, w - 1);
        sy0 = std::clamp(static_cast<int>(std::min(startPt.y, curPt.y) - dotaBounds.top), 0, h - 1);
        sx1 = std::clamp(static_cast<int>(std::max(startPt.x, curPt.x) - dotaBounds.left), 0, w);
        sy1 = std::clamp(static_cast<int>(std::max(startPt.y, curPt.y) - dotaBounds.top), 0, h);
        hasRect = (sx1 > sx0 && sy1 > sy0);
    }

    if (hasRect) {
        Gdiplus::Region reg(Gdiplus::Rect(0, 0, w, h));
        reg.Exclude(Gdiplus::Rect(sx0, sy0, sx1 - sx0, sy1 - sy0));
        g.FillRegion(&scrimBrush, &reg);

        Gdiplus::Pen borderPen(Gdiplus::Color(255, 88, 224, 162), 2.0f);
        g.DrawRectangle(&borderPen, static_cast<Gdiplus::REAL>(sx0), static_cast<Gdiplus::REAL>(sy0),
                        static_cast<Gdiplus::REAL>(sx1 - sx0), static_cast<Gdiplus::REAL>(sy1 - sy0));

        const int bw = sx1 - sx0;
        const int bh = sy1 - sy0;
        wchar_t sizeLabel[64] = {};
        swprintf_s(sizeLabel, L"%d x %d px", bw, bh);

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font szFont(&ff, 12.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        const int pillW = 100;
        const int pillH = 24;
        const int pillX = std::clamp(sx0 + (bw - pillW) / 2, 4, std::max(4, w - pillW - 4));
        const int pillY = (sy0 >= pillH + 10) ? (sy0 - pillH - 6) : std::min(h - pillH - 4, sy1 + 6);

        fillAndStrokeRounded(g, static_cast<Gdiplus::REAL>(pillX), static_cast<Gdiplus::REAL>(pillY),
                             static_cast<Gdiplus::REAL>(pillW), static_cast<Gdiplus::REAL>(pillH), 6.0f,
                             Gdiplus::Color(220, 16, 20, 26),
                             Gdiplus::Color(220, 88, 224, 162), 1.2f);
        Gdiplus::SolidBrush lblBrush(Gdiplus::Color(255, 235, 245, 255));
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(sizeLabel, -1, &szFont,
                     Gdiplus::RectF(static_cast<Gdiplus::REAL>(pillX), static_cast<Gdiplus::REAL>(pillY),
                                    static_cast<Gdiplus::REAL>(pillW), static_cast<Gdiplus::REAL>(pillH)),
                     &sf, &lblBrush);
    } else {
        g.FillRectangle(&scrimBrush, 0, 0, w, h);
    }

    const int banW = std::min(460, std::max(260, w - 32));
    const int banH = 44;
    const int banX = (w - banW) / 2;
    const int banY = 24;
    fillAndStrokeRounded(g, static_cast<Gdiplus::REAL>(banX), static_cast<Gdiplus::REAL>(banY),
                         static_cast<Gdiplus::REAL>(banW), static_cast<Gdiplus::REAL>(banH), 9.0f,
                         Gdiplus::Color(230, 16, 20, 26),
                         Gdiplus::Color(220, 212, 168, 67), 1.5f);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font banFont(&ff, 13.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush banBrush(Gdiplus::Color(255, 242, 246, 252));
    Gdiplus::StringFormat sf;
    sf.SetAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    g.DrawString(L"Drag to select minimap drawable area   |   Esc to cancel", -1, &banFont,
                 Gdiplus::RectF(static_cast<Gdiplus::REAL>(banX), static_cast<Gdiplus::REAL>(banY),
                                static_cast<Gdiplus::REAL>(banW), static_cast<Gdiplus::REAL>(banH)),
                 &sf, &banBrush);

    m_surface.commit(m_hwnd, dotaBounds.left, dotaBounds.top);
}

// ---------------- ConfirmationOverlay ----------------

LRESULT CALLBACK ConfirmationOverlay::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    return defaultOverlayWndProc(hwnd, msg, wParam, lParam);
}

bool ConfirmationOverlay::create(HINSTANCE hInst) {
    if (m_hwnd) return true;
    m_hwnd = createLayeredOverlayWindow(hInst, L"MD_ConfirmOverlay", &ConfirmationOverlay::wndProc);
    return m_hwnd != nullptr;
}

void ConfirmationOverlay::destroy() {
    m_surface.cleanup();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    m_visible = false;
}

void ConfirmationOverlay::showAboveMinimap(const ScreenRect& calRect, const ScreenRect& dotaBounds) {
    if (!m_hwnd || !calRect.isValid(36) || !dotaBounds.isValid(100)) return;
    render(calRect, dotaBounds);
    showTopmostNoActivate(m_hwnd);
    m_visible = true;
}

void ConfirmationOverlay::hide() {
    if (m_hwnd && m_visible) {
        ShowWindow(m_hwnd, SW_HIDE);
    }
    m_visible = false;
    m_surface.cleanup();
}

bool ConfirmationOverlay::isVisible() const { return m_visible; }

void ConfirmationOverlay::render(const ScreenRect& calRect, const ScreenRect& dotaBounds) {
    const int maxAvailW = std::max(180, dotaBounds.width() - 16);
    const int cardW = std::clamp(std::max(calRect.width(), 230), 210, std::min(280, maxAvailW));
    const int cardH = 46;

    int cardX = calRect.left + (calRect.width() - cardW) / 2;
    cardX = std::clamp(cardX, dotaBounds.left + 6, std::max(dotaBounds.left + 6, dotaBounds.right - cardW - 6));

    int cardY = calRect.top - cardH - 14;
    if (cardY < dotaBounds.top + 6) {
        cardY = std::min(dotaBounds.bottom - cardH - 6, calRect.bottom + 14);
    }

    if (!m_surface.ensureSize(cardW, cardH)) return;

    Gdiplus::Graphics g(m_surface.memDc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    fillAndStrokeRounded(g, 1.0f, 1.0f, static_cast<Gdiplus::REAL>(cardW - 2), static_cast<Gdiplus::REAL>(cardH - 2), 7.0f,
                         Gdiplus::Color(205, 14, 18, 24),
                         Gdiplus::Color(205, 212, 168, 67), 1.2f);

    const Gdiplus::REAL fontSize = std::clamp(static_cast<Gdiplus::REAL>(cardW) / 20.5f, 10.0f, 12.0f);
    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font font(&ff, fontSize, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush lineBrush(Gdiplus::Color(255, 242, 246, 252));
    Gdiplus::StringFormat sf;
    sf.SetAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    const Gdiplus::REAL halfH = static_cast<Gdiplus::REAL>(cardH - 6) * 0.5f;
    g.DrawString(L"Ctrl + Shift + Enter: Draw", -1, &font,
                 Gdiplus::RectF(4.0f, 3.0f, static_cast<Gdiplus::REAL>(cardW - 8), halfH),
                 &sf, &lineBrush);
    g.DrawString(L"Ctrl + Shift + Del: Recalibrate", -1, &font,
                 Gdiplus::RectF(4.0f, 3.0f + halfH, static_cast<Gdiplus::REAL>(cardW - 8), halfH),
                 &sf, &lineBrush);

    m_surface.commit(m_hwnd, cardX, cardY);
}

// ---------------- InputOverlay ----------------

LRESULT CALLBACK InputOverlay::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    return defaultOverlayWndProc(hwnd, msg, wParam, lParam);
}

bool InputOverlay::create(HINSTANCE hInst) {
    if (m_hwnd) return true;
    m_hwnd = createLayeredOverlayWindow(hInst, L"MD_InputOverlay", &InputOverlay::wndProc);
    return m_hwnd != nullptr;
}

void InputOverlay::destroy() {
    m_surface.cleanup();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    m_visible = false;
    m_planValid = false;
    shutdownEmojiIcons();
}

void InputOverlay::showForMinimap(const ScreenRect& calRect,
                                  const ScreenRect& dotaBounds,
                                  const std::wstring& text,
                                  const TimingConfig& timing) {
    if (!m_hwnd || !calRect.isValid(36)) return;
    m_calRect = calRect;
    m_dotaBounds = dotaBounds;
    m_text = text;
    m_timing = timing;
    m_caretOn = true;
    m_planValid = false;
    m_visible = true;
    render();
    showTopmostNoActivate(m_hwnd);
}

void InputOverlay::rebuildLayout() {
    const auto& dotaBounds = m_dotaBounds;
    const auto& calRect = m_calRect;
    const int maxW = std::max(200, dotaBounds.width() - 16);
    const int maxH = std::max(180, dotaBounds.height() - 16);
    const int dlgW = std::min(366, maxW);
    // Keep the last grid row above the footer on a short client.
    const int cellH = std::clamp((maxH - 183) / 5, 12, 42);
    const int dlgH = std::min(m_library ? 429 + 5*cellH : 377, maxH);

    int x = calRect.left + (calRect.width() - dlgW) / 2;
    x = std::clamp(x, dotaBounds.left + 8, std::max(dotaBounds.left + 8, dotaBounds.right - dlgW - 8));

    int y = calRect.top - dlgH - 12;
    if (y < dotaBounds.top + 8) {
        y = calRect.bottom + 12;
        if (y + dlgH > dotaBounds.bottom - 8) {
            y = dotaBounds.top + (dotaBounds.height() - dlgH) / 2;
        }
    }

    m_dialogRect = {x, y, x + dlgW, y + dlgH};
    m_actionRects.fill({});
    m_previewTop = 135;
    m_actionRects[TextField] = {12,32,dlgW-12,66};
    const int available = dlgW-24;
    const int moreWidth = available < 240 ? 36 : 49;
    const int slotW = (available-moreWidth-5)/6;
    for (int i=0;i<6;++i)
        m_actionRects[FirstPin+i] = {12+i*slotW,73,10+(i+1)*slotW,108};
    m_actionRects[MoreEmojis] = {dlgW-12-moreWidth,73,dlgW-12,108};
    if (m_library) {
        if (m_mouseAvailable) {
            m_actionRects[EditPins] = {dlgW-94,114,dlgW-12,137};
            if (m_editing) m_actionRects[ResetPins] = {dlgW-152,114,dlgW-98,137};
        }
        const int gw = (dlgW-24)/6;
        for (int i=0;i<kEmojiCount;++i) {
            const int cx = 12+(i%6)*gw, cy = 142+(i/6)*cellH;
            m_actionRects[FirstEmoji+i] = {cx,cy,cx+gw-3,cy+cellH-3};
        }
        m_previewTop = 148+5*cellH;
    }
    if (m_mouseAvailable && isEmoji() && !m_editing) m_actionRects[ConfirmDraw] = {dlgW-89,dlgH-32,dlgW-12,dlgH-7};
}

void InputOverlay::beginSession(const EmojiPins& pins, bool mouseAvailable) {
    m_pins = normalizeEmojiPins(pins);
    m_mouseAvailable = mouseAvailable;
    m_library = m_editing = m_pinSaveError = false;
    m_pinSlot = -1;
    m_focus = TextField;
    m_planValid = false;
}

bool InputOverlay::matchesPlacement(const ScreenRect& calRect, const ScreenRect& dotaBounds) const {
    return sameRect(m_calRect,calRect) && sameRect(m_dotaBounds,dotaBounds);
}

void InputOverlay::updatePlacement(const ScreenRect& calRect, const ScreenRect& dotaBounds) {
    if (!m_visible || matchesPlacement(calRect,dotaBounds)) return;
    m_calRect=calRect;
    m_dotaBounds=dotaBounds;
    m_planValid=false;
    render();
}

bool InputOverlay::containsPoint(POINT p) const {
    return m_visible && p.x>=m_dialogRect.left && p.x<m_dialogRect.right &&
           p.y>=m_dialogRect.top && p.y<m_dialogRect.bottom;
}

int InputOverlay::hitAction(POINT p) const {
    if (!m_mouseAvailable || !containsPoint(p)) return NoAction;
    p.x-=m_dialogRect.left; p.y-=m_dialogRect.top;
    for (size_t i=1;i<m_actionRects.size();++i) {
        const auto& r=m_actionRects[i];
        if (p.x>=r.left && p.x<r.right && p.y>=r.top && p.y<r.bottom) return static_cast<int>(i);
    }
    return NoAction;
}

int InputOverlay::selectedEmoji() const {
    if (m_editing) return kNoEmoji;
    if (m_focus>=FirstPin && m_focus<FirstPin+6)
        return emojiIndex(m_pins[static_cast<size_t>(m_focus-FirstPin)]);
    if (m_library && m_focus>=FirstEmoji && m_focus<FirstEmoji+kEmojiCount)
        return m_focus-FirstEmoji;
    return kNoEmoji;
}

void InputOverlay::setFocus(int action) {
    if (m_focus==action) return;
    m_focus=action;
    m_planValid=false;
    m_caretOn=true;
}

void InputOverlay::moveFocus(UINT arrow) {
    if (!m_visible || m_editing) return;
    int next=m_focus;
    if (m_focus==TextField) {
        if (arrow==VK_RIGHT) next=FirstPin;
        else if (arrow==VK_LEFT) next=MoreEmojis;
        else if (arrow==VK_DOWN) next=FirstPin+3;
    } else if (m_focus==MoreEmojis || (m_focus>=FirstPin && m_focus<FirstPin+6)) {
        const int pos=m_focus==MoreEmojis ? 6 : m_focus-FirstPin;
        if (arrow==VK_UP) next=TextField;
        else if (arrow==VK_DOWN && m_library) next=FirstEmoji+(pos%6);
        else if (arrow==VK_LEFT || arrow==VK_RIGHT) {
            const int wrap=(pos+(arrow==VK_LEFT ? 6 : 1))%7;
            next=wrap==6 ? MoreEmojis : FirstPin+wrap;
        }
    } else if (m_library && m_focus>=FirstEmoji && m_focus<FirstEmoji+kEmojiCount) {
        const int index=m_focus-FirstEmoji;
        if (arrow==VK_LEFT && index%6>0) --next;
        if (arrow==VK_RIGHT && index%6<5 && index+1<kEmojiCount) ++next;
        if (arrow==VK_DOWN && index+6<kEmojiCount) next+=6;
        if (arrow==VK_UP) {
            if (index>=6) next-=6;
            else { m_library=false; next=MoreEmojis; }
        }
    }
    if (next!=m_focus) {
        if (next==MoreEmojis) m_library=false;
        setFocus(next);
        render();
    }
}

InputConfirmation InputOverlay::confirmFocus() {
    if (!m_visible || m_editing) return InputConfirmation::None;
    if (m_focus==MoreEmojis) {
        if (!m_library) applyAction(MoreEmojis);
        else { setFocus(FirstEmoji); render(); }
        return InputConfirmation::None;
    }
    if (isEmoji()) return InputConfirmation::Emoji;
    return m_focus==TextField ? InputConfirmation::Text : InputConfirmation::None;
}

bool InputOverlay::applyAction(int action) {
    if (!m_visible) return false;
    bool pinsChanged=false;
    m_pinSaveError=false;
    if (action == TextField) {
        m_editing=false;
        m_pinSlot=-1;
        setFocus(TextField);
    } else if (action == MoreEmojis) {
        m_library=!m_library;
        if (!m_library) { m_editing=false; m_pinSlot=-1; }
        setFocus(m_library ? FirstEmoji : MoreEmojis);
    } else if (action==EditPins && m_library && m_mouseAvailable) {
        m_editing=!m_editing;
        m_pinSlot=-1;
        setFocus(m_editing ? MoreEmojis : FirstEmoji);
    } else if (action==ResetPins && m_editing) {
        pinsChanged=m_pins!=defaultEmojiPins();
        m_pins=defaultEmojiPins();
        m_pinSlot=-1;
    } else if (action>=FirstPin && action<FirstPin+6) {
        const int slot=action-FirstPin;
        if (m_editing) m_pinSlot=slot;
        else setFocus(action);
    } else if (action>=FirstEmoji && action<FirstEmoji+kEmojiCount && m_library) {
        const int emoji=action-FirstEmoji;
        if (m_editing) {
            if (m_pinSlot>=0) {
                pinsChanged=replaceEmojiPin(m_pins,static_cast<size_t>(m_pinSlot),emoji);
                m_pinSlot=-1;
            }
        } else {
            setFocus(action);
        }
    }
    render();
    return pinsChanged;
}

void InputOverlay::revertPins(const EmojiPins& pins) {
    m_pins=pins;
    m_pinSaveError=true;
    if (m_visible) render();
}

void InputOverlay::updateText(const std::wstring& text) {
    if (m_text != text) {
        m_text = text;
        m_planValid = false;
    }
    m_editing=false;
    m_pinSlot=-1;
    setFocus(TextField);
    m_caretOn = true;
    if (m_visible) {
        render();
    }
}

void InputOverlay::toggleCaret() {
    m_caretOn = !m_caretOn;
    if (m_visible && m_focus==TextField && !m_editing) {
        render();
    }
}

void InputOverlay::hide() {
    if (m_hwnd && m_visible) {
        ShowWindow(m_hwnd, SW_HIDE);
    }
    m_visible = false;
    m_surface.cleanup();
}

bool InputOverlay::isVisible() const { return m_visible; }

void InputOverlay::ensurePlanUpToDate() {
    if (m_planValid && m_cachedText == m_text && sameRect(m_cachedCalRect, m_calRect)) {
        return;
    }
    m_cachedText = m_text;
    m_cachedCalRect = m_calRect;
    // showForMinimap invalidates the cache whenever it installs a timing configuration.
    const int emoji=selectedEmoji();
    if (emoji!=kNoEmoji) m_cachedPlan=planEmoji(emoji,m_calRect);
    else if (m_focus==TextField) m_cachedPlan=planDrawing(m_text,m_calRect,m_timing);
    else m_cachedPlan=DrawingPlan{};
    m_cachedEst = estimateExecution(m_cachedPlan, m_timing);
    m_planValid = true;
    ++m_planComputeCount;
}

void InputOverlay::render() {
    rebuildLayout();
    const int w = m_dialogRect.width();
    const int h = m_dialogRect.height();
    if (w <= 0 || h <= 0) return;

    ensurePlanUpToDate();
    if (!m_surface.ensureSize(w, h)) return;

    Gdiplus::Graphics g(m_surface.memDc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    fillAndStrokeRounded(g, 1.5f, 1.5f, static_cast<Gdiplus::REAL>(w - 3), static_cast<Gdiplus::REAL>(h - 3), 10.0f,
                         Gdiplus::Color(235, 16, 20, 26),
                         Gdiplus::Color(230, 212, 168, 67), 1.5f);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font titleFont(&ff, 11.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font metaFont(&ff, 11.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font inputFont(&ff, 14.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font hintFont(&ff, 11.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

    Gdiplus::SolidBrush goldBrush(Gdiplus::Color(255, 224, 184, 88));
    Gdiplus::SolidBrush dimBrush(Gdiplus::Color(255, 148, 160, 176));
    Gdiplus::SolidBrush textBrush(Gdiplus::Color(255, 244, 247, 252));

    const int pad = 12;
    const DrawingPlan& plan = m_cachedPlan;

    // Header + execution duration estimate from actual timing model
    g.DrawString(L"MINIMAP DRAWER", -1, &titleFont,
                 Gdiplus::PointF(static_cast<Gdiplus::REAL>(pad), 10.0f), &goldBrush);
    if (!plan.strokes.empty()) {
        wchar_t stats[80] = {};
        swprintf_s(stats, L"%.0fpx | %zu st | ~%.1fs",
                   plan.glyphHeightPx, plan.strokes.size(), m_cachedEst.durationMs / 1000.0);
        Gdiplus::StringFormat sfRight;
        sfRight.SetAlignment(Gdiplus::StringAlignmentFar);
        g.DrawString(stats, -1, &metaFont,
                     Gdiplus::RectF(static_cast<Gdiplus::REAL>(pad), 10.0f,
                                    static_cast<Gdiplus::REAL>(w - pad * 2), 18.0f),
                     &sfRight, &dimBrush);
    }

    // Input field box
    const int boxY = 32;
    const int boxH = 34;
    fillAndStrokeRounded(g, static_cast<Gdiplus::REAL>(pad), static_cast<Gdiplus::REAL>(boxY),
                         static_cast<Gdiplus::REAL>(w - pad * 2), static_cast<Gdiplus::REAL>(boxH), 6.0f,
                         Gdiplus::Color(255, 10, 13, 18),
                         m_focus==TextField && !m_editing ? Gdiplus::Color(255, 91, 161, 248)
                                                        : Gdiplus::Color(255, 66, 80, 97),
                         m_focus==TextField && !m_editing ? 1.8f : 1.2f);

    Gdiplus::StringFormat sfInput;
    sfInput.SetAlignment(Gdiplus::StringAlignmentNear);
    sfInput.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfInput.SetTrimming(Gdiplus::StringTrimmingNone);
    sfInput.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    const bool showCaret=m_caretOn && m_focus==TextField && !m_editing;
    std::wstring displayStr = m_text;
    if (displayStr.empty()) {
        Gdiplus::StringFormat sfPh;
        sfPh.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(showCaret ? L"| TYPE MESSAGE..." : L"  TYPE MESSAGE...", -1, &inputFont,
                     Gdiplus::RectF(static_cast<Gdiplus::REAL>(pad + 8), static_cast<Gdiplus::REAL>(boxY),
                                    static_cast<Gdiplus::REAL>(w - pad * 2 - 16), static_cast<Gdiplus::REAL>(boxH)),
                     &sfPh, &dimBrush);
    } else {
        if (displayStr.size() > 26) {
            displayStr = L"..." + displayStr.substr(displayStr.size() - 24);
        }
        if (showCaret) {
            displayStr.push_back(L'|');
        }
        g.DrawString(displayStr.c_str(), -1, &inputFont,
                     Gdiplus::RectF(static_cast<Gdiplus::REAL>(pad + 8), static_cast<Gdiplus::REAL>(boxY),
                                    static_cast<Gdiplus::REAL>(w - pad * 2 - 16), static_cast<Gdiplus::REAL>(boxH)),
                     &sfInput, &textBrush);
    }

    auto centered = [&](const wchar_t* label,const ScreenRect& r,const Gdiplus::Font& font,
                        const Gdiplus::SolidBrush& brush) {
        Gdiplus::StringFormat format;
        format.SetAlignment(Gdiplus::StringAlignmentCenter);
        format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        format.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        g.DrawString(label,-1,&font,Gdiplus::RectF(float(r.left),float(r.top),float(r.width()),float(r.height())), &format,&brush);
    };
    auto button = [&](int action,const wchar_t* label,bool active) {
        const auto& r=m_actionRects[static_cast<size_t>(action)];
        if (r.width()<=0) return;
        fillAndStrokeRounded(g,float(r.left),float(r.top),float(r.width()),float(r.height()),5.f,
            active?Gdiplus::Color(255,54,49,29):Gdiplus::Color(255,25,32,42),
            active?Gdiplus::Color(255,246,202,98):Gdiplus::Color(255,66,80,97),active?1.8f:1.2f);
        if (label) centered(label,r,metaFont,active?goldBrush:textBrush);
    };
    auto icon = [&](int action,int emoji,bool active,bool labeled) {
        if (emoji<0) return;
        const auto& r=m_actionRects[static_cast<size_t>(action)];
        button(action,nullptr,active);
        const auto* name=emojiCatalog()[static_cast<size_t>(emoji)].name;
        const int size=std::min(r.width()-3,r.height()-(labeled?11:2));
        if (size<=0) return;
        if (!drawEmojiIcon(g,emoji,r.left+(r.width()-size)/2,r.top+1,size)) {
            centered(name,r,metaFont,textBrush);
        } else if (labeled && r.height()>=30) {
            const Gdiplus::Font tiny(&ff,9.f,Gdiplus::FontStyleRegular,Gdiplus::UnitPixel);
            centered(name,{r.left,r.bottom-13,r.right,r.bottom-1},tiny,textBrush);
        }
    };
    {
        for (int i=0;i<6;++i) {
            const int emoji=emojiIndex(m_pins[static_cast<size_t>(i)]);
            icon(FirstPin+i,emoji,m_editing ? i==m_pinSlot : m_focus==FirstPin+i,false);
        }
        button(MoreEmojis,m_library?L"Hide":L"More",!m_editing && m_focus==MoreEmojis);
        if (m_library) {
            button(EditPins,m_editing?L"Done":L"Edit Pins",false);
            if (m_editing) button(ResetPins,L"Reset",false);
            for (int i=0;i<kEmojiCount;++i) icon(FirstEmoji+i,i,!m_editing && m_focus==FirstEmoji+i,true);
        }
        const wchar_t* status=L"Pinned reactions";
        if (m_pinSaveError) status=L"Could not save pins";
        else if (m_editing) status=m_pinSlot<0 ? L"Choose a pin" : L"Choose replacement";
        else if (isEmoji()) status=emojiCatalog()[static_cast<size_t>(selectedEmoji())].name;
        const int statusW=m_library ? (m_editing?w-170:w-108) : w-24;
        g.DrawString(status,-1,&metaFont,Gdiplus::RectF(12.f,116.f,float(statusW),17.f),nullptr,
                     (isEmoji() || m_editing)?&goldBrush:&dimBrush);
    }

    // Real-time preview viewport scaled proportionally to calibrated minimap aspect ratio
    const int availTop = m_previewTop;
    const int footerH = 34;
    const int availW = std::max(40, w - pad * 2);
    const int availH = std::max(40, h - availTop - footerH - 6);

    const double mapAspect = static_cast<double>(m_calRect.width()) /
                             static_cast<double>(std::max(1, m_calRect.height()));
    int prevW = availW;
    int prevH = static_cast<int>(std::lround(static_cast<double>(prevW) / mapAspect));
    if (prevH > availH) {
        prevH = availH;
        prevW = static_cast<int>(std::lround(static_cast<double>(prevH) * mapAspect));
    }
    prevW = std::max(32, prevW);
    prevH = std::max(32, prevH);
    const int prevX = (w - prevW) / 2;
    const int prevY = availTop + (availH - prevH) / 2;

    if (h-availTop-footerH >= 35) {
    fillAndStrokeRounded(g, static_cast<Gdiplus::REAL>(prevX), static_cast<Gdiplus::REAL>(prevY),
                         static_cast<Gdiplus::REAL>(prevW), static_cast<Gdiplus::REAL>(prevH), 6.0f,
                         Gdiplus::Color(255, 13, 19, 24),
                         Gdiplus::Color(170, 62, 78, 96), 1.0f);

    {
        Gdiplus::Pen gridPen(Gdiplus::Color(40, 120, 145, 170), 1.0f);
        g.DrawLine(&gridPen, static_cast<Gdiplus::REAL>(prevX + 4), static_cast<Gdiplus::REAL>(prevY + 4),
                   static_cast<Gdiplus::REAL>(prevX + prevW - 4), static_cast<Gdiplus::REAL>(prevY + prevH - 4));
        g.DrawLine(&gridPen, static_cast<Gdiplus::REAL>(prevX + prevW / 2), static_cast<Gdiplus::REAL>(prevY + 4),
                   static_cast<Gdiplus::REAL>(prevX + prevW / 2), static_cast<Gdiplus::REAL>(prevY + prevH - 4));
        g.DrawLine(&gridPen, static_cast<Gdiplus::REAL>(prevX + 4), static_cast<Gdiplus::REAL>(prevY + prevH / 2),
                   static_cast<Gdiplus::REAL>(prevX + prevW - 4), static_cast<Gdiplus::REAL>(prevY + prevH / 2));
    }

    if (!plan.strokes.empty()) {
        const double sx = static_cast<double>(prevW) / static_cast<double>(m_calRect.width());
        const double sy = static_cast<double>(prevH) / static_cast<double>(m_calRect.height());

        Gdiplus::Pen glowPen(Gdiplus::Color(85, 88, 232, 168), 4.0f);
        glowPen.SetStartCap(Gdiplus::LineCapRound);
        glowPen.SetEndCap(Gdiplus::LineCapRound);
        glowPen.SetLineJoin(Gdiplus::LineJoinRound);

        Gdiplus::Pen inkPen(Gdiplus::Color(255, 120, 248, 186), 1.9f);
        inkPen.SetStartCap(Gdiplus::LineCapRound);
        inkPen.SetEndCap(Gdiplus::LineCapRound);
        inkPen.SetLineJoin(Gdiplus::LineJoinRound);

        std::vector<Gdiplus::PointF> pts;
        for (const auto& s : plan.strokes) {
            if (s.size() < 2) continue;
            pts.clear();
            pts.reserve(s.size());
            for (const auto& p : s) {
                float px = static_cast<float>(prevX + (p.x - m_calRect.left) * sx);
                float py = static_cast<float>(prevY + (p.y - m_calRect.top) * sy);
                pts.push_back(Gdiplus::PointF(px, py));
            }
            g.DrawLines(&glowPen, pts.data(), static_cast<INT>(pts.size()));
            g.DrawLines(&inkPen, pts.data(), static_cast<INT>(pts.size()));
        }
    }

    }
    Gdiplus::StringFormat sfFoot;
    sfFoot.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfFoot.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    const wchar_t* hint = m_editing ? L"Esc: Cancel" :
        m_focus==MoreEmojis ? L"Enter to open  \u00b7  Esc to cancel" :
        isEmoji() ? L"Arrow keys to select  \u00b7  Enter to draw" : L"Enter to draw  \u00b7  \u2193 Emojis";
    const int footW=m_mouseAvailable && isEmoji() ? w-108 : w-pad*2;
    g.DrawString(hint, -1, &hintFont,
                 Gdiplus::RectF(static_cast<Gdiplus::REAL>(pad), static_cast<Gdiplus::REAL>(h - footerH - 2),
                                static_cast<Gdiplus::REAL>(footW), static_cast<Gdiplus::REAL>(footerH)),
                 &sfFoot, &dimBrush);
    button(ConfirmDraw,L"Draw",false);

    g.Flush(Gdiplus::FlushIntentionSync);
    m_surface.commit(m_hwnd, m_dialogRect.left, m_dialogRect.top);
}

} // namespace md
