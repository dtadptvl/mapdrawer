#include "config.hpp"
#include "dota_window.hpp"
#include "font.hpp"
#include "hook_input.hpp"
#include "input_engine.hpp"
#include "layout.hpp"
#include "overlay_windows.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond);       \
            ++g_failures;                                                                \
        }                                                                                \
    } while (0)

int getEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    std::vector<BYTE> buf(size);
    auto* pInfo = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    Gdiplus::GetImageEncoders(num, size, pInfo);
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pInfo[j].MimeType, format) == 0) {
            *pClsid = pInfo[j].Clsid;
            return static_cast<int>(j);
        }
    }
    return -1;
}

void renderPlanToPng(const md::DrawingPlan& plan, const wchar_t* title, const wchar_t* outPath) {
    const int w = std::max(100, plan.targetRect.width());
    const int h = std::max(100, plan.targetRect.height());

    Gdiplus::Bitmap bmp(w, h, PixelFormat32bppARGB);
    Gdiplus::Graphics g(&bmp);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.Clear(Gdiplus::Color(255, 16, 22, 28));

    // Faint minimap border & river diagonal
    Gdiplus::Pen borderPen(Gdiplus::Color(180, 90, 110, 130), 1.0f);
    g.DrawRectangle(&borderPen, 0, 0, w - 1, h - 1);
    Gdiplus::Pen gridPen(Gdiplus::Color(40, 120, 150, 180), 1.0f);
    g.DrawLine(&gridPen, 0, 0, w, h);

    // Draw strokes exactly as executed
    Gdiplus::Pen inkPen(Gdiplus::Color(255, 110, 246, 178), 2.4f);
    inkPen.SetStartCap(Gdiplus::LineCapRound);
    inkPen.SetEndCap(Gdiplus::LineCapRound);
    inkPen.SetLineJoin(Gdiplus::LineJoinRound);

    for (const auto& s : plan.strokes) {
        if (s.size() < 2) continue;
        std::vector<Gdiplus::PointF> pts;
        pts.reserve(s.size());
        for (const auto& p : s) {
            pts.push_back(Gdiplus::PointF(
                static_cast<float>(p.x - plan.targetRect.left),
                static_cast<float>(p.y - plan.targetRect.top)));
        }
        g.DrawLines(&inkPen, pts.data(), static_cast<INT>(pts.size()));
    }

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font font(&ff, 10.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush lblBrush(Gdiplus::Color(180, 200, 210, 220));
    wchar_t label[128] = {};
    swprintf_s(label, L"%s (%.0fpx, %zu st)", title, plan.glyphHeightPx, plan.strokes.size());
    g.DrawString(label, -1, &font, Gdiplus::PointF(4.0f, 2.0f), &lblBrush);

    CLSID clsid{};
    if (getEncoderClsid(L"image/png", &clsid) >= 0) {
        bmp.Save(outPath, &clsid, nullptr);
    }
}

void testFontAndNormalization() {
    for (wchar_t c = L'A'; c <= L'Z'; ++c) {
        CHECK(md::getGlyph(c) != nullptr);
        wchar_t lower = static_cast<wchar_t>(c - L'A' + L'a');
        CHECK(md::getGlyph(lower) == md::getGlyph(c));
    }
    for (wchar_t c = L'0'; c <= L'9'; ++c) {
        CHECK(md::getGlyph(c) != nullptr);
    }
    CHECK(md::normalizeInputText(L"  go   roshan! ") == L"GO ROSHAN!");
    CHECK(md::normalizeInputText(L"stop feeding mid") == L"STOP FEEDING MID");
    CHECK(md::normalizeInputText(L"   ") == L"");
}

void testLayoutAndGeometry() {
    const md::ScreenRect map1080{15, 816, 275, 1072}; // 260x256
    const std::vector<std::wstring> samples = {
        L"I HAVE A BIG DICK",
        L"DO U GET IT?",
        L"BUY BKB",
        L"UNDERSTAND",
        L"IIII",
        L"LLLL",
        L"VVVV",
        L"OOOO",
        L"HHHH",
        L"BBBB",
        L"HI HI HI",
        L"FEEDER",
        L"GO ROSHAN",
        L"STOP FEEDING MID",
        L"PUSH TOP TOWER NOW OR LOSE",
        L"ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789"
    };

    md::TimingConfig sparseCfg;
    sparseCfg.interpolationMode = 0;
    sparseCfg.holdCtrlThroughout = true;
    sparseCfg.moveStepPx = 18.0;
    sparseCfg.moveStepMs = 8;
    md::TimingConfig vertexCfg = sparseCfg;
    vertexCfg.interpolationMode = 1;
    md::TimingConfig denseCfg = sparseCfg;
    denseCfg.interpolationMode = 2;
    denseCfg.moveStepPx = 5.0;
    denseCfg.moveStepMs = 10;

    for (const auto& msg : samples) {
        md::DrawingPlan plan = md::planDrawing(msg, map1080);
        CHECK(!plan.lines.empty());
        CHECK(!plan.strokes.empty());
        CHECK(plan.glyphHeightPx >= 10.0);
        CHECK(plan.glyphWidthScalePx >= 4.0);
        CHECK(plan.glyphHeightPx <= plan.glyphWidthScalePx * 1.46 + 1e-6);

        // Verify reading order and non-space character integrity (allowing smart long-word splits)
        std::wstring rejoinedNoSpaces;
        for (const auto& line : plan.lines) {
            for (wchar_t c : line) {
                if (c != L' ') rejoinedNoSpaces.push_back(c);
            }
        }
        std::wstring msgNoSpaces;
        for (wchar_t c : msg) {
            if (c != L' ') msgNoSpaces.push_back(c);
        }
        CHECK(rejoinedNoSpaces == msgNoSpaces);

        // Verify all coordinates stay strictly inside calibrated region and check symmetry
        double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;
        for (const auto& s : plan.strokes) {
            CHECK(s.size() >= 2);
            for (const auto& p : s) {
                CHECK(p.x >= map1080.left && p.x <= map1080.right - 1);
                CHECK(p.y >= map1080.top && p.y <= map1080.bottom - 1);
                minX = std::min(minX, p.x);
                maxX = std::max(maxX, p.x);
                minY = std::min(minY, p.y);
                maxY = std::max(maxY, p.y);
            }
        }
        double centerOffsetX = std::abs(((minX + maxX) * 0.5) - ((map1080.left + map1080.right) * 0.5));
        double centerOffsetY = std::abs(((minY + maxY) * 0.5) - ((map1080.top + map1080.bottom) * 0.5));
        CHECK(centerOffsetX < 18.0);
        CHECK(centerOffsetY < 18.0);

        auto estSparse = md::estimateExecution(plan, sparseCfg);
        auto estVertex = md::estimateExecution(plan, vertexCfg);
        auto estDense = md::estimateExecution(plan, denseCfg);
        CHECK(estSparse.inputEvents <= estDense.inputEvents);
        CHECK(estVertex.inputEvents <= estSparse.inputEvents);
        CHECK(estSparse.durationMs <= estDense.durationMs + 1.0);

        std::printf("Layout \"%ls\": lines=%zu scale=%.1fx%.1fpx strokes=%zu ink=%.0fpx est=%.2fs ev=%zu\n",
                    msg.c_str(), plan.lines.size(), plan.glyphWidthScalePx, plan.glyphHeightPx,
                    plan.strokes.size(), plan.totalInkPx, estSparse.durationMs / 1000.0, estSparse.inputEvents);
    }

    // Verify repeated glyph consistency (same stroke count per glyph, monotonically advancing left-to-right)
    for (const wchar_t* rep : {L"IIII", L"LLLL", L"VVVV", L"OOOO", L"HHHH", L"BBBB"}) {
        auto plan = md::planDrawing(rep, map1080);
        const auto* g = md::getGlyph(rep[0]);
        CHECK(g != nullptr);
        const size_t spg = g->strokes.size();
        CHECK(plan.strokes.size() == 4 * spg);
        for (size_t gi = 1; gi < 4; ++gi) {
            for (size_t si = 0; si < spg; ++si) {
                const auto& a = plan.strokes[si];
                const auto& b = plan.strokes[gi * spg + si];
                CHECK(a.size() == b.size());
                if (a.size() == b.size() && !a.empty()) {
                    const double dx = b[0].x - a[0].x;
                    CHECK(dx > 4.0);
                    for (size_t vi = 0; vi < a.size(); ++vi) {
                        CHECK(std::abs((b[vi].x - a[vi].x) - dx) < 0.25);
                        CHECK(std::abs(b[vi].y - a[vi].y) < 0.25);
                    }
                }
            }
        }
    }

    // Verify natural top-to-bottom reading order for multi-line messages ("GO ROSHAN", "HI HI HI")
    {
        auto pGo = md::planDrawing(L"GO ROSHAN", map1080);
        CHECK(pGo.lines.size() == 2);
        CHECK(pGo.lines[0] == L"GO");
        CHECK(pGo.lines[1] == L"ROSHAN");
        CHECK(pGo.strokes.front()[0].y < pGo.strokes.back()[0].y);

        auto pHi = md::planDrawing(L"HI HI HI", map1080);
        CHECK(pHi.lines.size() == 3);
        CHECK(pHi.strokes.front()[0].y < pHi.strokes.back()[0].y);
    }

    // Verify full supported character & punctuation set plans cleanly within bounds
    {
        const wchar_t* fullSet = L"ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789 !?.,:;+-=/\\()[]_'\"*#%@&<>^~";
        auto pFull = md::planDrawing(fullSet, md::ScreenRect{0, 0, 320, 320});
        CHECK(!pFull.strokes.empty());
        for (const auto& s : pFull.strokes) {
            for (const auto& p : s) {
                CHECK(p.x >= 0.0 && p.x <= 319.0);
                CHECK(p.y >= 0.0 && p.y <= 319.0);
            }
        }
    }

    // Visual render sheets for inspection
    const wchar_t* outDir = L"C:\\Users\\PC\\.gemini\\antigravity\\brain\\cd1dbaf5-5431-43c1-a61c-501aaee6ca41\\scratch";
    wchar_t pathBuf[512] = {};
    swprintf_s(pathBuf, L"%s\\preview_feeder.png", outDir);
    renderPlanToPng(md::planDrawing(L"FEEDER", map1080), L"FEEDER", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_roshan.png", outDir);
    renderPlanToPng(md::planDrawing(L"GO ROSHAN", map1080), L"GO ROSHAN", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_stop_feeding.png", outDir);
    renderPlanToPng(md::planDrawing(L"STOP FEEDING MID", map1080), L"STOP FEEDING MID", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_long.png", outDir);
    renderPlanToPng(md::planDrawing(L"PUSH TOP TOWER NOW OR LOSE", map1080), L"LONG MSG", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_big_sentence.png", outDir);
    renderPlanToPng(md::planDrawing(L"I HAVE A BIG DICK", md::ScreenRect{15, 846, 235, 1065}), L"I HAVE A BIG DICK", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_doget.png", outDir);
    renderPlanToPng(md::planDrawing(L"DO U GET IT?", md::ScreenRect{15, 846, 235, 1065}), L"DO U GET IT?", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_bkb.png", outDir);
    renderPlanToPng(md::planDrawing(L"BUY BKB", md::ScreenRect{15, 846, 235, 1065}), L"BUY BKB", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_understand.png", outDir);
    renderPlanToPng(md::planDrawing(L"UNDERSTAND", md::ScreenRect{15, 846, 235, 1065}), L"UNDERSTAND", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_bbbb.png", outDir);
    renderPlanToPng(md::planDrawing(L"BBBB", md::ScreenRect{15, 846, 235, 1065}), L"BBBB", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_hhhh.png", outDir);
    renderPlanToPng(md::planDrawing(L"HHHH", md::ScreenRect{15, 846, 235, 1065}), L"HHHH", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_hihihi.png", outDir);
    renderPlanToPng(md::planDrawing(L"HI HI HI", md::ScreenRect{15, 846, 235, 1065}), L"HI HI HI", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_coffee.png", outDir);
    renderPlanToPng(md::planDrawing(L"CAN WE HAVE A COFFEE", md::ScreenRect{15, 846, 235, 1065}), L"CAN WE HAVE A COFFEE", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_charset.png", outDir);
    renderPlanToPng(md::planDrawing(L"ABCDEFG HIJKLMN OPQRSTU VWXYZ 0123456789", md::ScreenRect{0, 0, 320, 320}), L"CHARSET", pathBuf);

    // Verify smart readability-aware word wrapping:
    // Short/medium words remain intact; excessively narrow words wrap into balanced readable lines.
    const md::ScreenRect cal217Test{15, 847, 232, 1065};
    CHECK(md::planDrawing(L"FEEDER", cal217Test).lines == std::vector<std::wstring>{L"FEEDER"});
    CHECK(md::planDrawing(L"ROSHAN", cal217Test).lines == std::vector<std::wstring>{L"ROSHAN"});
    CHECK(md::planDrawing(L"GOOD JOB", cal217Test).lines == (std::vector<std::wstring>{L"GOOD", L"JOB"}));
    CHECK(md::planDrawing(L"STOP FEEDING MID", cal217Test).lines ==
          (std::vector<std::wstring>{L"STOP", L"FEEDING", L"MID"}));
    {
        auto pUnderstand = md::planDrawing(L"UNDERSTAND", cal217Test);
        CHECK(pUnderstand.lines == (std::vector<std::wstring>{L"UNDER", L"STAND"}));
        CHECK(pUnderstand.glyphHeightPx >= 42.0);
    }
    {
        auto pUnbel = md::planDrawing(L"UNBELIEVABLE", cal217Test);
        CHECK(pUnbel.lines.size() == 2);
        CHECK(pUnbel.lines[0].size() >= 5 && pUnbel.lines[1].size() >= 5);
        CHECK(pUnbel.glyphHeightPx >= 40.0);
    }
    {
        auto giant = md::planDrawing(L"ABCDEFGHIJKLMNOPQRSTUVWXYZ", map1080);
        CHECK(giant.lines.size() >= 2);
        CHECK(giant.glyphHeightPx >= 18.0);
    }
}

void testCalibrationAndResolutionAdaptation() {
    // 1920x1080 left-sided minimap
    md::ScreenRect client1080{0, 0, 1920, 1080};
    md::ScreenRect leftSel{14, 818, 274, 1072}; // 260x254
    auto calLeft = md::createCalibrationFromSelection(leftSel, client1080);
    CHECK(calLeft.valid);
    CHECK(calLeft.side == md::MinimapSide::Left);

    // Same resolution round-trip
    auto r1080 = md::resolveCalibratedRect(calLeft, client1080);
    CHECK(std::abs(r1080.left - leftSel.left) <= 1);
    CHECK(std::abs(r1080.top - leftSel.top) <= 1);
    CHECK(std::abs(r1080.width() - leftSel.width()) <= 1);
    CHECK(std::abs(r1080.height() - leftSel.height()) <= 1);

    // Adapted to 1280x720 (0.6667x scale)
    auto r720 = md::resolveCalibratedRect(calLeft, md::ScreenRect{0, 0, 1280, 720});
    CHECK(r720.isValid(36));
    CHECK(std::abs(r720.width() - 173) <= 2);
    CHECK(r720.left >= 0 && r720.bottom <= 720);

    // Adapted to 2560x1080 ultrawide (height-anchored to left edge!)
    auto rUltra = md::resolveCalibratedRect(calLeft, md::ScreenRect{0, 0, 2560, 1080});
    CHECK(rUltra.left == 14);
    CHECK(rUltra.width() == 260);

    // Windowed mode shifted to (100, 50)
    auto rWin = md::resolveCalibratedRect(calLeft, md::ScreenRect{100, 50, 1380, 770});
    CHECK(rWin.left >= 100 && rWin.bottom <= 770);
    CHECK(std::abs((rWin.left - 100) - r720.left) <= 1);

    // Right-sided minimap
    md::ScreenRect rightSel{1646, 818, 1906, 1072};
    auto calRight = md::createCalibrationFromSelection(rightSel, client1080);
    CHECK(calRight.valid);
    CHECK(calRight.side == md::MinimapSide::Right);
    auto rRightUltra = md::resolveCalibratedRect(calRight, md::ScreenRect{0, 0, 2560, 1080});
    CHECK(rRightUltra.right == 2560 - 14);
    CHECK(rRightUltra.width() == 260);

    // Invalid tiny selection rejected
    auto badCal = md::createCalibrationFromSelection(md::ScreenRect{10, 10, 25, 25}, client1080);
    CHECK(!badCal.valid);
    auto badRes = md::resolveCalibratedRect(badCal, client1080);
    CHECK(!badRes.isValid());
}

void testFocusLossSafetyAndPixelMapping() {
    // Verify virtual desktop coordinate conversion round-trip stays within bounds
    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int32_t ax = 0, ay = 0;
    md::screenPixelToVirtualAbsolute(vx, vy, ax, ay);
    CHECK(ax == 0 && ay == 0);
    md::screenPixelToVirtualAbsolute(vx + vw - 1, vy + vh - 1, ax, ay);
    CHECK(ax == 65535 && ay == 65535);

    // Verify drawing refuses to execute if Dota 2 is NOT foreground
    md::setTargetProcessNameForTest(L"nonexistent_dota_process_12345.exe");
    md::DrawingPlan plan = md::planDrawing(L"FEEDER", md::ScreenRect{20, 820, 270, 1060});
    std::atomic<bool> abortFlag{false};
    md::DrawStats stats = md::executeDrawingPlan(plan, md::TimingConfig{}, abortFlag);
    CHECK(!stats.completed);
    CHECK(stats.abortedFocusLost);
    CHECK(stats.strokesDrawn == 0);
    md::setTargetProcessNameForTest(nullptr);
}

void testConfigPersistenceAndOverlays() {
    // Save/load round-trip (preserving any existing user config)
    const std::wstring cfgPath = md::getConfigFilePath();
    std::vector<BYTE> backup;
    bool hadBackup = false;
    {
        HANDLE h = CreateFileW(cfgPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD sz = GetFileSize(h, nullptr);
            if (sz > 0 && sz < 1024 * 1024) {
                backup.resize(sz);
                DWORD rd = 0;
                if (ReadFile(h, backup.data(), sz, &rd, nullptr)) {
                    hadBackup = true;
                }
            }
            CloseHandle(h);
        }
    }

    md::AppConfig cfg;
    cfg.calib = md::createCalibrationFromSelection(
        md::ScreenRect{1646, 818, 1906, 1072},
        md::ScreenRect{0, 0, 1920, 1080});
    CHECK(cfg.calib.valid);
    CHECK(md::saveConfig(cfg));

    md::AppConfig reloaded = md::loadConfig();
    CHECK(reloaded.calib.valid);
    CHECK(reloaded.calib.side == md::MinimapSide::Right);
    CHECK(std::abs(reloaded.calib.widthRatio - cfg.calib.widthRatio) < 1e-4);
    CHECK(std::abs(reloaded.calib.marginHorizRatio - cfg.calib.marginHorizRatio) < 1e-4);

    if (hadBackup) {
        HANDLE h = CreateFileW(cfgPath.c_str(), GENERIC_WRITE, 0, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD wr = 0;
            WriteFile(h, backup.data(), static_cast<DWORD>(backup.size()), &wr, nullptr);
            CloseHandle(h);
        }
    } else {
        DeleteFileW(cfgPath.c_str());
    }

    // Verify all overlays create, render, preserve non-activating behavior, and activate near-instantly
    md::initOverlayGraphics();
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    HWND fgBefore = GetForegroundWindow();

    LARGE_INTEGER freq{}, t0{}, t1{};
    QueryPerformanceFrequency(&freq);

    md::HintOverlay hint;
    md::CalibrationOverlay calibOv;
    md::ConfirmationOverlay confirmOv;
    md::InputOverlay inputOv;

    CHECK(hint.create(hInst));
    CHECK(calibOv.create(hInst));
    CHECK(confirmOv.create(hInst));
    CHECK(inputOv.create(hInst));

    QueryPerformanceCounter(&t0);
    hint.showCenteredIn(md::ScreenRect{0, 0, 1920, 1080});
    QueryPerformanceCounter(&t1);
    double hintMs = (t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart;
    CHECK(hint.isVisible());
    CHECK(GetForegroundWindow() == fgBefore);

    QueryPerformanceCounter(&t0);
    inputOv.showForMinimap(md::ScreenRect{15, 816, 275, 1072},
                           md::ScreenRect{0, 0, 1920, 1080},
                           L"STOP FEEDING MID");
    QueryPerformanceCounter(&t1);
    double inputMs = (t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart;
    CHECK(inputOv.isVisible());
    CHECK(GetForegroundWindow() == fgBefore);
    const size_t computesAfterOpen = inputOv.planComputeCountForTest();
    CHECK(computesAfterOpen == 1);
    for (int blink = 0; blink < 5; ++blink) {
        inputOv.toggleCaret();
    }
    CHECK(inputOv.planComputeCountForTest() == computesAfterOpen);
    inputOv.updateText(L"BUY BKB");
    CHECK(inputOv.planComputeCountForTest() == computesAfterOpen + 1);
    CHECK(inputOv.cachedPlan().lines.size() == 2);

    confirmOv.showAboveMinimap(md::ScreenRect{15, 816, 275, 1072},
                               md::ScreenRect{0, 0, 1920, 1080});
    CHECK(confirmOv.isVisible());
    CHECK(GetForegroundWindow() == fgBefore);

    calibOv.show(md::ScreenRect{0, 0, 1920, 1080});
    calibOv.updateDrag(md::ScreenRect{0, 0, 1920, 1080}, true, POINT{20, 820}, POINT{270, 1070});
    CHECK(calibOv.isVisible());
    CHECK(GetForegroundWindow() == fgBefore);

    std::printf("Overlay activation+render latency: Hint=%.2fms Input+Preview=%.2fms\n",
                hintMs, inputMs);

    hint.destroy();
    calibOv.destroy();
    confirmOv.destroy();
    inputOv.destroy();
    md::shutdownOverlayGraphics();
}

void testSimulatedCanvasExecution() {
    // Create a local window on the active test desktop to verify real SendInput strokes,
    // Ctrl key state, zero unintended connections, cursor restoration, and real timing.
    struct CanvasLog {
        bool ctrlDown = false;
        bool mouseDown = false;
        std::vector<std::vector<POINT>> capturedStrokes;
        std::vector<POINT> currentStroke;
    };
    static CanvasLog g_log;
    g_log = CanvasLog{};

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM, LPARAM lParam) -> LRESULT {
        switch (msg) {
        case WM_LBUTTONDOWN: {
            g_log.mouseDown = true;
            g_log.ctrlDown = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            POINT p{static_cast<LONG>(static_cast<short>(LOWORD(lParam))),
                    static_cast<LONG>(static_cast<short>(HIWORD(lParam)))};
            ClientToScreen(hwnd, &p);
            g_log.currentStroke.clear();
            if (g_log.ctrlDown) g_log.currentStroke.push_back(p);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (g_log.mouseDown && (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
                POINT p{static_cast<LONG>(static_cast<short>(LOWORD(lParam))),
                        static_cast<LONG>(static_cast<short>(HIWORD(lParam)))};
                ClientToScreen(hwnd, &p);
                g_log.currentStroke.push_back(p);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            g_log.mouseDown = false;
            if (g_log.currentStroke.size() >= 2) {
                g_log.capturedStrokes.push_back(g_log.currentStroke);
            }
            g_log.currentStroke.clear();
            return 0;
        }
        }
        return DefWindowProcW(hwnd, msg, 0, lParam);
    };
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"MD_TestCanvasWnd";
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"TestCanvas",
                                WS_POPUP | WS_VISIBLE, 100, 100, 400, 400,
                                nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) return;
    SetForegroundWindow(hwnd);
    UpdateWindow(hwnd);

    // Pump initial paint/activation messages
    MSG m{};
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }

    if (GetForegroundWindow() == hwnd) {
        // Point target checker to this test executable so we can exercise live SendInput
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        std::wstring exeName(exePath);
        size_t pos = exeName.find_last_of(L"\\/");
        if (pos != std::wstring::npos) exeName = exeName.substr(pos + 1);
        md::setTargetProcessNameForTest(exeName.c_str());

        POINT origCursor{550, 550};
        SetCursorPos(origCursor.x, origCursor.y);

        md::ScreenRect box{120, 120, 380, 380};
        md::DrawingPlan plan = md::planDrawing(L"STOP FEEDING MID", box);
        std::atomic<bool> abortFlag{false};

        // Run message pump on main thread while executeDrawingPlan runs on worker thread
        md::DrawStats stats{};
        HANDLE threadDone = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        DWORD tid = 0;
        struct ThreadArg {
            const md::DrawingPlan* plan;
            std::atomic<bool>* abortFlag;
            md::DrawStats* stats;
            HANDLE done;
        } arg{&plan, &abortFlag, &stats, threadDone};

        HANDLE hThread = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD {
            auto* a = static_cast<ThreadArg*>(p);
            *a->stats = md::executeDrawingPlan(*a->plan, md::TimingConfig{}, *a->abortFlag);
            SetEvent(a->done);
            return 0;
        }, &arg, 0, &tid);

        while (MsgWaitForMultipleObjects(1, &threadDone, FALSE, 10000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) {
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
        }
        WaitForSingleObject(hThread, INFINITE);
        CloseHandle(hThread);
        CloseHandle(threadDone);

        POINT afterCursor{};
        GetCursorPos(&afterCursor);

        std::printf("Simulated Win32 Canvas execution for \"STOP FEEDING MID\":\n");
        std::printf("  completed=%d strokesDrawn=%zu/%zu captured=%zu elapsed=%.1fms events=%zu failed=%zu\n",
                    stats.completed ? 1 : 0, stats.strokesDrawn, plan.strokes.size(),
                    g_log.capturedStrokes.size(), stats.elapsedMs, stats.inputEventsSent, stats.failedInputEvents);

        CHECK(stats.completed);
        CHECK(!stats.inputSendFailed);
        CHECK(stats.failedInputEvents == 0);
        CHECK(stats.strokesDrawn == plan.strokes.size());
        CHECK(g_log.capturedStrokes.size() == plan.strokes.size());
        CHECK(std::abs(afterCursor.x - origCursor.x) <= 1);
        CHECK(std::abs(afterCursor.y - origCursor.y) <= 1);
        CHECK((GetAsyncKeyState(VK_CONTROL) & 0x8000) == 0);
        CHECK((GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0);

        md::setTargetProcessNameForTest(nullptr);
    } else {
        std::printf("Note: headless/non-foreground desktop prevented live SetForegroundWindow canvas test.\n");
    }

    DestroyWindow(hwnd);
}

void testRemoteAndInjectedInputHandling() {
    // 1. Self-input identification must ignore MapDrawer's own SendInput events while
    // accepting both hardware events and external/remote-desktop injected events.
    static_assert(md::selfInputExtraInfo() != 0, "selfInputExtraInfo must be non-zero");
    const ULONG_PTR selfTag = md::selfInputExtraInfo();
    CHECK(md::isSelfInjectedExtraInfo(selfTag));
    CHECK(!md::isSelfInjectedExtraInfo(0));
    CHECK(!md::isSelfInjectedExtraInfo(static_cast<ULONG_PTR>(0x12345)));

    KBDLLHOOKSTRUCT kbPhysical{};
    kbPhysical.vkCode = 'A';
    CHECK(md::shouldProcessKeyboardHookEvent(kbPhysical));

    KBDLLHOOKSTRUCT kbRemoteInjected{};
    kbRemoteInjected.vkCode = VK_RETURN;
    kbRemoteInjected.flags = LLKHF_INJECTED;
    kbRemoteInjected.dwExtraInfo = 0;
    CHECK(md::shouldProcessKeyboardHookEvent(kbRemoteInjected));

    KBDLLHOOKSTRUCT kbRemoteOtherExtra{};
    kbRemoteOtherExtra.vkCode = VK_BACK;
    kbRemoteOtherExtra.flags = LLKHF_INJECTED | LLKHF_LOWER_IL_INJECTED;
    kbRemoteOtherExtra.dwExtraInfo = static_cast<ULONG_PTR>(0x9988);
    CHECK(md::shouldProcessKeyboardHookEvent(kbRemoteOtherExtra));

    KBDLLHOOKSTRUCT kbSelf{};
    kbSelf.vkCode = VK_CONTROL;
    kbSelf.flags = LLKHF_INJECTED;
    kbSelf.dwExtraInfo = selfTag;
    CHECK(!md::shouldProcessKeyboardHookEvent(kbSelf));

    MSLLHOOKSTRUCT msPhysical{};
    msPhysical.pt = POINT{100, 900};
    CHECK(md::shouldProcessMouseHookEvent(msPhysical));

    MSLLHOOKSTRUCT msRemoteInjected{};
    msRemoteInjected.pt = POINT{100, 900};
    msRemoteInjected.flags = LLMHF_INJECTED;
    msRemoteInjected.dwExtraInfo = 0;
    CHECK(md::shouldProcessMouseHookEvent(msRemoteInjected));

    MSLLHOOKSTRUCT msRemoteLowerIl{};
    msRemoteLowerIl.pt = POINT{100, 900};
    msRemoteLowerIl.flags = LLMHF_INJECTED | LLMHF_LOWER_IL_INJECTED;
    msRemoteLowerIl.dwExtraInfo = static_cast<ULONG_PTR>(0x55AA);
    CHECK(md::shouldProcessMouseHookEvent(msRemoteLowerIl));

    MSLLHOOKSTRUCT msSelf{};
    msSelf.pt = POINT{100, 900};
    msSelf.flags = LLMHF_INJECTED;
    msSelf.dwExtraInfo = selfTag;
    CHECK(!md::shouldProcessMouseHookEvent(msSelf));

    // 2. ModifierTracker handles batched SendInput transitions even if async key state lags,
    // while still honoring pre-hook held modifiers before release events arrive.
    auto mockAllFalse = [](int) -> bool { return false; };
    auto mockCtrlShiftTrue = [](int vk) -> bool {
        return vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_SHIFT || vk == VK_LSHIFT;
    };

    md::ModifierTracker mods;
    CHECK(!mods.ctrlDown(mockAllFalse));
    CHECK(mods.ctrlDown(mockCtrlShiftTrue));
    CHECK(mods.shiftDown(mockCtrlShiftTrue));

    // Pre-hook LControl + LShift released through hook -> clears even if mock stays true
    mods.onHookKeyEvent(VK_LCONTROL, false);
    mods.onHookKeyEvent(VK_LSHIFT, false);
    CHECK(!mods.ctrlDown(mockCtrlShiftTrue));
    CHECK(!mods.shiftDown(mockCtrlShiftTrue));

    // Batched SendInput down/up while async query returns false throughout
    mods.reset();
    mods.onHookKeyEvent(VK_LSHIFT, true);
    CHECK(mods.shiftDown(mockAllFalse));
    mods.onHookKeyEvent(VK_LSHIFT, false);
    CHECK(!mods.shiftDown(mockAllFalse));

    // Generic VK_CONTROL injection
    mods.reset();
    mods.onHookKeyEvent(VK_CONTROL, true);
    CHECK(mods.ctrlDown(mockCtrlShiftTrue));
    mods.onHookKeyEvent(VK_CONTROL, false);
    CHECK(!mods.ctrlDown(mockCtrlShiftTrue));

    // 3. Unicode-injected (VK_PACKET) and zero-scancode keystrokes translate properly
    HKL layout = GetKeyboardLayout(0);
    CHECK(md::decodeSupportedKeyboardChar(VK_PACKET, 'a', false, false, false, false, layout) == L'A');
    CHECK(md::decodeSupportedKeyboardChar(VK_PACKET, '?', true, false, false, false, layout) == L'?');
    CHECK(md::decodeSupportedKeyboardChar(VK_PACKET, '!', true, false, false, false, layout) == L'!');
    CHECK(md::decodeSupportedKeyboardChar(VK_PACKET, ' ', false, false, false, false, layout) == L' ');
    CHECK(md::decodeSupportedKeyboardChar(VK_PACKET, 'a', false, true, false, false, layout) == 0);
    CHECK(md::decodeSupportedKeyboardChar(VK_PACKET, 0, false, false, false, false, layout) == 0);
    CHECK(md::decodeSupportedKeyboardChar(VK_SPACE, 0, false, false, false, false, layout) == L' ');
    CHECK(md::decodeSupportedKeyboardChar('A', 0, false, false, false, false, layout) == L'A');
    CHECK(md::decodeSupportedKeyboardChar(VK_NUMPAD7, 0, false, false, false, false, layout) == L'7');

    // 4. Every internally generated INPUT event (strokes, modifier toggles, emergency cleanup,
    // and cursor restoration) must carry MapDrawer's selfInputExtraInfo() tag and be rejected by hooks.
    for (const wchar_t* phrase : {L"BUY BKB", L"HI HI HI"}) {
        md::DrawingPlan plan = md::planDrawing(phrase, md::ScreenRect{15, 816, 275, 1072});
        std::vector<INPUT> inputs =
            md::collectDrawingInputsForTest(plan, md::TimingConfig{}, POINT{640, 360}, true);
        CHECK(!inputs.empty());

        bool sawMouseMove = false;
        bool sawLeftDown = false;
        bool sawLeftUp = false;
        bool sawCtrlDown = false;
        bool sawCtrlUp = false;

        for (const INPUT& in : inputs) {
            if (in.type == INPUT_MOUSE) {
                CHECK(in.mi.dwExtraInfo == selfTag);
                CHECK(md::isSelfInjectedExtraInfo(in.mi.dwExtraInfo));
                MSLLHOOKSTRUCT ms{};
                ms.pt = POINT{100, 100};
                ms.flags = LLMHF_INJECTED;
                ms.dwExtraInfo = in.mi.dwExtraInfo;
                CHECK(!md::shouldProcessMouseHookEvent(ms));

                if (in.mi.dwFlags & MOUSEEVENTF_MOVE) sawMouseMove = true;
                if (in.mi.dwFlags & MOUSEEVENTF_LEFTDOWN) sawLeftDown = true;
                if (in.mi.dwFlags & MOUSEEVENTF_LEFTUP) sawLeftUp = true;
            } else if (in.type == INPUT_KEYBOARD) {
                CHECK(in.ki.dwExtraInfo == selfTag);
                CHECK(md::isSelfInjectedExtraInfo(in.ki.dwExtraInfo));
                KBDLLHOOKSTRUCT kb{};
                kb.vkCode = in.ki.wVk;
                kb.flags = LLKHF_INJECTED;
                kb.dwExtraInfo = in.ki.dwExtraInfo;
                CHECK(!md::shouldProcessKeyboardHookEvent(kb));

                if (in.ki.wVk == VK_CONTROL) {
                    if (in.ki.dwFlags & KEYEVENTF_KEYUP) sawCtrlUp = true;
                    else sawCtrlDown = true;
                }
            }
        }
        CHECK(sawMouseMove && sawLeftDown && sawLeftUp && sawCtrlDown && sawCtrlUp);
    }
}

void testAdaptiveVelocityAndTimingProfiles() {
    // 1. Verify safe 1.0.14 Reference default, historical controls (1.0.9 & 1.0.14),
    // and 1.0.18 variable-speed (~830 px/s) + 400 px/s fallback profiles.
    const md::TimingConfig defCfg;
    CHECK(defCfg.version == 18);
    CHECK(defCfg.profile == md::TimingProfile::Reference1014);
    CHECK(defCfg.executionMode == md::ExecutionMode::ScheduleQpc);
    CHECK(defCfg.interpolationMode == 2);
    CHECK(!defCfg.holdCtrlThroughout);
    CHECK(defCfg.moveStepMs == 10);
    CHECK(std::abs(defCfg.moveStepPx - 3.0) < 1e-6);

    const md::TimingConfig leg109Prof = md::makeTimingPreset(md::TimingProfile::Legacy109Exact);
    CHECK(leg109Prof.executionMode == md::ExecutionMode::Legacy109Gtc);
    CHECK(leg109Prof.interpolationMode == 2);
    CHECK(!leg109Prof.holdCtrlThroughout);
    CHECK(leg109Prof.moveStepMs == 6);
    CHECK(std::abs(leg109Prof.moveStepPx - 5.0) < 1e-6);

    const md::TimingConfig qualProf = md::makeTimingPreset(md::TimingProfile::Quality1014);
    CHECK(qualProf.executionMode == md::ExecutionMode::ScheduleQpc);
    CHECK(qualProf.interpolationMode == 3);
    CHECK(!qualProf.holdCtrlThroughout);

    const md::TimingConfig fast400Prof = md::makeTimingPreset(md::TimingProfile::ExpFast400);
    CHECK(fast400Prof.executionMode == md::ExecutionMode::ScheduleQpc);
    CHECK(fast400Prof.interpolationMode == 2);
    CHECK(!fast400Prof.holdCtrlThroughout);
    CHECK(std::abs(fast400Prof.moveStepPx - 4.0) < 1e-6);
    CHECK(fast400Prof.moveStepMs == 10);

    const md::TimingConfig vel830Prof = md::makeTimingPreset(md::TimingProfile::ExpVel830);
    CHECK(vel830Prof.executionMode == md::ExecutionMode::ScheduleQpc);
    CHECK(vel830Prof.interpolationMode == 4);
    CHECK(!vel830Prof.holdCtrlThroughout);
    CHECK(std::abs(vel830Prof.cruiseStepPx - 5.1) < 1e-6);
    CHECK(vel830Prof.moveStepMs == 6);
    CHECK(vel830Prof.releaseGapMs + vel830Prof.postReleaseSettleMs >= 46);
    CHECK(vel830Prof.prePressSettleMs + vel830Prof.ctrlSettleMs >= 34);

    const md::TimingConfig vel830Step8Prof = md::makeTimingPreset(md::TimingProfile::ExpVel830Step8);
    CHECK(vel830Step8Prof.interpolationMode == 4);
    CHECK(std::abs(vel830Step8Prof.cruiseStepPx - 6.7) < 1e-6);
    CHECK(vel830Step8Prof.moveStepMs == 8);

    const md::TimingConfig vel830SafeProf = md::makeTimingPreset(md::TimingProfile::ExpVel830Safe);
    CHECK(vel830SafeProf.interpolationMode == 4);
    CHECK(vel830SafeProf.releaseGapMs + vel830SafeProf.postReleaseSettleMs >= 52);
    CHECK(vel830SafeProf.prePressSettleMs + vel830SafeProf.ctrlSettleMs >= 42);

    // 2. Verify velocity envelope behavior, straight-segment speed metrics, and zero wait-skipping on short edges.
    {
        md::DrawingPlan longPlan;
        longPlan.targetRect = md::ScreenRect{0, 0, 300, 300};
        longPlan.strokes = {
            {{50.0, 50.0}, {150.0, 50.0}, {150.0, 150.0}}
        };
        longPlan.totalInkPx = 200.0;

        for (const auto& prof : {defCfg, leg109Prof, qualProf, fast400Prof, vel830Prof, vel830Step8Prof, vel830SafeProf}) {
            const auto est = md::estimateExecution(longPlan, prof);
            const auto ins = md::collectDrawingInputsForTest(longPlan, prof, POINT{10, 10}, false);
            CHECK(est.inputEvents == ins.size());
            CHECK(est.moveEvents + est.keyEvents + est.mouseButtonEvents == est.inputEvents);
            CHECK(std::abs((est.moveDurationMs + est.dwellDurationMs + est.transitionDurationMs) - est.durationMs) < 1e-6);
        }

        const auto estRef = md::estimateExecution(longPlan, defCfg);
        const auto est400 = md::estimateExecution(longPlan, fast400Prof);
        const auto est830 = md::estimateExecution(longPlan, vel830Prof);
        const auto est830Safe = md::estimateExecution(longPlan, vel830SafeProf);
        const auto estLeg109 = md::estimateExecution(longPlan, leg109Prof);

        CHECK(est830.durationMs < est830Safe.durationMs);
        CHECK(est830.durationMs < est400.durationMs);
        CHECK(est400.durationMs < estRef.durationMs);
        CHECK(est830.expectedStraightPxPerSec >= 780.0 && est830.expectedStraightPxPerSec <= 920.0);
        CHECK(est830.averageDrawPxPerSec < est830.expectedStraightPxPerSec);
        CHECK(est830.cruiseInkPx < longPlan.totalInkPx); // vertices & ends decelerate cleanly
        CHECK(estLeg109.durationMs > estLeg109.nominalDurationMs);

        // Short 6 px segment: mode 4 must emit >= 2 steps with nonzero wait before arrival dwell
        md::DrawingPlan shortPlan;
        shortPlan.targetRect = md::ScreenRect{0, 0, 300, 300};
        shortPlan.strokes = {{{50.0, 50.0}, {56.0, 50.0}}};
        const auto estShort = md::estimateExecution(shortPlan, vel830Prof);
        CHECK(estShort.moveEvents >= 3);
        CHECK(estShort.moveDurationMs > 0.0);
    }

    // 3. Verify 1.0.14 closed-path seam relocation & rounded-bevel B on O, 0, D, Q, 8, B.
    for (wchar_t ch : {L'O', L'0', L'D', L'Q'}) {
        const md::GlyphDef* g = md::getGlyph(ch);
        CHECK(g != nullptr && !g->strokes.empty());
        const auto& loop = g->strokes[0];
        CHECK(loop.size() >= 6);
        CHECK(loop.front().x == 0.0 && loop.front().y > 0.25 && loop.front().y < 0.75);
        CHECK(loop.back().x == 0.0 && loop.back().y < loop.front().y - 0.05);
    }
    {
        const md::GlyphDef* g8 = md::getGlyph(L'8');
        CHECK(g8 != nullptr && g8->strokes.size() == 1);
        CHECK(g8->strokes[0].front().y > 0.50);
        CHECK(g8->strokes[0].back().x > 0.60 && g8->strokes[0].back().y < 0.45);

        const md::GlyphDef* gB = md::getGlyph(L'B');
        CHECK(gB != nullptr && gB->strokes.size() == 1);
        CHECK(gB->strokes[0].size() == 13);
        CHECK(gB->strokes[0].front().x == 0.0 && gB->strokes[0].front().y < 0.45);
        CHECK(gB->strokes[0].back().x < 0.45 && std::abs(gB->strokes[0].back().y - 0.48) < 1e-6);
    }

    // 4. Verify INI handling:
    // - Broken Version=16 Balanced1016 recovers to safe Reference1014.
    // - Version=17 Reference1014 remains safe default without silent promotion to ExpVel830.
    // - Manual Version=13 custom config preserved untouched.
    // - Profile= switching loads ExpVel830, ExpVel830Step8, ExpVel830Safe, Legacy109Exact cleanly.
    {
        const std::wstring cfgPath = md::getConfigFilePath();
        std::vector<BYTE> backup;
        bool hadBackup = false;
        {
            HANDLE h = CreateFileW(cfgPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                   OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                DWORD sz = GetFileSize(h, nullptr);
                if (sz > 0 && sz < 1024 * 1024) {
                    backup.resize(sz);
                    DWORD rd = 0;
                    if (ReadFile(h, backup.data(), sz, &rd, nullptr)) {
                        hadBackup = true;
                    }
                }
                CloseHandle(h);
            }
        }

        WritePrivateProfileStringW(L"Calibration", L"Valid", L"1", cfgPath.c_str());
        WritePrivateProfileStringW(L"Calibration", L"Side", L"0", cfgPath.c_str());
        WritePrivateProfileStringW(L"Calibration", L"MarginHorizRatio", L"0.013889", cfgPath.c_str());
        WritePrivateProfileStringW(L"Calibration", L"MarginBottomRatio", L"0.013889", cfgPath.c_str());
        WritePrivateProfileStringW(L"Calibration", L"WidthRatio", L"0.200926", cfgPath.c_str());
        WritePrivateProfileStringW(L"Calibration", L"HeightRatio", L"0.201852", cfgPath.c_str());

        // Broken 1.0.16 config -> rescued to Reference1014.
        WritePrivateProfileStringW(L"Timing", L"Version", L"16", cfgPath.c_str());
        WritePrivateProfileStringW(L"Timing", L"Profile", L"Balanced1016", cfgPath.c_str());
        WritePrivateProfileStringW(L"Timing", L"AppliedProfile", L"Balanced1016", cfgPath.c_str());
        md::AppConfig recovered = md::loadConfig();
        CHECK(recovered.calib.valid);
        CHECK(recovered.timing.version == 18);
        CHECK(recovered.timing.profile == md::TimingProfile::Reference1014);
        CHECK(recovered.timing.interpolationMode == 2);

        // Existing 1.0.17 Reference1014 config -> remains Reference1014 (no silent experimental promotion).
        WritePrivateProfileStringW(L"Timing", L"Version", L"17", cfgPath.c_str());
        WritePrivateProfileStringW(L"Timing", L"Profile", L"Reference1014", cfgPath.c_str());
        WritePrivateProfileStringW(L"Timing", L"AppliedProfile", L"Reference1014", cfgPath.c_str());
        WritePrivateProfileStringW(L"Timing", L"InterpolationMode", L"2", cfgPath.c_str());
        WritePrivateProfileStringW(L"Timing", L"MoveStepMs", L"10", cfgPath.c_str());
        WritePrivateProfileStringW(L"Timing", L"MoveStepPx", L"3.0", cfgPath.c_str());
        md::AppConfig stayRef = md::loadConfig();
        CHECK(stayRef.timing.profile == md::TimingProfile::Reference1014);
        CHECK(stayRef.timing.interpolationMode == 2);

        // Explicit switch to ExpVel830 via Profile= in INI.
        WritePrivateProfileStringW(L"Timing", L"Version", L"18", cfgPath.c_str());
        WritePrivateProfileStringW(L"Timing", L"AppliedProfile", L"Reference1014", cfgPath.c_str());
        WritePrivateProfileStringW(L"Timing", L"Profile", L"ExpVel830", cfgPath.c_str());
        md::AppConfig exp830 = md::loadConfig();
        CHECK(exp830.timing.profile == md::TimingProfile::ExpVel830);
        CHECK(exp830.timing.interpolationMode == 4);
        CHECK(exp830.timing.moveStepMs == 6);
        CHECK(std::abs(exp830.timing.cruiseStepPx - 5.1) < 1e-6);

        if (hadBackup) {
            HANDLE h = CreateFileW(cfgPath.c_str(), GENERIC_WRITE, 0, nullptr,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                DWORD wr = 0;
                WriteFile(h, backup.data(), static_cast<DWORD>(backup.size()), &wr, nullptr);
                CloseHandle(h);
            }
        } else {
            DeleteFileW(cfgPath.c_str());
        }
    }

    // 5. Compare all 11 regression inputs across historical controls & 1.0.18 profiles on 217x218 px.
    const md::ScreenRect cal217{15, 847, 232, 1065}; // 217x218
    const wchar_t* regInputs[] = {
        L"IIII", L"LLLL", L"OOOO", L"BBBB", L"GG", L"FEEDER",
        L"BUY BKB", L"UNDERSTAND", L"STOP FEEDING MID", L"DO U GET IT?", L"I HAVE A BIG DICK"
    };
    std::printf("=== 1.0.18 Profile Schedule Diagnostics (217x218 px, Readable 1.0.14 Scale Caps) ===\n");
    std::printf("Input              | Scale     | Ref1014      | Leg109GTC      | Qual1014    | ExpFast400  | ExpVel830 (M+D+T, ev, Straight / Avg)\n");
    for (const wchar_t* s : regInputs) {
        md::DrawingPlan p = md::planDrawing(s, cal217);
        auto eRef = md::estimateExecution(p, defCfg);
        auto eLeg = md::estimateExecution(p, leg109Prof);
        auto eQual = md::estimateExecution(p, qualProf);
        auto e400 = md::estimateExecution(p, fast400Prof);
        auto e830 = md::estimateExecution(p, vel830Prof);
        auto e830s8 = md::estimateExecution(p, vel830Step8Prof);
        auto e830safe = md::estimateExecution(p, vel830SafeProf);
        CHECK(e830.durationMs < e400.durationMs);
        CHECK(e400.durationMs < eRef.durationMs);
        CHECK(e830.expectedStraightPxPerSec >= 740.0);
        (void)e830s8;
        (void)e830safe;
        std::printf("%-18ls | %4.1fx%4.1f | %5.2fs(%3zu) | %4.2f/%4.2fs(%3zu) | %4.2fs(%3zu) | %4.2fs(%3zu) | %4.2fs (%4.2f+%4.2f+%4.2f, %3zu, %3.0f/%3.0f px/s)\n",
                    s, p.glyphWidthScalePx, p.glyphHeightPx,
                    eRef.durationMs / 1000.0, eRef.inputEvents,
                    eLeg.durationMs / 1000.0, eLeg.nominalDurationMs / 1000.0, eLeg.inputEvents,
                    eQual.durationMs / 1000.0, eQual.inputEvents,
                    e400.durationMs / 1000.0, e400.inputEvents,
                    e830.durationMs / 1000.0,
                    e830.moveDurationMs / 1000.0, e830.dwellDurationMs / 1000.0, e830.transitionDurationMs / 1000.0,
                    e830.inputEvents,
                    e830.expectedStraightPxPerSec, e830.averageDrawPxPerSec);
    }

    std::printf("\n=== 1.0.18 Variants Comparison (ExpVel830 vs Step8 vs SafeTrans) ===\n");
    for (const wchar_t* s : regInputs) {
        md::DrawingPlan p = md::planDrawing(s, cal217);
        auto e830 = md::estimateExecution(p, vel830Prof);
        auto eS8 = md::estimateExecution(p, vel830Step8Prof);
        auto eSafe = md::estimateExecution(p, vel830SafeProf);
        std::printf("%-18ls | ExpVel830: %4.2fs(%3zu ev) | Step8ms: %4.2fs(%3zu ev) | SafeTrans: %4.2fs(%3zu ev)\n",
                    s, e830.durationMs / 1000.0, e830.inputEvents,
                    eS8.durationMs / 1000.0, eS8.inputEvents,
                    eSafe.durationMs / 1000.0, eSafe.inputEvents);
    }
}

} // namespace

int main() {
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput gi;
    Gdiplus::GdiplusStartup(&token, &gi, nullptr);

    testFontAndNormalization();
    testLayoutAndGeometry();
    testCalibrationAndResolutionAdaptation();
    testFocusLossSafetyAndPixelMapping();
    testConfigPersistenceAndOverlays();
    testSimulatedCanvasExecution();
    testRemoteAndInjectedInputHandling();
    testAdaptiveVelocityAndTimingProfiles();

    Gdiplus::GdiplusShutdown(token);

    if (g_failures == 0) {
        std::printf("ALL UNIT TESTS PASSED.\n");
        return 0;
    }
    std::fprintf(stderr, "TESTS FAILED: %d\n", g_failures);
    return 1;
}
