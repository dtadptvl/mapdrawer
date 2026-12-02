#include "config.hpp"
#include "dota_window.hpp"
#include "emoji.hpp"
#include "emoji_icons.hpp"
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

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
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
    swprintf_s(pathBuf, L"%s\\preview_aaaa_1019.png", outDir);
    renderPlanToPng(md::planDrawing(L"AAAA", md::ScreenRect{15, 847, 232, 1065}, md::GlyphSet::Targeted1019), L"1.0.19 AAAA", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_prq_1019.png", outDir);
    renderPlanToPng(md::planDrawing(L"P R ?", md::ScreenRect{15, 847, 232, 1065}, md::GlyphSet::Targeted1019), L"1.0.19 P R ?", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_bkb_1019.png", outDir);
    renderPlanToPng(md::planDrawing(L"BUY BKB", md::ScreenRect{15, 847, 232, 1065}, md::GlyphSet::Targeted1019), L"1.0.19 BUY BKB", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_doget_1019.png", outDir);
    renderPlanToPng(md::planDrawing(L"DO U GET IT?", md::ScreenRect{15, 847, 232, 1065}, md::GlyphSet::Targeted1019), L"1.0.19 DO U GET IT?", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_big_sentence_1019.png", outDir);
    renderPlanToPng(md::planDrawing(L"I HAVE A BIG DICK", md::ScreenRect{15, 847, 232, 1065}, md::GlyphSet::Targeted1019), L"1.0.19 I HAVE A BIG DICK", pathBuf);
    swprintf_s(pathBuf, L"%s\\preview_understand_1019.png", outDir);
    renderPlanToPng(md::planDrawing(L"UNDERSTAND", md::ScreenRect{15, 847, 232, 1065}, md::GlyphSet::Targeted1019), L"1.0.19 UNDERSTAND", pathBuf);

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
    CHECK(stats.inputEventsSent == 0);
    CHECK(!stats.inputSendFailed);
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
        CHECK(reloaded.timing.profile == md::TimingProfile::SamplingBalanced);
        CHECK(reloaded.timing.version == 45);
    CHECK(std::abs(reloaded.calib.widthRatio - cfg.calib.widthRatio) < 1e-4);
    CHECK(std::abs(reloaded.calib.marginHorizRatio - cfg.calib.marginHorizRatio) < 1e-4);

    // 1.0.45 uses the same timing schema and has no Emoji section.
    CHECK(WritePrivateProfileStringW(L"Emoji",nullptr,nullptr,cfgPath.c_str())!=FALSE);
    CHECK(md::loadConfig().emojiPins==md::defaultEmojiPins());
    auto pins=md::defaultEmojiPins();
    CHECK(md::replaceEmojiPin(pins,0,md::emojiIndex("wow")));
    CHECK(md::saveEmojiPins(pins));
    reloaded=md::loadConfig();
    CHECK(reloaded.emojiPins==pins);
    CHECK(reloaded.calib.side==md::MinimapSide::Right && reloaded.timing.version==45);
    CHECK(md::saveConfig(reloaded));
    CHECK(md::loadConfig().emojiPins==pins);
    CHECK(WritePrivateProfileStringW(L"Emoji",L"Pins",L"broken-key,love,love,haha,,",cfgPath.c_str())!=FALSE);
    CHECK(md::loadConfig().emojiPins==md::normalizeEmojiPins({"broken-key","love","love","haha","",""}));
    CHECK(WritePrivateProfileStringW(L"Emoji",L"Pins",L"love,dislike,smirk,haha,star,angry",cfgPath.c_str())!=FALSE);
    const auto migrated=md::loadConfig();
    const md::EmojiPins targetPins{"love","dislike","bullseye","haha","star","angry"};
    CHECK(migrated.emojiPins==targetPins);
    CHECK(migrated.calib.side==reloaded.calib.side && migrated.timing.profile==reloaded.timing.profile);
    wchar_t persisted[128]{};
    GetPrivateProfileStringW(L"Emoji",L"Pins",L"",persisted,128,cfgPath.c_str());
    CHECK(std::wstring_view(persisted)==L"love,dislike,bullseye,haha,star,angry");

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

    // Switching to Fidelity1019 must pass Targeted1019 glyph set through to preview & execution plan.
    inputOv.showForMinimap(md::ScreenRect{15, 816, 275, 1072},
                           md::ScreenRect{0, 0, 1920, 1080},
                           L"AA",
                           md::makeTimingPreset(md::TimingProfile::Fidelity1019));
    CHECK(inputOv.cachedPlan().strokes.size() == 4); // two 2-stroke 'A's

    auto checkLodPreview = [&](md::ScreenRect rect, md::TimingProfile profile, md::GlyphLod lod) {
        const auto cfg = md::makeTimingPreset(profile);
        inputOv.showForMinimap(rect, md::ScreenRect{0, 0, 1920, 1080}, L"BDX", cfg);
        const auto plan = md::planDrawing(L"BDX", rect, cfg.glyphSet, lod);
        const auto& preview = inputOv.cachedPlan();
        CHECK(preview.lines == plan.lines && preview.strokes.size() == plan.strokes.size());
        for (size_t i = 0; i < std::min(preview.strokes.size(), plan.strokes.size()); ++i) {
            CHECK(std::equal(preview.strokes[i].begin(), preview.strokes[i].end(),
                             plan.strokes[i].begin(), plan.strokes[i].end(),
                             [](md::Vec2 a, md::Vec2 b) { return a.x == b.x && a.y == b.y; }));
        }
    };
    checkLodPreview({10, 570, 74, 634}, md::TimingProfile::SamplingAdaptiveGlyph, md::GlyphLod::Adaptive);
    checkLodPreview({15, 816, 233, 1034}, md::TimingProfile::SamplingActiveVertex, md::GlyphLod::Original);
    checkLodPreview({15, 816, 233, 1034}, md::TimingProfile::SamplingForcedLod, md::GlyphLod::Forced);
    {
        const md::ScreenRect previewRect{25, 838, 242, 1056};
        const auto dirCfg = md::makeTimingPreset(md::TimingProfile::SamplingStrokeDirection);
        inputOv.showForMinimap(previewRect, md::ScreenRect{0, 0, 1920, 1080}, L"LS59", dirCfg);
        const auto expected = md::planDrawing(L"LS59", previewRect, dirCfg.glyphSet, dirCfg.glyphLod, true);
        const auto& preview = inputOv.cachedPlan();
        CHECK(preview.strokes.size() == expected.strokes.size() && preview.strokes.size() == 4);
        CHECK(std::equal(preview.strokes[3].begin(), preview.strokes[3].end(),
                         expected.strokes[3].begin(), expected.strokes[3].end(),
                         [](md::Vec2 a, md::Vec2 b) { return a.x == b.x && a.y == b.y; }));
        CHECK(preview.strokes[3].front().x == expected.strokes[3].front().x &&
              preview.strokes[3].front().y == expected.strokes[3].front().y);
    }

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

void testSimulatedCanvasExecution(bool profileOnly = false) {
    POINT userCursor{};
    HDESK desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    const bool sawForeground = desktop && GetForegroundWindow() && GetCursorPos(&userCursor);
    if (desktop) CloseDesktop(desktop);
    if (!sawForeground) {
        std::printf("SKIP: no accessible foreground input desktop; live Win32 cleanup unverified.\n");
        return;
    }

    enum class CanvasExit { Complete, Cancel, LoseForeground, WrongStart };
    struct CanvasLog {
        CanvasExit action = CanvasExit::Complete;
        bool mouseDown = false;
        bool interruptedOnMove = false;
        bool withdrewForeground = false;
        size_t downsWithCtrl = 0;
        size_t strokeUps = 0;
        std::atomic<bool>* abortFlag = nullptr;
        std::vector<std::vector<POINT>> capturedStrokes;
        std::vector<POINT> currentStroke;
    };
    static CanvasLog g_log;
    g_log = CanvasLog{};

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        switch (msg) {
        case WM_KEYDOWN:
            if (wParam == VK_CONTROL && g_log.action == CanvasExit::WrongStart) {
                g_log.interruptedOnMove = SetCursorPos(440, 440) != FALSE;
                return 0;
            }
            break;
        case WM_LBUTTONDOWN: {
            g_log.mouseDown = true;
            POINT p{static_cast<LONG>(static_cast<short>(LOWORD(lParam))),
                    static_cast<LONG>(static_cast<short>(HIWORD(lParam)))};
            ClientToScreen(hwnd, &p);
            g_log.currentStroke.clear();
            if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) {
                ++g_log.downsWithCtrl;
                g_log.currentStroke.push_back(p);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (g_log.mouseDown && (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
                POINT p{static_cast<LONG>(static_cast<short>(LOWORD(lParam))),
                         static_cast<LONG>(static_cast<short>(HIWORD(lParam)))};
                ClientToScreen(hwnd, &p);
                if ((g_log.action == CanvasExit::Cancel || g_log.action == CanvasExit::LoseForeground) &&
                    !g_log.interruptedOnMove &&
                    !g_log.currentStroke.empty() &&
                    (p.x != g_log.currentStroke.front().x || p.y != g_log.currentStroke.front().y)) {
                    g_log.interruptedOnMove = true;
                    if (g_log.action == CanvasExit::Cancel) {
                        g_log.abortFlag->store(true, std::memory_order_relaxed);
                    } else if (GetForegroundWindow() == hwnd) {
                        ShowWindow(hwnd, SW_HIDE);
                        g_log.withdrewForeground = GetForegroundWindow() != hwnd;
                    }
                }
                g_log.currentStroke.push_back(p);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (g_log.mouseDown) ++g_log.strokeUps;
            g_log.mouseDown = false;
            if (g_log.currentStroke.size() >= 2) {
                g_log.capturedStrokes.push_back(g_log.currentStroke);
            }
            g_log.currentStroke.clear();
            return 0;
        }
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    };
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"MD_TestCanvasWnd";
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"TestCanvas",
                                WS_POPUP | WS_VISIBLE, 100, 100, 400, 400,
                                nullptr, nullptr, wc.hInstance, nullptr);
    CHECK(hwnd != nullptr);
    if (!hwnd) return;
    SetForegroundWindow(hwnd);
    UpdateWindow(hwnd);

    auto pumpMessages = [] {
        MSG m{};
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    };
    pumpMessages();

    if (GetForegroundWindow() == hwnd) {
        // Point target checker to this test executable so we can exercise live SendInput
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        std::wstring exeName(exePath);
        size_t pos = exeName.find_last_of(L"\\/");
        if (pos != std::wstring::npos) exeName = exeName.substr(pos + 1);
        md::setTargetProcessNameForTest(exeName.c_str());

        auto runCanvasCheck = [&](const wchar_t* label, const md::DrawingPlan& plan,
                                  const md::TimingConfig& timing, CanvasExit action = CanvasExit::Complete,
                                  bool restoreOnAbort = false) {
            CHECK(GetForegroundWindow() == hwnd);
            if (GetForegroundWindow() != hwnd) return;

            g_log = {CanvasExit::Complete, false, false, false, 0, 0, nullptr, {}, {}};
            const POINT seed{450, 450};
            POINT origCursor{};
            const bool seeded = SetCursorPos(seed.x, seed.y) && GetCursorPos(&origCursor) &&
                                std::abs(seed.x - origCursor.x) <= 1 && std::abs(seed.y - origCursor.y) <= 1;
            CHECK(seeded);
            if (!seeded) return;
            pumpMessages();

            std::atomic<bool> abortFlag{false};
            md::DrawStats stats{};
            struct ThreadArg {
                const md::DrawingPlan* plan;
                const md::TimingConfig* timing;
                std::atomic<bool>* abortFlag;
                md::DrawStats* stats;
                bool restoreOnAbort;
            } arg{&plan, &timing, &abortFlag, &stats, restoreOnAbort};

            HANDLE hThread = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD {
                auto* a = static_cast<ThreadArg*>(p);
                *a->stats = md::executeDrawingPlan(*a->plan, *a->timing, *a->abortFlag, a->restoreOnAbort);
                return 0;
            }, &arg, 0, nullptr);
            CHECK(hThread != nullptr);
            if (!hThread) return;
            g_log.action = action;
            g_log.abortFlag = &abortFlag;

            DWORD waitResult;
            while ((waitResult = MsgWaitForMultipleObjectsEx(1, &hThread, 15000, QS_ALLINPUT,
                                                             MWMO_INPUTAVAILABLE)) == WAIT_OBJECT_0 + 1) {
                pumpMessages();
            }
            CHECK(waitResult == WAIT_OBJECT_0);
            if (waitResult != WAIT_OBJECT_0) abortFlag.store(true, std::memory_order_relaxed);
            WaitForSingleObject(hThread, INFINITE);
            CloseHandle(hThread);
            g_log.abortFlag = nullptr;
            g_log.action = CanvasExit::Complete;

            const bool interrupted = action != CanvasExit::Complete;
            const bool wrongStart = action == CanvasExit::WrongStart;
            const bool expectedRestore = !interrupted || restoreOnAbort;
            POINT firstCursor{}, afterCursor{};
            bool readCursor = false;
            bool atOrigin = false;
            bool ctrlReleased = false;
            bool lmbReleased = false;
            const auto observationStart = GetTickCount64();
            ULONGLONG observationMs = 0;
            bool immediateRestore = false;
            for (bool firstObservation = true;; firstObservation = false) {
                if (!firstObservation) pumpMessages();
                readCursor = GetCursorPos(&afterCursor) != FALSE;
                atOrigin = readCursor && std::abs(afterCursor.x - origCursor.x) <= 1 &&
                           std::abs(afterCursor.y - origCursor.y) <= 1;
                ctrlReleased = (GetAsyncKeyState(VK_CONTROL) & 0x8000) == 0;
                lmbReleased = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0;
                if (firstObservation) {
                    firstCursor = afterCursor;
                    immediateRestore = atOrigin;
                }
                observationMs = GetTickCount64() - observationStart;
                if ((expectedRestore && atOrigin && ctrlReleased && lmbReleased) || observationMs >= 100) break;
                Sleep(1);
            }
            pumpMessages();
            const auto est = md::estimateExecution(plan, timing);

            std::printf("Simulated Win32 Canvas execution for \"%ls\":\n", label);
            std::printf("  completed=%d strokesDrawn=%zu/%zu captured=%zu elapsed=%.1fms (est=%.1fms) events=%zu failed=%zu\n",
                        stats.completed ? 1 : 0, stats.strokesDrawn, plan.strokes.size(),
                        g_log.capturedStrokes.size(), stats.elapsedMs, est.durationMs,
                        stats.inputEventsSent, stats.failedInputEvents);
            const char* cursorStatus = !readCursor ? "unreadable" : expectedRestore
                ? (atOrigin ? (immediateRestore ? "immediate" : "observed after wait") : "not restored")
                : (atOrigin ? "unexpectedly restored" : "not restored (by policy)");
            std::printf("  cursor=%s after %llu ms (origin %ld,%ld; immediate %ld,%ld; final %ld,%ld); Ctrl released=%d LMB released=%d\n",
                        cursorStatus, observationMs, origCursor.x, origCursor.y, firstCursor.x, firstCursor.y,
                        afterCursor.x, afterCursor.y, ctrlReleased, lmbReleased);

            CHECK(stats.completed == !interrupted);
            CHECK(stats.abortedFocusLost == (interrupted && !wrongStart));
            CHECK(stats.unsafeTransition == wrongStart);
            CHECK(!stats.inputSendFailed);
            CHECK(stats.failedInputEvents == 0);
            if (interrupted) {
                CHECK(g_log.interruptedOnMove);
                CHECK(g_log.downsWithCtrl == (wrongStart ? 0 : 1));
                CHECK(stats.strokesDrawn == 0);
                CHECK(abortFlag.load(std::memory_order_relaxed) != wrongStart);
                if (action == CanvasExit::LoseForeground) {
                    CHECK(g_log.withdrewForeground);
                    CHECK(GetForegroundWindow() != hwnd);
                } else {
                    CHECK(GetForegroundWindow() == hwnd);
                    CHECK(g_log.strokeUps == (wrongStart ? 0 : 1) && !g_log.mouseDown);
                }
            } else {
                CHECK(stats.strokesDrawn == plan.strokes.size());
                CHECK(g_log.capturedStrokes.size() == plan.strokes.size());
                CHECK(g_log.downsWithCtrl == plan.strokes.size());
                CHECK(g_log.strokeUps == plan.strokes.size() && !g_log.mouseDown);
            }
            CHECK(readCursor);
            CHECK(atOrigin == expectedRestore);
            if (timing.closureAccountingAudit && !interrupted) CHECK(immediateRestore);
            CHECK(ctrlReleased);
            CHECK(lmbReleased);
        };

        md::ScreenRect box{120, 120, 380, 380};
        if (profileOnly) {
            const auto cfg = md::makeTimingPreset(md::TimingProfile::SamplingFastMode);
            runCanvasCheck(L"Fast submission profile", md::planDrawing(L"I HAVE A BIG DICK", {120, 120, 337, 338}, cfg), cfg);
            SetCursorPos(userCursor.x, userCursor.y);
            md::setTargetProcessNameForTest(nullptr);
            DestroyWindow(hwnd);
            return;
        }
        runCanvasCheck(L"STOP FEEDING MID (Ref1014)", md::planDrawing(L"STOP FEEDING MID", box), md::TimingConfig{});
        const md::TimingConfig fidCfg = md::makeTimingPreset(md::TimingProfile::Fidelity1019);
        runCanvasCheck(L"A BARK? (Fidelity1019)", md::planDrawing(L"A BARK?", box, fidCfg.glyphSet), fidCfg);
        auto transition30 = md::makeTimingPreset(md::TimingProfile::SamplingTransition30);
        const auto holdPlan = md::planDrawing(L"HI", box, transition30.glyphSet);
        runCanvasCheck(L"HI (Transition 30)", holdPlan, transition30);
        transition30.postPressSettleMs = 250;
        runCanvasCheck(L"HI (Transition 30, cancel and restore)", holdPlan, transition30, CanvasExit::Cancel, true);

        auto fastStart = md::makeTimingPreset(md::TimingProfile::SamplingFastStrokeStart);
        const auto fastPlan = md::planDrawing(L"HI", box, fastStart.glyphSet);
        runCanvasCheck(L"HI (Fast Stroke Start)", fastPlan, fastStart);
        fastStart.postPressSettleMs = 250;
        for (const auto profile : {md::TimingProfile::SamplingQuality, md::TimingProfile::SamplingBalanced,
                                   md::TimingProfile::SamplingFastMode}) {
            const auto cfg = md::makeTimingPreset(profile);
            runCanvasCheck(md::timingProfileKeyName(profile), md::planDrawing(L"VC BD", box, cfg), cfg);
        }
        auto guarded = md::makeTimingPreset(md::TimingProfile::SamplingBalanced);
        guarded.ctrlSettleMs = 50; // Let the canvas displace the cursor before LEFTDOWN.
        runCanvasCheck(L"Balanced (displaced stroke start)", md::planDrawing(L"HI", box, guarded), guarded,
                       CanvasExit::WrongStart);
        runCanvasCheck(L"HI (mid-stroke focus loss, no restore)", fastPlan, fastStart, CanvasExit::LoseForeground);
        SetCursorPos(userCursor.x, userCursor.y);

        md::setTargetProcessNameForTest(nullptr);
    } else {
        std::printf("SKIP: test canvas could not acquire foreground; live Win32 cleanup unverified.\n");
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
    const md::TimingConfig defCfg;
    CHECK(defCfg.version == 45);
    CHECK(defCfg.profile == md::TimingProfile::Reference1014);
    CHECK(defCfg.executionMode == md::ExecutionMode::ScheduleQpc);
    CHECK(defCfg.glyphSet == md::GlyphSet::Reference1014);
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
    CHECK(vel830Prof.glyphSet == md::GlyphSet::Reference1014);
    CHECK(vel830Prof.interpolationMode == 4);
    CHECK(!vel830Prof.holdCtrlThroughout);
    CHECK(std::abs(vel830Prof.cruiseStepPx - 5.1) < 1e-6);
    CHECK(vel830Prof.moveStepMs == 6);
    CHECK(vel830Prof.bevelPauseMs == 8);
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

    const md::TimingConfig fid1019Prof = md::makeTimingPreset(md::TimingProfile::Fidelity1019);
    CHECK(fid1019Prof.executionMode == md::ExecutionMode::ScheduleQpc);
    CHECK(fid1019Prof.glyphSet == md::GlyphSet::Targeted1019);
    CHECK(fid1019Prof.interpolationMode == 5);
    CHECK(!fid1019Prof.holdCtrlThroughout);
    CHECK(std::abs(fid1019Prof.cruiseStepPx - 5.1) < 1e-6);
    CHECK(fid1019Prof.moveStepMs == 6);
    CHECK(std::abs(fid1019Prof.nearCornerStepPx - 3.0) < 1e-6);
    CHECK(fid1019Prof.bevelStepMs == 9);
    CHECK(fid1019Prof.bevelPauseMs == 15);
    CHECK(fid1019Prof.cornerPauseMs == 24);
    CHECK(fid1019Prof.endDwellMs == 25);
    CHECK(fid1019Prof.releaseGapMs + fid1019Prof.postReleaseSettleMs >= 49);
    CHECK(fid1019Prof.prePressSettleMs + fid1019Prof.ctrlSettleMs >= 37);

    const md::TimingConfig fid1019EnvProf = md::makeTimingPreset(md::TimingProfile::Fidelity1019Env);
    CHECK(fid1019EnvProf.interpolationMode == 5);
    CHECK(fid1019EnvProf.glyphSet == md::GlyphSet::Reference1014);

    const md::TimingConfig fid1020Prof = md::makeTimingPreset(md::TimingProfile::Fidelity1020);
    CHECK(fid1020Prof.interpolationMode == 6);
    CHECK(fid1020Prof.glyphSet == md::GlyphSet::Targeted1019);
    CHECK(std::abs(fid1020Prof.endLandingZonePx - 14.0) < 1e-6);
    CHECK(fid1020Prof.endDwellMs == 36);
    CHECK(std::abs(fid1020Prof.endRetracePx - 3.5) < 1e-6);
    CHECK(fid1020Prof.endRetraceIndependentOnly);

    const md::TimingConfig fid1020LandProf = md::makeTimingPreset(md::TimingProfile::Fidelity1020Land);
    CHECK(fid1020LandProf.interpolationMode == 6);
    CHECK(std::abs(fid1020LandProf.endLandingZonePx - 15.0) < 1e-6);
    CHECK(fid1020LandProf.endDwellMs == 25);
    CHECK(fid1020LandProf.endRetracePx == 0.0);

    const md::TimingConfig fid1020DwellProf = md::makeTimingPreset(md::TimingProfile::Fidelity1020Dwell);
    CHECK(fid1020DwellProf.interpolationMode == 6);
    CHECK(std::abs(fid1020DwellProf.endLandingZonePx - 8.0) < 1e-6);
    CHECK(fid1020DwellProf.endDwellMs == 42);
    CHECK(fid1020DwellProf.endRetracePx == 0.0);

    const md::TimingConfig fid1020RetraceProf = md::makeTimingPreset(md::TimingProfile::Fidelity1020Retrace);
    CHECK(fid1020RetraceProf.interpolationMode == 6);
    CHECK(std::abs(fid1020RetraceProf.endLandingZonePx - 8.0) < 1e-6);
    CHECK(std::abs(fid1020RetraceProf.endRetracePx - 4.0) < 1e-6);
    CHECK(!fid1020RetraceProf.endRetraceIndependentOnly);

    const md::TimingConfig fid1021Prof = md::makeTimingPreset(md::TimingProfile::Fidelity1021);
    CHECK(fid1021Prof.executionMode == md::ExecutionMode::ScheduleQpc);
    CHECK(fid1021Prof.interpolationMode == 7);
    CHECK(fid1021Prof.glyphSet == md::GlyphSet::Targeted1019);
    CHECK(std::abs(fid1021Prof.cruiseStepPx - 5.1) < 1e-6);
    CHECK(fid1021Prof.moveStepMs == 6);
    CHECK(std::abs(fid1021Prof.cornerCosThreshold - 0.48) < 1e-6);
    CHECK(std::abs(fid1021Prof.minPrecisionSegPx - 20.0) < 1e-6);
    CHECK(std::abs(fid1021Prof.shortApproachStepPx - 3.2) < 1e-6);
    CHECK(fid1021Prof.bevelPauseMs == 17);
    CHECK(fid1021Prof.cornerPauseMs == 26);
    CHECK(fid1021Prof.endDwellMs == 30);
    CHECK(fid1021Prof.endRetracePreDwellMs == 14);
    CHECK(fid1021Prof.endRetracePostDwellMs == 8);
    CHECK(std::abs(fid1021Prof.endRetraceMinSegPx - 14.0) < 1e-6);
    CHECK(fid1021Prof.releaseGapMs + fid1021Prof.postReleaseSettleMs >= 49);
    CHECK(fid1021Prof.prePressSettleMs + fid1021Prof.ctrlSettleMs >= 37);

    const md::TimingConfig sampRobustProf = md::makeTimingPreset(md::TimingProfile::SamplingRobust);
    CHECK(sampRobustProf.executionMode == md::ExecutionMode::ScheduleQpc);
    CHECK(sampRobustProf.interpolationMode == 8);
    CHECK(sampRobustProf.glyphSet == md::GlyphSet::Targeted1019);
    CHECK(std::abs(sampRobustProf.cruiseStepPx - 5.1) < 1e-6);
    CHECK(sampRobustProf.moveStepMs == 6);
    CHECK(std::abs(sampRobustProf.endRetracePx - 2.0) < 1e-6);
    CHECK(!sampRobustProf.endRetraceIndependentOnly);
    CHECK(sampRobustProf.vertexPreSplitMs == 13);
    CHECK(sampRobustProf.cornerBudgetMs == 45);
    CHECK(sampRobustProf.bevelBudgetMs == 29);
    CHECK(sampRobustProf.endBudgetMs == 50);
    CHECK(sampRobustProf.releaseGapMs + sampRobustProf.postReleaseSettleMs >= 48);
    CHECK(sampRobustProf.prePressSettleMs + sampRobustProf.ctrlSettleMs >= 37);

    const md::TimingConfig sampStrRelProf = md::makeTimingPreset(md::TimingProfile::SamplingStrokeRel);
    CHECK(sampStrRelProf.executionMode == md::ExecutionMode::ScheduleQpc);
    CHECK(sampStrRelProf.interpolationMode == 9);
    CHECK(sampStrRelProf.glyphSet == md::GlyphSet::Targeted1019);
    CHECK(std::abs(sampStrRelProf.cruiseStepPx - 5.1) < 1e-6);
    CHECK(sampStrRelProf.moveStepMs == 6);
    CHECK(std::abs(sampStrRelProf.endRetracePx - 2.0) < 1e-6);
    CHECK(!sampStrRelProf.endRetraceIndependentOnly);
    CHECK(sampStrRelProf.vertexPreSplitMs == 10);
    CHECK(std::abs(sampStrRelProf.strokePeriodMs - 49.5) < 1e-6);
    CHECK(std::abs(sampStrRelProf.strokePhaseMarginMs - 6.5) < 1e-6);
    CHECK(sampStrRelProf.releaseGapMs + sampStrRelProf.postReleaseSettleMs >= 48);

    const md::TimingConfig sampFastProf = md::makeTimingPreset(md::TimingProfile::SamplingFast);
    CHECK(sampFastProf.executionMode == md::ExecutionMode::ScheduleQpc);
    CHECK(sampFastProf.interpolationMode == 10);
    CHECK(sampFastProf.glyphSet == md::GlyphSet::Targeted1019);
    CHECK(std::abs(sampFastProf.cruiseStepPx - 9.5) < 1e-6);
    CHECK(sampFastProf.moveStepMs == 6);
    CHECK(std::abs(sampFastProf.minPrecisionSegPx - 18.0) < 1e-6);
    CHECK(std::abs(sampFastProf.endLandingZonePx - 7.0) < 1e-6);
    CHECK(std::abs(sampFastProf.endRetracePx - 2.0) < 1e-6);
    CHECK(std::abs(sampFastProf.endRetraceMinSegPx - 4.5) < 1e-6);
    CHECK(!sampFastProf.endRetraceIndependentOnly);
    CHECK(sampFastProf.selectiveSeamRetrace);
    CHECK(sampFastProf.seamEndDwellMs == 15);
    CHECK(std::abs(sampFastProf.startTakeoffStepPx - 2.0) < 1e-6);
    CHECK(sampFastProf.startTakeoffStepMs == 10);
    CHECK(sampFastProf.vertexPreSplitMs == 10);
    CHECK(sampFastProf.cornerBudgetMs == 51);
    CHECK(sampFastProf.bevelBudgetMs == 38);
    CHECK(sampFastProf.endBudgetMs == 56);
    CHECK(sampFastProf.releaseGapMs + sampFastProf.postReleaseSettleMs >= 48);
    CHECK(sampFastProf.prePressSettleMs + sampFastProf.ctrlSettleMs >= 17);

    // 1.0.24 controlled A/B Profiles B, C (cruise-only changes from SamplingRobust) & D (Mode 10 + Robust transitions).
    const md::TimingConfig sampRob1100Prof = md::makeTimingPreset(md::TimingProfile::SamplingRobust1100);
    CHECK(sampRob1100Prof.interpolationMode == 8);
    CHECK(std::abs(sampRob1100Prof.cruiseStepPx - 6.6) < 1e-6);
    CHECK(sampRob1100Prof.moveStepMs == sampRobustProf.moveStepMs);
    CHECK(std::abs(sampRob1100Prof.minPrecisionSegPx - sampRobustProf.minPrecisionSegPx) < 1e-6);
    CHECK(std::abs(sampRob1100Prof.endLandingZonePx - sampRobustProf.endLandingZonePx) < 1e-6);
    CHECK(std::abs(sampRob1100Prof.endCoreZonePx - sampRobustProf.endCoreZonePx) < 1e-6);
    CHECK(!sampRob1100Prof.selectiveSeamRetrace);
    CHECK(sampRob1100Prof.initialSettleMs == 52 && sampRob1100Prof.prePressSettleMs == 22);
    CHECK(sampRob1100Prof.ctrlSettleMs == 15 && sampRob1100Prof.postPressSettleMs == 24);
    CHECK(sampRob1100Prof.releaseGapMs == 12 && sampRob1100Prof.postReleaseSettleMs == 36 && sampRob1100Prof.finalSettleMs == 14);

    const md::TimingConfig sampRob1300Prof = md::makeTimingPreset(md::TimingProfile::SamplingRobust1300);
    CHECK(sampRob1300Prof.interpolationMode == 8);
    CHECK(std::abs(sampRob1300Prof.cruiseStepPx - 7.8) < 1e-6);
    CHECK(sampRob1300Prof.moveStepMs == sampRobustProf.moveStepMs);
    CHECK(std::abs(sampRob1300Prof.minPrecisionSegPx - sampRobustProf.minPrecisionSegPx) < 1e-6);
    CHECK(std::abs(sampRob1300Prof.endLandingZonePx - sampRobustProf.endLandingZonePx) < 1e-6);
    CHECK(!sampRob1300Prof.selectiveSeamRetrace);
    CHECK(sampRob1300Prof.initialSettleMs == 52 && sampRob1300Prof.prePressSettleMs == 22 && sampRob1300Prof.ctrlSettleMs == 15);

    const md::TimingConfig sampFastFixProf = md::makeTimingPreset(md::TimingProfile::SamplingFastSafeTrans);
    CHECK(sampFastFixProf.interpolationMode == 10);
    CHECK(std::abs(sampFastFixProf.cruiseStepPx - 9.5) < 1e-6);
    CHECK(std::abs(sampFastFixProf.endLandingZonePx - 7.0) < 1e-6);
    CHECK(std::abs(sampFastFixProf.endCoreZonePx - 2.8) < 1e-6);
    CHECK(sampFastFixProf.selectiveSeamRetrace && sampFastFixProf.seamEndDwellMs == 15);
    CHECK(sampFastFixProf.initialSettleMs == 52);
    CHECK(sampFastFixProf.prePressSettleMs == 22);
    CHECK(sampFastFixProf.ctrlSettleMs == 15);
    CHECK(sampFastFixProf.postPressSettleMs == 24);
    CHECK(sampFastFixProf.releaseGapMs == 12);
    CHECK(sampFastFixProf.postReleaseSettleMs == 36);
    CHECK(sampFastFixProf.finalSettleMs == 14);

    // 1.0.25 controlled cruise experiments derived strictly from promoted Balanced (Profile D):
    // change ONLY cruiseStepPx/moveStepPx to 10.8 (1800 px/s) and 12.0 (2000 px/s), keeping transitions & protection identical.
    const md::TimingConfig sampFast1800Prof = md::makeTimingPreset(md::TimingProfile::SamplingFast1800);
    CHECK(sampFast1800Prof.interpolationMode == 10);
    CHECK(std::abs(sampFast1800Prof.cruiseStepPx - 10.8) < 1e-6);
    CHECK(sampFast1800Prof.moveStepMs == 6);
    CHECK(std::abs(sampFast1800Prof.minPrecisionSegPx - sampFastFixProf.minPrecisionSegPx) < 1e-6);
    CHECK(std::abs(sampFast1800Prof.endLandingZonePx - sampFastFixProf.endLandingZonePx) < 1e-6);
    CHECK(std::abs(sampFast1800Prof.endCoreZonePx - sampFastFixProf.endCoreZonePx) < 1e-6);
    CHECK(sampFast1800Prof.selectiveSeamRetrace == sampFastFixProf.selectiveSeamRetrace);
    CHECK(sampFast1800Prof.initialSettleMs == 52 && sampFast1800Prof.prePressSettleMs == 22 && sampFast1800Prof.ctrlSettleMs == 15);
    CHECK(sampFast1800Prof.postPressSettleMs == 24 && sampFast1800Prof.releaseGapMs == 12 && sampFast1800Prof.postReleaseSettleMs == 36 && sampFast1800Prof.finalSettleMs == 14);

    const md::TimingConfig sampFast2000Prof = md::makeTimingPreset(md::TimingProfile::SamplingFast2000);
    CHECK(sampFast2000Prof.interpolationMode == 10);
    CHECK(std::abs(sampFast2000Prof.cruiseStepPx - 12.0) < 1e-6);
    CHECK(sampFast2000Prof.moveStepMs == 6);
    CHECK(std::abs(sampFast2000Prof.minPrecisionSegPx - sampFastFixProf.minPrecisionSegPx) < 1e-6);
    CHECK(std::abs(sampFast2000Prof.endLandingZonePx - sampFastFixProf.endLandingZonePx) < 1e-6);
    CHECK(std::abs(sampFast2000Prof.endCoreZonePx - sampFastFixProf.endCoreZonePx) < 1e-6);
    CHECK(sampFast2000Prof.selectiveSeamRetrace == sampFastFixProf.selectiveSeamRetrace);
    CHECK(sampFast2000Prof.initialSettleMs == 52 && sampFast2000Prof.prePressSettleMs == 22 && sampFast2000Prof.ctrlSettleMs == 15);
    CHECK(sampFast2000Prof.postPressSettleMs == 24 && sampFast2000Prof.releaseGapMs == 12 && sampFast2000Prof.postReleaseSettleMs == 36 && sampFast2000Prof.finalSettleMs == 14);

    // 1.0.26 Experimental Geometry-Aware preset (Mode 11 + validated 1.0.22 Robust transitions):
    const md::TimingConfig sampGeoProf = md::makeTimingPreset(md::TimingProfile::SamplingGeometry);
    CHECK(sampGeoProf.version == 45);
    CHECK(sampGeoProf.interpolationMode == 11);
    CHECK(!sampGeoProf.holdCtrlThroughout);
    CHECK(std::abs(sampGeoProf.cruiseStepPx - 12.0) < 1e-6);
    CHECK(sampGeoProf.moveStepMs == 6);
    CHECK(sampGeoProf.vertexPreSplitMs == 0);
    CHECK(sampGeoProf.initialSettleMs == 52 && sampGeoProf.prePressSettleMs == 22 && sampGeoProf.ctrlSettleMs == 15);
    CHECK(sampGeoProf.postPressSettleMs == 24 && sampGeoProf.releaseGapMs == 12 && sampGeoProf.postReleaseSettleMs == 36 && sampGeoProf.finalSettleMs == 14);

    // 2. Verify velocity envelope behavior, straight-segment speed metrics, and 1.0.19 short-segment precision.
    {
        md::DrawingPlan longPlan;
        longPlan.targetRect = md::ScreenRect{0, 0, 300, 300};
        longPlan.strokes = {
            {{50.0, 50.0}, {150.0, 50.0}, {150.0, 150.0}}
        };
        longPlan.totalInkPx = 200.0;

        for (const auto& prof : {defCfg, leg109Prof, qualProf, fast400Prof, vel830Prof,
                                 vel830Step8Prof, vel830SafeProf, fid1019Prof, fid1019EnvProf,
                                 fid1020Prof, fid1020LandProf, fid1020DwellProf, fid1020RetraceProf,
                                 fid1021Prof, sampRobustProf, sampRob1100Prof, sampRob1300Prof,
                                 sampStrRelProf, sampFastProf, sampFastFixProf,
                                 sampFast1800Prof, sampFast2000Prof, sampGeoProf}) {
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
        const auto estFid19 = md::estimateExecution(longPlan, fid1019Prof);

        CHECK(est830.durationMs < est830Safe.durationMs);
        CHECK(est830.durationMs < est400.durationMs);
        CHECK(est400.durationMs < estRef.durationMs);
        CHECK(estFid19.durationMs < est400.durationMs);
        CHECK(estFid19.durationMs < estRef.durationMs);
        CHECK(est830.expectedStraightPxPerSec >= 780.0 && est830.expectedStraightPxPerSec <= 920.0);
        CHECK(estFid19.expectedStraightPxPerSec >= 780.0 && estFid19.expectedStraightPxPerSec <= 920.0);
        CHECK(est830.averageDrawPxPerSec < est830.expectedStraightPxPerSec);
        CHECK(est830.cruiseInkPx < longPlan.totalInkPx); // vertices & ends decelerate cleanly
        CHECK(estLeg109.durationMs > estLeg109.nominalDurationMs);

        // Short 8 px bevel proxy & 8.6 px '?' dot:
        // Mode 4 (ExpVel830) forced ~35% cruise onto 8 px segments, whereas Mode 5 (Fidelity1019)
        // must keep short bevel/dot segments completely out of high-speed cruise (cruiseInkPx == 0).
        md::DrawingPlan bevelPlan;
        bevelPlan.targetRect = md::ScreenRect{0, 0, 300, 300};
        bevelPlan.strokes = {
            {{50.0, 50.0}, {50.0, 42.0}, {58.0, 42.0}}
        };
        const auto estBevel830 = md::estimateExecution(bevelPlan, vel830Prof);
        const auto estBevel19 = md::estimateExecution(bevelPlan, fid1019Prof);
        CHECK(estBevel830.cruiseInkPx > 0.0);
        CHECK(estBevel19.cruiseInkPx == 0.0);
        CHECK(estBevel19.cruiseDurationMs == 0.0);
        CHECK(estBevel19.moveDurationMs > estBevel830.moveDurationMs);
        CHECK(estBevel19.dwellDurationMs > estBevel830.dwellDurationMs);

        md::DrawingPlan dotPlan;
        dotPlan.targetRect = md::ScreenRect{0, 0, 300, 300};
        dotPlan.strokes = {{{50.0, 50.0}, {50.0, 58.6}}};
        const auto estDot19 = md::estimateExecution(dotPlan, fid1019Prof);
        CHECK(estDot19.cruiseInkPx == 0.0);
        CHECK(estDot19.moveEvents >= 4); // start move + >= 2 precision steps + arrival
        CHECK(estDot19.moveDurationMs > 0.0);
    }

    // 3. Verify 1.0.14 closed-path baselines AND 1.0.19 Targeted1019 glyph fixes.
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

        const md::GlyphDef* gARef = md::getGlyph(L'A', md::GlyphSet::Reference1014);
        const md::GlyphDef* gA19 = md::getGlyph(L'A', md::GlyphSet::Targeted1019);
        CHECK(gARef != nullptr && gARef->strokes.size() == 1);
        CHECK(gA19 != nullptr && gA19->strokes.size() == 2);
        CHECK(std::abs(gARef->width - gA19->width) < 1e-6);
        CHECK(gA19->strokes[0].size() == 3); // clean inverted V without 180-deg retrace
        CHECK(gA19->strokes[1].size() == 2); // independent left-to-right crossbar
        CHECK(gA19->strokes[1].front().x < 0.14 && gA19->strokes[1].back().x > 0.58);

        const md::GlyphDef* gP19 = md::getGlyph(L'P', md::GlyphSet::Targeted1019);
        const md::GlyphDef* gR19 = md::getGlyph(L'R', md::GlyphSet::Targeted1019);
        const md::GlyphDef* gQ19 = md::getGlyph(L'?', md::GlyphSet::Targeted1019);
        CHECK(gP19 != nullptr && gP19->strokes[0].back().y <= 0.32 + 1e-6);
        CHECK(gR19 != nullptr && gR19->strokes.size() == 2 &&
              gR19->strokes[0].back().y <= 0.32 + 1e-6 &&
              gR19->strokes[1].front().x <= 0.34);
        CHECK(gQ19 != nullptr && gQ19->strokes.size() == 2 &&
              (gQ19->strokes[1][1].y - gQ19->strokes[1][0].y) >= 0.159);

        // 1.0.30 font refinements: footless single-stroke '1' in both sets; lower-separated 'Q' tail in GlyphPrecision only.
        for (const auto gs : {md::GlyphSet::Targeted1019, md::GlyphSet::GlyphPrecision}) {
            const md::GlyphDef* g1 = md::getGlyph(L'1', gs);
            const md::GlyphDef* gI = md::getGlyph(L'I', gs);
            CHECK(g1 != nullptr && gI != nullptr && g1->strokes.size() == 1 && g1->strokes[0].size() == 3);
            CHECK(std::abs(g1->width - 0.36) < 1e-6 && g1->width >= gI->width + 0.10);
            CHECK(std::abs(g1->strokes[0][0].x - 0.02) < 1e-6 && std::abs(g1->strokes[0][0].y - 0.22) < 1e-6);
            CHECK(std::abs(g1->strokes[0][1].x - 0.24) < 1e-6 && std::abs(g1->strokes[0][1].y - 0.00) < 1e-6);
            CHECK(std::abs(g1->strokes[0][2].x - 0.24) < 1e-6 && std::abs(g1->strokes[0][2].y - 1.00) < 1e-6);
        }
        const md::GlyphDef* gQBal = md::getGlyph(L'Q', md::GlyphSet::Targeted1019);
        const md::GlyphDef* gQGp  = md::getGlyph(L'Q', md::GlyphSet::GlyphPrecision);
        CHECK(gQBal != nullptr && gQGp != nullptr && gQBal->strokes.size() == 2 && gQGp->strokes.size() == 2);
        CHECK(std::abs(gQBal->width - 0.72) < 1e-6 && std::abs(gQGp->width - 0.75) < 1e-6);
        CHECK(gQBal->strokes[0].size() == gQGp->strokes[0].size());
        CHECK(std::abs(gQGp->strokes[1][0].x - 0.38) < 1e-6 && std::abs(gQGp->strokes[1][0].y - 0.64) < 1e-6);
        CHECK(std::abs(gQGp->strokes[1][1].x - 0.75) < 1e-6 && std::abs(gQGp->strokes[1][1].y - 1.08) < 1e-6);
        CHECK(md::getGlyph(L'R', md::GlyphSet::GlyphPrecision) == gR19);
    }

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
        WritePrivateProfileStringW(L"Other", L"Keep", L"untouched", cfgPath.c_str());
        using Profile = md::TimingProfile;
        for (const auto* name : {L"Legacy109Exact", L"Reference1014", L"ExpVel830", L"Fidelity1019", L"Fidelity1020", L"SamplingRobust", L"SamplingStrokeRel", L"SamplingFast", L"SamplingFast1800", L"SamplingFast2000", L"SamplingGeometry", L"SamplingMovementPrecision", L"SamplingEndpointClosurePrecision", L"SamplingMovementFast", L"SamplingMovementOptimized", L"SamplingSpeedOptimized", L"SamplingGlyphPrecision", L"SamplingScaleAwarePrecision", L"SamplingPrecisionEfficiency", L"PrecisionEfficiency", L"SpeedOptimized", L"Balanced", L"Fast", L"HighQuality", L"Balanced1025", L"Unknown", L"SamplingHoldCtrlSafe", L"SamplingHoldCtrlFast", L"SamplingAdaptiveGlyph", L"SamplingActiveVertex", L"SamplingTransition30", L"SamplingForcedLod", L"SamplingActiveVertexFast", L"SamplingBevelPrecision", L"SamplingFastStrokeStart1035", L"SamplingClosurePrecision", L"SamplingBevelPrecisionV2", L"SamplingStrokeDirection", L"SamplingFastStrokeStart", L"SamplingResolutionAdaptive", L"SamplingCostAwareLayout", L"SamplingFastStrokeStart21", L"SamplingAdaptiveFast", L"SamplingLoopClosurePrecision", L"SamplingAdaptiveVertexMotion", L"SamplingQuality", L"SamplingBalanced", L"SamplingFastMode", L"Stable"}) {
            WritePrivateProfileStringW(L"Timing", L"Version", L"39", cfgPath.c_str());
            WritePrivateProfileStringW(L"Timing", L"Profile", name, cfgPath.c_str());
            WritePrivateProfileStringW(L"Timing", L"AppliedProfile", name, cfgPath.c_str());
            WritePrivateProfileStringW(L"Timing", L"InterpolationMode", L"11", cfgPath.c_str());
            WritePrivateProfileStringW(L"Timing", L"CruiseStepPx", L"6.0", cfgPath.c_str());
            md::AppConfig migrated = md::loadConfig();
            CHECK(migrated.calib.valid && migrated.calib.side == md::MinimapSide::Left);
            CHECK(migrated.timing.version == 45);
            CHECK(migrated.timing.profile == Profile::SamplingBalanced);
            CHECK(migrated.timing.appliedProfile == Profile::SamplingBalanced);
            CHECK(migrated.timing.interpolationMode == 10 && migrated.timing.glyphSet == md::GlyphSet::GlyphPrecision);
            CHECK(migrated.timing.activeVertexProtection && migrated.timing.reduceActiveVertexDwell &&
                  !migrated.timing.holdCtrlThroughout && migrated.timing.glyphLod == md::GlyphLod::Original);
            CHECK(migrated.timing.closurePrecision && migrated.timing.loopClosurePrecision &&
                  migrated.timing.closureAccountingAudit && !migrated.timing.selectiveQualityPrecision &&
                  !migrated.timing.fastSelectivePrecision && !migrated.timing.adaptiveVertexMotion &&
                  !migrated.timing.bevelPrecision && !migrated.timing.bevelPrecisionV2 &&
                  !migrated.timing.strokeDirectionOptimization && !migrated.timing.resolutionAdaptive &&
                  !migrated.timing.costAwareLayout && migrated.timing.postPressSettleMs == 24);
            CHECK(migrated.timing.precisionExperiment == md::PrecisionExperiment::GlyphPrecision);
            CHECK(migrated.timing.cruiseStepPx == 12.0 && migrated.timing.endRetracePx == 2.0);
            wchar_t canonical[64]{};
            GetPrivateProfileStringW(L"Timing", L"Profile", L"", canonical, 64, cfgPath.c_str());
            CHECK(std::wcscmp(canonical, L"SamplingBalanced") == 0);
            GetPrivateProfileStringW(L"Timing", L"AppliedProfile", L"", canonical, 64, cfgPath.c_str());
            CHECK(std::wcscmp(canonical, L"SamplingBalanced") == 0);
            wchar_t keep[32]{};
            GetPrivateProfileStringW(L"Other", L"Keep", L"", keep, 32, cfgPath.c_str());
            CHECK(std::wcscmp(keep, L"untouched") == 0);
            CHECK(GetPrivateProfileIntW(L"Timing", L"Version", 0, cfgPath.c_str()) == 45);
        }
        for (const auto name : {L"Legacy109Exact", L"Reference1014", L"ExpVel830", L"Fidelity1019", L"Fidelity1020", L"SamplingRobust", L"SamplingStrokeRel", L"SamplingFast", L"SamplingFast1800", L"SamplingFast2000", L"SamplingGeometry", L"SamplingMovementPrecision", L"SamplingEndpointClosurePrecision", L"SamplingMovementFast", L"SamplingMovementOptimized", L"SamplingSpeedOptimized", L"SpeedOptimized", L"SamplingGlyphPrecision", L"GlyphPrecision", L"SamplingScaleAwarePrecision", L"ScaleAwarePrecision", L"SamplingPrecisionEfficiency", L"PrecisionEfficiency", L"Balanced", L"Fast", L"HighQuality", L"Balanced1025", L"Unknown"}) {
            CHECK(md::parseTimingProfileName(name) != md::TimingProfile::Custom);
        }
        md::AppConfig discardedCfg;
        md::applyTimingPreset(discardedCfg.timing, md::TimingProfile::SamplingSpeedOptimized);
        CHECK(discardedCfg.timing.profile == md::TimingProfile::SamplingGlyphPrecision);
        CHECK(discardedCfg.timing.glyphSet == md::GlyphSet::GlyphPrecision);

        CHECK(md::parseTimingProfileName(L"Stable") == Profile::SamplingClosurePrecision);
        CHECK(md::parseTimingProfileName(L"AdaptiveFast") == Profile::Quality1014);
        for (const auto obsolete : {Profile::SamplingActiveVertex, Profile::SamplingTransition30, Profile::SamplingForcedLod,
                                    Profile::SamplingActiveVertexFast, Profile::SamplingBevelPrecision, Profile::SamplingFastStrokeStart1035,
                                    Profile::SamplingClosurePrecision, Profile::SamplingBevelPrecisionV2, Profile::SamplingStrokeDirection,
                                    Profile::SamplingFastStrokeStart, Profile::SamplingResolutionAdaptive, Profile::SamplingCostAwareLayout,
                                    Profile::SamplingFastStrokeStart21, Profile::SamplingAdaptiveFast,
                                    Profile::SamplingLoopClosurePrecision, Profile::SamplingAdaptiveVertexMotion}) {
            const auto* key = md::timingProfileKeyName(obsolete);
            CHECK(md::parseTimingProfileName(key) == obsolete);
            WritePrivateProfileStringW(L"Timing", L"Profile", key, cfgPath.c_str());
            CHECK(md::loadConfig().timing.profile == Profile::SamplingBalanced);
        }
        const struct { Profile profile; const wchar_t* key; } activeProfiles[] = {
            {Profile::SamplingQuality, L"SamplingQuality"},
            {Profile::SamplingBalanced, L"SamplingBalanced"},
            {Profile::SamplingFastMode, L"SamplingFastMode"},
        };
        for (const auto& [profile, key] : activeProfiles) {
            CHECK(md::parseTimingProfileName(key) == profile);
            CHECK(std::wcscmp(md::timingProfileKeyName(profile), key) == 0);
            md::applyTimingPreset(discardedCfg.timing, profile);
            CHECK(md::saveConfig(discardedCfg));
            const auto loaded = md::loadConfig().timing;
            CHECK(loaded.version == 45 && loaded.profile == profile && loaded.appliedProfile == profile);
            CHECK(loaded.activeVertexProtection && !loaded.holdCtrlThroughout);
            CHECK(loaded.holdCtrlMoveToPressMs == -1);
            CHECK(loaded.closurePrecision && loaded.loopClosurePrecision && loaded.closureAccountingAudit);
            CHECK(!loaded.bevelPrecisionV2 && !loaded.strokeDirectionOptimization && !loaded.resolutionAdaptive);
            CHECK(loaded.reduceActiveVertexDwell == (profile != Profile::SamplingQuality));
            CHECK(loaded.selectiveQualityPrecision == (profile == Profile::SamplingQuality));
            CHECK(loaded.fastSelectivePrecision == (profile == Profile::SamplingFastMode));
            CHECK(loaded.costAwareLayout == (profile == Profile::SamplingFastMode));
            CHECK(loaded.glyphLod == md::GlyphLod::Original);
            CHECK(loaded.postPressSettleMs == (profile == Profile::SamplingFastMode ? 21 : 24));
            for (const auto* oldVersion : {L"40", L"41", L"42", L"43", L"44"}) {
                WritePrivateProfileStringW(L"Timing", L"Version", oldVersion, cfgPath.c_str());
                const auto upgraded = md::loadConfig().timing;
                CHECK(upgraded.version == 45 && upgraded.profile == profile && upgraded.appliedProfile == profile);
            }
            WritePrivateProfileStringW(L"Timing", L"Version", L"39", cfgPath.c_str());
            CHECK(md::loadConfig().timing.profile == Profile::SamplingBalanced);
        }
        const auto historicalSafe = md::makeTimingPreset(Profile::SamplingHoldCtrlSafe);
        const auto historicalFast = md::makeTimingPreset(Profile::SamplingHoldCtrlFast);
        CHECK(historicalSafe.holdCtrlThroughout && historicalSafe.holdCtrlMoveToPressMs == -1);
        CHECK(historicalFast.holdCtrlThroughout && historicalFast.holdCtrlMoveToPressMs == 22);
        CHECK(md::parseTimingProfileName(L"SamplingHoldCtrlSafe") == Profile::SamplingHoldCtrlSafe);
        CHECK(md::parseTimingProfileName(L"SamplingHoldCtrlFast") == Profile::SamplingHoldCtrlFast);
        CHECK(md::parseTimingProfileName(L"SamplingAdaptiveGlyph") == Profile::SamplingAdaptiveGlyph);
        CHECK(md::makeTimingPreset(Profile::SamplingAdaptiveGlyph).glyphLod == md::GlyphLod::Adaptive);

        DeleteFileW(cfgPath.c_str());
        md::AppConfig freshCfg = md::loadConfig();
        CHECK(freshCfg.timing.profile == Profile::SamplingBalanced);
        CHECK(freshCfg.timing.closurePrecision && freshCfg.timing.loopClosurePrecision &&
              freshCfg.timing.closureAccountingAudit && freshCfg.timing.activeVertexProtection &&
              freshCfg.timing.reduceActiveVertexDwell);
        CHECK(!freshCfg.timing.selectiveQualityPrecision && !freshCfg.timing.fastSelectivePrecision &&
              !freshCfg.timing.adaptiveVertexMotion && !freshCfg.timing.resolutionAdaptive &&
              !freshCfg.timing.costAwareLayout && freshCfg.timing.postPressSettleMs == 24);
        CHECK(freshCfg.timing.version == 45 && freshCfg.timing.interpolationMode == 10);
        CHECK(freshCfg.timing.glyphSet == md::GlyphSet::GlyphPrecision);
        CHECK(freshCfg.timing.cruiseStepPx == 12.0);
        CHECK(freshCfg.timing.precisionExperiment == md::PrecisionExperiment::GlyphPrecision);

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

    // 5. Compare all 12 regression inputs across historical controls, 1.0.18, and 1.0.19 profiles on 217x218 px.
    const md::ScreenRect cal217{15, 847, 232, 1065}; // 217x218
    const wchar_t* regInputs[] = {
        L"AAAA", L"IIII", L"LLLL", L"OOOO", L"BBBB", L"GG", L"FEEDER",
        L"BUY BKB", L"UNDERSTAND", L"STOP FEEDING MID", L"DO U GET IT?", L"I HAVE A BIG DICK"
    };
    std::printf("=== 1.0.19 Schedule Diagnostics (217x218 px, Readable 1.0.14 Scale Caps) ===\n");
    std::printf("Input              | Scale     | Ref1014      | Leg109GTC      | ExpVel830    | Fid1019Env (+%%)   | Fidelity1019 (+%%, M+D+T, ev, Str/Avg px/s)\n");
    for (const wchar_t* s : regInputs) {
        md::DrawingPlan pRef = md::planDrawing(s, cal217, md::GlyphSet::Reference1014);
        md::DrawingPlan p19 = md::planDrawing(s, cal217, md::GlyphSet::Targeted1019);
        CHECK(std::abs(pRef.glyphWidthScalePx - p19.glyphWidthScalePx) < 1e-6);
        CHECK(std::abs(pRef.glyphHeightPx - p19.glyphHeightPx) < 1e-6);
        CHECK(pRef.lines == p19.lines);

        auto eRef = md::estimateExecution(pRef, defCfg);
        auto eLeg = md::estimateExecution(pRef, leg109Prof);
        auto e400 = md::estimateExecution(pRef, fast400Prof);
        auto e830 = md::estimateExecution(pRef, vel830Prof);
        auto eF19Env = md::estimateExecution(pRef, fid1019EnvProf);
        auto eF19 = md::estimateExecution(p19, fid1019Prof);
        CHECK(e830.durationMs < e400.durationMs);
        CHECK(e400.durationMs < eRef.durationMs);
        CHECK(eF19.durationMs < eRef.durationMs);
        CHECK(eF19Env.durationMs >= e830.durationMs);
        CHECK(eF19.expectedStraightPxPerSec >= 760.0);

        const double envPct = ((eF19Env.durationMs - e830.durationMs) / e830.durationMs) * 100.0;
        const double fidPct = ((eF19.durationMs - e830.durationMs) / e830.durationMs) * 100.0;
        std::printf("%-18ls | %4.1fx%4.1f | %5.2fs(%3zu) | %4.2f/%4.2fs(%3zu) | %4.2fs(%3zu) | %4.2fs (+%4.1f%%) | %4.2fs (+%4.1f%%, %4.2f+%4.2f+%4.2f, %3zu, %3.0f/%3.0f)\n",
                    s, p19.glyphWidthScalePx, p19.glyphHeightPx,
                    eRef.durationMs / 1000.0, eRef.inputEvents,
                    eLeg.durationMs / 1000.0, eLeg.nominalDurationMs / 1000.0, eLeg.inputEvents,
                    e830.durationMs / 1000.0, e830.inputEvents,
                    eF19Env.durationMs / 1000.0, envPct,
                    eF19.durationMs / 1000.0, fidPct,
                    eF19.moveDurationMs / 1000.0, eF19.dwellDurationMs / 1000.0, eF19.transitionDurationMs / 1000.0,
                    eF19.inputEvents,
                    eF19.expectedStraightPxPerSec, eF19.averageDrawPxPerSec);
    }
}

void testEndpointFidelityDiagnostics() {
    const auto pRef = md::makeTimingPreset(md::TimingProfile::Reference1014);
    const auto p19 = md::makeTimingPreset(md::TimingProfile::Fidelity1019);
    const auto pLand = md::makeTimingPreset(md::TimingProfile::Fidelity1020Land);
    const auto pDwell = md::makeTimingPreset(md::TimingProfile::Fidelity1020Dwell);
    const auto pRetrace = md::makeTimingPreset(md::TimingProfile::Fidelity1020Retrace);
    const auto p20 = md::makeTimingPreset(md::TimingProfile::Fidelity1020);
    const auto p21 = md::makeTimingPreset(md::TimingProfile::Fidelity1021);

    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);

    auto verifyStrokeEndpointsAndRetrace = [&](const md::DrawingPlan& plan, const md::TimingConfig& cfg, bool expectRetrace) {
        const auto ins = md::collectDrawingInputsForTest(plan, cfg, POINT{0, 0}, false);
        size_t sIdx = 0;
        bool inStroke = false;
        std::vector<POINT> pts;
        size_t retracedStrokes = 0;

        for (size_t i = 0; i < ins.size(); ++i) {
            const INPUT& in = ins[i];
            if (in.type == INPUT_MOUSE && (in.mi.dwFlags & MOUSEEVENTF_LEFTDOWN)) {
                inStroke = true;
                pts.clear();
                for (size_t k = i; k > 0; --k) {
                    if (ins[k - 1].type == INPUT_MOUSE && (ins[k - 1].mi.dwFlags & MOUSEEVENTF_MOVE)) {
                        int px = vx + static_cast<int>(std::lround(ins[k - 1].mi.dx * (vw - 1) / 65535.0));
                        int py = vy + static_cast<int>(std::lround(ins[k - 1].mi.dy * (vh - 1) / 65535.0));
                        pts.push_back(POINT{px, py});
                        break;
                    }
                }
            } else if (in.type == INPUT_MOUSE && (in.mi.dwFlags & MOUSEEVENTF_MOVE) && inStroke) {
                int px = vx + static_cast<int>(std::lround(in.mi.dx * (vw - 1) / 65535.0));
                int py = vy + static_cast<int>(std::lround(in.mi.dy * (vh - 1) / 65535.0));
                pts.push_back(POINT{px, py});
            } else if (in.type == INPUT_MOUSE && (in.mi.dwFlags & MOUSEEVENTF_LEFTUP) && inStroke) {
                inStroke = false;
                const auto& stroke = plan.strokes[sIdx++];
                const double x0 = stroke[stroke.size() - 2].x;
                const double y0 = stroke[stroke.size() - 2].y;
                const double x1 = stroke.back().x;
                const double y1 = stroke.back().y;
                const int expEndX = static_cast<int>(std::lround(x1));
                const int expEndY = static_cast<int>(std::lround(y1));

                // Intended endpoint MUST be reached while LEFTDOWN is held (search backward so
                // closed-path overlaps reaching the end coordinate earlier don't mask the terminal arrival).
                size_t endPosIdx = pts.size();
                for (size_t pi = pts.size(); pi-- > 0;) {
                    if (pts[pi].x == expEndX && pts[pi].y == expEndY) {
                        endPosIdx = pi;
                        break;
                    }
                }
                CHECK(endPosIdx < pts.size());

                if (endPosIdx + 1 < pts.size()) {
                    ++retracedStrokes;
                    // Verify zero overshoot and strict containment along the final stroke segment during retrace.
                    const double segLen = std::hypot(x1 - x0, y1 - y0);
                    const double ux = (x1 - x0) / segLen;
                    const double uy = (y1 - y0) / segLen;
                    double prevProj = 0.0;
                    for (size_t pi = endPosIdx + 1; pi < pts.size(); ++pi) {
                        const double dx = static_cast<double>(pts[pi].x) - x1;
                        const double dy = static_cast<double>(pts[pi].y) - y1;
                        const double projBack = -(dx * ux + dy * uy);
                        const double perpDist = std::abs(dx * (-uy) + dy * ux);
                        CHECK(projBack > prevProj - 0.1 && projBack <= segLen * 0.36 + 1.0);
                        CHECK(perpDist <= 1.05);
                        prevProj = projBack;
                    }
                }
            }
        }
        CHECK(sIdx == plan.strokes.size());
        if (!expectRetrace) {
            CHECK(retracedStrokes == 0);
        } else {
            CHECK(retracedStrokes > 0);
        }
    };

    // 1. Controlled diagnostic pattern suite (Section 3):
    // Vertical T->B & B->T, Horizontal L->R & R->L, Diagonal both ways, Continuous L, Repeated ||||
    // tested at short (12px), medium (24px), and long stem (54px, 68px) scales.
    const md::ScreenRect diagRect{15, 847, 232, 1065};
    for (double len : {12.0, 24.0, 54.0, 68.0}) {
        md::DrawingPlan diagPlan;
        diagPlan.targetRect = diagRect;
        const double diagD = std::round(len * 0.7071);
        diagPlan.strokes = {
            {{40.0, 880.0}, {40.0, 880.0 + len}},                   // Vertical T->B
            {{55.0, 880.0 + len}, {55.0, 880.0}},                   // Vertical B->T
            {{70.0, 890.0}, {70.0 + len, 890.0}},                   // Horizontal L->R
            {{70.0 + len, 905.0}, {70.0, 905.0}},                   // Horizontal R->L
            {{70.0, 920.0}, {70.0 + diagD, 920.0 + diagD}},         // Diagonal TL->BR
            {{70.0 + diagD, 985.0}, {70.0, 985.0 - diagD}},         // Diagonal BR->TL
            {{160.0, 880.0}, {160.0, 880.0 + len}, {160.0 + std::min(40.0, len), 880.0 + len}}, // Continuous L
            {{180.0, 880.0}, {180.0, 880.0 + len}},                 // Repeated independent 1
            {{190.0, 880.0}, {190.0, 880.0 + len}},                 // Repeated independent 2
        };
        for (const auto& s : diagPlan.strokes) {
            for (size_t vi = 1; vi < s.size(); ++vi) {
                diagPlan.totalInkPx += std::hypot(s[vi].x - s[vi - 1].x, s[vi].y - s[vi - 1].y);
            }
        }

        verifyStrokeEndpointsAndRetrace(diagPlan, p19, false);
        verifyStrokeEndpointsAndRetrace(diagPlan, pLand, false);
        verifyStrokeEndpointsAndRetrace(diagPlan, pDwell, false);
        verifyStrokeEndpointsAndRetrace(diagPlan, pRetrace, len >= 18.0);
        verifyStrokeEndpointsAndRetrace(diagPlan, p20, len >= 18.0);
        verifyStrokeEndpointsAndRetrace(diagPlan, p21, len >= 14.0);

        const auto estShortCheck = md::estimateExecution(diagPlan, p20);
        const auto estShortCheck21 = md::estimateExecution(diagPlan, p21);
        if (len <= 12.0) {
            CHECK(estShortCheck.cruiseInkPx == 0.0); // never force 12px short strokes into high-speed cruise
            CHECK(estShortCheck21.cruiseInkPx == 0.0);
        } else if (len >= 54.0) {
            CHECK(estShortCheck.expectedStraightPxPerSec >= 810.0 && estShortCheck.expectedStraightPxPerSec <= 900.0);
            CHECK(estShortCheck21.expectedStraightPxPerSec >= 810.0 && estShortCheck21.expectedStraightPxPerSec <= 900.0);
        }
    }

    // Verify selective retrace in Fidelity1020 & Fidelity1021 leaves continuous strokes ('C', 'D', 'G', 'O', 'B') untraced
    // while cleanly protecting independent stems ('I', 'H', 'K', 'T').
    verifyStrokeEndpointsAndRetrace(md::planDrawing(L"CDGOBL", diagRect, p20.glyphSet), p20, false);
    verifyStrokeEndpointsAndRetrace(md::planDrawing(L"IHKT", diagRect, p20.glyphSet), p20, true);
    verifyStrokeEndpointsAndRetrace(md::planDrawing(L"CDGOBL", diagRect, p21.glyphSet), p21, false);
    verifyStrokeEndpointsAndRetrace(md::planDrawing(L"IHKTAEF", diagRect, p21.glyphSet), p21, true);

    // Localized 1.0.21 improvement check:
    // Upper/lower 'B' bevel segments (13.6..15.0 px) previously slipped past the 13.5px threshold in BBBB/BUY BKB.
    // Mode 7 (minPrecisionSegPx=20.0) must keep ALL 'B' bevels in full precision so cruiseInkPx drops compared with Mode 6.
    {
        const auto planBBBB = md::planDrawing(L"BBBB", diagRect, p21.glyphSet);
        const auto estB20 = md::estimateExecution(planBBBB, p20);
        const auto estB21 = md::estimateExecution(planBBBB, p21);
        CHECK(estB21.cruiseInkPx < estB20.cruiseInkPx);
        CHECK(estB21.moveDurationMs > estB20.moveDurationMs);
    }

    // 2. Full 18-phrase 1.0.21 Consolidation Matrix vs Balanced (Fidelity1020) on 217x218 px, 1080p.
    const wchar_t* reg18[] = {
        L"IIII", L"HHHH", L"KKKK", L"TTTT", L"LLLL", L"AAAA",
        L"BBBB", L"DDDD", L"OOOO", L"RRRR", L"SSSS", L"GGGG",
        L"FEEDER", L"BUY BKB", L"UNDERSTAND", L"STOP FEEDING MID",
        L"DO U GET IT?", L"I HAVE A BIG DICK"
    };
    std::printf("\n=== 1.0.21 Consolidation Matrix vs Balanced (Fidelity1020, 217x218 px 1080p) ===\n");
    std::printf("Input              | HighQual | Fast(Retr) | Balanced(Fid20, Str) | Exp1021 (+%% vs Bal, M+D+T, ev, Str px/s)\n");
    for (const wchar_t* s : reg18) {
        md::DrawingPlan plan20 = md::planDrawing(s, diagRect, p20.glyphSet);
        auto eHQ = md::estimateExecution(md::planDrawing(s, diagRect, pRef.glyphSet), pRef);
        auto eFast = md::estimateExecution(plan20, pRetrace);
        auto eBal = md::estimateExecution(plan20, p20);
        auto e21 = md::estimateExecution(plan20, p21);

        CHECK(e21.durationMs < eHQ.durationMs);
        CHECK(eBal.expectedStraightPxPerSec >= 800.0);
        CHECK(e21.expectedStraightPxPerSec >= 800.0);

        const double pctVsBal = (e21.durationMs - eBal.durationMs) * 100.0 / eBal.durationMs;
        std::printf("%-18ls | %6.2fs | %6.2fs    | %5.2fs (%3.0f px/s)    | %5.2fs (%+5.1f%%, %4.2f+%4.2f+%4.2f, %3zu, %3.0f)\n",
                    s,
                    eHQ.durationMs / 1000.0,
                    eFast.durationMs / 1000.0,
                    eBal.durationMs / 1000.0, eBal.expectedStraightPxPerSec,
                    e21.durationMs / 1000.0, pctVsBal,
                    e21.moveDurationMs / 1000.0, e21.dwellDurationMs / 1000.0, e21.transitionDurationMs / 1000.0,
                    e21.inputEvents,
                    e21.expectedStraightPxPerSec);
    }
}

struct TraceMove {
    double tMs = 0.0;
    double x = 0.0;
    double y = 0.0;
};

struct StrokeTrace {
    double tDown = 0.0;
    double tUp = 0.0;
    std::vector<TraceMove> moves;
    md::Stroke intended;
};

double traceDist(md::Vec2 a, md::Vec2 b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

double traceSegDist(md::Vec2 p, md::Vec2 a, md::Vec2 b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double l2 = dx * dx + dy * dy;
    if (l2 <= 1e-12) return traceDist(p, a);
    const double u = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l2, 0.0, 1.0);
    return traceDist(p, {a.x + dx * u, a.y + dy * u});
}

double tracePolyDist(md::Vec2 p, const std::vector<md::Vec2>& poly) {
    if (poly.empty()) return 999.0;
    if (poly.size() == 1) return traceDist(p, poly[0]);
    double best = 1e9;
    for (size_t i = 1; i < poly.size(); ++i) {
        best = std::min(best, traceSegDist(p, poly[i - 1], poly[i]));
    }
    return best;
}

std::vector<md::Vec2> traceResample(const std::vector<md::Vec2>& poly, size_t n = 48) {
    if (poly.size() <= 1) return poly;
    std::vector<double> cum(poly.size(), 0.0);
    for (size_t i = 1; i < poly.size(); ++i) {
        cum[i] = cum[i - 1] + traceDist(poly[i - 1], poly[i]);
    }
    if (cum.back() < 1e-9) return {poly[0]};
    std::vector<md::Vec2> out;
    out.reserve(n);
    for (size_t i = 0, j = 1; i < n; ++i) {
        const double d = cum.back() * static_cast<double>(i) / static_cast<double>(n - 1);
        while (j + 1 < cum.size() && cum[j] < d) ++j;
        const double span = cum[j] - cum[j - 1];
        const double f = (span > 1e-9) ? (d - cum[j - 1]) / span : 0.0;
        out.push_back({poly[j - 1].x + (poly[j].x - poly[j - 1].x) * f,
                       poly[j - 1].y + (poly[j].y - poly[j - 1].y) * f});
    }
    return out;
}

double traceSymRmse(const md::Stroke& intended, const std::vector<md::Vec2>& pred, double& worstPx) {
    if (pred.empty()) {
        worstPx = std::max(worstPx, traceDist(intended.front(), intended.back()));
        return 50.0;
    }
    const auto a = traceResample(intended, 48);
    const auto b = traceResample(pred, 48);
    double sumSq = 0.0;
    for (const auto& p : a) {
        const double d = tracePolyDist(p, pred);
        sumSq += d * d;
        worstPx = std::max(worstPx, d);
    }
    for (const auto& p : b) {
        const double d = tracePolyDist(p, intended);
        sumSq += d * d;
        worstPx = std::max(worstPx, d);
    }
    return std::sqrt(sumSq / static_cast<double>(a.size() + b.size()));
}

void appendTraceSample(std::vector<md::Vec2>& path, md::Vec2 p) {
    if (!path.empty() && traceDist(path.back(), p) < 1e-9) return;
    if (path.size() >= 2) {
        const md::Vec2 a{path.back().x - path[path.size() - 2].x, path.back().y - path[path.size() - 2].y};
        const md::Vec2 b{p.x - path.back().x, p.y - path.back().y};
        if (std::abs(a.x * b.y - a.y * b.x) < 1e-9 && (a.x * b.x + a.y * b.y) >= 0.0) {
            path.back() = p;
            return;
        }
    }
    path.push_back(p);
}

std::vector<StrokeTrace> extractStrokeTraces(const md::DrawingPlan& plan,
                                             const md::TimingConfig& cfg,
                                             double& outMinReleaseToMoveGapMs) {
    outMinReleaseToMoveGapMs = 1e9;
    const auto evs = md::collectScheduledEventsForTest(plan, cfg, POINT{0, 0}, false);
    std::vector<StrokeTrace> traces;
    bool down = false;
    double lastUpMs = -1.0;
    bool waitingFirstMoveAfterUp = false;
    md::Vec2 curPt{0.0, 0.0};
    StrokeTrace active;
    size_t si = 0;

    for (const auto& ev : evs) {
        if (ev.input.type != INPUT_MOUSE) continue;
        const DWORD fl = ev.input.mi.dwFlags;
        if (fl & MOUSEEVENTF_MOVE) {
            curPt = {static_cast<double>(ev.px), static_cast<double>(ev.py)};
            if (waitingFirstMoveAfterUp) {
                outMinReleaseToMoveGapMs = std::min(outMinReleaseToMoveGapMs, ev.timestampMs - lastUpMs);
                waitingFirstMoveAfterUp = false;
            }
            if (down) {
                active.moves.push_back({ev.timestampMs, curPt.x, curPt.y});
            }
        }
        if (fl & MOUSEEVENTF_LEFTDOWN) {
            down = true;
            active = StrokeTrace{};
            active.tDown = ev.timestampMs;
            active.intended = plan.strokes[si++];
            active.moves.push_back({ev.timestampMs, curPt.x, curPt.y});
        }
        if ((fl & MOUSEEVENTF_LEFTUP) && down) {
            down = false;
            active.tUp = ev.timestampMs;
            lastUpMs = ev.timestampMs;
            waitingFirstMoveAfterUp = true;
            traces.push_back(std::move(active));
        }
    }
    return traces;
}

enum class TestHypothesis { Global33, Global38, Global40, Stroke48, Stroke495, Stroke505, Elapsed46, Coalesce50, Displacement3 };

struct HypothesisMetrics {
    double rmsePx = 0.0;
    double start25Pct = 0.0;
    double corner25Pct = 0.0;
    double end25Pct = 0.0;
    double worstTipPx = 0.0;
    double worstPathPx = 0.0;
    size_t segmentMisses = 0;
    size_t closureHits = 0;
    size_t closureTrials = 0;
    double worstStrokeSpreadPx = 0.0;
    double segmentCoveragePct = 100.0; // Multi-sample (25%, 50%, 75%) coverage within 2.5 px
    double missingLengthPct = 0.0;     // Segment-length-weighted % of missed (25%, 50%, 75%) sub-segments
    double normGeoError = 0.0;         // Normalized geometric error (rmsePx / normScalePx when normScalePx > 1)
    size_t segSampleHits = 0;
    size_t segSampleTrials = 0;
    size_t finalNearHits = 0;
    size_t strokeTrials = 0;
    size_t inkClosureHits = 0;
    size_t inkClosureTrials = 0;
    size_t worstPathStroke = 0;
    double worstFinalPx = 0.0;
};

std::vector<md::Vec2> sampleHypothesis(const StrokeTrace& s, TestHypothesis h, double ph = 0.0) {
    std::vector<md::Vec2> pred;
    if (s.moves.empty()) return pred;
    auto runPer = [&](double period, bool strokeRel) {
        const double origin = strokeRel ? s.tDown : (ph * period);
        auto tick = static_cast<std::int64_t>(std::floor((s.tDown - origin) / period));
        size_t cur = 0;
        for (;; ++tick) {
            const double at = origin + static_cast<double>(tick) * period;
            if (at >= s.tUp) break;
            if (at < s.tDown) continue;
            while (cur + 1 < s.moves.size() && s.moves[cur + 1].tMs <= at) ++cur;
            appendTraceSample(pred, {s.moves[cur].x, s.moves[cur].y});
        }
    };
    if (h == TestHypothesis::Global33) runPer(1000.0 / 30.0, false);
    else if (h == TestHypothesis::Global38) runPer(38.0, false);
    else if (h == TestHypothesis::Global40) runPer(40.0, false);
    else if (h == TestHypothesis::Stroke48) runPer(48.0, true);
    else if (h == TestHypothesis::Stroke495) runPer(49.5, true);
    else if (h == TestHypothesis::Stroke505) runPer(50.5, true);
    else if (h == TestHypothesis::Elapsed46) {
        appendTraceSample(pred, {s.moves[0].x, s.moves[0].y});
        double last = s.tDown;
        for (size_t i = 1; i < s.moves.size(); ++i) {
            if (s.moves[i].tMs - last >= 46.0) {
                appendTraceSample(pred, {s.moves[i].x, s.moves[i].y});
                last = s.moves[i].tMs;
            }
        }
    } else if (h == TestHypothesis::Coalesce50) {
        appendTraceSample(pred, {s.moves[0].x, s.moves[0].y});
        for (size_t first = 1; first < s.moves.size();) {
            const double flush = s.moves[first].tMs + 50.0;
            if (flush >= s.tUp) break;
            size_t last = first;
            while (last + 1 < s.moves.size() && s.moves[last + 1].tMs < flush) ++last;
            appendTraceSample(pred, {s.moves[last].x, s.moves[last].y});
            first = last + 1;
        }
    } else if (h == TestHypothesis::Displacement3) {
        for (const auto& move : s.moves) {
            const md::Vec2 p{move.x, move.y};
            if (pred.empty() || traceDist(pred.back(), p) >= 3.0) appendTraceSample(pred, p);
        }
    }
    return pred;
}

HypothesisMetrics evaluateHypothesis(const std::vector<StrokeTrace>& traces, TestHypothesis h,
                                     bool ignoreSeamTips = false, bool detail = false, size_t repeatStride = 0,
                                     double normScalePx = 0.0,
                                     const std::vector<size_t>* repeatGroups = nullptr) {
    HypothesisMetrics result;
    const size_t slots = repeatGroups ? traces.size() : repeatStride;
    std::vector<double> minStrokeRmse(slots, std::numeric_limits<double>::infinity());
    std::vector<double> maxStrokeRmse(slots, 0.0);
    const bool mp = (h == TestHypothesis::Global33 || h == TestHypothesis::Global38 || h == TestHypothesis::Global40);
    const int nPh = mp ? 10 : 1;
    double sumRmse = 0.0, worstTip = 0.0;
    size_t nS = 0, nSt = 0, hitSt = 0, nC = 0, hitC = 0, nE = 0, hitE = 0;
    double totalSegLen = 0.0, missingSegLen = 0.0;

    for (int pi = 0; pi < nPh; ++pi) {
        const double ph = static_cast<double>(pi) / static_cast<double>(nPh);
        if (repeatGroups) {
            std::fill(minStrokeRmse.begin(), minStrokeRmse.end(), std::numeric_limits<double>::infinity());
            std::fill(maxStrokeRmse.begin(), maxStrokeRmse.end(), 0.0);
        }
        for (size_t si = 0; si < traces.size(); ++si) {
            const auto& s = traces[si];
            const auto pred = sampleHypothesis(s, h, ph);
            const double oldWorst = result.worstPathPx;
            const double strokeRmse = traceSymRmse(s.intended, pred, result.worstPathPx);
            if (result.worstPathPx > oldWorst) result.worstPathStroke = si;
            sumRmse += strokeRmse;
            if (slots != 0) {
                const size_t slot = repeatGroups ? (*repeatGroups)[si] : nS % repeatStride;
                minStrokeRmse[slot] = std::min(minStrokeRmse[slot], strokeRmse);
                maxStrokeRmse[slot] = std::max(maxStrokeRmse[slot], strokeRmse);
            }
            const auto& stroke = s.intended;
            for (size_t i = 1; i < stroke.size(); ++i) {
                const double segLen = traceDist(stroke[i - 1], stroke[i]);
                if (segLen <= 1e-6) continue;
                totalSegLen += segLen;
                for (const double frac : {0.25, 0.50, 0.75}) {
                    const md::Vec2 samplePt{
                        stroke[i - 1].x + (stroke[i].x - stroke[i - 1].x) * frac,
                        stroke[i - 1].y + (stroke[i].y - stroke[i - 1].y) * frac
                    };
                    ++result.segSampleTrials;
                    if (tracePolyDist(samplePt, pred) <= 2.5) {
                        ++result.segSampleHits;
                    } else {
                        missingSegLen += segLen / 3.0;
                    }
                }
            }
            if (repeatGroups) {
                ++result.strokeTrials;
                const double finalPx = pred.empty() ? 999.0 : traceDist(pred.back(), stroke.back());
                result.finalNearHits += finalPx <= 2.5;
                result.worstFinalPx = std::max(result.worstFinalPx, finalPx);
                if (stroke.size() >= 4) {
                    auto seam = stroke.begin() + 1;
                    const auto seamEnd = stroke.end() - 2;
                    while (seam != seamEnd && traceSegDist(stroke.back(), *(seam - 1), *seam) > 1.2) ++seam;
                    if (seam != seamEnd) {
                        ++result.inkClosureTrials;
                        const auto tail = std::min_element(pred.begin(), pred.end(), [&](auto a, auto b) {
                            return traceDist(a, stroke[stroke.size() - 2]) < traceDist(b, stroke[stroke.size() - 2]);
                        });
                        if (tail != pred.end() && traceDist(*tail, stroke[stroke.size() - 2]) <= 2.5) {
                            for (auto it = tail + 1; it != pred.end(); ++it) {
                                const auto& a = *(it - 1);
                                if (traceSegDist(stroke.back(), a, *it) <= 2.5 &&
                                    (traceSegDist(a, *(seam - 1), *seam) <= 1.5 ||
                                     traceSegDist(*it, *(seam - 1), *seam) <= 1.5)) {
                                    ++result.inkClosureHits;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            if (detail) {
                for (size_t i = 1; i < stroke.size(); ++i) {
                    const md::Vec2 mid{(stroke[i - 1].x + stroke[i].x) * 0.5, (stroke[i - 1].y + stroke[i].y) * 0.5};
                    if (tracePolyDist(mid, pred) > 2.5) ++result.segmentMisses;
                }
                if (stroke.size() >= 4 && traceSegDist(stroke.back(), stroke[0], stroke[1]) <= 1.2) {
                    ++result.closureTrials;
                    if (pred.size() > 1 && traceDist(pred.back(), stroke.back()) <= 2.5 &&
                        traceSegDist(pred.back(), stroke[0], stroke[1]) <= 1.5) ++result.closureHits;
                }
            }
            ++nS;
            ++nSt;
            if (tracePolyDist(s.intended.front(), pred) <= 2.5) ++hitSt;
            for (size_t vi = 1; vi + 1 < s.intended.size(); ++vi) {
                ++nC;
                double b = 999.0;
                for (const auto& p : pred) b = std::min(b, traceDist(p, s.intended[vi]));
                if (b <= 2.5) ++hitC;
            }
            bool isSeam = false;
            if (ignoreSeamTips && s.intended.size() >= 4) {
                const size_t vi = s.intended.size() - 1;
                const double segLen = traceDist(s.intended[vi - 1], s.intended[vi]);
                if (segLen <= 16.0) {
                    const md::Vec2& endPt = s.intended.back();
                    for (size_t j = 0; j + 2 < vi; ++j) {
                        if (traceSegDist(endPt, s.intended[j], s.intended[j + 1]) <= 1.2) {
                            isSeam = true;
                            break;
                        }
                    }
                }
            }
            if (!isSeam) {
                ++nE;
                const double etp = tracePolyDist(s.intended.back(), pred);
                worstTip = std::max(worstTip, etp);
                if (etp <= 2.5) ++hitE;
            }
        }
        if (repeatGroups) {
            for (size_t i = 0; i < slots; ++i) {
                result.worstStrokeSpreadPx = std::max(result.worstStrokeSpreadPx, maxStrokeRmse[i] - minStrokeRmse[i]);
            }
        }
    }

    result.rmsePx = nS ? sumRmse / static_cast<double>(nS) : 0.0;
    result.start25Pct = nSt ? 100.0 * static_cast<double>(hitSt) / static_cast<double>(nSt) : 100.0;
    result.corner25Pct = nC ? 100.0 * static_cast<double>(hitC) / static_cast<double>(nC) : 100.0;
    result.end25Pct = nE ? 100.0 * static_cast<double>(hitE) / static_cast<double>(nE) : 100.0;
    result.worstTipPx = worstTip;
    result.segmentCoveragePct = result.segSampleTrials
                                    ? (100.0 * static_cast<double>(result.segSampleHits) /
                                       static_cast<double>(result.segSampleTrials))
                                    : 100.0;
    result.missingLengthPct = (totalSegLen > 1e-6) ? (100.0 * missingSegLen / totalSegLen) : 0.0;
    result.normGeoError = (normScalePx > 1.0) ? (result.rmsePx / normScalePx) : 0.0;
    for (size_t i = 0; !repeatGroups && i < repeatStride; ++i) {
        result.worstStrokeSpreadPx = std::max(result.worstStrokeSpreadPx, maxStrokeRmse[i] - minStrokeRmse[i]);
    }
    return result;
}

void testSamplingAwareEngine1022() {
    const md::ScreenRect rect217{25, 838, 242, 1056}; // 217x218 px at 1080p
    const md::TimingConfig pBal = md::makeTimingPreset(md::TimingProfile::Fidelity1020);
    const md::TimingConfig p21 = md::makeTimingPreset(md::TimingProfile::Fidelity1021);
    const md::TimingConfig pRob = md::makeTimingPreset(md::TimingProfile::SamplingRobust);
    const md::TimingConfig pStr = md::makeTimingPreset(md::TimingProfile::SamplingStrokeRel);

    const wchar_t* reg18[] = {
        L"IIII", L"HHHH", L"KKKK", L"TTTT", L"LLLL", L"AAAA",
        L"BBBB", L"DDDD", L"OOOO", L"RRRR", L"SSSS", L"GGGG",
        L"FEEDER", L"BUY BKB", L"UNDERSTAND", L"STOP FEEDING MID",
        L"DO U GET IT?", L"I HAVE A BIG DICK"
    };

    auto collectAll = [&](const md::TimingConfig& cfg, double& outMinGap) {
        outMinGap = 1e9;
        std::vector<StrokeTrace> all;
        for (const wchar_t* s : reg18) {
            const auto plan = md::planDrawing(s, rect217, cfg.glyphSet);
            const auto est = md::estimateExecution(plan, cfg);
            CHECK(est.expectedStraightPxPerSec >= 810.0 && est.expectedStraightPxPerSec <= 900.0);
            double gap = 1e9;
            auto tr = extractStrokeTraces(plan, cfg, gap);
            CHECK(tr.size() == plan.strokes.size());
            if (tr.size() > 1) {
                outMinGap = std::min(outMinGap, gap);
            }
            for (auto& st : tr) all.push_back(std::move(st));
        }
        return all;
    };

    double gapBal = 0.0, gapRob = 0.0, gapStr = 0.0;
    const auto trBal = collectAll(pBal, gapBal);
    const auto trRob = collectAll(pRob, gapRob);
    const auto trStr = collectAll(pStr, gapStr);

    // Connector prevention: inter-stroke release-to-move gap must always stay >= 48ms.
    CHECK(gapBal >= 48.0);
    CHECK(gapRob >= 48.0);
    CHECK(gapStr >= 48.0);

    // Verify phase-independent improvement of SamplingRobust across EVERY candidate sampling model,
    // and stroke-relative optimization of SamplingStrokeRel under the 49.5ms hypothesis.
    const auto balG33  = evaluateHypothesis(trBal, TestHypothesis::Global33);
    const auto balG38  = evaluateHypothesis(trBal, TestHypothesis::Global38);
    const auto balG40  = evaluateHypothesis(trBal, TestHypothesis::Global40);
    const auto balS495 = evaluateHypothesis(trBal, TestHypothesis::Stroke495);
    const auto balE46  = evaluateHypothesis(trBal, TestHypothesis::Elapsed46);
    const auto balC50  = evaluateHypothesis(trBal, TestHypothesis::Coalesce50);

    const auto robG33  = evaluateHypothesis(trRob, TestHypothesis::Global33);
    const auto robG38  = evaluateHypothesis(trRob, TestHypothesis::Global38);
    const auto robG40  = evaluateHypothesis(trRob, TestHypothesis::Global40);
    const auto robS495 = evaluateHypothesis(trRob, TestHypothesis::Stroke495);
    const auto robE46  = evaluateHypothesis(trRob, TestHypothesis::Elapsed46);
    const auto robC50  = evaluateHypothesis(trRob, TestHypothesis::Coalesce50);

    const auto strG38  = evaluateHypothesis(trStr, TestHypothesis::Global38);
    const auto strS48  = evaluateHypothesis(trStr, TestHypothesis::Stroke48);
    const auto strS495 = evaluateHypothesis(trStr, TestHypothesis::Stroke495);
    const auto strS505 = evaluateHypothesis(trStr, TestHypothesis::Stroke505);
    const auto strE46  = evaluateHypothesis(trStr, TestHypothesis::Elapsed46);

    CHECK(robG33.corner25Pct > balG33.corner25Pct + 7.0);
    CHECK(robG38.corner25Pct > balG38.corner25Pct + 10.0);
    CHECK(robG40.corner25Pct > balG40.corner25Pct + 10.0);
    CHECK(robS495.corner25Pct > balS495.corner25Pct + 15.0);
    CHECK(robE46.corner25Pct > balE46.corner25Pct + 20.0);
    CHECK(robC50.corner25Pct > balC50.corner25Pct + 18.0);
    CHECK(robE46.rmsePx < balE46.rmsePx * 0.65);

    for (const auto& m : {robG33, robG38, robG40, robS495, robE46, robC50}) {
        CHECK(m.end25Pct >= 99.5);
        CHECK(m.worstTipPx <= 3.0);
    }

    CHECK(strS495.corner25Pct > robS495.corner25Pct + 5.0);
    CHECK(strS495.corner25Pct >= 94.0);
    CHECK(strS495.rmsePx < robS495.rmsePx);
    CHECK(strS495.rmsePx < 0.30);
    CHECK(strS495.end25Pct >= 99.5);
    CHECK(strS48.end25Pct >= 99.5 && strS505.end25Pct >= 99.5);
    CHECK(strG38.end25Pct >= 99.5 && strE46.end25Pct >= 99.5);

    std::printf("\n=== 1.0.22 Sampling-Aware Profile Matrix (217x218 px, 1080p) ===\n");
    std::printf("Input              | Bal(1020) | Exp1021 | Rob1022 (+%%)     | StrRel1022 (+%%, Str px/s)\n");
    for (const wchar_t* s : reg18) {
        const auto plan = md::planDrawing(s, rect217, md::GlyphSet::Targeted1019);
        const auto eBal = md::estimateExecution(plan, pBal);
        const auto e21  = md::estimateExecution(plan, p21);
        const auto eRob = md::estimateExecution(plan, pRob);
        const auto eStr = md::estimateExecution(plan, pStr);
        std::printf("%-18ls | %6.2fs  | %6.2fs | %6.2fs (%+5.1f%%) | %6.2fs (%+5.1f%%, %3.0f)\n",
                    s,
                    eBal.durationMs / 1000.0,
                    e21.durationMs / 1000.0,
                    eRob.durationMs / 1000.0, (eRob.durationMs - eBal.durationMs) * 100.0 / eBal.durationMs,
                    eStr.durationMs / 1000.0, (eStr.durationMs - eBal.durationMs) * 100.0 / eBal.durationMs,
                    eStr.expectedStraightPxPerSec);
    }
    std::printf("--- Offline Hypothesis Summary (Corner%% / End2.5%% / WorstTip / RMSE) ---\n");
    auto logH = [](const char* model, const HypothesisMetrics& b, const HypothesisMetrics& r, const HypothesisMetrics& st) {
        std::printf("%-10s | Bal: %4.1f%%/%5.1f%%/%4.1f/%.2f | Rob: %4.1f%%/%5.1f%%/%4.1f/%.2f | StrRel: %4.1f%%/%5.1f%%/%4.1f/%.2f\n",
                    model,
                    b.corner25Pct, b.end25Pct, b.worstTipPx, b.rmsePx,
                    r.corner25Pct, r.end25Pct, r.worstTipPx, r.rmsePx,
                    st.corner25Pct, st.end25Pct, st.worstTipPx, st.rmsePx);
    };
    logH("Global33.3", balG33, robG33, evaluateHypothesis(trStr, TestHypothesis::Global33));
    logH("Global38.0", balG38, robG38, strG38);
    logH("Global40.0", balG40, robG40, evaluateHypothesis(trStr, TestHypothesis::Global40));
    logH("StrRel49.5", balS495, robS495, strS495);
    logH("Elapsd46.0", balE46, robE46, strE46);
    logH("Coales50.0", balC50, robC50, evaluateHypothesis(trStr, TestHypothesis::Coalesce50));
}

void testSamplingFastEngine1023() {
    const md::ScreenRect rect217{25, 838, 242, 1056}; // 217x218 px at 1080p
    const md::TimingConfig p109 = md::makeTimingPreset(md::TimingProfile::Legacy109Exact);
    const md::TimingConfig pBal = md::makeTimingPreset(md::TimingProfile::Fidelity1020);
    const md::TimingConfig pRob = md::makeTimingPreset(md::TimingProfile::SamplingRobust);
    const md::TimingConfig pStr = md::makeTimingPreset(md::TimingProfile::SamplingStrokeRel);
    const md::TimingConfig pFast = md::makeTimingPreset(md::TimingProfile::SamplingFast);

    const wchar_t* reg18[] = {
        L"IIII", L"HHHH", L"KKKK", L"TTTT", L"LLLL", L"AAAA",
        L"BBBB", L"DDDD", L"OOOO", L"RRRR", L"SSSS", L"GGGG",
        L"FEEDER", L"BUY BKB", L"UNDERSTAND", L"STOP FEEDING MID",
        L"DO U GET IT?", L"I HAVE A BIG DICK"
    };

    double minGapFast = 1e9;
    std::vector<StrokeTrace> trBal, trRob, trFast;

    std::printf("\n=== 1.0.23 Sampling-Aware Fast Matrix (217x218 px, 1080p) ===\n");
    std::printf("Input              |  1.0.9 | Bal(20)| Rob(22)| StrRel | Fast(23) (vsBal, vsRob, StrPx/s, M+D+T)\n");
    for (const wchar_t* s : reg18) {
        const auto plan109 = md::planDrawing(s, rect217, p109.glyphSet);
        const auto plan = md::planDrawing(s, rect217, pFast.glyphSet);

        const auto e109 = md::estimateExecution(plan109, p109);
        const auto eBal = md::estimateExecution(plan, pBal);
        const auto eRob = md::estimateExecution(plan, pRob);
        const auto eStr = md::estimateExecution(plan, pStr);
        const auto eFast = md::estimateExecution(plan, pFast);

        CHECK(eFast.durationMs < eBal.durationMs);
        CHECK(eFast.durationMs < eRob.durationMs);
        if (std::wcscmp(s, L"I HAVE A BIG DICK") == 0) {
            CHECK(eFast.durationMs < 5550.0);
            CHECK(eFast.durationMs < e109.durationMs * 0.82);
            CHECK(eFast.expectedStraightPxPerSec >= 1400.0 && eFast.expectedStraightPxPerSec <= 1700.0);
        }
        if (std::wcscmp(s, L"IIII") == 0 || std::wcscmp(s, L"LLLL") == 0) {
            CHECK(eFast.expectedStraightPxPerSec >= 1400.0 && eFast.expectedStraightPxPerSec <= 1700.0);
        }

        double gB = 1e9, gR = 1e9, gF = 1e9;
        for (auto& st : extractStrokeTraces(plan, pBal, gB)) trBal.push_back(std::move(st));
        for (auto& st : extractStrokeTraces(plan, pRob, gR)) trRob.push_back(std::move(st));
        auto fTraces = extractStrokeTraces(plan, pFast, gF);
        CHECK(fTraces.size() == plan.strokes.size());
        if (fTraces.size() > 1) {
            minGapFast = std::min(minGapFast, gF);
        }
        for (auto& st : fTraces) trFast.push_back(std::move(st));

        const double pctBal = (eFast.durationMs - eBal.durationMs) * 100.0 / eBal.durationMs;
        const double pctRob = (eFast.durationMs - eRob.durationMs) * 100.0 / eRob.durationMs;
        std::printf("%-18ls | %5.2fs | %5.2fs | %5.2fs | %5.2fs | %5.2fs (%+5.1f%%, %+5.1f%%, %4.0f, %4.2f+%4.2f+%4.2f)\n",
                    s,
                    e109.durationMs / 1000.0,
                    eBal.durationMs / 1000.0,
                    eRob.durationMs / 1000.0,
                    eStr.durationMs / 1000.0,
                    eFast.durationMs / 1000.0,
                    pctBal, pctRob,
                    eFast.expectedStraightPxPerSec,
                    eFast.moveDurationMs / 1000.0,
                    eFast.dwellDurationMs / 1000.0,
                    eFast.transitionDurationMs / 1000.0);
    }

    // Strict connector-line isolation must be preserved (>= 48ms release-to-move gap).
    CHECK(minGapFast >= 48.0);

    // Verify exposed-tip completeness and multi-hypothesis quality via evaluateHypothesis(..., ignoreSeamTips=true)
    // alongside unmasked start/corner/RMSE invariants.
    const TestHypothesis hyps[] = {
        TestHypothesis::Global33, TestHypothesis::Global38, TestHypothesis::Global40,
        TestHypothesis::Stroke495, TestHypothesis::Elapsed46, TestHypothesis::Coalesce50
    };
    const char* hypNames[] = {
        "Global33.3", "Global38.0", "Global40.0", "StrRel49.5", "Elapsd46.0", "Coales50.0"
    };
    std::printf("--- 1.0.23 Multi-Hypothesis Check (Start / Corner / AllEnd / ExpEnd / RMSE) ---\n");
    for (size_t hi = 0; hi < 6; ++hi) {
        const auto mBal = evaluateHypothesis(trBal, hyps[hi]);
        const auto mRob = evaluateHypothesis(trRob, hyps[hi]);
        const auto mFast = evaluateHypothesis(trFast, hyps[hi]);
        const auto mFastExp = evaluateHypothesis(trFast, hyps[hi], true);
        std::printf("%-10s | Bal: St=%4.1f%% Cr=%4.1f%% End=%5.1f%% RMSE=%.2f | Rob: St=%4.1f%% Cr=%4.1f%% End=%5.1f%% RMSE=%.2f | Fast: St=%4.1f%% Cr=%4.1f%% End=%5.1f%% ExpEnd=%5.1f%%(w=%.1f) RMSE=%.2f\n",
                    hypNames[hi],
                    mBal.start25Pct, mBal.corner25Pct, mBal.end25Pct, mBal.rmsePx,
                    mRob.start25Pct, mRob.corner25Pct, mRob.end25Pct, mRob.rmsePx,
                    mFast.start25Pct, mFast.corner25Pct, mFast.end25Pct,
                    mFastExp.end25Pct, mFastExp.worstTipPx, mFast.rmsePx);
        CHECK(mFast.start25Pct >= mBal.start25Pct);
        if (hi == 0 || hi >= 3) {
            CHECK(mFast.start25Pct >= 98.0);
        }
        CHECK(mFast.corner25Pct > mBal.corner25Pct + 10.0);
        if (hi != 4) {
            CHECK(mFast.corner25Pct >= mRob.corner25Pct);
            CHECK(mFast.rmsePx <= mRob.rmsePx);
        }
        CHECK(mFast.rmsePx < mBal.rmsePx * 0.90);
        CHECK(mFastExp.end25Pct >= 99.5);
    }
}

struct SyntheticClientLagConfig {
    const char* name = "";
    double cursorCommitDelayMs = 0.0;
    double ctrlDownDelayMs = 0.0;
    double ctrlUpDelayMs = 0.0;
    double leftDownDelayMs = 0.0;
    double leftUpDelayMs = 0.0;
    double pollPeriodMs = 0.0;
};

struct FullStreamMetrics {
    size_t unintendedConnectorCount = 0;
    double unintendedConnectorLengthPx = 0.0;
    double maxOffPathPx = 0.0;
    size_t missingStarts = 0;
    size_t missingEndpoints = 0;
};

double pointToPlanMinDist(md::Vec2 p, const md::DrawingPlan& plan) {
    double best = 1e9;
    for (const auto& st : plan.strokes) {
        best = std::min(best, tracePolyDist(p, st));
    }
    return best;
}

double pointToRenderedMinDist(md::Vec2 p, const std::vector<std::vector<md::Vec2>>& rendered) {
    double best = 1e9;
    for (const auto& poly : rendered) {
        best = std::min(best, tracePolyDist(p, poly));
    }
    return best;
}

// Synthetic full-stream consumer reading unified MOVE + CTRL + LMB events at exact scheduled timestamps
// without relying on plan.strokes segmentation. Models synthetic delayed state recognition scenarios
// (not verified Dota 2 internal behavior).
FullStreamMetrics evaluateFullStreamTransitionRobustness(const md::DrawingPlan& plan,
                                                         const md::TimingConfig& cfg,
                                                         const SyntheticClientLagConfig& lag) {
    struct MoveUpdate { double t = 0.0; size_t seq = 0; md::Vec2 pt; };
    struct BoolUpdate { double t = 0.0; size_t seq = 0; bool val = false; };

    const auto evs = md::collectScheduledEventsForTest(plan, cfg, POINT{10, 10}, false);
    std::vector<MoveUpdate> moveUpdates;
    std::vector<BoolUpdate> ctrlUpdates;
    std::vector<BoolUpdate> lmbUpdates;
    size_t seq = 0;

    for (const auto& ev : evs) {
        if (ev.input.type == INPUT_MOUSE) {
            const DWORD fl = ev.input.mi.dwFlags;
            if (fl & MOUSEEVENTF_MOVE) {
                moveUpdates.push_back({ev.timestampMs + lag.cursorCommitDelayMs, seq++,
                                       {static_cast<double>(ev.px), static_cast<double>(ev.py)}});
            }
            if (fl & MOUSEEVENTF_LEFTDOWN) {
                lmbUpdates.push_back({ev.timestampMs + lag.leftDownDelayMs, seq++, true});
            }
            if (fl & MOUSEEVENTF_LEFTUP) {
                lmbUpdates.push_back({ev.timestampMs + lag.leftUpDelayMs, seq++, false});
            }
        } else if (ev.input.type == INPUT_KEYBOARD && ev.input.ki.wVk == VK_CONTROL) {
            const bool isUp = (ev.input.ki.dwFlags & KEYEVENTF_KEYUP) != 0;
            ctrlUpdates.push_back({ev.timestampMs + (isUp ? lag.ctrlUpDelayMs : lag.ctrlDownDelayMs), seq++, !isUp});
        }
    }

    auto cmpMove = [](const MoveUpdate& a, const MoveUpdate& b) {
        return (a.t != b.t) ? (a.t < b.t) : (a.seq < b.seq);
    };
    auto cmpBool = [](const BoolUpdate& a, const BoolUpdate& b) {
        return (a.t != b.t) ? (a.t < b.t) : (a.seq < b.seq);
    };
    std::sort(moveUpdates.begin(), moveUpdates.end(), cmpMove);
    std::sort(ctrlUpdates.begin(), ctrlUpdates.end(), cmpBool);
    std::sort(lmbUpdates.begin(), lmbUpdates.end(), cmpBool);

    double maxT = 0.0;
    for (const auto& u : moveUpdates) maxT = std::max(maxT, u.t);
    for (const auto& u : ctrlUpdates) maxT = std::max(maxT, u.t);
    for (const auto& u : lmbUpdates) maxT = std::max(maxT, u.t);

    std::vector<double> uniqueEventTimes;
    const int nPh = (lag.pollPeriodMs > 0.0) ? 10 : 1;
    if (lag.pollPeriodMs <= 0.0) {
        uniqueEventTimes.reserve(moveUpdates.size() + ctrlUpdates.size() + lmbUpdates.size());
        for (const auto& u : moveUpdates) uniqueEventTimes.push_back(u.t);
        for (const auto& u : ctrlUpdates) uniqueEventTimes.push_back(u.t);
        for (const auto& u : lmbUpdates) uniqueEventTimes.push_back(u.t);
        std::sort(uniqueEventTimes.begin(), uniqueEventTimes.end());
        uniqueEventTimes.erase(std::unique(uniqueEventTimes.begin(), uniqueEventTimes.end(),
                                           [](double a, double b) { return std::abs(a - b) < 1e-9; }),
                               uniqueEventTimes.end());
    }

    FullStreamMetrics worstOut;
    for (int pi = 0; pi < nPh; ++pi) {
        std::vector<std::vector<md::Vec2>> rendered;
        std::vector<md::Vec2> activePoly;
        md::Vec2 curPos{10.0, 10.0};
        bool curCtrl = false;
        bool curLmb = false;
        bool wasDrawing = false;
        size_t mi = 0, ci = 0, li = 0;

        auto advanceStateTo = [&](double t) {
            while (mi < moveUpdates.size() && moveUpdates[mi].t <= t + 1e-9) curPos = moveUpdates[mi++].pt;
            while (ci < ctrlUpdates.size() && ctrlUpdates[ci].t <= t + 1e-9) curCtrl = ctrlUpdates[ci++].val;
            while (li < lmbUpdates.size() && lmbUpdates[li].t <= t + 1e-9) curLmb = lmbUpdates[li++].val;
        };

        auto recordSample = [&]() {
            const bool drawing = (curCtrl && curLmb);
            if (drawing && !wasDrawing) {
                activePoly.clear();
                activePoly.push_back(curPos);
            } else if (drawing) {
                appendTraceSample(activePoly, curPos);
            } else if (wasDrawing) {
                if (!activePoly.empty()) rendered.push_back(std::move(activePoly));
                activePoly.clear();
            }
            wasDrawing = drawing;
        };

        if (lag.pollPeriodMs <= 0.0) {
            for (double t : uniqueEventTimes) {
                advanceStateTo(t);
                recordSample();
            }
        } else {
            const double ph = (static_cast<double>(pi) / static_cast<double>(nPh)) * lag.pollPeriodMs;
            for (double t = ph; t <= maxT + lag.pollPeriodMs; t += lag.pollPeriodMs) {
                advanceStateTo(t);
                recordSample();
            }
        }
        if (wasDrawing && !activePoly.empty()) {
            rendered.push_back(std::move(activePoly));
        }

        FullStreamMetrics phaseRes;
        for (const auto& poly : rendered) {
            for (const auto& pt : poly) {
                phaseRes.maxOffPathPx = std::max(phaseRes.maxOffPathPx, pointToPlanMinDist(pt, plan));
            }
            for (size_t i = 1; i < poly.size(); ++i) {
                const double segLen = traceDist(poly[i - 1], poly[i]);
                if (segLen < 0.5) continue;
                double segDev = 0.0;
                for (double f : {0.25, 0.5, 0.75}) {
                    const md::Vec2 sample{poly[i - 1].x + (poly[i].x - poly[i - 1].x) * f,
                                          poly[i - 1].y + (poly[i].y - poly[i - 1].y) * f};
                    segDev = std::max(segDev, pointToPlanMinDist(sample, plan));
                }
                phaseRes.maxOffPathPx = std::max(phaseRes.maxOffPathPx, segDev);
                if (segDev > 4.0) {
                    ++phaseRes.unintendedConnectorCount;
                    phaseRes.unintendedConnectorLengthPx += segLen;
                }
            }
        }
        for (const auto& intendedStroke : plan.strokes) {
            if (intendedStroke.size() < 2) continue;
            if (pointToRenderedMinDist(intendedStroke.front(), rendered) > 3.5) {
                ++phaseRes.missingStarts;
            }
            if (pointToRenderedMinDist(intendedStroke.back(), rendered) > 3.5) {
                ++phaseRes.missingEndpoints;
            }
        }

        worstOut.unintendedConnectorCount += phaseRes.unintendedConnectorCount;
        worstOut.unintendedConnectorLengthPx += phaseRes.unintendedConnectorLengthPx;
        worstOut.maxOffPathPx = std::max(worstOut.maxOffPathPx, phaseRes.maxOffPathPx);
        worstOut.missingStarts += phaseRes.missingStarts;
        worstOut.missingEndpoints += phaseRes.missingEndpoints;
    }
    return worstOut;
}

void testFullStreamTransitionAndAbComparison1024() {
    const md::ScreenRect rect217{25, 838, 242, 1056};
    const md::TimingConfig pA = md::makeTimingPreset(md::TimingProfile::SamplingRobust);
    const md::TimingConfig pB = md::makeTimingPreset(md::TimingProfile::SamplingRobust1100);
    const md::TimingConfig pC = md::makeTimingPreset(md::TimingProfile::SamplingRobust1300);
    const md::TimingConfig pD = md::makeTimingPreset(md::TimingProfile::SamplingFastSafeTrans);
    const md::TimingConfig p1023Reg = md::makeTimingPreset(md::TimingProfile::SamplingFast);

    const wchar_t* bench10[] = {
        L"IIII", L"HHHH", L"KKKK", L"LLLL", L"AAAA",
        L"BBBB", L"BUY BKB", L"UNDERSTAND", L"STOP FEEDING MID", L"I HAVE A BIG DICK"
    };

    // Audit check (Section 3): verify Robust, Robust 1100, and Robust 1300 keep identical transition durations
    // and strictly monotonic cruise velocity while faster cruise speeds reduce duration vs Robust Control.
    for (const wchar_t* s : bench10) {
        const auto plan = md::planDrawing(s, rect217, pA.glyphSet);
        const auto eA = md::estimateExecution(plan, pA);
        const auto eB = md::estimateExecution(plan, pB);
        const auto eC = md::estimateExecution(plan, pC);
        CHECK(std::abs(eA.transitionDurationMs - eB.transitionDurationMs) < 1e-6);
        CHECK(std::abs(eA.transitionDurationMs - eC.transitionDurationMs) < 1e-6);
        CHECK(eB.durationMs < eA.durationMs);
        CHECK(eC.durationMs < eA.durationMs);
        CHECK(eB.expectedStraightPxPerSec > eA.expectedStraightPxPerSec);
        CHECK(eC.expectedStraightPxPerSec > eB.expectedStraightPxPerSec);
        if (std::wcscmp(s, L"I HAVE A BIG DICK") == 0) {
            CHECK(eC.durationMs < eB.durationMs);
        }
    }

    struct ProfileEntry {
        const char* name;
        md::TimingConfig cfg;
    };
    const ProfileEntry entries[] = {
        {"A:Rob850", pA},
        {"B:Rob1100", pB},
        {"C:Rob1300", pC},
        {"D:FastFix", pD},
        {"1.0.23Reg", p1023Reg},
    };

    // Synthetic delayed state recognition scenarios (NOT verified Dota 2 behavior).
    const SyntheticClientLagConfig synNominal{
        "Synthetic Nominal (0ms lag, full stream)", 0.0, 0.0, 0.0, 0.0, 0.0, 0.0
    };
    const SyntheticClientLagConfig synDelayedState{
        "Synthetic Delayed Move+Ctrl (MoveLag=24ms, CtrlDownLag=12ms, LmbUpLag=8ms)",
        24.0, 12.0, 4.0, 0.0, 8.0, 0.0
    };
    const SyntheticClientLagConfig synPolledAsync{
        "Synthetic Polled 33.3ms x10 phases (MoveLag=20ms, CtrlDownLag=10ms, LmbUpLag=6ms)",
        20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0
    };

    std::printf("\n=== 1.0.24 Controlled A/B Duration Table (217x218 px, 1080p) ===\n");
    std::printf("Input              | A:Rob850 | B:Rob1100 | C:Rob1300 | D:FastFix | 1.0.23Reg(KnownIssue)\n");
    for (const wchar_t* s : bench10) {
        const auto plan = md::planDrawing(s, rect217, pA.glyphSet);
        const auto eA = md::estimateExecution(plan, pA);
        const auto eB = md::estimateExecution(plan, pB);
        const auto eC = md::estimateExecution(plan, pC);
        const auto eD = md::estimateExecution(plan, pD);
        const auto eR = md::estimateExecution(plan, p1023Reg);
        std::printf("%-18ls |  %5.2fs  |   %5.2fs  |   %5.2fs  |   %5.2fs  |   %5.2fs\n",
                    s,
                    eA.durationMs / 1000.0,
                    eB.durationMs / 1000.0,
                    eC.durationMs / 1000.0,
                    eD.durationMs / 1000.0,
                    eR.durationMs / 1000.0);
    }

    std::printf("\n=== 1.0.24 Summary & Synthetic Full-Stream Connector Robustness ===\n");
    std::printf("Profile     | DICK(s) | StrPx/s | Trans(s) | G33 Cr%%/ExpEnd%% | S49 Cr%%/ExpEnd%% | SynDelay Conn(len,MaxDev,MisSt,MisEnd) | SynPoll Conn(MaxDev)\n");
    for (const auto& pe : entries) {
        const auto dickPlan = md::planDrawing(L"I HAVE A BIG DICK", rect217, pe.cfg.glyphSet);
        const auto eDick = md::estimateExecution(dickPlan, pe.cfg);

        std::vector<StrokeTrace> traces;
        FullStreamMetrics mNom, mDelay, mPoll;
        for (const wchar_t* s : bench10) {
            const auto plan = md::planDrawing(s, rect217, pe.cfg.glyphSet);
            double dummyGap = 1e9;
            for (auto& st : extractStrokeTraces(plan, pe.cfg, dummyGap)) traces.push_back(std::move(st));

            const auto rNom = evaluateFullStreamTransitionRobustness(plan, pe.cfg, synNominal);
            const auto rDel = evaluateFullStreamTransitionRobustness(plan, pe.cfg, synDelayedState);
            const auto rPol = evaluateFullStreamTransitionRobustness(plan, pe.cfg, synPolledAsync);
            mNom.unintendedConnectorCount += rNom.unintendedConnectorCount;
            mNom.maxOffPathPx = std::max(mNom.maxOffPathPx, rNom.maxOffPathPx);
            mNom.missingStarts += rNom.missingStarts;
            mNom.missingEndpoints += rNom.missingEndpoints;

            mDelay.unintendedConnectorCount += rDel.unintendedConnectorCount;
            mDelay.unintendedConnectorLengthPx += rDel.unintendedConnectorLengthPx;
            mDelay.maxOffPathPx = std::max(mDelay.maxOffPathPx, rDel.maxOffPathPx);
            mDelay.missingStarts += rDel.missingStarts;
            mDelay.missingEndpoints += rDel.missingEndpoints;

            mPoll.unintendedConnectorCount += rPol.unintendedConnectorCount;
            mPoll.unintendedConnectorLengthPx += rPol.unintendedConnectorLengthPx;
            mPoll.maxOffPathPx = std::max(mPoll.maxOffPathPx, rPol.maxOffPathPx);
        }

        const auto g33All = evaluateHypothesis(traces, TestHypothesis::Global33);
        const auto g33Exp = evaluateHypothesis(traces, TestHypothesis::Global33, true);
        const auto s49All = evaluateHypothesis(traces, TestHypothesis::Stroke495);
        const auto s49Exp = evaluateHypothesis(traces, TestHypothesis::Stroke495, true);

        std::printf("%-11s | %6.2fs |  %5.0f  |  %5.2fs  |   %5.1f%% / %5.1f%% |   %5.1f%% / %5.1f%% | %4zu (%6.1fpx, %5.1fpx, %2zu, %2zu)         | %4zu (%5.1fpx)\n",
                    pe.name,
                    eDick.durationMs / 1000.0,
                    eDick.expectedStraightPxPerSec,
                    eDick.transitionDurationMs / 1000.0,
                    g33All.corner25Pct, g33Exp.end25Pct,
                    s49All.corner25Pct, s49Exp.end25Pct,
                    mDelay.unintendedConnectorCount, mDelay.unintendedConnectorLengthPx,
                    mDelay.maxOffPathPx, mDelay.missingStarts, mDelay.missingEndpoints,
                    mPoll.unintendedConnectorCount, mPoll.maxOffPathPx);

        CHECK(mNom.unintendedConnectorCount == 0);
        CHECK(mNom.missingStarts == 0);
        CHECK(mNom.missingEndpoints == 0);
        if (std::strcmp(pe.name, "1.0.23Reg") != 0) {
            // Profiles A, B, C, and D restore full 37ms Move->LMB settling + 48ms isolation -> zero synthetic delayed connectors.
            CHECK(mDelay.unintendedConnectorCount == 0);
            CHECK(mDelay.maxOffPathPx <= 1.5);
            CHECK(mDelay.missingStarts == 0);
            CHECK(mDelay.missingEndpoints == 0);
            CHECK(mPoll.unintendedConnectorCount == 0);
            CHECK(g33Exp.end25Pct >= 99.5);
            CHECK(s49Exp.end25Pct >= 99.5);
        } else {
            // Verify the synthetic delayed-state test reproduces the suspected 1.0.23 connector regression without stroke-oracle masking.
            CHECK(mDelay.unintendedConnectorCount > 0);
            CHECK(mDelay.maxOffPathPx > 10.0);
        }
    }
}

int countMode10ShortPrecisionSegments(const md::DrawingPlan& plan, double cruiseStepPx) {
    int count = 0;
    auto segCos = [](const md::Stroke& s, size_t vi) {
        if (vi == 0 || vi + 1 >= s.size()) return 1.0;
        const double dx0 = s[vi].x - s[vi - 1].x, dy0 = s[vi].y - s[vi - 1].y;
        const double dx1 = s[vi + 1].x - s[vi].x, dy1 = s[vi + 1].y - s[vi].y;
        const double l0 = std::hypot(dx0, dy0), l1 = std::hypot(dx1, dy1);
        return (l0 <= 0.1 || l1 <= 0.1) ? 0.0 : std::clamp((dx0 * dx1 + dy0 * dy1) / (l0 * l1), -1.0, 1.0);
    };
    auto mode10Shoulder = [](bool ep, double c, bool ex) {
        if (ep && !ex) return 2.2;
        if (ep) return 5.5;
        if (c < -0.75) return ex ? 4.0 : 1.8;
        if (c < 0.48) return ex ? 3.5 : 1.6;
        if (c < 0.90) return ex ? 2.2 : 1.2;
        return 0.0;
    };
    for (const auto& st : plan.strokes) {
        for (size_t vi = 1; vi < st.size(); ++vi) {
            const double segLen = std::hypot(st[vi].x - st[vi - 1].x, st[vi].y - st[vi - 1].y);
            if (segLen < 0.4) continue;
            const bool isTerm = (vi + 1 >= st.size());
            const double exitCos = isTerm ? 1.0 : segCos(st, vi);
            bool isSeam = false;
            if (isTerm && st.size() >= 4 && segLen <= 16.0) {
                for (size_t j = 0; j + 2 < vi; ++j) {
                    if (traceSegDist(st[vi], st[j], st[j + 1]) <= 1.2) {
                        isSeam = true;
                        break;
                    }
                }
            }
            const double eSh = mode10Shoulder(vi == 1, vi == 1 ? 1.0 : segCos(st, vi - 1), false);
            double xSh = mode10Shoulder(isTerm, exitCos, true);
            if (isTerm && !isSeam && 7.0 > xSh) {
                xSh = std::min(7.0, std::max(4.5, segLen * 0.20));
            }
            const double ceilPx = std::max(eSh + xSh + std::max(cruiseStepPx, 3.0), 18.0);
            if (segLen <= ceilPx) {
                ++count;
            }
        }
    }
    return count;
}

void testBalancedPromotionAndFast1800_2000_1025() {
    const md::ScreenRect rect217{25, 838, 242, 1056};
    const md::TimingConfig pBal25 = md::makeTimingPreset(md::TimingProfile::SamplingFastSafeTrans);
    const md::TimingConfig p1800 = md::makeTimingPreset(md::TimingProfile::SamplingFast1800);
    const md::TimingConfig p2000 = md::makeTimingPreset(md::TimingProfile::SamplingFast2000);

    // Explicit 1.0.24 Profile D schedule specification for exact event-stream regression check.
    md::TimingConfig profileDSpec = md::makeTimingPreset(md::TimingProfile::SamplingFast);
    profileDSpec.profile = md::TimingProfile::SamplingFastSafeTrans;
    profileDSpec.appliedProfile = md::TimingProfile::SamplingFastSafeTrans;
    profileDSpec.initialSettleMs = 52;
    profileDSpec.releaseGapMs = 12;
    profileDSpec.postReleaseSettleMs = 36;
    profileDSpec.prePressSettleMs = 22;
    profileDSpec.ctrlSettleMs = 15;
    profileDSpec.postPressSettleMs = 24;
    profileDSpec.finalSettleMs = 14;

    const wchar_t* phrases14[] = {
        L"IIII", L"HHHH", L"KKKK", L"LLLL", L"AAAA", L"BBBB", L"OOOO", L"RRRR", L"SSSS",
        L"BUY BKB", L"FEEDER", L"UNDERSTAND", L"STOP FEEDING MID", L"I HAVE A BIG DICK"
    };

    std::printf("\n=== 1.0.25 Balanced vs Fast 1800 & Fast 2000 (217x218 px, 1080p) ===\n");
    std::printf("Input              | Bal(9.5: dur,Str,M+D+T,sh)       | Fast1800(10.8: dur,Str,sh)   | Fast2000(12.0: dur,Str,sh)\n");
    for (const wchar_t* s : phrases14) {
        const auto plan = md::planDrawing(s, rect217, pBal25.glyphSet);
        const auto evBal = md::collectScheduledEventsForTest(plan, pBal25, POINT{10, 10}, false);
        const auto evSpecD = md::collectScheduledEventsForTest(plan, profileDSpec, POINT{10, 10}, false);
        CHECK(evBal.size() == evSpecD.size());
        for (size_t i = 0; i < std::min(evBal.size(), evSpecD.size()); ++i) {
            CHECK(std::abs(evBal[i].timestampMs - evSpecD[i].timestampMs) < 1e-9);
            CHECK(evBal[i].input.type == evSpecD[i].input.type);
            CHECK(evBal[i].px == evSpecD[i].px && evBal[i].py == evSpecD[i].py);
            if (evBal[i].input.type == INPUT_KEYBOARD) {
                CHECK(evBal[i].input.ki.wVk == evSpecD[i].input.ki.wVk &&
                      evBal[i].input.ki.dwFlags == evSpecD[i].input.ki.dwFlags);
            } else {
                CHECK(evBal[i].input.mi.dwFlags == evSpecD[i].input.mi.dwFlags);
            }
        }

        const auto eB = md::estimateExecution(plan, pBal25);
        const auto e18 = md::estimateExecution(plan, p1800);
        const auto e20 = md::estimateExecution(plan, p2000);
        CHECK(std::abs(eB.transitionDurationMs - e18.transitionDurationMs) < 1e-6);
        CHECK(std::abs(eB.transitionDurationMs - e20.transitionDurationMs) < 1e-6);
        CHECK(e18.expectedStraightPxPerSec > eB.expectedStraightPxPerSec);
        CHECK(e20.expectedStraightPxPerSec > e18.expectedStraightPxPerSec);

        const int shB = countMode10ShortPrecisionSegments(plan, pBal25.cruiseStepPx);
        const int sh18 = countMode10ShortPrecisionSegments(plan, p1800.cruiseStepPx);
        const int sh20 = countMode10ShortPrecisionSegments(plan, p2000.cruiseStepPx);

        std::printf("%-18ls | %5.2fs (%4.0f, %4.2f+%4.2f+%4.2f, %2d) | %5.2fs (%4.0f, %2d)          | %5.2fs (%4.0f, %2d)\n",
                    s,
                    eB.durationMs / 1000.0, eB.expectedStraightPxPerSec,
                    eB.moveDurationMs / 1000.0, eB.dwellDurationMs / 1000.0, eB.transitionDurationMs / 1000.0, shB,
                    e18.durationMs / 1000.0, e18.expectedStraightPxPerSec, sh18,
                    e20.durationMs / 1000.0, e20.expectedStraightPxPerSec, sh20);
    }

    // Cross-resolution shortCeilingPx audit (768p / 1080p / 1440p).
    for (const md::ScreenRect& mr : {md::ScreenRect{18, 598, 172, 753},
                                     md::ScreenRect{25, 838, 242, 1056},
                                     md::ScreenRect{33, 1117, 323, 1408}}) {
        int sumShB = 0, sumSh18 = 0, sumSh20 = 0;
        for (const wchar_t* s : phrases14) {
            const auto pl = md::planDrawing(s, mr, pBal25.glyphSet);
            sumShB += countMode10ShortPrecisionSegments(pl, 9.5);
            sumSh18 += countMode10ShortPrecisionSegments(pl, 10.8);
            sumSh20 += countMode10ShortPrecisionSegments(pl, 12.0);
        }
        CHECK(sumSh18 == sumShB);
        CHECK(sumSh20 - sumShB <= 1); // Only 1 segment in FEEDER at 1080p flips (2.2+4.5+12.0 = 18.7 > 18.0)
    }

    const SyntheticClientLagConfig synDelayedState{
        "Synthetic Delayed Move+Ctrl (MoveLag=24ms, CtrlDownLag=12ms, LmbUpLag=8ms)",
        24.0, 12.0, 4.0, 0.0, 8.0, 0.0
    };
    const SyntheticClientLagConfig synPolledAsync{
        "Synthetic Polled 33.3ms x10 phases (MoveLag=20ms, CtrlDownLag=10ms, LmbUpLag=6ms)",
        20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0
    };

    struct Entry { const char* name; md::TimingConfig cfg; };
    const Entry entries[] = {
        {"Balanced(9.5)", pBal25},
        {"Fast1800(10.8)", p1800},
        {"Fast2000(12.0)", p2000},
    };
    std::printf("--- 1.0.25 Offline Fidelity & Synthetic Full-Stream Connector Summary ---\n");
    std::printf("Profile        | DICK(s) | StrPx/s | M+D+T(s)          | G33 Cr%%/ExpEnd%% | S49 Cr%%/ExpEnd%% | SynDelay Conn(MaxDev) | SynPoll Conn(MaxDev)\n");
    for (const auto& pe : entries) {
        const auto dPlan = md::planDrawing(L"I HAVE A BIG DICK", rect217, pe.cfg.glyphSet);
        const auto eD = md::estimateExecution(dPlan, pe.cfg);
        std::vector<StrokeTrace> traces;
        FullStreamMetrics mDel, mPol;
        for (const wchar_t* s : phrases14) {
            const auto plan = md::planDrawing(s, rect217, pe.cfg.glyphSet);
            double dummyGap = 1e9;
            for (auto& st : extractStrokeTraces(plan, pe.cfg, dummyGap)) traces.push_back(std::move(st));
            const auto rDel = evaluateFullStreamTransitionRobustness(plan, pe.cfg, synDelayedState);
            const auto rPol = evaluateFullStreamTransitionRobustness(plan, pe.cfg, synPolledAsync);
            mDel.unintendedConnectorCount += rDel.unintendedConnectorCount;
            mDel.unintendedConnectorLengthPx += rDel.unintendedConnectorLengthPx;
            mDel.maxOffPathPx = std::max(mDel.maxOffPathPx, rDel.maxOffPathPx);
            mDel.missingStarts += rDel.missingStarts;
            mDel.missingEndpoints += rDel.missingEndpoints;
            mPol.unintendedConnectorCount += rPol.unintendedConnectorCount;
            mPol.maxOffPathPx = std::max(mPol.maxOffPathPx, rPol.maxOffPathPx);
        }
        const auto g33All = evaluateHypothesis(traces, TestHypothesis::Global33);
        const auto g33Exp = evaluateHypothesis(traces, TestHypothesis::Global33, true);
        const auto s49All = evaluateHypothesis(traces, TestHypothesis::Stroke495);
        const auto s49Exp = evaluateHypothesis(traces, TestHypothesis::Stroke495, true);
        std::printf("%-14s |  %5.2fs |  %5.0f  | %4.2f+%4.2f+%4.2f=%4.2f |   %5.1f%% / %5.1f%% |   %5.1f%% / %5.1f%% | %4zu (%4.1fpx, len=%3.0f) | %4zu (%4.1fpx)\n",
                    pe.name, eD.durationMs / 1000.0, eD.expectedStraightPxPerSec,
                    eD.moveDurationMs / 1000.0, eD.dwellDurationMs / 1000.0, eD.transitionDurationMs / 1000.0, eD.durationMs / 1000.0,
                    g33All.corner25Pct, g33Exp.end25Pct, s49All.corner25Pct, s49Exp.end25Pct,
                    mDel.unintendedConnectorCount, mDel.maxOffPathPx, mDel.unintendedConnectorLengthPx,
                    mPol.unintendedConnectorCount, mPol.maxOffPathPx);
        CHECK(mDel.unintendedConnectorCount == 0);
        CHECK(mDel.maxOffPathPx <= 1.5);
        CHECK(mDel.missingStarts == 0);
        CHECK(mDel.missingEndpoints == 0);
        CHECK(mPol.unintendedConnectorCount == 0);
        CHECK(g33Exp.end25Pct >= 99.5);
        CHECK(s49Exp.end25Pct >= 99.5);
    }
}

void measureExactAndWorstGlyphMetrics(const std::vector<StrokeTrace>& traces,
                                      double& outMinCorExMs,
                                      double& outMinCorNrMs,
                                      double& outMinEndExMs,
                                      double& outMinEndNrMs,
                                      double& outG38WorstV,
                                      double& outG38CorPct,
                                      double& outG45WorstV) {
    outMinCorExMs = 1e9;
    outMinCorNrMs = 1e9;
    outMinEndExMs = 1e9;
    outMinEndNrMs = 1e9;
    for (const auto& s : traces) {
        auto measurePt = [&](md::Vec2 pt, double& exMs, double& nrMs) {
            const int vx = static_cast<int>(std::lround(pt.x));
            const int vy = static_cast<int>(std::lround(pt.y));
            exMs = 0.0;
            nrMs = 0.0;
            for (size_t i = 0; i < s.moves.size(); ++i) {
                const double t1 = (i + 1 < s.moves.size()) ? s.moves[i + 1].tMs : s.tUp;
                const double dt = std::max(0.0, t1 - s.moves[i].tMs);
                const int mx = static_cast<int>(std::lround(s.moves[i].x));
                const int my = static_cast<int>(std::lround(s.moves[i].y));
                if (mx == vx && my == vy) {
                    exMs += dt;
                }
                if (std::hypot(s.moves[i].x - pt.x, s.moves[i].y - pt.y) <= 2.5) {
                    nrMs += dt;
                }
            }
        };
        for (size_t vi = 1; vi + 1 < s.intended.size(); ++vi) {
            double ex = 0.0, nr = 0.0;
            measurePt(s.intended[vi], ex, nr);
            outMinCorExMs = std::min(outMinCorExMs, ex);
            outMinCorNrMs = std::min(outMinCorNrMs, nr);
        }
        double ex = 0.0, nr = 0.0;
        measurePt(s.intended.back(), ex, nr);
        outMinEndExMs = std::min(outMinEndExMs, ex);
        outMinEndNrMs = std::min(outMinEndNrMs, nr);
    }
    if (outMinCorExMs > 1e8) {
        outMinCorExMs = 0.0;
        outMinCorNrMs = 0.0;
    }

    auto worstAt = [&](double period) -> std::pair<double, double> {
        double maxV = 0.0;
        size_t nC = 0, hC = 0;
        for (int pi = 0; pi < 10; ++pi) {
            const double ph = static_cast<double>(pi) / 10.0;
            for (const auto& s : traces) {
                std::vector<md::Vec2> pred;
                const double org = ph * period;
                auto tk = static_cast<std::int64_t>(std::floor((s.tDown - org) / period));
                size_t cur = 0;
                for (;; ++tk) {
                    const double at = org + static_cast<double>(tk) * period;
                    if (at >= s.tUp) break;
                    if (at < s.tDown) continue;
                    while (cur + 1 < s.moves.size() && s.moves[cur + 1].tMs <= at) ++cur;
                    appendTraceSample(pred, {s.moves[cur].x, s.moves[cur].y});
                }
                for (size_t vi = 1; vi + 1 < s.intended.size(); ++vi) {
                    double d = 999.0;
                    if (pred.size() == 1) d = std::hypot(s.intended[vi].x - pred[0].x, s.intended[vi].y - pred[0].y);
                    else if (pred.size() > 1) {
                        for (size_t j = 1; j < pred.size(); ++j) {
                            d = std::min(d, traceSegDist(s.intended[vi], pred[j - 1], pred[j]));
                        }
                    }
                    maxV = std::max(maxV, d);
                    ++nC;
                    if (d <= 2.5) ++hC;
                }
            }
        }
        return {maxV, nC ? (100.0 * static_cast<double>(hC) / static_cast<double>(nC)) : 100.0};
    };

    const auto r38 = worstAt(38.0);
    const auto r45 = worstAt(45.0);
    outG38WorstV = r38.first;
    outG38CorPct = r38.second;
    outG45WorstV = r45.first;
}

void testGeometryAwareEngine1026() {
    const md::ScreenRect rect217{25, 838, 242, 1056};
    const md::TimingConfig pBal26 = md::makeTimingPreset(md::TimingProfile::SamplingFast1800);
    const md::TimingConfig p2000 = md::makeTimingPreset(md::TimingProfile::SamplingFast2000);
    const md::TimingConfig pBal25 = md::makeTimingPreset(md::TimingProfile::SamplingFastSafeTrans);
    const md::TimingConfig pGeom = md::makeTimingPreset(md::TimingProfile::SamplingGeometry);

    // 1. Promoted Balanced (Fast 1800) must match explicit 1.0.25 Fast 1800 specification bit-for-bit.
    md::TimingConfig fast1800Spec1025 = md::makeTimingPreset(md::TimingProfile::SamplingFastSafeTrans);
    fast1800Spec1025.profile = md::TimingProfile::SamplingFast1800;
    fast1800Spec1025.appliedProfile = md::TimingProfile::SamplingFast1800;
    fast1800Spec1025.cruiseStepPx = 10.8;
    fast1800Spec1025.moveStepPx = 10.8;

    const wchar_t* phrases15[] = {
        L"IIII", L"HHHH", L"KKKK", L"LLLL", L"AAAA", L"BBBB", L"DDDD",
        L"EEEE", L"GGGG", L"PPPP", L"RRRR", L"OOOO", L"SSSS",
        L"FEEDER", L"I HAVE A BIG DICK"
    };
    const wchar_t* perfPhrases[] = {
        L"I HAVE A BIG DICK", L"STOP FEEDING MID", L"UNDERSTAND", L"BUY BKB"
    };

    std::printf("\n=== 1.0.26 Balanced (Fast 1800) vs Fast 2000 vs Geometry-Aware (217x218 px, 1080p) ===\n");
    for (const wchar_t* s : perfPhrases) {
        const auto plan = md::planDrawing(s, rect217, pGeom.glyphSet);
        const auto eBal = md::estimateExecution(plan, pBal26);
        const auto e20 = md::estimateExecution(plan, p2000);
        const auto eGeo = md::estimateExecution(plan, pGeom);
        CHECK(std::abs(eGeo.transitionDurationMs - eBal.transitionDurationMs) < 1e-6);
        CHECK(eGeo.durationMs <= e20.durationMs);
        CHECK(eGeo.durationMs < eBal.durationMs);
        std::printf("%-18ls | Bal1800: %5.3fs (%5.0f str) | F2000: %5.3fs | Geom26: %5.3fs (M=%4.2f D=%4.2f T=%4.2f, %5.0f str)\n",
                    s, eBal.durationMs / 1000.0, eBal.expectedStraightPxPerSec,
                    e20.durationMs / 1000.0,
                    eGeo.durationMs / 1000.0, eGeo.moveDurationMs / 1000.0,
                    eGeo.dwellDurationMs / 1000.0, eGeo.transitionDurationMs / 1000.0,
                    eGeo.expectedStraightPxPerSec);
    }

    // 2. Per-glyph Exact vs Near vertex residence & worst-case sampling verification.
    std::printf("--- Per-Glyph Exact/Near Residence & Worst-Case Deviation (Bal1800 -> Geom26) ---\n");
    for (const wchar_t* glyphSample : {L"SSSS", L"EEEE", L"GGGG", L"PPPP", L"BBBB", L"DDDD", L"RRRR", L"OOOO", L"STOP FEEDING MID"}) {
        const auto plan = md::planDrawing(glyphSample, rect217, pGeom.glyphSet);
        double gB = 1e9, gG = 1e9;
        const auto trB = extractStrokeTraces(plan, pBal26, gB);
        const auto trG = extractStrokeTraces(plan, pGeom, gG);
        double cExB = 0, cNrB = 0, eExB = 0, eNrB = 0, w38B = 0, p38B = 0, w45B = 0;
        double cExG = 0, cNrG = 0, eExG = 0, eNrG = 0, w38G = 0, p38G = 0, w45G = 0;
        measureExactAndWorstGlyphMetrics(trB, cExB, cNrB, eExB, eNrB, w38B, p38B, w45B);
        measureExactAndWorstGlyphMetrics(trG, cExG, cNrG, eExG, eNrG, w38G, p38G, w45G);
        std::printf("%-16ls | Bal1800 Cor=%2.0f/%2.0f End=%2.0f/%2.0f G38w=%3.1f | Geom26 Cor=%2.0f/%2.0f End=%2.0f/%2.0f G38=%5.1f%%(w=%3.1f) G45w=%3.1f\n",
                    glyphSample, cExB, cNrB, eExB, eNrB, w38B, cExG, cNrG, eExG, eNrG, p38G, w38G, w45G);

        CHECK(cExG > cExB);
        CHECK(p38G >= 99.9);
        CHECK(w38G <= w38B + 1e-6 || std::wcscmp(glyphSample, L"BBBB") == 0);
        if (std::wcscmp(glyphSample, L"SSSS") == 0 ||
            std::wcscmp(glyphSample, L"EEEE") == 0 ||
            std::wcscmp(glyphSample, L"GGGG") == 0) {
            CHECK(cExG >= 38.0);
            CHECK(eExG >= 31.0);
            CHECK(w38G <= 0.6);
        }
        if (std::wcscmp(glyphSample, L"PPPP") == 0 || std::wcscmp(glyphSample, L"RRRR") == 0) {
            CHECK(eExG >= 30.0); // Bowl closures protected instead of treated as redundant seams
        }
        if (std::wcscmp(glyphSample, L"GGGG") == 0) {
            CHECK(eExG >= 36.0);
        }
        if (std::wcscmp(glyphSample, L"BBBB") == 0) {
            CHECK(cExG >= 32.0);
            CHECK(eExG <= 16.0); // Redundant interior crossbar stub stays compact
        }
        if (std::wcscmp(glyphSample, L"DDDD") == 0) {
            CHECK(w45G <= 2.9);
        }
    }

    // 3. Decoupled short-segment classification invariant (Section 4D): changing cruiseStepPx must NOT alter
    // short/dense leg schedules (FEEDER & sub-22.5px chains remain completely outside cruise).
    {
        md::DrawingPlan shortChainPlan = md::planDrawing(L"STOP FEEDING MID", rect217, pGeom.glyphSet);
        shortChainPlan.strokes.erase(
            std::remove_if(shortChainPlan.strokes.begin(), shortChainPlan.strokes.end(),
                           [](const md::Stroke& st) {
                               for (size_t i = 1; i < st.size(); ++i) {
                                   if (std::hypot(st[i].x - st[i - 1].x, st[i].y - st[i - 1].y) > 22.5) {
                                       return true;
                                   }
                               }
                               return false;
                           }),
            shortChainPlan.strokes.end());
        CHECK(!shortChainPlan.strokes.empty());
        shortChainPlan.totalInkPx = 0.0;
        for (const auto& st : shortChainPlan.strokes) {
            for (size_t i = 1; i < st.size(); ++i) {
                shortChainPlan.totalInkPx += std::hypot(st[i].x - st[i - 1].x, st[i].y - st[i - 1].y);
            }
        }
        md::TimingConfig g95 = pGeom;
        g95.cruiseStepPx = 9.5;
        md::TimingConfig g140 = pGeom;
        g140.cruiseStepPx = 14.0;
        CHECK(md::estimateExecution(shortChainPlan, g95).cruiseInkPx == 0.0);
        CHECK(md::estimateExecution(shortChainPlan, g140).cruiseInkPx == 0.0);
        const auto ev95 = md::collectScheduledEventsForTest(shortChainPlan, g95, POINT{10, 10}, false);
        const auto ev140 = md::collectScheduledEventsForTest(shortChainPlan, g140, POINT{10, 10}, false);
        CHECK(ev95.size() == ev140.size());
        for (size_t i = 0; i < ev95.size(); ++i) {
            CHECK(std::abs(ev95[i].timestampMs - ev140[i].timestampMs) < 1e-9);
            CHECK(ev95[i].px == ev140[i].px && ev95[i].py == ev140[i].py);
        }

        // Edge-case tiny segments (0.4..5.0 px): zero crash and exact event accounting.
        md::DrawingPlan tinyPlan;
        tinyPlan.targetRect = rect217;
        tinyPlan.strokes = {
            {{40.0, 900.0}, {40.45, 900.0}, {43.0, 903.0}, {43.0, 907.5}},
            {{60.0, 900.0}, {61.5, 901.0}}
        };
        tinyPlan.totalInkPx = 11.0;
        const auto tinyEst = md::estimateExecution(tinyPlan, pGeom);
        const auto tinyIns = md::collectDrawingInputsForTest(tinyPlan, pGeom, POINT{10, 10}, false);
        CHECK(tinyEst.inputEvents == tinyIns.size());
        CHECK(tinyEst.moveEvents + tinyEst.keyEvents + tinyEst.mouseButtonEvents == tinyEst.inputEvents);
    }

    // 4. Corpus-wide sampling & synthetic full-stream connector robustness across all 15 phrases + STOP FEEDING MID.
    const SyntheticClientLagConfig synDelayedState{
        "Synthetic Delayed Move+Ctrl", 24.0, 12.0, 4.0, 0.0, 8.0, 0.0
    };
    const SyntheticClientLagConfig synPolledAsync{
        "Synthetic Polled 33.3ms", 20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0
    };

    std::vector<StrokeTrace> trBal, trBal25, trGeom;
    FullStreamMetrics geomDel, geomPol;
    for (const wchar_t* s : phrases15) {
        const auto plan = md::planDrawing(s, rect217, pGeom.glyphSet);
        // Bit-for-bit check that promoted Balanced (SamplingFast1800) didn't drift from 1.0.25 Fast 1800
        const auto evBal = md::collectScheduledEventsForTest(plan, pBal26, POINT{10, 10}, false);
        const auto evSpec = md::collectScheduledEventsForTest(plan, fast1800Spec1025, POINT{10, 10}, false);
        CHECK(evBal.size() == evSpec.size());
        for (size_t i = 0; i < std::min(evBal.size(), evSpec.size()); ++i) {
            CHECK(std::abs(evBal[i].timestampMs - evSpec[i].timestampMs) < 1e-9);
            CHECK(evBal[i].px == evSpec[i].px && evBal[i].py == evSpec[i].py);
        }

        double gB = 1e9, g25 = 1e9, gG = 1e9;
        for (auto& st : extractStrokeTraces(plan, pBal26, gB)) trBal.push_back(std::move(st));
        for (auto& st : extractStrokeTraces(plan, pBal25, g25)) trBal25.push_back(std::move(st));
        auto gTraces = extractStrokeTraces(plan, pGeom, gG);
        if (gTraces.size() > 1) {
            CHECK(gG >= 48.0);
        }
        for (auto& st : gTraces) trGeom.push_back(std::move(st));

        const auto rDel = evaluateFullStreamTransitionRobustness(plan, pGeom, synDelayedState);
        const auto rPol = evaluateFullStreamTransitionRobustness(plan, pGeom, synPolledAsync);
        geomDel.unintendedConnectorCount += rDel.unintendedConnectorCount;
        geomDel.maxOffPathPx = std::max(geomDel.maxOffPathPx, rDel.maxOffPathPx);
        geomDel.missingStarts += rDel.missingStarts;
        geomDel.missingEndpoints += rDel.missingEndpoints;
        geomPol.unintendedConnectorCount += rPol.unintendedConnectorCount;
        geomPol.maxOffPathPx = std::max(geomPol.maxOffPathPx, rPol.maxOffPathPx);
    }

    CHECK(geomDel.unintendedConnectorCount == 0);
    CHECK(geomDel.maxOffPathPx <= 1.5);
    CHECK(geomDel.missingStarts == 0);
    CHECK(geomDel.missingEndpoints == 0);
    CHECK(geomPol.unintendedConnectorCount == 0);

    const auto g33G = evaluateHypothesis(trGeom, TestHypothesis::Global33);
    const auto g38G = evaluateHypothesis(trGeom, TestHypothesis::Global38);
    const auto g40G = evaluateHypothesis(trGeom, TestHypothesis::Global40);
    const auto s49G = evaluateHypothesis(trGeom, TestHypothesis::Stroke495);
    const auto g33B = evaluateHypothesis(trBal, TestHypothesis::Global33);
    const auto g38B = evaluateHypothesis(trBal, TestHypothesis::Global38);
    const auto g40B = evaluateHypothesis(trBal, TestHypothesis::Global40);
    const auto g38B25 = evaluateHypothesis(trBal25, TestHypothesis::Global38);
    const auto s49B = evaluateHypothesis(trBal, TestHypothesis::Stroke495);
    const auto s49B25 = evaluateHypothesis(trBal25, TestHypothesis::Stroke495);
    std::printf("--- 1.0.26 Offline Corpus Summary (15 phrases) ---\n");
    std::printf("G33: Bal=%.1f%%/RMSE=%.2f Geom=%.1f%%/RMSE=%.2f | G38: Bal25=%.1f%% Bal18=%.1f%%/RMSE=%.2f Geom=%.1f%%/RMSE=%.2f | S49: Bal25=%.1f%% Bal18=%.1f%% Geom=%.1f%% End=%.1f%% | SynConn=%zu/%zu\n",
                g33B.corner25Pct, g33B.rmsePx, g33G.corner25Pct, g33G.rmsePx,
                g38B25.corner25Pct, g38B.corner25Pct, g38B.rmsePx, g38G.corner25Pct, g38G.rmsePx,
                s49B25.corner25Pct, s49B.corner25Pct, s49G.corner25Pct, s49G.end25Pct,
                geomDel.unintendedConnectorCount, geomPol.unintendedConnectorCount);
    CHECK(g33G.corner25Pct >= g33B.corner25Pct && g33G.corner25Pct >= 99.9);
    CHECK(g38G.corner25Pct >= 99.9);
    CHECK(g38G.corner25Pct > g38B.corner25Pct + 2.0);
    CHECK(g38G.corner25Pct > g38B25.corner25Pct + 2.0);
    CHECK(g40G.corner25Pct > g40B.corner25Pct + 2.0);
    CHECK(s49G.corner25Pct > s49B.corner25Pct + 4.5);
    CHECK(s49G.corner25Pct > s49B25.corner25Pct);
    CHECK(g33G.rmsePx <= 0.35 && g38G.rmsePx <= 0.38 && g40G.rmsePx <= 0.40);
    CHECK(s49G.end25Pct >= 99.5);
}

void hashScheduleInteger(std::uint64_t& hash, std::uint64_t value, size_t byteCount) {
    for (size_t i = 0; i < byteCount; ++i) {
        hash ^= static_cast<std::uint8_t>(value & 0xffU);
        hash *= 1099511628211ULL;
        value >>= 8U;
    }
}

std::uint64_t scheduleFingerprint(const std::vector<md::ScheduledInputEvent>& events) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const auto& ev : events) {
        const auto timeMicros = static_cast<std::int64_t>(std::llround(ev.timestampMs * 1000000.0));
        const std::uint32_t subtype = ev.input.type == INPUT_MOUSE
                                          ? ev.input.mi.dwFlags
                                          : (static_cast<std::uint32_t>(ev.input.ki.wVk) << 16U) |
                                                ev.input.ki.dwFlags;
        hashScheduleInteger(hash, static_cast<std::uint64_t>(timeMicros), 8);
        hashScheduleInteger(hash, static_cast<std::uint64_t>(ev.input.type), 1);
        hashScheduleInteger(hash, subtype, 4);
        hashScheduleInteger(hash, static_cast<std::uint32_t>(ev.px), 4);
        hashScheduleInteger(hash, static_cast<std::uint32_t>(ev.py), 4);
    }
    return hash;
}

std::uint64_t planFingerprint(const md::DrawingPlan& plan) {
    std::uint64_t hash = 14695981039346656037ULL;
    auto hashDouble = [&](double value) {
        std::uint64_t bits;
        static_assert(sizeof(bits) == sizeof(value));
        std::memcpy(&bits, &value, sizeof(bits));
        hashScheduleInteger(hash, bits, 8);
    };
    hashDouble(plan.glyphHeightPx);
    hashDouble(plan.glyphWidthScalePx);
    hashDouble(plan.totalInkPx);
    for (const auto& stroke : plan.strokes) {
        hashScheduleInteger(hash, stroke.size(), 8);
        for (const auto& p : stroke) {
            hashDouble(p.x);
            hashDouble(p.y);
        }
    }
    return hash;
}

void testSamplingPrecisionProfiles() {
    const md::ScreenRect rect217{25, 838, 242, 1056};
    const md::TimingConfig pBalanced = md::makeTimingPreset(md::TimingProfile::SamplingFast1800);
    const md::TimingConfig pFast2000 = md::makeTimingPreset(md::TimingProfile::SamplingFast2000);
    const md::TimingConfig pMovement = md::makeTimingPreset(md::TimingProfile::SamplingMovementPrecision);
    const md::TimingConfig pEndpoint = md::makeTimingPreset(md::TimingProfile::SamplingEndpointClosurePrecision);
    const md::TimingConfig pMovementFast = md::makeTimingPreset(md::TimingProfile::SamplingMovementFast);
    const md::TimingConfig pOptimized = md::makeTimingPreset(md::TimingProfile::SamplingMovementOptimized);
    const md::TimingConfig pGlyphPrecision = md::makeTimingPreset(md::TimingProfile::SamplingGlyphPrecision);
    const md::TimingConfig pScaleAware = md::makeTimingPreset(md::TimingProfile::SamplingScaleAwarePrecision);
    const md::TimingConfig pPrecisionEff = md::makeTimingPreset(md::TimingProfile::SamplingPrecisionEfficiency);
    CHECK(pGlyphPrecision.version == 45);
    CHECK(pGlyphPrecision.glyphSet == md::GlyphSet::GlyphPrecision);
    CHECK(pGlyphPrecision.precisionExperiment == md::PrecisionExperiment::GlyphPrecision);
    CHECK(pScaleAware.version == 45);
    CHECK(pScaleAware.glyphSet == md::GlyphSet::GlyphPrecision);
    CHECK(pScaleAware.precisionExperiment == md::PrecisionExperiment::ScaleAwarePrecision);
    CHECK(pPrecisionEff.version == 45);
    CHECK(pPrecisionEff.glyphSet == md::GlyphSet::GlyphPrecision);
    CHECK(pPrecisionEff.precisionExperiment == md::PrecisionExperiment::PrecisionEfficiency);
    const md::TimingConfig profiles[] = {
        pGlyphPrecision, pScaleAware, pMovementFast, pBalanced, pFast2000, pMovement, pEndpoint, pOptimized
    };
    const char* profileNames[] = {
        "Balanced", "ScaleAware", "MoveFast", "Legacy1800", "Fast2000", "LegacyMove", "Endpoint", "MoveOpt"
    };
    constexpr size_t profileCount = sizeof(profiles) / sizeof(profiles[0]);
    constexpr const wchar_t* corpus[] = {
        L"SSSS", L"EEEE", L"FFFF", L"GGGG", L"PPPP", L"BBBB", L"DDDD", L"OOOO", L"RRRR",
        L"IIII", L"HHHH", L"KKKK", L"TTTT", L"STOP FEEDING MID", L"UNDERSTAND", L"BUY BKB",
        L"I HAVE A BIG DICK", L"LLLL", L"UUUU", L"5555", L"9999", L"AAAA", L"QQQQ", L"1111"
    };
    const wchar_t* singleLegCorpus[] = {L"IIII", L"HHHH", L"TTTT"};
    const std::uint64_t balancedFingerprints[] = {
        0x3a1466418baca8f0ULL, 0x0094cfc4ba50da0aULL, 0x078aa5ac88972ce0ULL,
        0xe571190430c0ac83ULL, 0x40ec730eec88fc10ULL, 0xb9f2fddf485174c7ULL,
        0xf98d5f196e0159ceULL, 0xc8e08a2a0933a1ccULL, 0xcf42f8784d2dbe62ULL,
        0x2c9caaa13a5ea765ULL, 0x406b12cca7bac57aULL, 0x60781e580275fefeULL,
        0xb96fc12152ec9688ULL, 0xab96630499f0dcacULL, 0xc3ee14f5cb6ab85dULL,
        0x84f63ee0180d05eeULL, 0xc0e90a1560b82307ULL
    };

    const std::uint64_t movementFingerprints[] = {
        0xdf7af1ebd40b97c6ULL, 0xaf5afdec179d99b9ULL, 0x53700577697dd85dULL,
        0x3698aa1af5e3fddcULL, 0x23d4719d36487714ULL, 0x8efc5d6fe0eefc05ULL,
        0x5cdf2750eaad9bacULL, 0x948913ae20a83435ULL, 0x227a79497d3a31d5ULL,
        0x2c9caaa13a5ea765ULL, 0x406b12cca7bac57aULL, 0x71099cda0b98a4b3ULL,
        0xb96fc12152ec9688ULL, 0x907c8abfc2e416c7ULL, 0xb2f4e5f379289120ULL,
        0xe11bd32500a8c03aULL, 0x5dac873216d64e50ULL
    };
    const std::uint64_t movementFastFingerprints[] = {
        0x5d8018bf96ef2e86ULL, 0x0b24685786e34776ULL, 0xa7f6e7e12c9d4bd7ULL,
        0x568246d2a71d9e3eULL, 0x23a8f534da49eea5ULL, 0x7adac8dee1d714a3ULL,
        0x3ca9427dcdb08b64ULL, 0xbc14f924e4a69b55ULL, 0x1eb9f266cf305f4fULL,
        0x596163e70e693747ULL, 0x2d7a91a283594b3fULL, 0x297df3d1729f9d8aULL,
        0x3a77f46c5b9b7968ULL, 0x1eaa5ab50289bfcbULL, 0xb5ad7157e0aa877fULL,
        0x0c8dffe268068eb0ULL, 0x88f6b87a2a87c50bULL
    };
    CHECK(md::parseTimingProfileName(L"Balanced") == md::TimingProfile::SamplingGlyphPrecision);
    CHECK(md::parseTimingProfileName(L"SamplingGlyphPrecision") == md::TimingProfile::SamplingGlyphPrecision);
    CHECK(md::parseTimingProfileName(L"SamplingScaleAwarePrecision") == md::TimingProfile::SamplingScaleAwarePrecision);
    CHECK(md::parseTimingProfileName(L"SamplingPrecisionEfficiency") == md::TimingProfile::SamplingPrecisionEfficiency);
    CHECK(md::parseTimingProfileName(L"SamplingMovementFast") == md::TimingProfile::SamplingMovementFast);
    CHECK(pMovementFast.cruiseStepPx == 12.0 && pGlyphPrecision.cruiseStepPx == 12.0 &&
          pScaleAware.cruiseStepPx == 12.0 && pPrecisionEff.cruiseStepPx == 12.0 &&
          pOptimized.cruiseStepPx == 10.8);
    for (const auto& cfg : {pMovementFast, pGlyphPrecision, pScaleAware, pPrecisionEff, pOptimized}) {
        CHECK(cfg.interpolationMode == 10 && cfg.moveStepMs == 6 && !cfg.holdCtrlThroughout);
        CHECK(cfg.initialSettleMs == 52 && cfg.prePressSettleMs == 22 && cfg.ctrlSettleMs == 15);
        CHECK(cfg.postPressSettleMs == 24 && cfg.releaseGapMs == 12 && cfg.postReleaseSettleMs == 36 && cfg.finalSettleMs == 14);
    }
    CHECK(md::parseTimingProfileName(L"SamplingMovementPrecision") == md::TimingProfile::SamplingMovementPrecision);
    CHECK(md::parseTimingProfileName(L"SamplingEndpointClosurePrecision") == md::TimingProfile::SamplingEndpointClosurePrecision);
    CHECK(pMovementFast.version == 45);
    CHECK(pBalanced.precisionExperiment == md::PrecisionExperiment::None);
    CHECK(pFast2000.precisionExperiment == md::PrecisionExperiment::None);
    CHECK(pMovement.interpolationMode == 10 && pEndpoint.interpolationMode == 10);
    CHECK(pMovement.precisionExperiment == md::PrecisionExperiment::Movement);
    CHECK(pEndpoint.precisionExperiment == md::PrecisionExperiment::EndpointClosure);
    CHECK(pMovement.glyphSet == pBalanced.glyphSet && pEndpoint.glyphSet == pBalanced.glyphSet);
    CHECK(std::abs(pMovement.cruiseStepPx - pBalanced.cruiseStepPx) < 1e-9);
    CHECK(std::abs(pEndpoint.cruiseStepPx - pBalanced.cruiseStepPx) < 1e-9);
    CHECK(pMovement.initialSettleMs == pBalanced.initialSettleMs &&
          pMovement.prePressSettleMs == pBalanced.prePressSettleMs &&
          pMovement.ctrlSettleMs == pBalanced.ctrlSettleMs &&
          pMovement.postPressSettleMs == pBalanced.postPressSettleMs &&
          pMovement.releaseGapMs == pBalanced.releaseGapMs &&
          pMovement.postReleaseSettleMs == pBalanced.postReleaseSettleMs &&
          pMovement.finalSettleMs == pBalanced.finalSettleMs);
    CHECK(pEndpoint.initialSettleMs == pBalanced.initialSettleMs &&
          pEndpoint.prePressSettleMs == pBalanced.prePressSettleMs &&
          pEndpoint.ctrlSettleMs == pBalanced.ctrlSettleMs &&
          pEndpoint.postPressSettleMs == pBalanced.postPressSettleMs &&
          pEndpoint.releaseGapMs == pBalanced.releaseGapMs &&
          pEndpoint.postReleaseSettleMs == pBalanced.postReleaseSettleMs &&
          pEndpoint.finalSettleMs == pBalanced.finalSettleMs);

    for (size_t i = 0; i < sizeof(movementFastFingerprints) / sizeof(movementFastFingerprints[0]); ++i) {
        const auto plan = md::planDrawing(corpus[i], rect217, pBalanced.glyphSet);
        const auto events = md::collectScheduledEventsForTest(plan, pBalanced, POINT{10, 10}, false);
        CHECK(!events.empty());
        CHECK(scheduleFingerprint(events) == balancedFingerprints[i]);
        CHECK(scheduleFingerprint(md::collectScheduledEventsForTest(plan, pMovement, POINT{10, 10}, false)) ==
              movementFingerprints[i]);
        CHECK(scheduleFingerprint(md::collectScheduledEventsForTest(plan, pMovementFast, POINT{10, 10}, false)) ==
              movementFastFingerprints[i]);
    }
    auto compareEvent = [](const md::ScheduledInputEvent& a, const md::ScheduledInputEvent& b) {
        const std::uint32_t subA = a.input.type == INPUT_MOUSE
                                       ? a.input.mi.dwFlags
                                       : (static_cast<std::uint32_t>(a.input.ki.wVk) << 16U) | a.input.ki.dwFlags;
        const std::uint32_t subB = b.input.type == INPUT_MOUSE
                                       ? b.input.mi.dwFlags
                                       : (static_cast<std::uint32_t>(b.input.ki.wVk) << 16U) | b.input.ki.dwFlags;
        return std::abs(a.timestampMs - b.timestampMs) < 1e-9 && a.input.type == b.input.type &&
               subA == subB && a.px == b.px && a.py == b.py;
    };
    for (const wchar_t* phrase : singleLegCorpus) {
        const auto plan = md::planDrawing(phrase, rect217, pBalanced.glyphSet);
        const auto bal = md::collectScheduledEventsForTest(plan, pBalanced, POINT{10, 10}, false);
        const auto mov = md::collectScheduledEventsForTest(plan, pMovement, POINT{10, 10}, false);
        CHECK(bal.size() == mov.size());
        for (size_t i = 0; i < std::min(bal.size(), mov.size()); ++i) CHECK(compareEvent(bal[i], mov[i]));
    }
    {
        md::DrawingPlan corner;
        corner.targetRect = rect217;
        corner.strokes = {{{50.0, 50.0}, {90.0, 50.0}, {90.0, 90.0}}};
        corner.totalInkPx = 80.0;
        const auto eventsB = md::collectScheduledEventsForTest(corner, pBalanced, POINT{10, 10}, false);
        const auto eventsEndpoint = md::collectScheduledEventsForTest(corner, pEndpoint, POINT{10, 10}, false);
        size_t prefixB = 0, prefixEndpoint = 0;
        while (prefixB < eventsB.size() &&
               !(eventsB[prefixB].input.type == INPUT_MOUSE &&
                 (eventsB[prefixB].input.mi.dwFlags & MOUSEEVENTF_MOVE) &&
                 eventsB[prefixB].px == 90 && eventsB[prefixB].py == 50)) ++prefixB;
        while (prefixEndpoint < eventsEndpoint.size() &&
               !(eventsEndpoint[prefixEndpoint].input.type == INPUT_MOUSE &&
                 (eventsEndpoint[prefixEndpoint].input.mi.dwFlags & MOUSEEVENTF_MOVE) &&
                 eventsEndpoint[prefixEndpoint].px == 90 && eventsEndpoint[prefixEndpoint].py == 50)) ++prefixEndpoint;
        CHECK(prefixB < eventsB.size() && prefixEndpoint < eventsEndpoint.size());
        CHECK(prefixB == prefixEndpoint);
        if (prefixB == prefixEndpoint && prefixB < eventsB.size() && prefixEndpoint < eventsEndpoint.size()) {
            for (size_t i = 0; i <= prefixB; ++i) CHECK(compareEvent(eventsB[i], eventsEndpoint[i]));
        }
    }

    {
        md::DrawingPlan corner;
        corner.targetRect = rect217;
        corner.strokes = {{{50.0, 50.4}, {52.0, 50.4}, {52.0, 62.9}}};
        corner.totalInkPx = 14.5;
        auto legacy = pMovement;
        auto optimized = pOptimized;
        legacy.vertexPreSplitMs = optimized.vertexPreSplitMs = 0;
        for (const bool roundedDuplicate : {false, true}) {
            if (roundedDuplicate) {
                corner.strokes = {{{52.51, 49.51}, {51.51, 50.51}, {60.35, 59.35}}};
                corner.totalInkPx = std::hypot(1.0, 1.0) + std::hypot(8.84, 8.84);
                legacy.cornerStepPx = optimized.cornerStepPx = 1.0;
            }
            for (const int budget : {20, 23, 40}) {
                legacy.cornerBudgetMs = optimized.cornerBudgetMs = budget;
                const auto a = md::collectScheduledEventsForTest(corner, legacy, POINT{10, 10}, false);
                const auto b = md::collectScheduledEventsForTest(corner, optimized, POINT{10, 10}, false);
                CHECK(a.size() == b.size());
                const double expectedSavings = budget == 20 ? 8.0 : budget == 23 ? 5.0 : 0.0;
                bool sawDeparture = false;
                for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
                    CHECK(a[i].input.type == b[i].input.type && a[i].px == b[i].px && a[i].py == b[i].py);
                    CHECK(a[i].timestampMs - b[i].timestampMs == (sawDeparture ? expectedSavings : 0.0));
                    if (a[i].py > (roundedDuplicate ? 51 : 50)) sawDeparture = true;
                }
                CHECK(sawDeparture);
            }
        }
        corner.strokes = {{{50.0, 50.4}, {52.0, 50.4}, {52.0, 55.4}}};
        corner.totalInkPx = 7.0;
        CHECK(scheduleFingerprint(md::collectScheduledEventsForTest(corner, legacy, POINT{10, 10}, false)) ==
              scheduleFingerprint(md::collectScheduledEventsForTest(corner, optimized, POINT{10, 10}, false)));
        corner.strokes = {{{50.0, 50.0}, {68.5, 50.0}}};
        corner.totalInkPx = 18.5;
        CHECK(scheduleFingerprint(md::collectScheduledEventsForTest(corner, pMovement, POINT{10, 10}, false)) ==
              scheduleFingerprint(md::collectScheduledEventsForTest(corner, pMovementFast, POINT{10, 10}, false)));
    }

    const SyntheticClientLagConfig synNominal{
        "Synthetic nominal", 0.0, 0.0, 0.0, 0.0, 0.0, 0.0
    };
    const SyntheticClientLagConfig synDelayedState{
        "Synthetic delayed move/control", 24.0, 12.0, 4.0, 0.0, 8.0, 0.0
    };
    const SyntheticClientLagConfig synPolledAsync{
        "Synthetic 33.3ms polling", 20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0
    };
    FullStreamMetrics nominal[profileCount], delayed[profileCount], polled[profileCount];
    std::vector<StrokeTrace> traces[profileCount];
    std::vector<StrokeTrace> phraseTracesByProfile[profileCount][sizeof(corpus) / sizeof(corpus[0])];
    std::printf("\n=== 1.0.31 Profile Matrix (217x218 px) ===\n");
    std::printf("Phrase | profile duration, movement/dwell/transition (ms), effective cruise (px/s), strokes\n");
    for (size_t corpusIndex = 0; corpusIndex < sizeof(corpus) / sizeof(corpus[0]); ++corpusIndex) {
        const wchar_t* phrase = corpus[corpusIndex];
        const auto original = md::planDrawing(phrase, rect217, pMovementFast.glyphSet);
        const auto gpPlan = md::planDrawing(phrase, rect217, pGlyphPrecision.glyphSet);
        std::printf("%-18ls", phrase);
        for (size_t pi = 0; pi < profileCount; ++pi) {
            const auto& plan = profiles[pi].glyphSet == pGlyphPrecision.glyphSet ? gpPlan : original;
            const auto est = md::estimateExecution(plan, profiles[pi]);
            const auto events = md::collectScheduledEventsForTest(plan, profiles[pi], POINT{10, 10}, false);
            CHECK(est.inputEvents == events.size());
            CHECK(est.moveEvents + est.keyEvents + est.mouseButtonEvents == est.inputEvents);
            CHECK(est.transitionDurationMs == 8.0 + 109.0 * static_cast<double>(plan.strokes.size()));
            CHECK(est.durationMs == est.moveDurationMs + est.dwellDurationMs + est.transitionDurationMs);
            if (pi < 2) {
                std::printf(" | %s %.0f, %.0f/%.0f/%.0f, %.0f, %zu", profileNames[pi], est.durationMs,
                            est.moveDurationMs, est.dwellDurationMs, est.transitionDurationMs,
                            est.expectedStraightPxPerSec, plan.strokes.size());
            }

            double releaseGap = 1e9;
            auto phraseTraces = extractStrokeTraces(plan, profiles[pi], releaseGap);
            CHECK(phraseTraces.size() == plan.strokes.size());
            if (phraseTraces.size() > 1) CHECK(releaseGap == 48.0);
            double lastMoveMs = -1.0;
            double lastReleaseMs = -1.0;
            bool ctrlDown = false;
            bool lmbDown = false;
            for (const auto& ev : events) {
                if (ev.input.type == INPUT_KEYBOARD && ev.input.ki.wVk == VK_CONTROL) {
                    CHECK(!lmbDown);
                    ctrlDown = (ev.input.ki.dwFlags & KEYEVENTF_KEYUP) == 0;
                }
                if (ev.input.type != INPUT_MOUSE) continue;
                const DWORD flags = ev.input.mi.dwFlags;
                if (flags & MOUSEEVENTF_MOVE) lastMoveMs = ev.timestampMs;
                if (flags & MOUSEEVENTF_LEFTDOWN) {
                    CHECK(ctrlDown && !lmbDown);
                    CHECK(lastMoveMs >= 0.0 && ev.timestampMs - lastMoveMs == (lastReleaseMs < 0.0 ? 67.0 : 37.0));
                    if (lastReleaseMs >= 0.0) CHECK(lastMoveMs - lastReleaseMs == 48.0);
                    lmbDown = true;
                }
                if ((flags & MOUSEEVENTF_LEFTUP) && lmbDown) {
                    CHECK(ctrlDown);
                    lmbDown = false;
                    lastReleaseMs = ev.timestampMs;
                }
            }
            CHECK(!ctrlDown && !lmbDown);
            for (auto& trace : phraseTraces) {
                traces[pi].push_back(trace);
                phraseTracesByProfile[pi][corpusIndex].push_back(std::move(trace));
            }

            const auto mNom = evaluateFullStreamTransitionRobustness(plan, profiles[pi], synNominal);
            const auto mDel = evaluateFullStreamTransitionRobustness(plan, profiles[pi], synDelayedState);
            const auto mPol = evaluateFullStreamTransitionRobustness(plan, profiles[pi], synPolledAsync);
            nominal[pi].unintendedConnectorCount += mNom.unintendedConnectorCount;
            nominal[pi].unintendedConnectorLengthPx += mNom.unintendedConnectorLengthPx;
            nominal[pi].maxOffPathPx = std::max(nominal[pi].maxOffPathPx, mNom.maxOffPathPx);
            nominal[pi].missingStarts += mNom.missingStarts;
            nominal[pi].missingEndpoints += mNom.missingEndpoints;
            delayed[pi].unintendedConnectorCount += mDel.unintendedConnectorCount;
            delayed[pi].unintendedConnectorLengthPx += mDel.unintendedConnectorLengthPx;
            delayed[pi].maxOffPathPx = std::max(delayed[pi].maxOffPathPx, mDel.maxOffPathPx);
            delayed[pi].missingStarts += mDel.missingStarts;
            delayed[pi].missingEndpoints += mDel.missingEndpoints;
            polled[pi].unintendedConnectorCount += mPol.unintendedConnectorCount;
            polled[pi].unintendedConnectorLengthPx += mPol.unintendedConnectorLengthPx;
            polled[pi].maxOffPathPx = std::max(polled[pi].maxOffPathPx, mPol.maxOffPathPx);
            polled[pi].missingStarts += mPol.missingStarts;
            polled[pi].missingEndpoints += mPol.missingEndpoints;
        }

        std::printf("\n");
    }
    for (size_t pi = 0; pi < profileCount; ++pi) {
        CHECK(nominal[pi].unintendedConnectorCount == 0);
        CHECK(nominal[pi].missingStarts == 0 && nominal[pi].missingEndpoints == 0);
        CHECK(delayed[pi].unintendedConnectorCount == 0);
        CHECK(delayed[pi].maxOffPathPx <= 1.5);
        CHECK(delayed[pi].missingStarts == 0 && delayed[pi].missingEndpoints == 0);
        CHECK(polled[pi].unintendedConnectorCount == 0);
        CHECK(polled[pi].missingStarts == 0 && polled[pi].missingEndpoints == 0);
    }
    std::printf("--- Full-stream synthetic connector audit (nominal / delayed / polled): profile | conn, maxDev, missing start/end ---\n");
    for (size_t pi = 0; pi < profileCount; ++pi) {
        std::printf("%-12s | %zu/%zu/%zu connectors, delay max %.2fpx, missing %zu/%zu\n",
                    profileNames[pi], nominal[pi].unintendedConnectorCount,
                    delayed[pi].unintendedConnectorCount, polled[pi].unintendedConnectorCount,
                    delayed[pi].maxOffPathPx, delayed[pi].missingStarts, delayed[pi].missingEndpoints);
    }

    std::printf("--- Vertex/endpoint residence and global 38 ms proxies (minimum ms; vertex coverage/worst px) ---\n");
    for (size_t corpusIndex = 0; corpusIndex < sizeof(corpus) / sizeof(corpus[0]); ++corpusIndex) {
        std::printf("%-18ls", corpus[corpusIndex]);
        for (size_t pi = 0; pi < profileCount; ++pi) {
            double cExact = 0, cNear = 0, eExact = 0, eNear = 0;
            double worst38 = 0, hit38 = 0, worst45 = 0;
            measureExactAndWorstGlyphMetrics(phraseTracesByProfile[pi][corpusIndex],
                                             cExact, cNear, eExact, eNear, worst38, hit38, worst45);
            std::printf(" | %s C %.0f/%.0f E %.0f/%.0f G38 %.1f%%/%.1f G45 %.1f",
                        profileNames[pi], cExact, cNear, eExact, eNear, hit38, worst38, worst45);
        }
        std::printf("\n");
    }

    const TestHypothesis hypotheses[] = {
        TestHypothesis::Elapsed46, TestHypothesis::Coalesce50,
        TestHypothesis::Global33, TestHypothesis::Global38, TestHypothesis::Global40,
        TestHypothesis::Stroke495, TestHypothesis::Displacement3
    };
    const char* hypothesisNames[] = {"Elapsed46", "Coalesce50", "Periodic33", "Periodic38", "Periodic40", "Stroke49.5", "Displace3px"};
    std::printf("--- Sampling hypotheses (each profile's intended traversal): model | start/corner/end %%, RMSE, worst tip/path px, midpoint misses, closures ---\n");
    for (size_t hi = 0; hi < sizeof(hypotheses) / sizeof(hypotheses[0]); ++hi) {
        std::printf("%-11s", hypothesisNames[hi]);
        for (size_t pi = 0; pi < profileCount; ++pi) {
            const auto m = evaluateHypothesis(traces[pi], hypotheses[hi], false, true);
            std::printf(" | %s %.1f/%.1f/%.1f RMSE %.2f worst %.1f/%.1f miss %zu close %zu/%zu",
                        profileNames[pi], m.start25Pct, m.corner25Pct, m.end25Pct,
                        m.rmsePx, m.worstTipPx, m.worstPathPx, m.segmentMisses, m.closureHits, m.closureTrials);
        }
        std::printf("\n");
    }
    std::printf("--- Per-input movement-triggered proxies: corner/end %%, worst path px, midpoint misses, closures, repeat RMSE spread px ---\n");
    for (size_t hi : {0U, 1U}) {
        std::printf("%s\n", hypothesisNames[hi]);
        for (size_t ci = 0; ci < sizeof(corpus) / sizeof(corpus[0]); ++ci) {
            std::printf("%-18ls", corpus[ci]);
            for (size_t pi = 0; pi < profileCount; ++pi) {
                const auto& phraseTraces = phraseTracesByProfile[pi][ci];
                const bool repeatedGlyph = corpus[ci][0] == corpus[ci][1] && phraseTraces.size() % 4 == 0;
                const auto m = evaluateHypothesis(phraseTraces, hypotheses[hi], false, true,
                                                  repeatedGlyph ? phraseTraces.size() / 4 : 0);
                std::printf(" | %s %.0f/%.0f w %.1f m %zu c %zu/%zu r %.2f", profileNames[pi],
                            m.corner25Pct, m.end25Pct, m.worstPathPx, m.segmentMisses,
                            m.closureHits, m.closureTrials, m.worstStrokeSpreadPx);
            }
            std::printf("\n");
        }
    }
}

void testFullAlphabetAndDigits1030() {
    const md::ScreenRect rect217{25, 838, 242, 1056};
    const md::TimingConfig pBal = md::makeTimingPreset(md::TimingProfile::SamplingMovementFast);
    const md::TimingConfig pGp  = md::makeTimingPreset(md::TimingProfile::SamplingGlyphPrecision);
    const SyntheticClientLagConfig synNominal{"Nominal", 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    const SyntheticClientLagConfig synDelayed{"Delayed", 24.0, 12.0, 4.0, 0.0, 8.0, 0.0};
    const SyntheticClientLagConfig synPolled{"Polled", 20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0};

    // 1. Programmatic full alphabet (A-Z) and digit (0-9) repeated-glyph sweep (6x per glyph).
    std::vector<wchar_t> chars;
    for (wchar_t c = L'A'; c <= L'Z'; ++c) chars.push_back(c);
    for (wchar_t c = L'0'; c <= L'9'; ++c) chars.push_back(c);

    for (const wchar_t ch : chars) {
        const std::wstring text(6, ch);
        const auto planBal = md::planDrawing(text, rect217, pBal.glyphSet);
        const auto planGp  = md::planDrawing(text, rect217, pGp.glyphSet);
        CHECK(!planBal.strokes.empty() && !planGp.strokes.empty());
        CHECK(planGp.strokes.size() == planBal.strokes.size());

        double gapGp = 1e9;
        const auto trBal = extractStrokeTraces(planBal, pBal, gapGp);
        const auto trGp  = extractStrokeTraces(planGp,  pGp,  gapGp);
        CHECK(trBal.size() == planBal.strokes.size() && trGp.size() == planGp.strokes.size());
        if (trGp.size() > 1) CHECK(gapGp >= 48.0);

        for (const auto& lag : {synNominal, synDelayed, synPolled}) {
            const auto fm = evaluateFullStreamTransitionRobustness(planGp, pGp, lag);
            CHECK(fm.unintendedConnectorCount == 0);
            CHECK(fm.missingStarts == 0 && fm.missingEndpoints == 0);
        }

        const auto e46Bal = evaluateHypothesis(trBal, TestHypothesis::Elapsed46, false, true, trBal.size() / 6);
        const auto c50Bal = evaluateHypothesis(trBal, TestHypothesis::Coalesce50, false, true, trBal.size() / 6);
        const auto e46Gp  = evaluateHypothesis(trGp,  TestHypothesis::Elapsed46, false, true, trGp.size() / 6);
        const auto c50Gp  = evaluateHypothesis(trGp,  TestHypothesis::Coalesce50, false, true, trGp.size() / 6);
        const auto d3Gp   = evaluateHypothesis(trGp,  TestHypothesis::Displacement3, false, true, trGp.size() / 6);

        // Zero missing starts/ends across every A-Z and 0-9 character under sampling models.
        CHECK(e46Gp.start25Pct == 100.0 && e46Gp.end25Pct == 100.0);
        CHECK(c50Gp.start25Pct == 100.0 && c50Gp.end25Pct == 100.0);
        CHECK(d3Gp.start25Pct == 100.0);

        // Priority defect & reference glyphs must achieve 100% endpoint registration under displacement sampling too.
        if (std::wstring_view(L"LUS59FEAGQ1BDR68IH02347").find(ch) != std::wstring_view::npos) {
            CHECK(d3Gp.end25Pct == 100.0);
        }
        // Section 5A/5B fidelity wins and preserves corner completeness on U/J/Z & tip accuracy on L/S/9/G.
        if (ch == L'U' || ch == L'J' || ch == L'Z') {
            CHECK(c50Gp.corner25Pct == 100.0 && c50Gp.corner25Pct >= c50Bal.corner25Pct);
        }
        if (ch == L'L' || ch == L'S' || ch == L'9') {
            CHECK(e46Gp.worstTipPx <= 1.0 && c50Gp.worstTipPx <= 1.0 && d3Gp.worstTipPx <= 1.0);
        }
        if (ch == L'G') {
            CHECK(e46Gp.worstTipPx <= 1.0 && d3Gp.worstTipPx <= 1.0 && c50Gp.worstTipPx <= 2.5);
        }
        if (ch == L'F' || ch == L'E' || ch == L'A') {
            // Short independent crossbars (stroke 1) must emit multi-sample interior traversal + ~3 px on-path retrace & return.
            for (size_t gi = 0; gi < 6; ++gi) {
                const auto& bar = trGp[gi * 2 + 1];
                CHECK(bar.intended.size() == 2);
                CHECK(bar.moves.size() >= 8);
                const auto& tip = bar.moves.back();
                const int endX = static_cast<int>(std::lround(bar.intended.back().x));
                const int endY = static_cast<int>(std::lround(bar.intended.back().y));
                CHECK(static_cast<int>(std::lround(tip.x)) == endX &&
                      static_cast<int>(std::lround(tip.y)) == endY);
                bool sawBacktrack = false;
                bool sawEndBeforeBacktrack = false;
                for (size_t mi = 1; mi + 1 < bar.moves.size(); ++mi) {
                    const int mx = static_cast<int>(std::lround(bar.moves[mi].x));
                    const int my = static_cast<int>(std::lround(bar.moves[mi].y));
                    if (mx == endX && my == endY) sawEndBeforeBacktrack = true;
                    if (sawEndBeforeBacktrack && mx <= endX - 2 && my == endY) sawBacktrack = true;
                }
                CHECK(sawEndBeforeBacktrack && sawBacktrack);
            }
        }
        if (ch == L'I' || ch == L'H' || ch == L'T') {
            // Preserve Balanced's fast long vertical stems with zero slowdown overhead.
            CHECK(md::estimateExecution(planGp, pGp).durationMs ==
                  md::estimateExecution(planBal, pBal).durationMs);
        }
    }

    // 2. Stroke direction test (5C): reversing L/U/S preserves clean endpoints and shifts asymmetry strictly to stroke endings.
    for (const wchar_t* s : {L"LLLLLL", L"UUUUUU", L"SSSSSS"}) {
        auto revPlan = md::planDrawing(s, rect217, pGp.glyphSet);
        double fwdGap = 1e9;
        const auto fwdTr = extractStrokeTraces(revPlan, pGp, fwdGap);
        for (auto& st : revPlan.strokes) std::reverse(st.begin(), st.end());
        double revGap = 1e9;
        const auto revTr = extractStrokeTraces(revPlan, pGp, revGap);
        const auto fwdE46 = evaluateHypothesis(fwdTr, TestHypothesis::Elapsed46, false, true, 1);
        const auto revE46 = evaluateHypothesis(revTr, TestHypothesis::Elapsed46, false, true, 1);
        const auto revC50 = evaluateHypothesis(revTr, TestHypothesis::Coalesce50, false, true, 1);
        CHECK(fwdGap >= 48.0 && revGap >= 48.0);
        CHECK(fwdE46.end25Pct == 100.0);
        CHECK(revE46.start25Pct == 100.0 && revE46.end25Pct == 100.0);
        CHECK(revC50.start25Pct == 100.0 && revC50.end25Pct == 100.0);
    }

    // 3. Production phrase benchmarks & timing bounds relative to Balanced.
    struct BenchCheck { const wchar_t* text; double maxOverheadMs; };
    for (const auto& b : {BenchCheck{L"STOP FEEDING MID", 160.0},
                          BenchCheck{L"I HAVE A BIG DICK", 140.0},
                          BenchCheck{L"UNDERSTAND", 100.0},
                          BenchCheck{L"BUY BKB", 20.0}}) {
        const auto planBal = md::planDrawing(b.text, rect217, pBal.glyphSet);
        const auto planGp  = md::planDrawing(b.text, rect217, pGp.glyphSet);
        const auto eBal = md::estimateExecution(planBal, pBal);
        const auto eGp  = md::estimateExecution(planGp, pGp);
        const double deltaMs = eGp.durationMs - eBal.durationMs;
        CHECK(deltaMs >= -25.0 && deltaMs <= b.maxOverheadMs);
        CHECK(eGp.expectedStraightPxPerSec >= 1850.0);
        for (const auto& lag : {synNominal, synDelayed, synPolled}) {
            const auto fm = evaluateFullStreamTransitionRobustness(planGp, pGp, lag);
            CHECK(fm.unintendedConnectorCount == 0 && fm.missingStarts == 0 && fm.missingEndpoints == 0);
        }
    }
}

void testScaleAwarePrecision1031() {
    const md::ScreenRect rect217{25, 838, 242, 1056}; // 1080p minimap (217x218)
    const md::ScreenRect rect145{10, 570, 155, 715};  // 720p compact minimap (145x145)
    const md::TimingConfig pBal = md::makeTimingPreset(md::TimingProfile::SamplingGlyphPrecision);
    const md::TimingConfig pSa  = md::makeTimingPreset(md::TimingProfile::SamplingScaleAwarePrecision);
    const md::TimingConfig pLeg1800 = md::makeTimingPreset(md::TimingProfile::SamplingMovementPrecision);
    const md::TimingConfig pLegOpt  = md::makeTimingPreset(md::TimingProfile::SamplingMovementOptimized);

    const SyntheticClientLagConfig synNominal{"Nominal", 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    const SyntheticClientLagConfig synDelayed{"Delayed", 24.0, 12.0, 4.0, 0.0, 8.0, 0.0};
    const SyntheticClientLagConfig synPolled{"Polled", 20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0};

    // 1. Layout bug fix (glyphSet propagated through measureUnits/wrapping/balancing/placement + Q tail bounds).
    {
        for (const wchar_t* nonQ : {L"STOP FEEDING MID", L"I HAVE A BIG DICK", L"UNDERSTAND", L"BUY BKB"}) {
            const auto plan19 = md::planDrawing(nonQ, rect217, md::GlyphSet::Targeted1019);
            const auto planGp = md::planDrawing(nonQ, rect217, md::GlyphSet::GlyphPrecision);
            CHECK(plan19.lines == planGp.lines);
            CHECK(std::abs(plan19.glyphWidthScalePx - planGp.glyphWidthScalePx) < 1e-6);
            CHECK(std::abs(plan19.glyphHeightPx - planGp.glyphHeightPx) < 1e-6);
        }

        // Verify exact 1.0.30 GlyphPrecision benchmark durations are preserved on promoted Balanced.
        struct RefBench { const wchar_t* text; double exactMs; };
        for (const auto& rb : {RefBench{L"STOP FEEDING MID", 6432.0},
                               RefBench{L"I HAVE A BIG DICK", 5958.0},
                               RefBench{L"UNDERSTAND", 5027.0},
                               RefBench{L"BUY BKB", 3880.0},
                               RefBench{L"IIII", 892.0},
                               RefBench{L"HHHH", 2600.0},
                               RefBench{L"TTTT", 1716.0}}) {
            const auto plan = md::planDrawing(rb.text, rect217, pBal.glyphSet);
            const auto est = md::estimateExecution(plan, pBal);
            CHECK(std::abs(est.durationMs - rb.exactMs) < 1e-6);
        }

        // Verify Q width (0.75 vs 0.72), centering symmetry, and extended tail (1.08 y) stay unclipped in both profiles.
        const auto qPlan = md::planDrawing(L"QQQQ", rect217, md::GlyphSet::GlyphPrecision);
        const auto qLegacy = md::planDrawing(L"QQQQ", rect217, md::GlyphSet::Targeted1019);
        CHECK(qPlan.glyphWidthScalePx < qLegacy.glyphWidthScalePx); // 4*0.75+0.60=3.60 -> 52.0px vs buggy 3.48 -> 54.0px
        double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;
        for (const auto& s : qPlan.strokes) {
            for (const auto& p : s) {
                minX = std::min(minX, p.x);
                maxX = std::max(maxX, p.x);
                minY = std::min(minY, p.y);
                maxY = std::max(maxY, p.y);
                CHECK(p.x >= rect217.left + 1 && p.x <= rect217.right - 2);
                CHECK(p.y >= rect217.top + 1 && p.y <= rect217.bottom - 2);
            }
        }
        const double centerOffsetX = std::abs(((minX + maxX) * 0.5) - ((rect217.left + rect217.right) * 0.5));
        CHECK(centerOffsetX < 0.75);

        // Tight vertical rect with Q on the bottom line must keep extended 1.08 tail unclipped and slope intact.
        const md::ScreenRect tightRect{0, 0, 120, 44};
        const auto qTight = md::planDrawing(L"Q Q", tightRect, md::GlyphSet::GlyphPrecision);
        CHECK(qTight.strokes.size() >= 4);
        const auto& lastTail = qTight.strokes.back();
        CHECK(lastTail.size() == 2);
        CHECK(lastTail[1].y < tightRect.bottom - 2 - 0.1 || lastTail[1].y <= tightRect.bottom - 2.0 + 1e-6);
        CHECK((lastTail[1].y - lastTail[0].y) / std::max(0.1, lastTail[1].x - lastTail[0].x) >
              (qTight.glyphHeightPx / std::max(1.0, qTight.glyphWidthScalePx)) * 1.05);
        for (const auto& s : qTight.strokes) {
            for (const auto& p : s) {
                CHECK(p.x >= tightRect.left + 1 && p.x <= tightRect.right - 2);
                CHECK(p.y >= tightRect.top + 1 && p.y <= tightRect.bottom - 2);
            }
        }
        // Check LS59L S59 UFEAGQ Q layout fits cleanly in both profiles.
        const auto lsPlanBal = md::planDrawing(L"LS59L S59 UFEAGQ", rect217, pBal.glyphSet);
        const auto lsPlanSa  = md::planDrawing(L"LS59L S59 UFEAGQ", rect217, pSa.glyphSet);
        CHECK(lsPlanBal.lines == lsPlanSa.lines &&
              std::abs(lsPlanBal.glyphWidthScalePx - lsPlanSa.glyphWidthScalePx) < 1e-6);
    }

    // 2. Isolated 4C departure-accounting, 4A classification, and 4B envelope tests.
    {
        // 4C.1 Budget clamping + once-only transfer + rounded duplicate handling on 2->3 corner
        // (isolated from 4A/4B terminal-segment rules by ending with a long >34px leg that shares identical stepping).
        md::DrawingPlan corner;
        corner.targetRect = rect217;
        corner.strokes = {{{50.0, 50.4}, {52.0, 50.4}, {52.0, 62.9}, {90.0, 62.9}}};
        corner.totalInkPx = 52.5;
        auto legacy = pLeg1800;
        auto saTest = pSa;
        legacy.vertexPreSplitMs = saTest.vertexPreSplitMs = 0;
        legacy.endRetracePx = saTest.endRetracePx = 0.0;
        for (const bool roundedDuplicate : {false, true}) {
            if (roundedDuplicate) {
                corner.strokes = {{{52.51, 49.51}, {51.51, 50.51}, {60.35, 59.35}, {98.35, 59.35}}};
                corner.totalInkPx = std::hypot(1.0, 1.0) + std::hypot(8.84, 8.84) + 38.0;
                legacy.cornerStepPx = saTest.cornerStepPx = 1.0;
            }
            for (const int budget : {20, 23, 40}) {
                legacy.cornerBudgetMs = saTest.cornerBudgetMs = budget;
                const auto a = md::collectScheduledEventsForTest(corner, legacy, POINT{10, 10}, false);
                const auto b = md::collectScheduledEventsForTest(corner, saTest, POINT{10, 10}, false);
                const double expectedSavings = budget == 20 ? 8.0 : budget == 23 ? 5.0 : 0.0;
                bool sawDeparture = false;
                size_t comparedMoves = 0;
                for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
                    if (a[i].input.type == INPUT_MOUSE && (a[i].input.mi.dwFlags & MOUSEEVENTF_MOVE) &&
                        a[i].px > (roundedDuplicate ? 60 : 52)) {
                        break; // Stop before final leg where endpoint rules apply.
                    }
                    ++comparedMoves;
                    CHECK(a[i].input.type == b[i].input.type && a[i].px == b[i].px && a[i].py == b[i].py);
                    CHECK(a[i].timestampMs - b[i].timestampMs == (sawDeparture ? expectedSavings : 0.0));
                    if (a[i].py > (roundedDuplicate ? 51 : 50)) sawDeparture = true;
                }
                CHECK(sawDeparture && comparedMoves >= 6);
            }
        }
        // 4C.2 Consistent eligibility on terminal closure vs redundant interior seam:
        // On a sharp corner before a terminal segment (L-style), corner dwell + departure equals full corner budget (never lost).
        // On a bevel before a redundant interior seam (B-style overrun), no departure deduction occurs.
        md::DrawingPlan pStyleCorner;
        pStyleCorner.targetRect = rect217;
        pStyleCorner.strokes = {{{50.0, 50.0}, {80.0, 50.0}, {80.0, 74.0}, {50.0, 74.0}, {50.0, 62.0}}};
        pStyleCorner.glyphWidthScalePx = 45.0;
        pStyleCorner.glyphHeightPx = 65.0;
        for (const auto& cfg : {pBal, pSa}) {
            const auto evs = md::collectScheduledEventsForTest(pStyleCorner, cfg, POINT{10, 10}, false);
            CHECK(!evs.empty());
        }
        auto cornerRefEst = md::estimateExecution(pStyleCorner, pLegOpt);
        auto cornerSaEst  = md::estimateExecution(pStyleCorner, pSa);
        CHECK(cornerSaEst.durationMs >= cornerRefEst.durationMs - 1e-6);

        // 4A Classification: compact full-height 22 px vertical stem stays fast (not misclassified as short crossbar).
        md::DrawingPlan compactStem;
        compactStem.targetRect = rect217;
        compactStem.strokes = {{{100.0, 100.0}, {100.0, 122.0}}};
        compactStem.totalInkPx = 22.0;
        compactStem.glyphWidthScalePx = 15.0;
        compactStem.glyphHeightPx = 22.0;
        const auto stemBal = md::estimateExecution(compactStem, pBal);
        const auto stemSa  = md::estimateExecution(compactStem, pSa);
        // Balanced misclassified 22px full stem as isShortCrossbar (4.2/6ms + 3px retrace); ScaleAware recognizes full-height vertical stem!
        CHECK(stemSa.durationMs < stemBal.durationMs);

        // 4B Envelope ordering: 19.5 px corner-to-corner segment keeps unshrunk protection and avoids 12px/6ms cruise in ScaleAware
        // (19.5 > Balanced's minPrecisionSegPx=18.0 and > Balanced's pre-expansion shortCeilingPx=15.9, while 4.0+5.5=9.5 leaves 10.0 < 10.8).
        md::DrawingPlan envSeg;
        envSeg.targetRect = rect217;
        envSeg.strokes = {{{80.0, 80.0}, {80.0, 110.0}, {99.5, 110.0}, {99.5, 140.0}}};
        envSeg.totalInkPx = 79.5;
        envSeg.glyphWidthScalePx = 27.0;
        envSeg.glyphHeightPx = 30.0;
        const auto eEnvBal = md::estimateExecution(envSeg, pBal);
        const auto eEnvSa  = md::estimateExecution(envSeg, pSa);
        CHECK(eEnvSa.cruiseInkPx < eEnvBal.cruiseInkPx);
    }

    // 3. Scale-aware corpus: 6x Medium + 12x Compact A-Z / 0-9 + Priority phrases + 720p Compact minimap.
    auto checkCorpusBatch = [&](const char* label, const std::vector<std::wstring>& texts,
                                const md::ScreenRect& rect, size_t repeatStridesZeroMeansWhole,
                                bool requireStrict100End) {
        double sumNormRmseBal = 0.0, sumNormRmseSa = 0.0;
        double worstNormPathBal = 0.0, worstNormPathSa = 0.0;
        size_t totalMissBal = 0, totalMissSa = 0;
        double cornerSumBal = 0.0, cornerSumSa = 0.0, endSumBal = 0.0, endSumSa = 0.0;
        size_t cornerN = 0, endN = 0;
        double sumDurBal = 0.0, sumDurSa = 0.0;
        size_t connBal = 0, connSa = 0;

        std::printf("\n=== %s ===\n", label);
        std::printf("%-24s | %-11s | %-34s | %-34s\n",
                    "Input", "Glyph WxH", "Balanced (ms, normRMSE, w/H, C/E, m)", "ScaleAware (ms, normRMSE, w/H, C/E, m)");
        for (const auto& t : texts) {
            const auto planBal = md::planDrawing(t, rect, pBal.glyphSet);
            const auto planSa  = md::planDrawing(t, rect, pSa.glyphSet);
            const auto eBal = md::estimateExecution(planBal, pBal);
            const auto eSa  = md::estimateExecution(planSa, pSa);
            sumDurBal += eBal.durationMs;
            sumDurSa += eSa.durationMs;

            double gap = 1e9;
            const auto trBal = extractStrokeTraces(planBal, pBal, gap);
            const auto trSa  = extractStrokeTraces(planSa, pSa, gap);
            if (trSa.size() > 1) CHECK(gap >= 48.0);

            for (const auto& lag : {synNominal, synDelayed, synPolled}) {
                const auto fmB = evaluateFullStreamTransitionRobustness(planBal, pBal, lag);
                const auto fmS = evaluateFullStreamTransitionRobustness(planSa, pSa, lag);
                connBal += fmB.unintendedConnectorCount + fmB.missingStarts + fmB.missingEndpoints;
                connSa  += fmS.unintendedConnectorCount + fmS.missingStarts + fmS.missingEndpoints;
                CHECK(fmS.unintendedConnectorCount == 0);
                CHECK(fmS.missingStarts == 0 && fmS.missingEndpoints == 0);
            }

            // Evaluate average over Coalesce50 & Displacement3 & Elapsed46 movement models
            const auto c50B = evaluateHypothesis(trBal, TestHypothesis::Coalesce50, false, true, repeatStridesZeroMeansWhole);
            const auto c50S = evaluateHypothesis(trSa,  TestHypothesis::Coalesce50, false, true, repeatStridesZeroMeansWhole);
            const auto e46B = evaluateHypothesis(trBal, TestHypothesis::Elapsed46,  false, true, repeatStridesZeroMeansWhole);
            const auto e46S = evaluateHypothesis(trSa,  TestHypothesis::Elapsed46,  false, true, repeatStridesZeroMeansWhole);
            const auto d3B  = evaluateHypothesis(trBal, TestHypothesis::Displacement3, false, true, repeatStridesZeroMeansWhole);
            const auto d3S  = evaluateHypothesis(trSa,  TestHypothesis::Displacement3, false, true, repeatStridesZeroMeansWhole);

            const double invH = 1.0 / std::max(1.0, planSa.glyphHeightPx);
            const double normRmseB = ((c50B.rmsePx + e46B.rmsePx + d3B.rmsePx) / 3.0) * invH;
            const double normRmseS = ((c50S.rmsePx + e46S.rmsePx + d3S.rmsePx) / 3.0) * invH;
            const double normWorstB = std::max({c50B.worstPathPx, e46B.worstPathPx, d3B.worstPathPx}) * invH;
            const double normWorstS = std::max({c50S.worstPathPx, e46S.worstPathPx, d3S.worstPathPx}) * invH;
            const size_t missB = c50B.segmentMisses + e46B.segmentMisses + d3B.segmentMisses;
            const size_t missS = c50S.segmentMisses + e46S.segmentMisses + d3S.segmentMisses;
            const double cPctB = std::min({c50B.corner25Pct, e46B.corner25Pct, d3B.corner25Pct});
            const double cPctS = std::min({c50S.corner25Pct, e46S.corner25Pct, d3S.corner25Pct});
            const double ePctB = std::min({c50B.end25Pct, e46B.end25Pct, d3B.end25Pct});
            const double ePctS = std::min({c50S.end25Pct, e46S.end25Pct, d3S.end25Pct});

            sumNormRmseBal += normRmseB;
            sumNormRmseSa += normRmseS;
            worstNormPathBal = std::max(worstNormPathBal, normWorstB);
            worstNormPathSa  = std::max(worstNormPathSa,  normWorstS);
            totalMissBal += missB;
            totalMissSa  += missS;
            cornerSumBal += cPctB; cornerSumSa += cPctS; ++cornerN;
            endSumBal    += ePctB; endSumSa    += ePctS; ++endN;

            CHECK(e46S.start25Pct == 100.0 && c50S.start25Pct == 100.0 && d3S.start25Pct == 100.0);
            if (requireStrict100End) {
                CHECK(e46S.end25Pct == 100.0);
                CHECK(c50S.end25Pct == 100.0);
            } else {
                // Multi-line compact grids introduce fractional .51 coordinate rounding against 2.0px non-return retraces;
                // verify ScaleAware stays within tight bounds and never degrades significantly vs Balanced.
                CHECK(e46S.end25Pct >= 80.0 && c50S.end25Pct >= 75.0);
                CHECK(e46S.end25Pct >= e46B.end25Pct - 5.0 && c50S.end25Pct >= c50B.end25Pct - 8.0);
                CHECK(e46S.worstTipPx <= 2.8 && c50S.worstTipPx <= 2.8);
            }

            std::printf("%-24ls | %4.1fx%4.1f   | %4.0fms %.4f %.3f %.0f/%.0f m%zu      | %4.0fms %.4f %.3f %.0f/%.0f m%zu\n",
                        t.c_str(), planSa.glyphWidthScalePx, planSa.glyphHeightPx,
                        eBal.durationMs, normRmseB, normWorstB, cPctB, ePctB, missB,
                        eSa.durationMs, normRmseS, normWorstS, cPctS, ePctS, missS);
        }
        const double invN = 1.0 / std::max<size_t>(1, texts.size());
        std::printf("SUMMARY %-16s | Bal: %.0fms avgNormRMSE %.4f maxNormW %.3f C/E %.1f/%.1f%% miss %zu conn %zu | SA: %.0fms (%+.1f%%) avgNormRMSE %.4f maxNormW %.3f C/E %.1f/%.1f%% miss %zu conn %zu\n",
                    label, sumDurBal, sumNormRmseBal * invN, worstNormPathBal, cornerSumBal / cornerN, endSumBal / endN, totalMissBal, connBal,
                    sumDurSa, ((sumDurSa - sumDurBal) / std::max(1.0, sumDurBal)) * 100.0,
                    sumNormRmseSa * invN, worstNormPathSa, cornerSumSa / cornerN, endSumSa / endN, totalMissSa, connSa);
    };

    // Priority corpus at 1080p (217x218) + Compact 720p (145x145)
    checkCorpusBatch("Priority 1080p (217x218)",
                     {L"LLLLLLLL", L"UUUUUUUU", L"SSSSSSSS", L"55555555", L"99999999",
                      L"LS59L S59 UFEAGQ", L"STOP FEEDING MID", L"I HAVE A BIG DICK",
                      L"UNDERSTAND", L"BUY BKB"},
                     rect217, 0, false);

    checkCorpusBatch("Priority Compact 720p (145x145)",
                     {L"LLLLLLLL", L"UUUUUUUU", L"SSSSSSSS", L"55555555", L"99999999",
                      L"LS59L S59 UFEAGQ", L"STOP FEEDING MID"},
                     rect145, 0, false);

    // Medium (~6x) and Compact (~12x dense) full A-Z + 0-9 sweeps.
    // Note: on 217x218, an unbroken 12-char word triggers expandWordsForReadability split into 6+6;
    // grouping 12 chars as "XXXX XXXX XXXX" on compact 145x145 or 6x vs 12x spaced words checks both scales cleanly.
    std::vector<std::wstring> medCorpus, compact1080Corpus, compact720Corpus;
    for (wchar_t c = L'A'; c <= L'Z'; ++c) {
        medCorpus.push_back(std::wstring(6, c));
        const std::wstring w4(4, c);
        compact1080Corpus.push_back(w4 + L" " + w4 + L" " + w4 + L" " + w4 + L" " + w4 + L" " + w4);
        compact720Corpus.push_back(w4 + L" " + w4 + L" " + w4);
    }
    for (wchar_t c = L'0'; c <= L'9'; ++c) {
        medCorpus.push_back(std::wstring(6, c));
        const std::wstring w4(4, c);
        compact1080Corpus.push_back(w4 + L" " + w4 + L" " + w4 + L" " + w4 + L" " + w4 + L" " + w4);
        compact720Corpus.push_back(w4 + L" " + w4 + L" " + w4);
    }
    checkCorpusBatch("Medium A-Z 0-9 (6x, 217x218)", medCorpus, rect217, 0, true);
    checkCorpusBatch("Compact A-Z 0-9 (24c, 217x218)", compact1080Corpus, rect217, 0, false);
    checkCorpusBatch("Compact A-Z 0-9 (12c, 145x145)", compact720Corpus, rect145, 0, false);
}

void testPrecisionEfficiency1032() {
    const md::ScreenRect rect217{25, 838, 242, 1056}; // 1080p minimap (217x218)
    const md::ScreenRect rect145{10, 570, 155, 715};  // 720p compact minimap (145x145)
    const md::TimingConfig pBal = md::makeTimingPreset(md::TimingProfile::SamplingGlyphPrecision);
    const md::TimingConfig pSa  = md::makeTimingPreset(md::TimingProfile::SamplingScaleAwarePrecision);
    const md::TimingConfig pPe  = md::makeTimingPreset(md::TimingProfile::SamplingPrecisionEfficiency);

    const SyntheticClientLagConfig synNominal{"Nominal", 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    const SyntheticClientLagConfig synDelayed{"Delayed", 24.0, 12.0, 4.0, 0.0, 8.0, 0.0};
    const SyntheticClientLagConfig synPolled{"Polled", 20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0};

    // 1. Preserve 1.0.31 Balanced and Original 1.0.31 Scale-Aware exact behaviors.
    const std::vector<std::wstring> corePhrases = {
        L"LS59LS59 UFEAGQ",
        L"SSSSSSSSS 999999999",
        L"LLLLLLLL UUUUUUUU",
        L"STOP FEEDING MID",
        L"I HAVE A BIG DICK",
        L"UNDERSTAND",
        L"BUY BKB"
    };
    const std::vector<std::wstring> diagChars = {
        L"AAAA", L"KKKK", L"QQQQ", L"RRRR", L"XXXX", L"YYYY",
        L"AAAA KKKK QQQQ RRRR XXXX YYYY"
    };

    struct AggregateRow {
        double durMs = 0.0, moveMs = 0.0, dwellMs = 0.0, cruiseMs = 0.0;
        size_t moveEvs = 0;
        double covSum = 0.0, missLenSum = 0.0, normErrSum = 0.0, cornerSum = 0.0, endSum = 0.0;
        size_t segMisses = 0, count = 0;
        size_t bLt15 = 0, b15_25 = 0, b25_50 = 0, b50_90 = 0, b90_125 = 0;
        double msLt15 = 0.0, ms15_25 = 0.0, ms25_50 = 0.0, ms50_90 = 0.0, ms90_125 = 0.0;
    };

    auto evalConfig = [&](const std::wstring& text, const md::ScreenRect& rect,
                          const md::TimingConfig& cfg, AggregateRow& agg,
                          bool verifyNoConnectors) {
        const auto plan = md::planDrawing(text, rect, cfg.glyphSet);
        const auto est = md::estimateExecution(plan, cfg);
        agg.durMs += est.durationMs;
        agg.moveMs += est.moveDurationMs;
        agg.dwellMs += est.dwellDurationMs;
        agg.cruiseMs += est.cruiseDurationMs;
        agg.moveEvs += est.moveEvents;

        double gap = 1e9;
        const auto traces = extractStrokeTraces(plan, cfg, gap);
        if (traces.size() > 1) CHECK(gap >= 48.0);
        if (verifyNoConnectors) {
            for (const auto& lag : {synNominal, synDelayed, synPolled}) {
                const auto fm = evaluateFullStreamTransitionRobustness(plan, cfg, lag);
                CHECK(fm.unintendedConnectorCount == 0);
                CHECK(fm.missingStarts == 0 && fm.missingEndpoints == 0);
            }
        }

        // Audit intra-stroke move step distances & wait intervals
        const auto evs = md::collectScheduledEventsForTest(plan, cfg, POINT{0, 0}, false);
        bool down = false;
        int lx = 0, ly = 0;
        for (size_t i = 0; i < evs.size(); ++i) {
            const auto& ev = evs[i];
            if (ev.input.type != INPUT_MOUSE) continue;
            const DWORD fl = ev.input.mi.dwFlags;
            if (fl & MOUSEEVENTF_MOVE) {
                if (down) {
                    const double hop = std::hypot(static_cast<double>(ev.px - lx), static_cast<double>(ev.py - ly));
                    double dt = 0.0;
                    if (i + 1 < evs.size()) dt = std::max(0.0, evs[i + 1].timestampMs - ev.timestampMs);
                    if (hop < 1.5) { ++agg.bLt15; agg.msLt15 += dt; }
                    else if (hop < 2.5) { ++agg.b15_25; agg.ms15_25 += dt; }
                    else if (hop < 5.0) { ++agg.b25_50; agg.ms25_50 += dt; }
                    else if (hop < 9.0) { ++agg.b50_90; agg.ms50_90 += dt; }
                    else { ++agg.b90_125; agg.ms90_125 += dt; }
                }
                lx = ev.px;
                ly = ev.py;
            }
            if (fl & MOUSEEVENTF_LEFTDOWN) down = true;
            if (fl & MOUSEEVENTF_LEFTUP) down = false;
        }

        const auto c50 = evaluateHypothesis(traces, TestHypothesis::Coalesce50, false, true, 0, plan.glyphHeightPx);
        const auto e46 = evaluateHypothesis(traces, TestHypothesis::Elapsed46, false, true, 0, plan.glyphHeightPx);
        const auto d3  = evaluateHypothesis(traces, TestHypothesis::Displacement3, false, true, 0, plan.glyphHeightPx);
        agg.covSum += (c50.segmentCoveragePct + e46.segmentCoveragePct + d3.segmentCoveragePct) / 3.0;
        agg.missLenSum += (c50.missingLengthPct + e46.missingLengthPct + d3.missingLengthPct) / 3.0;
        agg.normErrSum += (c50.normGeoError + e46.normGeoError + d3.normGeoError) / 3.0;
        agg.cornerSum += std::min({c50.corner25Pct, e46.corner25Pct, d3.corner25Pct});
        agg.endSum += std::min({c50.end25Pct, e46.end25Pct, d3.end25Pct});
        agg.segMisses += c50.segmentMisses + e46.segmentMisses + d3.segmentMisses;
        agg.count += 1;

        return std::tuple<double, double, double, double, double, double, size_t>{
            est.durationMs,
            (c50.segmentCoveragePct + e46.segmentCoveragePct + d3.segmentCoveragePct) / 3.0,
            (c50.missingLengthPct + e46.missingLengthPct + d3.missingLengthPct) / 3.0,
            (c50.normGeoError + e46.normGeoError + d3.normGeoError) / 3.0,
            std::min({c50.corner25Pct, e46.corner25Pct, d3.corner25Pct}),
            std::min({c50.end25Pct, e46.end25Pct, d3.end25Pct}),
            c50.segmentMisses + e46.segmentMisses + d3.segmentMisses
        };
    };

    std::printf("\n=== 1.0.32 Precision Efficiency Audit (217x218 & 145x145) ===\n");
    std::printf("%-22s | %-28s | %-28s | %-28s\n",
                "Input", "Balanced (ms cov missL err)", "ScaleAware (ms cov missL err)", "PrecEff (ms cov missL err)");

    auto runBatch = [&](const char* title, const std::vector<std::wstring>& texts, const md::ScreenRect& rect) {
        AggregateRow aBal, aSa, aPe;
        std::printf("--- %s ---\n", title);
        for (const auto& t : texts) {
            const auto rB = evalConfig(t, rect, pBal, aBal, true);
            const auto rS = evalConfig(t, rect, pSa, aSa, true);
            const auto rP = evalConfig(t, rect, pPe, aPe, true);
            CHECK(std::get<1>(rP) >= 95.0);
            std::printf("%-22ls | %4.0f %5.1f%% %4.2f%% %.4f | %4.0f %5.1f%% %4.2f%% %.4f | %4.0f %5.1f%% %4.2f%% %.4f\n",
                        t.c_str(),
                        std::get<0>(rB), std::get<1>(rB), std::get<2>(rB), std::get<3>(rB),
                        std::get<0>(rS), std::get<1>(rS), std::get<2>(rS), std::get<3>(rS),
                        std::get<0>(rP), std::get<1>(rP), std::get<2>(rP), std::get<3>(rP));
        }
        auto printBuckets = [&](const char* name, const AggregateRow& a) {
            std::printf("  %s: sumMs=%.0f (move=%.0f dwell=%.0f cruise=%.0f) evs=%zu cov=%.2f%% missL=%.2f%% err=%.4f C/E=%.1f/%.1f misses=%zu\n"
                        "    hops <1.5:%zu(%.0fms) 1.5-2.5:%zu(%.0fms) 2.5-5:%zu(%.0fms) 5-9:%zu(%.0fms) >=9:%zu(%.0fms)\n",
                        name, a.durMs, a.moveMs, a.dwellMs, a.cruiseMs, a.moveEvs,
                        a.covSum / a.count, a.missLenSum / a.count, a.normErrSum / a.count,
                        a.cornerSum / a.count, a.endSum / a.count, a.segMisses,
                        a.bLt15, a.msLt15, a.b15_25, a.ms15_25, a.b25_50, a.ms25_50,
                        a.b50_90, a.ms50_90, a.b90_125, a.ms90_125);
        };
        printBuckets("Balanced  ", aBal);
        printBuckets("ScaleAware", aSa);
        printBuckets("PrecEff   ", aPe);
    };

    runBatch("Core Live Phrases (217x218)", corePhrases, rect217);
    runBatch("Diagonals AKQRXY (217x218)", diagChars, rect217);
    runBatch("Diagonals Compact (145x145)", diagChars, rect145);
    {
        const std::vector<std::wstring> diagCompact24 = {
            L"AAAA AAAA AAAA AAAA AAAA AAAA",
            L"KKKK KKKK KKKK KKKK KKKK KKKK",
            L"QQQQ QQQQ QQQQ QQQQ QQQQ QQQQ",
            L"RRRR RRRR RRRR RRRR RRRR RRRR",
            L"XXXX XXXX XXXX XXXX XXXX XXXX",
            L"YYYY YYYY YYYY YYYY YYYY YYYY"
        };
        runBatch("Diagonals Compact 24c (217x218)", diagCompact24, rect217);
    }

    // Detailed intra-stroke hop/overhead audit on LS59LS59 UFEAGQ & STOP FEEDING MID
    for (const wchar_t* auditText : {L"LS59LS59 UFEAGQ", L"STOP FEEDING MID", L"I HAVE A BIG DICK"}) {
        const auto planPe = md::planDrawing(auditText, rect217, pPe.glyphSet);
        const auto planBal = md::planDrawing(auditText, rect217, pBal.glyphSet);
        const auto evsPe = md::collectScheduledEventsForTest(planPe, pPe, POINT{0, 0}, false);
        const auto evsBal = md::collectScheduledEventsForTest(planBal, pBal, POINT{0, 0}, false);
        auto inspectHops = [&](const char* tag, const std::vector<md::ScheduledInputEvent>& evs) {
            size_t moves = 0, le1px = 0, le15px = 0, eq0ms = 0, smallPairs = 0;
            double msLe1px = 0.0, msLe15px = 0.0;
            bool down = false;
            int lx = 0, ly = 0;
            double prevHop = 999.0;
            double prevDt = 0.0;
            for (size_t i = 0; i < evs.size(); ++i) {
                const auto& ev = evs[i];
                if (ev.input.type != INPUT_MOUSE) continue;
                const DWORD fl = ev.input.mi.dwFlags;
                if (fl & MOUSEEVENTF_MOVE) {
                    if (down) {
                        const double hop = std::hypot(static_cast<double>(ev.px - lx), static_cast<double>(ev.py - ly));
                        const double dt = (i + 1 < evs.size()) ? std::max(0.0, evs[i + 1].timestampMs - ev.timestampMs) : 0.0;
                        ++moves;
                        if (hop <= 1.05) { ++le1px; msLe1px += dt; }
                        else if (hop <= 1.55) { ++le15px; msLe15px += dt; }
                        if (dt < 0.5) ++eq0ms;
                        if (hop <= 2.3 && prevHop <= 2.3 && prevDt <= 11.0 && dt <= 11.0) ++smallPairs;
                        prevHop = hop;
                        prevDt = dt;
                    }
                    lx = ev.px; ly = ev.py;
                }
                if (fl & MOUSEEVENTF_LEFTDOWN) { down = true; prevHop = 999.0; prevDt = 0.0; }
                if (fl & MOUSEEVENTF_LEFTUP) down = false;
            }
            std::printf("  [Audit %ls] %s: inStrokeMoves=%zu <=1px:%zu(%.0fms) (1..1.5]:%zu(%.0fms) adj<=2.3pairs:%zu\n",
                        auditText, tag, moves, le1px, msLe1px, le15px, msLe15px, smallPairs);
        };
        inspectHops("Bal ", evsBal);
        inspectHops("Prec", evsPe);
    }

    // Quantify junction cosine classes + breakdown of <= 1.1px hops across Core Live Phrases
    {
        size_t jGe90 = 0, j65_90 = 0, jLt65 = 0, smallRetrace = 0, smallDwell = 0, smallMove = 0;
        double msSmallRetrace = 0.0, msSmallDwell = 0.0, msSmallMove = 0.0;
        for (const auto& t : corePhrases) {
            const auto pl = md::planDrawing(t, rect217, pPe.glyphSet);
            for (const auto& st : pl.strokes) {
                for (size_t vi = 1; vi + 1 < st.size(); ++vi) {
                    const double dx0 = st[vi].x - st[vi - 1].x, dy0 = st[vi].y - st[vi - 1].y;
                    const double dx1 = st[vi + 1].x - st[vi].x, dy1 = st[vi + 1].y - st[vi].y;
                    const double l0 = std::hypot(dx0, dy0), l1 = std::hypot(dx1, dy1);
                    if (l0 > 1e-6 && l1 > 1e-6) {
                        const double c = (dx0 * dx1 + dy0 * dy1) / (l0 * l1);
                        if (c >= 0.90) ++jGe90;
                        else if (c >= 0.65) ++j65_90;
                        else ++jLt65;
                    }
                }
            }
            const auto evs = md::collectScheduledEventsForTest(pl, pPe, POINT{0, 0}, false);
            bool down = false;
            int lx = 0, ly = 0;
            for (size_t i = 0; i < evs.size(); ++i) {
                const auto& ev = evs[i];
                if (ev.input.type != INPUT_MOUSE) continue;
                const DWORD fl = ev.input.mi.dwFlags;
                if (fl & MOUSEEVENTF_MOVE) {
                    if (down) {
                        const double hop = std::hypot(static_cast<double>(ev.px - lx), static_cast<double>(ev.py - ly));
                        const double dt = (i + 1 < evs.size()) ? std::max(0.0, evs[i + 1].timestampMs - ev.timestampMs) : 0.0;
                        const bool nextUp = (i + 2 < evs.size() && evs[i + 1].input.type == INPUT_MOUSE &&
                                             (evs[i + 2].input.mi.dwFlags & MOUSEEVENTF_LEFTUP));
                        if (hop <= 1.1) {
                            if (nextUp) { ++smallRetrace; msSmallRetrace += dt; }
                            else if (dt >= 15.0) { ++smallDwell; msSmallDwell += dt; }
                            else { ++smallMove; msSmallMove += dt; }
                        }
                    }
                    lx = ev.px; ly = ev.py;
                }
                if (fl & MOUSEEVENTF_LEFTDOWN) down = true;
                if (fl & MOUSEEVENTF_LEFTUP) down = false;
            }
        }
        std::printf("  [Core Junctions] cos>=0.90:%zu 0.65..0.90:%zu <0.65:%zu\n", jGe90, j65_90, jLt65);
        std::printf("  [Core <=1.1px hops] retrace:%zu(%.0fms) dwell/corner:%zu(%.0fms) interiorMove:%zu(%.0fms)\n",
                    smallRetrace, msSmallRetrace, smallDwell, msSmallDwell, smallMove, msSmallMove);
        CHECK(jGe90 == 0);
        CHECK(smallMove <= 15);
    }

    // Verify 3C multi-sample coverage reliably detects partial segment losses even when midpoint hits.
    {
        StrokeTrace synthetic;
        synthetic.tDown = 0.0;
        synthetic.tUp = 220.0;
        synthetic.intended = {{0.0, 0.0}, {40.0, 0.0}};
        // Hits start (0,0), midpoint (20,0), and end (40,0), while deflecting at 75% (30,4) > 2.5 px away.
        synthetic.moves = {
            {0.0, 0.0, 0.0},
            {55.0, 20.0, 0.0},
            {110.0, 30.0, 4.0},
            {165.0, 40.0, 0.0}
        };
        const auto mMiss = evaluateHypothesis({synthetic}, TestHypothesis::Coalesce50, false, true, 0, 40.0);
        CHECK(mMiss.segmentMisses == 0); // Midpoint hits exact (20,0)
        CHECK(mMiss.segSampleTrials == 3 && mMiss.segSampleHits == 2); // 25% & 50% hit, 75% misses
        CHECK(std::abs(mMiss.segmentCoveragePct - (200.0 / 3.0)) < 1e-6);
        CHECK(std::abs(mMiss.missingLengthPct - (100.0 / 3.0)) < 1e-6);
        CHECK(mMiss.normGeoError > 0.0);
    }

    // Verify unchanged 1.0.31 Balanced LS59LS59 UFEAGQ & core phrase plans/events.
    {
        const auto pLs = md::planDrawing(L"LS59LS59 UFEAGQ", rect217, pBal.glyphSet);
        const auto eLs = md::estimateExecution(pLs, pBal);
        CHECK(std::abs(eLs.durationMs - 6629.0) < 1e-6);
        const auto pQq = md::planDrawing(L"QQ", rect217, pPe.glyphSet);
        double gapQq = 1e9;
        const auto trQqPe = extractStrokeTraces(pQq, pPe, gapQq);
        const auto cQqPe = evaluateHypothesis(trQqPe, TestHypothesis::Coalesce50, false, true, 0, pQq.glyphHeightPx);
        CHECK(cQqPe.segmentCoveragePct == 100.0 && cQqPe.end25Pct == 100.0);
    }

    // Three-way corpus comparison: 1.0.31 Balanced vs Original 1.0.31 Scale-Aware vs 1.0.32 Precision Efficiency
    auto runThreeWayCorpus = [&](const char* title, const std::vector<std::wstring>& texts,
                                 const md::ScreenRect& rect, bool checkDurationGainVsSa) {
        AggregateRow aBal, aSa, aPe;
        for (const auto& t : texts) {
            const auto planBal = md::planDrawing(t, rect, pBal.glyphSet);
            const auto planSa  = md::planDrawing(t, rect, pSa.glyphSet);
            const auto planPe  = md::planDrawing(t, rect, pPe.glyphSet);
            CHECK(planBal.strokes.size() == planSa.strokes.size() && planBal.strokes.size() == planPe.strokes.size());
            evalConfig(t, rect, pBal, aBal, false);
            evalConfig(t, rect, pSa, aSa, false);
            evalConfig(t, rect, pPe, aPe, true);
        }
        const double covBal = aBal.covSum / aBal.count, covSa = aSa.covSum / aSa.count, covPe = aPe.covSum / aPe.count;
        const double missLBal = aBal.missLenSum / aBal.count, missLSa = aSa.missLenSum / aSa.count, missLPe = aPe.missLenSum / aPe.count;
        const double errBal = aBal.normErrSum / aBal.count, errSa = aSa.normErrSum / aSa.count, errPe = aPe.normErrSum / aPe.count;
        std::printf("THREE-WAY %-28s | Bal:%6.0fms cov=%.2f%% missL=%.2f%% err=%.4f | SA:%6.0fms cov=%.2f%% missL=%.2f%% err=%.4f | PE:%6.0fms (%+.1f%% vs SA) cov=%.2f%% missL=%.2f%% err=%.4f\n",
                    title,
                    aBal.durMs, covBal, missLBal, errBal,
                    aSa.durMs, covSa, missLSa, errSa,
                    aPe.durMs, 100.0 * (aPe.durMs - aSa.durMs) / std::max(1.0, aSa.durMs), covPe, missLPe, errPe);
        CHECK(covPe >= covSa - 0.05);
        CHECK(aPe.durMs <= aSa.durMs);
        if (checkDurationGainVsSa) {
            CHECK(aPe.durMs < aSa.durMs);
        }
        CHECK(aPe.endSum / aPe.count >= aSa.endSum / aSa.count - 0.1);
    };

    std::vector<std::wstring> medAZ09;
    std::vector<std::wstring> compact24AZ09;
    for (wchar_t ch = L'A'; ch <= L'Z'; ++ch) {
        medAZ09.push_back(std::wstring(6, ch));
        const std::wstring w4(4, ch);
        compact24AZ09.push_back(w4 + L" " + w4 + L" " + w4 + L" " + w4 + L" " + w4 + L" " + w4);
    }
    for (wchar_t ch = L'0'; ch <= L'9'; ++ch) {
        medAZ09.push_back(std::wstring(6, ch));
        const std::wstring w4(4, ch);
        compact24AZ09.push_back(w4 + L" " + w4 + L" " + w4 + L" " + w4 + L" " + w4 + L" " + w4);
    }
    runThreeWayCorpus("Core Live Phrases (217x218)", corePhrases, rect217, true);
    runThreeWayCorpus("Medium A-Z 0-9 (6x)", medAZ09, rect217, true);
    runThreeWayCorpus("Compact A-Z 0-9 (24c)", compact24AZ09, rect217, true);
}

void checkHoldCtrlSchedule(const md::DrawingPlan& plan, const md::TimingConfig& cfg, int subsequentSettleMs,
                           const std::vector<md::ScheduledInputEvent>& baseline,
                           const std::vector<md::ScheduledInputEvent>& events, bool checkFirstInkTime = false) {
    if (events.size() < 6) {
        CHECK(events.size() >= 6);
        return;
    }
    auto isMouse = [](const md::ScheduledInputEvent& ev, DWORD flag) {
        return ev.input.type == INPUT_MOUSE && (ev.input.mi.dwFlags & flag) != 0;
    };
    auto isCtrl = [](const md::ScheduledInputEvent& ev, bool up) {
        return ev.input.type == INPUT_KEYBOARD && ev.input.ki.wVk == VK_CONTROL &&
               ((ev.input.ki.dwFlags & KEYEVENTF_KEYUP) != 0) == up;
    };
    CHECK(isMouse(events[0], MOUSEEVENTF_LEFTUP) && isCtrl(events[1], true));
    CHECK(events[0].timestampMs == 0.0 && events[1].timestampMs == 0.0 && events[2].timestampMs == 0.0);
    CHECK(isMouse(events[2], MOUSEEVENTF_MOVE) && isCtrl(events[3], false));
    CHECK(events[3].timestampMs - events[2].timestampMs == 52.0);
    CHECK(isMouse(events[4], MOUSEEVENTF_LEFTDOWN));
    CHECK(events[4].timestampMs - events[3].timestampMs == 15.0);
    const auto& lastUp = events[events.size() - 2];
    CHECK(isMouse(lastUp, MOUSEEVENTF_LEFTUP) && isCtrl(events.back(), true));
    CHECK(events.back().timestampMs - lastUp.timestampMs == 12.0);

    size_t keyCount = 0, downs = 0, baseIndex = 0;
    double savedMs = 0.0;
    for (size_t i = 0; i < events.size(); ++i) {
        const auto& ev = events[i];
        if (ev.input.type == INPUT_KEYBOARD) {
            ++keyCount;
            continue;
        }
        if (isMouse(ev, MOUSEEVENTF_LEFTDOWN)) {
            if (downs > 0) {
                CHECK(i >= 2 && isMouse(events[i - 2], MOUSEEVENTF_LEFTUP) && isMouse(events[i - 1], MOUSEEVENTF_MOVE));
                if (i >= 2) {
                    CHECK(events[i - 1].timestampMs - events[i - 2].timestampMs == 48.0);
                    CHECK(ev.timestampMs - events[i - 1].timestampMs == subsequentSettleMs);
                }
                savedMs += 37 - subsequentSettleMs;
            }
            ++downs;
            if (checkFirstInkTime) {
                CHECK(i + 1 < events.size() && isMouse(events[i + 1], MOUSEEVENTF_MOVE) &&
                      events[i + 1].timestampMs - ev.timestampMs == 24.0);
            }
        }
        while (baseIndex < baseline.size() && baseline[baseIndex].input.type != INPUT_MOUSE) ++baseIndex;
        CHECK(baseIndex < baseline.size());
        if (baseIndex == baseline.size()) break;
        const auto& ref = baseline[baseIndex++];
        CHECK(ev.input.mi.dwFlags == ref.input.mi.dwFlags && ev.px == ref.px && ev.py == ref.py);
        CHECK(ev.timestampMs + savedMs == ref.timestampMs);
    }
    CHECK(downs == plan.strokes.size() && keyCount == 3);
    CHECK(std::none_of(baseline.begin() + baseIndex, baseline.end(), [&](const auto& ev) {
        return ev.input.type == INPUT_MOUSE;
    }));

    const auto cleanup = md::collectScheduledEventsForTest(plan, cfg, POINT{10, 10}, true);
    CHECK(cleanup.size() == events.size() + 3);
    if (cleanup.size() == events.size() + 3) {
        const auto* tail = cleanup.data() + events.size();
        CHECK(isMouse(tail[0], MOUSEEVENTF_LEFTUP) && isCtrl(tail[1], true));
        CHECK(isMouse(tail[2], MOUSEEVENTF_MOVE) && tail[2].px == 10 && tail[2].py == 10);
        CHECK(tail[0].input.mi.dwExtraInfo == md::selfInputExtraInfo());
        CHECK(tail[1].input.ki.dwExtraInfo == md::selfInputExtraInfo());
        CHECK(tail[2].input.mi.dwExtraInfo == md::selfInputExtraInfo());
        for (size_t i = 0; i < 3; ++i) CHECK(tail[i].timestampMs - lastUp.timestampMs == 26.0);
    }
}

void testActiveVertexDwell1034() {
    using Profile = md::TimingProfile;
    auto stable = md::makeTimingPreset(Profile::SamplingActiveVertex);
    auto fast = md::makeTimingPreset(Profile::SamplingActiveVertexFast);
    md::DrawingPlan plan;
    plan.targetRect = {0, 0, 120, 120};
    plan.strokes = {{{30.0, 30.0}, {55.0, 30.0}, {55.0, 55.0}}};
    plan.totalInkPx = 50.0;
    auto collect = [&](const md::TimingConfig& cfg) {
        return md::collectScheduledEventsForTest(plan, cfg, POINT{10, 10}, true);
    };
    auto isMoveToCorner = [](const md::ScheduledInputEvent& ev) {
        return ev.input.type == INPUT_MOUSE && (ev.input.mi.dwFlags & MOUSEEVENTF_MOVE) && ev.px == 55 && ev.py == 30;
    };
    for (const int extraBudget : {0, 12}) {
        stable.cornerBudgetMs = fast.cornerBudgetMs = 51 + extraBudget;
        auto off = stable;
        off.activeVertexProtection = false;
        const auto before = collect(off);
        auto after = collect(stable);
        auto reduced = collect(fast);
        const auto corner = std::find_if(after.begin(), after.end(), isMoveToCorner);
        const auto baseEst = md::estimateExecution(plan, off);
        const auto stableEst = md::estimateExecution(plan, stable);
        const auto fastEst = md::estimateExecution(plan, fast);
        CHECK(after.size() == before.size() + 2 && reduced.size() == after.size());
        CHECK(stableEst.moveEvents == baseEst.moveEvents + 2 && fastEst.moveEvents == stableEst.moveEvents);
        CHECK(after.end() - corner >= 4);
        if (after.end() - corner < 4 || reduced.size() != after.size()) continue;
        const auto& back = corner[1];
        const auto& returned = corner[2];
        CHECK(back.input.type == INPUT_MOUSE && (back.input.mi.dwFlags & MOUSEEVENTF_MOVE));
        CHECK(back.py == 30 && back.px >= 53 && back.px < 55);
        const double retraceMs = std::ceil((55 - back.px) * stable.cornerStepMs / stable.cornerStepPx);
        CHECK(isMoveToCorner(returned) && returned.timestampMs - back.timestampMs == retraceMs);
        const double preDwell = back.timestampMs - corner->timestampMs;
        const double postDwell = corner[3].timestampMs - returned.timestampMs;
        CHECK(preDwell >= retraceMs && postDwell >= 1.0 && preDwell + postDwell >= 16.0);
        const double savedMs = std::min({4.0, preDwell + postDwell - 16.0, postDwell - 1.0});
        CHECK(extraBudget == 0 ? (savedMs > 0.0 && savedMs < 4.0) : savedMs == 4.0);
        CHECK(stableEst.moveDurationMs == baseEst.moveDurationMs + retraceMs);
        CHECK(stableEst.dwellDurationMs == baseEst.dwellDurationMs - retraceMs);
        CHECK(fastEst.moveDurationMs == stableEst.moveDurationMs && fastEst.transitionDurationMs == stableEst.transitionDurationMs);
        CHECK(fastEst.dwellDurationMs + savedMs == stableEst.dwellDurationMs);
        CHECK(fastEst.durationMs + savedMs == stableEst.durationMs);
        const auto departure = reduced.begin() + (corner - after.begin()) + 3;
        const double reducedPostDwell = departure->timestampMs - (departure - 1)->timestampMs;
        CHECK(reducedPostDwell == postDwell - savedMs && reducedPostDwell >= 1.0 && preDwell + reducedPostDwell >= 16.0);
        for (auto it = departure; it != reduced.end(); ++it) it->timestampMs += savedMs;
        CHECK(scheduleFingerprint(reduced) == scheduleFingerprint(after));
        after.erase(corner + 1, corner + 3);
        CHECK(scheduleFingerprint(after) == scheduleFingerprint(before));
    }

    stable.cornerBudgetMs = fast.cornerBudgetMs = 16;
    auto off = stable;
    off.activeVertexProtection = false;
    CHECK(scheduleFingerprint(collect(fast)) == scheduleFingerprint(collect(off)));
    CHECK(scheduleFingerprint(collect(stable)) == scheduleFingerprint(collect(off)));
    stable.cornerBudgetMs = fast.cornerBudgetMs = 51;
    plan.strokes[0].back() = {80.0, 30.0};
    CHECK(scheduleFingerprint(collect(fast)) == scheduleFingerprint(collect(stable)));
}

void testTransitionSettling1034() {
    using Profile = md::TimingProfile;
    const md::ScreenRect rect{25, 838, 242, 1056};
    const auto plan = md::planDrawing(L"HI", rect, md::GlyphSet::GlyphPrecision);
    const auto collect = [&](const md::TimingConfig& cfg) {
        return md::collectScheduledEventsForTest(plan, cfg, POINT{10, 10}, false);
    };
    const auto historical = collect(md::makeTimingPreset(Profile::SamplingGlyphPrecision));
    checkHoldCtrlSchedule(plan, md::makeTimingPreset(Profile::SamplingHoldCtrlSafe), 37, historical,
                          collect(md::makeTimingPreset(Profile::SamplingHoldCtrlSafe)));
    checkHoldCtrlSchedule(plan, md::makeTimingPreset(Profile::SamplingHoldCtrlFast), 22, historical,
                          collect(md::makeTimingPreset(Profile::SamplingHoldCtrlFast)));
    const auto transition30 = md::makeTimingPreset(Profile::SamplingTransition30);
    checkHoldCtrlSchedule(plan, transition30, 30, collect(md::makeTimingPreset(Profile::SamplingActiveVertex)),
                          collect(transition30), true);
}

void testGlyphLod1034() {
    using Lod = md::GlyphLod;
    const auto glyphSet = md::GlyphSet::GlyphPrecision;
    const md::ScreenRect compactRect{0, 0, 64, 64};
    const md::ScreenRect large{0, 0, 218, 218};
    const auto base = md::planDrawing(L"BDX", compactRect, glyphSet);
    const auto compact = md::planDrawing(L"BDX", compactRect, glyphSet, Lod::Adaptive);
    auto pointEquals = [](md::Vec2 a, md::Vec2 b) { return a.x == b.x && a.y == b.y; };
    auto bounds = [](const md::Stroke& stroke) {
        auto [x0, x1] = std::minmax_element(stroke.begin(), stroke.end(), [](md::Vec2 a, md::Vec2 b) { return a.x < b.x; });
        auto [y0, y1] = std::minmax_element(stroke.begin(), stroke.end(), [](md::Vec2 a, md::Vec2 b) { return a.y < b.y; });
        return std::array{x0->x, x1->x, y0->y, y1->y};
    };
    CHECK(compact.lines == base.lines && compact.glyphHeightPx == base.glyphHeightPx &&
          compact.glyphWidthScalePx == base.glyphWidthScalePx && compact.strokes.size() == base.strokes.size());
    if (compact.strokes.size() < 2 || compact.strokes.size() != base.strokes.size()) return;
    CHECK(base.strokes[0].size() == 13 && compact.strokes[0].size() == 11);
    CHECK(base.strokes[1].size() == 8 && compact.strokes[1].size() == 7);
    for (size_t i = 0; i < compact.strokes.size(); ++i) {
        const auto& a = base.strokes[i];
        const auto& b = compact.strokes[i];
        CHECK(!a.empty() && !b.empty());
        if (a.empty() || b.empty()) continue;
        CHECK(bounds(a) == bounds(b));
        CHECK(pointEquals(a.front(), b.front()) && pointEquals(a.back(), b.back()));
        if (i >= 2) CHECK(std::equal(a.begin(), a.end(), b.begin(), b.end(), pointEquals));
    }

    const auto& bStroke = compact.strokes[0];
    const auto& dStroke = compact.strokes[1];
    if (bStroke.size() == 11 && dStroke.size() == 7) {
        CHECK(pointEquals(base.strokes[0][2], bStroke[2]));
        CHECK(pointEquals(bStroke[2], bStroke[bStroke.size() - 2]));
        CHECK(dStroke.front().x == dStroke[1].x && dStroke.back().x == dStroke[dStroke.size() - 2].x);
        CHECK(dStroke.front().x == dStroke.back().x && dStroke.front().y > dStroke.back().y);
    }

    const auto roomy = md::planDrawing(L"BDX", large, glyphSet, Lod::Adaptive);
    const auto roomyBase = md::planDrawing(L"BDX", large, glyphSet);
    CHECK(planFingerprint(roomy) == planFingerprint(roomyBase));
    const auto roomyDense = md::planDrawing(L"BBBB DDDD BBBB DDDD BBBB DDDD BBBB DDDD BBBB DDDD", large, glyphSet, Lod::Adaptive);
    CHECK(roomyDense.glyphHeightPx < roomy.glyphHeightPx);
    CHECK(!roomyDense.strokes.empty() && roomyDense.strokes.front().size() == 11);

    const auto stableCfg = md::makeTimingPreset(md::TimingProfile::SamplingActiveVertex);
    const auto forcedCfg = md::makeTimingPreset(md::TimingProfile::SamplingForcedLod);
    CHECK(planFingerprint(md::planDrawing(L"BDX", compactRect, glyphSet, forcedCfg.glyphLod)) == planFingerprint(compact));
    const auto roomyForced = md::planDrawing(L"BDX", large, glyphSet, forcedCfg.glyphLod);
    CHECK(roomyForced.glyphHeightPx > compact.glyphHeightPx);
    CHECK(roomyForced.lines == roomyBase.lines && roomyForced.glyphHeightPx == roomyBase.glyphHeightPx &&
          roomyForced.glyphWidthScalePx == roomyBase.glyphWidthScalePx && roomyForced.strokes.size() == roomyBase.strokes.size());
    CHECK(roomyForced.strokes.size() >= 2);
    if (roomyForced.strokes.size() == roomyBase.strokes.size() && roomyForced.strokes.size() >= 2) {
        CHECK(roomyForced.strokes[0].size() == 11 && roomyForced.strokes[1].size() == 7);
        for (size_t i = 0; i < roomyForced.strokes.size(); ++i) {
            const auto& original = roomyBase.strokes[i];
            const auto& forced = roomyForced.strokes[i];
            CHECK(!original.empty() && !forced.empty());
            if (original.empty() || forced.empty()) continue;
            CHECK(bounds(original) == bounds(forced));
            CHECK(pointEquals(original.front(), forced.front()) && pointEquals(original.back(), forced.back()));
            if (i >= 2) CHECK(std::equal(original.begin(), original.end(), forced.begin(), forced.end(), pointEquals));
        }
    }
    for (const auto& rect : {compactRect, large}) {
        const auto original = md::planDrawing(L"LS59 XQ", rect, glyphSet);
        const auto selected = md::planDrawing(L"LS59 XQ", rect, glyphSet, forcedCfg.glyphLod);
        CHECK(original.lines == selected.lines && planFingerprint(original) == planFingerprint(selected));
        CHECK(scheduleFingerprint(md::collectScheduledEventsForTest(original, stableCfg, POINT{10, 10}, true)) ==
              scheduleFingerprint(md::collectScheduledEventsForTest(selected, forcedCfg, POINT{10, 10}, true)));
    }
}

bool sameStrokeTiming(const StrokeTrace& reference, const StrokeTrace& actual) {
    return reference.tUp - reference.tDown == actual.tUp - actual.tDown &&
           std::equal(reference.moves.begin(), reference.moves.end(), actual.moves.begin(), actual.moves.end(),
                      [&](const auto& a, const auto& b) {
                          return a.x == b.x && a.y == b.y && a.tMs - reference.tDown == b.tMs - actual.tDown;
                      });
}

bool sameStrokeWindow1035(const StrokeTrace& a, size_t aStart, size_t aEnd,
                          const StrokeTrace& b, size_t bStart, size_t bEnd) {
    if (aStart >= aEnd || bStart >= bEnd) return false;
    return std::equal(a.moves.begin() + aStart, a.moves.begin() + aEnd,
                      b.moves.begin() + bStart, b.moves.begin() + bEnd,
                      [&](const auto& x, const auto& y) {
                          return x.x == y.x && x.y == y.y &&
                                 x.tMs - a.moves[aStart].tMs == y.tMs - b.moves[bStart].tMs;
                      });
}

std::vector<size_t> vertexArrivals1035(const StrokeTrace& trace) {
    std::vector<size_t> arrivals;
    auto it = trace.moves.begin();
    for (const auto& vertex : trace.intended) {
        it = std::find_if(it, trace.moves.end(), [&](const auto& p) {
            return p.x == std::lround(vertex.x) && p.y == std::lround(vertex.y);
        });
        if (it == trace.moves.end()) break;
        arrivals.push_back(static_cast<size_t>(it - trace.moves.begin()));
    }
    return arrivals;
}

bool checkPrecisionFootprint1035(const StrokeTrace& reference, const StrokeTrace& actual, bool closure) {
    const auto a = vertexArrivals1035(reference);
    const auto b = vertexArrivals1035(actual);
    CHECK(a.size() == reference.intended.size() && a.size() == b.size());
    if (a.size() != reference.intended.size() || a.size() != b.size()) return false;
    const auto terminal = a.size() - 1;
    CHECK(reference.moves.front().x == actual.moves.front().x && reference.moves.front().y == actual.moves.front().y);
    if (closure) {
        CHECK(terminal == 12);
        if (terminal != 12) return false;
        CHECK(sameStrokeWindow1035(reference, 0, a[1] + 1, actual, 0, b[1] + 1));
        CHECK(sameStrokeWindow1035(reference, a[2], a[11] + 1, actual, b[2], b[11] + 1));
        if (b.back() + 1 < actual.moves.size()) {
            CHECK(actual.moves.back().x == actual.moves[b.back()].x && actual.moves.back().y == actual.moves[b.back()].y);
            return true;
        }
        return false;
    }
    CHECK(sameStrokeWindow1035(reference, a.back(), reference.moves.size(), actual, b.back(), actual.moves.size()));
    CHECK(reference.tUp - reference.moves[a.back()].tMs == actual.tUp - actual.moves[b.back()].tMs);
    return false;
}

void checkStrokeTransitions1035(const std::vector<md::ScheduledInputEvent>& events, size_t strokeCount, int settleMs,
                                std::uint64_t baselineFingerprint) {
    auto isMouse = [](const auto& ev, DWORD flag) {
        return ev.input.type == INPUT_MOUSE && (ev.input.mi.dwFlags & flag) != 0;
    };
    auto isCtrl = [](const auto& ev, bool up) {
        return ev.input.type == INPUT_KEYBOARD && ev.input.ki.wVk == VK_CONTROL &&
               ((ev.input.ki.dwFlags & KEYEVENTF_KEYUP) != 0) == up;
    };
    size_t downs = 0;
    double previousUp = 0.0;
    for (size_t i = 0; i + 3 < events.size(); ++i) {
        const auto& ev = events[i];
        if (isMouse(ev, MOUSEEVENTF_LEFTUP)) {
            previousUp = ev.timestampMs;
            CHECK(isCtrl(events[i + 1], true));
            CHECK(events[i + 1].timestampMs - ev.timestampMs == (i == 0 ? 0.0 : 12.0));
        }
        if (isMouse(ev, MOUSEEVENTF_LEFTDOWN)) {
            CHECK(i >= 2);
            if (i < 2) return;
            CHECK(isMouse(events[i - 2], MOUSEEVENTF_MOVE) && isCtrl(events[i - 1], false));
            CHECK(events[i - 2].timestampMs - previousUp == (downs == 0 ? 0.0 : 48.0));
            CHECK(events[i - 1].timestampMs - events[i - 2].timestampMs == (downs == 0 ? 52.0 : 22.0));
            CHECK(ev.timestampMs - events[i - 1].timestampMs == 15.0);
            CHECK(isMouse(events[i + 1], MOUSEEVENTF_MOVE) && events[i + 1].timestampMs - ev.timestampMs >= settleMs);
            ++downs;
        }
    }
    CHECK(downs == strokeCount);
    if (settleMs == 24) return;
    auto normalized = events;
    downs = 0;
    for (auto& ev : normalized) {
        ev.timestampMs += (24 - settleMs) * static_cast<double>(downs);
        if (isMouse(ev, MOUSEEVENTF_LEFTDOWN)) ++downs;
    }
    CHECK(scheduleFingerprint(normalized) == baselineFingerprint);
}

void logExperimentModel1035(const md::DrawingPlan& plan, const std::vector<StrokeTrace>& traces,
                            TestHypothesis model, const char* modelName) {
    const auto m = evaluateHypothesis(traces, model, false, true, 0, plan.glyphHeightPx);
    double startPx = 0.0, endPx = 0.0, bJoinPx = 0.0, bClosurePx = 0.0, dBevelPx = 0.0;
    for (size_t i = 0; i < traces.size(); ++i) {
        const auto& trace = traces[i];
        auto pred = sampleHypothesis(trace, model);
        if (pred.empty()) continue;
        startPx = std::max(startPx, traceDist(pred.front(), trace.intended.front()));
        endPx = std::max(endPx, traceDist(pred.back(), trace.intended.back()));
        if (plan.strokeGlyphs[i] == 'B' && trace.intended.size() == 13) {
            bClosurePx = std::max(bClosurePx, traceDist(pred.back(), trace.intended.back()));
            const auto& join = trace.intended[1];
            const auto passed = std::find_if(pred.begin(), pred.end(), [&](md::Vec2 p) {
                return p.x >= (join.x + trace.intended[2].x) * 0.5;
            });
            if (passed != pred.end()) pred.erase(passed + 1, pred.end());
            bJoinPx = std::max(bJoinPx, tracePolyDist(join, pred));
        } else if (plan.strokeGlyphs[i] == 'D' && trace.intended.size() == 8) {
            for (size_t j : {2, 3, 4, 5}) dBevelPx = std::max(dBevelPx, tracePolyDist(trace.intended[j], pred));
        }
    }
    std::printf(" %s=%.4f/%.2f/%.2f/%.2f", modelName, m.normGeoError, m.segmentCoveragePct, startPx, endPx);
    if (std::find(plan.strokeGlyphs.begin(), plan.strokeGlyphs.end(), 'B') != plan.strokeGlyphs.end()) {
        std::printf("(B:%.2f/%.2fpx)", bJoinPx, bClosurePx);
    }
    if (std::find(plan.strokeGlyphs.begin(), plan.strokeGlyphs.end(), 'D') != plan.strokeGlyphs.end()) {
        std::printf("(D:%.2fpx)", dBevelPx);
    }
}

void testExperimentMatrix1035() {
    using Profile = md::TimingProfile;
    const md::ScreenRect rects[] = {{25, 838, 242, 1056}, {10, 570, 155, 715}};
    const struct {
        const wchar_t* text;
        struct { std::uint64_t schedule, plan; } archived[2];
    } cases[] = {
        {L"BBBBBB DDDD", {{0x274eaa58aca02cacULL, 0x529519c799ad34d8ULL}, {0x97e66bcc3354b848ULL, 0xcd51fe54ef12e008ULL}}},
        {L"BBBBBBBB DDDDDDDD", {{0x89ef39ea236d2f8eULL, 0x52dd24692da0fcfdULL}, {0xef125339263af8d9ULL, 0xfb0cf590d8d3c381ULL}}},
        {L"IIIIIIII", {{0xe230e0827684e4c1ULL, 0x6c05a70c1df3df1dULL}, {0x4026c514e2f638d0ULL, 0xb63a9d174438064dULL}}},
        {L"HHHHHHHH", {{0x1185af54069e2930ULL, 0x44ae6c845503f1fdULL}, {0x4d4fb02e55ffb4beULL, 0x134e39c48d2f2a40ULL}}},
        {L"UUUUUUUU", {{0x3639c6d887e93f50ULL, 0x42e1cc902fbf9859ULL}, {0xdba479b94bcb88a3ULL, 0xb276fa475281a624ULL}}},
        {L"EEEEEEEE FFFFFFFF", {{0x4b5ce8e7118c0dd9ULL, 0xc8738b5347ac66e1ULL}, {0xa3304325e94cb0e3ULL, 0x5677ed81704619e6ULL}}},
        {L"LS59LS59 UFEAGQ", {{0x74d781cb77479757ULL, 0xe5158f93357a9f4eULL}, {0xd1e71f1ddab3395dULL, 0x2453dd0f6140dad1ULL}}},
        {L"STOP FEEDING MID", {{0xfdd144c2f4dda86eULL, 0xa187c026018bde21ULL}, {0xf47ae3ad21b1a4fbULL, 0xddf574ff985bcd11ULL}}},
        {L"I HAVE A BIG DICK", {{0xebd6a6b36ab22426ULL, 0xa8cded333d5bf6e5ULL}, {0x64b3f134e58d5783ULL, 0x07c943b21d9d7093ULL}}},
        {L"UNDERSTAND", {{0xb64c8f75ce03cb49ULL, 0x1477a320679610d7ULL}, {0x22d5035628c6b55eULL, 0x401cf0b9c83610d2ULL}}},
        {L"BUY BKB", {{0xecd59c0762d7ce8cULL, 0x4877bbd26498639eULL}, {0x102fd38daec19041ULL, 0x96d4a2373ab8121dULL}}},
    };
    const struct { const char* name; md::TimingConfig cfg; } profiles[] = {
        {"Stable", md::makeTimingPreset(Profile::SamplingActiveVertexFast)},
        {"A", md::makeTimingPreset(Profile::SamplingClosurePrecision)},
        {"B", md::makeTimingPreset(Profile::SamplingBevelPrecision)},
        {"C", md::makeTimingPreset(Profile::SamplingFastStrokeStart1035)},
    };
    const SyntheticClientLagConfig delayedPress{"LeftDown22", 0.0, 0.0, 0.0, 22.0, 0.0, 0.0};
    const SyntheticClientLagConfig lags[] = {
        {"Nominal"}, delayedPress, {"Delayed24", 24.0, 12.0, 4.0, 0.0, 8.0, 0.0},
        {"Polled", 20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0},
    };
    const struct { const char* name; TestHypothesis model; } models[] = {
        {"Coalesce50", TestHypothesis::Coalesce50}, {"Elapsed46", TestHypothesis::Elapsed46},
        {"Displacement3", TestHypothesis::Displacement3},
    };
    const auto& baseCfg = profiles[0].cfg;
    CHECK(baseCfg.glyphSet == md::GlyphSet::GlyphPrecision && baseCfg.precisionExperiment == md::PrecisionExperiment::GlyphPrecision);
    CHECK(baseCfg.interpolationMode == 10 && baseCfg.cruiseStepPx == 12.0 && baseCfg.moveStepMs == 6);
    std::printf("\n=== 1.0.35 offline experiment matrix (27da75e Active Vertex Fast control; not live results) ===\n");
    std::printf("Sampler: normalized error/coverage%%/worst start px/worst end px (B: worst join/closure; D: worst bevel); "
                "~22 delays LEFTDOWN only before sampling; lag: connectors/missing starts/missing ends/max off-path px\n");
    bool changedClosure = false, changedBevelB = false, changedBevelD = false;
    for (size_t ri = 0; ri < 2; ++ri) {
        const auto& rect = rects[ri];
        std::array<double, 4> totals{};
        for (const auto& entry : cases) {
            const auto basePlan = md::planDrawing(entry.text, rect, baseCfg.glyphSet);
            const auto& archive = entry.archived[ri];
            const auto baseEst = md::estimateExecution(basePlan, baseCfg);
            double releaseGap = 0.0;
            const auto baseTraces = extractStrokeTraces(basePlan, baseCfg, releaseGap);
            for (size_t pi = 0; pi < totals.size(); ++pi) {
                const auto& [name, cfg] = profiles[pi];
                CHECK(cfg.closurePrecision == (pi == 1) && cfg.bevelPrecision == (pi == 2));
                CHECK(cfg.postPressSettleMs == (pi == 3 ? 18 : 24));
                CHECK(cfg.activeVertexProtection && cfg.reduceActiveVertexDwell && !cfg.holdCtrlThroughout);
                const auto plan = md::planDrawing(entry.text, rect, cfg.glyphSet, cfg.glyphLod);
                CHECK(planFingerprint(plan) == archive.plan && plan.strokeGlyphs == basePlan.strokeGlyphs);
                CHECK(plan.strokeGlyphs.size() == plan.strokes.size());
                if (plan.strokeGlyphs.size() != plan.strokes.size()) continue;
                const auto events = md::collectScheduledEventsForTest(plan, cfg, POINT{10, 10}, true);
                const auto est = md::estimateExecution(plan, cfg);
                const auto traces = extractStrokeTraces(plan, cfg, releaseGap);
                CHECK(traces.size() == plan.strokes.size() && traces.size() == baseTraces.size());
                if (traces.size() != plan.strokes.size() || traces.size() != baseTraces.size()) continue;
                const double savedMs = (24 - cfg.postPressSettleMs) * static_cast<double>(traces.size());
                CHECK(est.transitionDurationMs + savedMs == baseEst.transitionDurationMs);
                if (savedMs != 0.0) {
                    CHECK(est.durationMs + savedMs == baseEst.durationMs);
                    CHECK(est.moveDurationMs == baseEst.moveDurationMs && est.dwellDurationMs == baseEst.dwellDurationMs);
                }
                checkStrokeTransitions1035(events, traces.size(), cfg.postPressSettleMs, archive.schedule);
                size_t changedStrokes = 0, vertices = 0, closureReturns = 0;
                for (size_t i = 0; i < traces.size(); ++i) {
                    const auto& trace = traces[i];
                    const auto& reference = baseTraces[i];
                    const char glyph = plan.strokeGlyphs[i];
                    vertices += trace.intended.size();
                    for (const auto& move : trace.moves) {
                        CHECK(tracePolyDist({move.x, move.y}, trace.intended) <= std::sqrt(0.5) + 1e-6);
                    }
                    if (savedMs != 0.0 || sameStrokeTiming(reference, trace)) continue;
                    ++changedStrokes;
                    CHECK((cfg.closurePrecision && glyph == 'B') || (cfg.bevelPrecision && (glyph == 'B' || glyph == 'D')));
                    changedClosure |= cfg.closurePrecision && glyph == 'B';
                    changedBevelB |= cfg.bevelPrecision && glyph == 'B';
                    changedBevelD |= cfg.bevelPrecision && glyph == 'D';
                    closureReturns += checkPrecisionFootprint1035(reference, trace, cfg.closurePrecision);
                }
                if (savedMs == 0.0 && changedStrokes == 0) CHECK(scheduleFingerprint(events) == archive.schedule);
                if (savedMs != 0.0) changedStrokes = traces.size();
                totals[pi] += est.durationMs;
                std::printf("%dx%d %-21ls %-6s ms=%.3f (%+.3f vs Stable; move=%.3f dwell=%.3f trans=%.3f) events=%zu moves=%zu vertices=%zu strokes=%zu changed=%zu closureReturns=%zu",
                            rect.width(), rect.height(), entry.text, name, est.durationMs, est.durationMs - baseEst.durationMs,
                            est.moveDurationMs, est.dwellDurationMs, est.transitionDurationMs, est.inputEvents, est.moveEvents,
                            vertices, plan.strokes.size(), changedStrokes, closureReturns);
                auto delayed = traces;
                for (auto& trace : delayed) {
                    trace.tDown += delayedPress.leftDownDelayMs;
                    const auto after = std::upper_bound(trace.moves.begin(), trace.moves.end(), trace.tDown,
                                                       [](double t, const auto& move) { return t < move.tMs; });
                    trace.moves.erase(trace.moves.begin(), after - 1);
                    trace.moves.front().tMs = trace.tDown;
                }
                for (const auto& [modelName, model] : models) {
                    logExperimentModel1035(plan, traces, model, modelName);
                    std::printf(" ~22");
                    logExperimentModel1035(plan, delayed, model, modelName);
                }
                for (const auto& lag : lags) {
                    const auto m = evaluateFullStreamTransitionRobustness(plan, cfg, lag);
                    std::printf(" %s=%zu/%zu/%zu/%.2f", lag.name, m.unintendedConnectorCount, m.missingStarts,
                                m.missingEndpoints, m.maxOffPathPx);
                    if (&lag == &lags[0]) CHECK(m.unintendedConnectorCount == 0);
                }
                std::printf("\n");
            }
        }
        for (size_t pi = 0; pi < totals.size(); ++pi) {
            std::printf("%dx%d total %-6s %.3f ms (%+.3f vs Stable)\n", rect.width(), rect.height(),
                        profiles[pi].name, totals[pi], totals[pi] - totals[0]);
        }
    }
    CHECK(changedClosure && changedBevelB && changedBevelD);
}

void testStableClosurePromotionAndExperiments1036() {
    using Profile = md::TimingProfile;
    const md::ScreenRect rects[] = {{25, 838, 242, 1056}, {10, 570, 155, 715}};
    const wchar_t* phrases[] = {
        L"BDBDBDB",
        L"BBBBBB DDDD",
        L"BBBBBBBB DDDDDDDD",
        L"LLLLLLLL UUUUUUUU",
        L"SSSSSSSS 55559999",
        L"IIIIIIII HHHHHHHH",
        L"LS59LS59 UFEAGQ",
        L"STOP FEEDING MID",
        L"I HAVE A BIG DICK",
        L"UNDERSTAND",
        L"BUY BKB",
    };
    const struct { const char* name; md::TimingConfig cfg; } profiles[] = {
        {"Stable", md::makeTimingPreset(Profile::SamplingClosurePrecision)},
        {"A_Bev2", md::makeTimingPreset(Profile::SamplingBevelPrecisionV2)},
        {"B_Dir",  md::makeTimingPreset(Profile::SamplingStrokeDirection)},
        {"C_Fast", md::makeTimingPreset(Profile::SamplingFastStrokeStart)},
    };
    const md::TimingConfig oldStable1035 = md::makeTimingPreset(Profile::SamplingActiveVertexFast);
    const md::TimingConfig bev1_1035 = md::makeTimingPreset(Profile::SamplingBevelPrecision);

    // 1. Verify Stable exact configuration and transition invariants.
    for (size_t pi = 0; pi < 4; ++pi) {
        const auto& c = profiles[pi].cfg;
        CHECK(c.version == 45 && c.interpolationMode == 10);
        CHECK(c.cruiseStepPx == 12.0 && c.moveStepMs == 6);
        CHECK(c.glyphSet == md::GlyphSet::GlyphPrecision);
        CHECK(c.precisionExperiment == md::PrecisionExperiment::GlyphPrecision);
        CHECK(c.glyphLod == md::GlyphLod::Original && !c.holdCtrlThroughout);
        CHECK(!c.resolutionAdaptive && !c.costAwareLayout);
        CHECK(c.activeVertexProtection && c.reduceActiveVertexDwell && c.closurePrecision);
        CHECK(c.bevelPrecision == (pi == 1) && c.bevelPrecisionV2 == (pi == 1));
        CHECK(c.strokeDirectionOptimization == (pi == 2));
        CHECK(c.initialSettleMs == 52 && c.prePressSettleMs == 22 && c.ctrlSettleMs == 15);
        CHECK(c.postPressSettleMs == (pi == 3 ? 18 : 24));
        CHECK(c.releaseGapMs == 12 && c.postReleaseSettleMs == 36 && c.finalSettleMs == 14);
    }

    // Check known 1.0.35 Experiment A baseline durations on 217x218.
    const struct { const wchar_t* text; double ms; } expectedStable217[] = {
        {L"BBBBBB DDDD", 7076.0},
        {L"BBBBBBBB DDDDDDDD", 10404.0},
        {L"STOP FEEDING MID", 6396.0},
        {L"I HAVE A BIG DICK", 5968.0},
        {L"UNDERSTAND", 4997.0},
        {L"BUY BKB", 3965.0},
    };
    for (const auto& ex : expectedStable217) {
        const auto plan = md::planDrawing(ex.text, rects[0], profiles[0].cfg.glyphSet);
        CHECK(md::estimateExecution(plan, profiles[0].cfg).durationMs == ex.ms);
    }

    // 2. Verify all 7 Stroke Direction candidates (L, U, S, 5, 9, C, G) and explain deterministic selection of '9'.
    {
        const struct { char ch; const wchar_t* txt; } cands[] = {
            {'L', L"LLLLLLLL"}, {'U', L"UUUUUUUU"}, {'S', L"SSSSSSSS"},
            {'5', L"55555555"}, {'9', L"99999999"}, {'C', L"CCCCCCCC"}, {'G', L"GGGGGGGG"},
        };
        std::printf("\n=== 1.0.36 Stroke Direction Candidate Evaluation (ClosurePrecision baseline) ===\n");
        for (const auto& cand : cands) {
            for (const auto& rect : rects) {
                const auto fwd = md::planDrawing(cand.txt, rect, profiles[0].cfg.glyphSet);
                auto rev = fwd;
                for (auto& st : rev.strokes) std::reverse(st.begin(), st.end());
                const auto fe = md::estimateExecution(fwd, profiles[0].cfg);
                const auto re = md::estimateExecution(rev, profiles[0].cfg);
                double g1 = 0.0, g2 = 0.0;
                const auto fTr = extractStrokeTraces(fwd, profiles[0].cfg, g1);
                const auto rTr = extractStrokeTraces(rev, profiles[0].cfg, g2);
                const auto fC50 = evaluateHypothesis(fTr, TestHypothesis::Coalesce50, false, true, 0, fwd.glyphHeightPx);
                const auto rC50 = evaluateHypothesis(rTr, TestHypothesis::Coalesce50, false, true, 0, rev.glyphHeightPx);
                const auto fE46 = evaluateHypothesis(fTr, TestHypothesis::Elapsed46, false, true, 0, fwd.glyphHeightPx);
                const auto rE46 = evaluateHypothesis(rTr, TestHypothesis::Elapsed46, false, true, 0, rev.glyphHeightPx);
                std::printf("%c %dx%d H=%.1f | d=%.0fms (%+.0f) | C50 err %.4f->%.4f tip %.2f->%.2f | E46 Cr %.1f->%.1f%% tip %.2f->%.2f\n",
                            cand.ch, rect.width(), rect.height(), fwd.glyphHeightPx,
                            fe.durationMs, re.durationMs - fe.durationMs,
                            fC50.normGeoError, rC50.normGeoError, fC50.worstTipPx, rC50.worstTipPx,
                            fE46.corner25Pct, rE46.corner25Pct, fE46.worstTipPx, rE46.worstTipPx);
                if (cand.ch == 'U' || cand.ch == 'S' || cand.ch == 'C') {
                    CHECK(fe.durationMs == re.durationMs);
                } else if (cand.ch == '9') {
                    CHECK(re.durationMs < fe.durationMs);
                    CHECK(rC50.normGeoError < fC50.normGeoError && rE46.normGeoError < fE46.normGeoError);
                    CHECK(rC50.worstTipPx < 0.6 && rE46.worstTipPx < 0.6);
                }
            }
        }
    }

    // 3. Evaluate full matrix across all 4 profiles at 217x218 and 145x145.
    const SyntheticClientLagConfig delayedPress{"LeftDown22", 0.0, 0.0, 0.0, 22.0, 0.0, 0.0};
    const SyntheticClientLagConfig lags[] = {
        {"Nominal"}, delayedPress, {"Delayed24", 24.0, 12.0, 4.0, 0.0, 8.0, 0.0},
        {"Polled", 20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0},
    };
    const TestHypothesis models[] = {
        TestHypothesis::Coalesce50, TestHypothesis::Elapsed46, TestHypothesis::Displacement3
    };
    std::printf("\n=== 1.0.36 Offline Verification Matrix (Stable = ClosurePrecision; not live acceptance) ===\n");
    double worstDBevStab = 0.0, worstDBevV2 = 0.0, worstDBevV1 = 0.0;
    double worstBJoinStab = 0.0, worstBBowlStab = 0.0, worstBCrossStab = 0.0, worstBEndStab = 0.0;
    double worstBJoinBev2 = 0.0, worstBBowlBev2 = 0.0, worstBCrossBev2 = 0.0, worstBEndBev2 = 0.0;
    bool sawNineReversed = false;

    for (const auto& rect : rects) {
        std::array<double, 4> totals{};
        for (const wchar_t* text : phrases) {
            const auto stabPlan = md::planDrawing(text, rect, profiles[0].cfg.glyphSet, profiles[0].cfg.glyphLod, false);
            const auto stabEvents = md::collectScheduledEventsForTest(stabPlan, profiles[0].cfg, POINT{10, 10}, true);
            const auto stabEst = md::estimateExecution(stabPlan, profiles[0].cfg);
            const std::uint64_t stabPlanHash = planFingerprint(stabPlan);
            const std::uint64_t stabSchedHash = scheduleFingerprint(stabEvents);

            const bool hasB = std::wcschr(text, L'B') != nullptr;
            const bool hasD = std::wcschr(text, L'D') != nullptr;
            const bool has9 = std::wcschr(text, L'9') != nullptr;
            if (!hasB) {
                CHECK(scheduleFingerprint(md::collectScheduledEventsForTest(stabPlan, oldStable1035, POINT{10, 10}, true)) == stabSchedHash);
            }

            if (hasD) {
                double gV1 = 0.0;
                const auto trV1 = extractStrokeTraces(stabPlan, bev1_1035, gV1);
                for (const auto m : models) {
                    for (size_t i = 0; i < trV1.size(); ++i) {
                        if (stabPlan.strokeGlyphs[i] != 'D' || trV1[i].intended.size() != 8) continue;
                        const auto pred = sampleHypothesis(trV1[i], m);
                        for (size_t j : {2, 3, 4, 5}) worstDBevV1 = std::max(worstDBevV1, tracePolyDist(trV1[i].intended[j], pred));
                    }
                }
            }

            for (size_t pi = 0; pi < 4; ++pi) {
                const auto& [name, cfg] = profiles[pi];
                const auto plan = md::planDrawing(text, rect, cfg.glyphSet, cfg.glyphLod, cfg.strokeDirectionOptimization);
                const auto est = md::estimateExecution(plan, cfg);
                const auto events = md::collectScheduledEventsForTest(plan, cfg, POINT{10, 10}, true);
                double minGap = 1e9;
                const auto traces = extractStrokeTraces(plan, cfg, minGap);
                CHECK(plan.strokes.size() == stabPlan.strokes.size() && plan.lines == stabPlan.lines);
                CHECK(plan.glyphHeightPx == stabPlan.glyphHeightPx && plan.glyphWidthScalePx == stabPlan.glyphWidthScalePx);
                CHECK(traces.size() == plan.strokes.size());
                if (plan.strokes.size() > 1) CHECK(minGap >= 48.0);
                totals[pi] += est.durationMs;

                if (pi == 1 && !hasB && !hasD) {
                    CHECK(planFingerprint(plan) == stabPlanHash);
                    CHECK(scheduleFingerprint(events) == stabSchedHash);
                }
                if (pi == 2) {
                    if (!has9) {
                        CHECK(planFingerprint(plan) == stabPlanHash);
                        CHECK(scheduleFingerprint(events) == stabSchedHash);
                    } else {
                        for (size_t si = 0; si < plan.strokes.size(); ++si) {
                            const auto& a = stabPlan.strokes[si];
                            const auto& b = plan.strokes[si];
                            CHECK(a.size() == b.size());
                            if (plan.strokeGlyphs[si] == '9' && a.size() == b.size()) {
                                sawNineReversed = true;
                                CHECK(std::equal(a.begin(), a.end(), b.rbegin(), [](md::Vec2 u, md::Vec2 v) {
                                    return u.x == v.x && u.y == v.y;
                                }));
                            } else if (a.size() == b.size()) {
                                CHECK(std::equal(a.begin(), a.end(), b.begin(), [](md::Vec2 u, md::Vec2 v) {
                                    return u.x == v.x && u.y == v.y;
                                }));
                            }
                        }
                        CHECK(est.durationMs < stabEst.durationMs);
                    }
                }
                if (pi == 3) {
                    CHECK(planFingerprint(plan) == stabPlanHash);
                    const double expectedSave = 6.0 * static_cast<double>(traces.size());
                    CHECK(est.transitionDurationMs + expectedSave == stabEst.transitionDurationMs);
                    CHECK(est.moveDurationMs == stabEst.moveDurationMs && est.dwellDurationMs == stabEst.dwellDurationMs);
                    CHECK(est.durationMs + expectedSave == stabEst.durationMs);
                    checkStrokeTransitions1035(events, traces.size(), 18, stabSchedHash);
                }

                // Evaluate B closure (endpoint + spine join + bottom bowl junction/crossbar overlap), D bevels, and lag models.
                double maxDBev = 0.0, maxBJoin = 0.0, maxBBowl11 = 0.0, maxBCrossGap = 0.0, maxBEnd = 0.0;
                double maxStartNom = 0.0, maxStartLd22 = 0.0, minCov = 100.0, maxErr = 0.0;
                for (const auto m : models) {
                    const auto met = evaluateHypothesis(traces, m, false, true, 0, plan.glyphHeightPx);
                    minCov = std::min(minCov, met.segmentCoveragePct);
                    maxErr = std::max(maxErr, met.normGeoError);

                    auto delayed = traces;
                    for (auto& tr : delayed) {
                        tr.tDown += delayedPress.leftDownDelayMs;
                        const auto after = std::upper_bound(tr.moves.begin(), tr.moves.end(), tr.tDown,
                                                            [](double t, const auto& mv) { return t < mv.tMs; });
                        tr.moves.erase(tr.moves.begin(), after - 1);
                        tr.moves.front().tMs = tr.tDown;
                    }
                    for (size_t i = 0; i < traces.size(); ++i) {
                        const auto pred = sampleHypothesis(traces[i], m);
                        const auto dPred = sampleHypothesis(delayed[i], m);
                        if (!pred.empty()) maxStartNom = std::max(maxStartNom, traceDist(pred.front(), traces[i].intended.front()));
                        if (!dPred.empty()) maxStartLd22 = std::max(maxStartLd22, traceDist(dPred.front(), delayed[i].intended.front()));
                        if (pred.empty()) continue;
                        if (plan.strokeGlyphs[i] == 'D' && traces[i].intended.size() == 8) {
                            for (size_t j : {2, 3, 4, 5}) maxDBev = std::max(maxDBev, tracePolyDist(traces[i].intended[j], pred));
                        } else if (plan.strokeGlyphs[i] == 'B' && traces[i].intended.size() == 13) {
                            maxBEnd = std::max(maxBEnd, traceDist(pred.back(), traces[i].intended.back()));
                            const auto& s = traces[i].intended;
                            auto passIt = std::find_if(pred.begin(), pred.end(), [&](md::Vec2 p) {
                                return p.x >= (s[1].x + s[2].x) * 0.5;
                            });
                            std::vector<md::Vec2> head(pred.begin(), passIt != pred.end() ? passIt + 1 : pred.end());
                            maxBJoin = std::max(maxBJoin, tracePolyDist(s[1], head));
                            auto botIt = std::find_if(pred.begin(), pred.end(), [&](md::Vec2 p) {
                                return traceDist(p, s[8]) <= 4.0 || p.y > (s[1].y + s[7].y) * 0.5;
                            });
                            if (botIt != pred.end()) {
                                std::vector<md::Vec2> tail(botIt, pred.end());
                                maxBBowl11 = std::max(maxBBowl11, tracePolyDist(s[11], tail));
                                double crossGap = 1e9;
                                for (const auto& q : tail) crossGap = std::min(crossGap, traceSegDist(q, s[1], s[2]));
                                maxBCrossGap = std::max(maxBCrossGap, crossGap);
                            }
                        }
                    }
                }
                if (hasB) {
                    CHECK(maxBJoin <= 2.55 && maxBBowl11 <= 2.55 && maxBCrossGap <= 2.55 && maxBEnd <= 2.56);
                }
                if (pi == 0) {
                    worstDBevStab = std::max(worstDBevStab, maxDBev);
                    worstBJoinStab = std::max(worstBJoinStab, maxBJoin);
                    worstBBowlStab = std::max(worstBBowlStab, maxBBowl11);
                    worstBCrossStab = std::max(worstBCrossStab, maxBCrossGap);
                    worstBEndStab = std::max(worstBEndStab, maxBEnd);
                } else if (pi == 1) {
                    worstDBevV2 = std::max(worstDBevV2, maxDBev);
                    worstBJoinBev2 = std::max(worstBJoinBev2, maxBJoin);
                    worstBBowlBev2 = std::max(worstBBowlBev2, maxBBowl11);
                    worstBCrossBev2 = std::max(worstBCrossBev2, maxBCrossGap);
                    worstBEndBev2 = std::max(worstBEndBev2, maxBEnd);
                }

                size_t connNom = 0, connDel = 0, connPol = 0;
                for (size_t li = 0; li < std::size(lags); ++li) {
                    const auto rm = evaluateFullStreamTransitionRobustness(plan, cfg, lags[li]);
                    if (li == 0) connNom = rm.unintendedConnectorCount;
                    if (li == 2) connDel = rm.unintendedConnectorCount;
                    if (li == 3) connPol = rm.unintendedConnectorCount;
                    if (li == 0) CHECK(rm.unintendedConnectorCount == 0);
                }
                std::printf("%dx%d %-20ls %-6s ms=%5.0f(%+4.0f M=%.0f D=%.0f T=%.0f) cov=%.1f err=%.4f st=%.2f(ld22=%.2f) Dbev=%.2f B=%.2f/%.2f/%.2f/%.2f conn=%zu/%zu/%zu\n",
                            rect.width(), rect.height(), text, name,
                            est.durationMs, est.durationMs - stabEst.durationMs,
                            est.moveDurationMs, est.dwellDurationMs, est.transitionDurationMs,
                            minCov, maxErr, maxStartNom, maxStartLd22, maxDBev,
                            maxBJoin, maxBBowl11, maxBCrossGap, maxBEnd, connNom, connDel, connPol);
            }
        }
        for (size_t pi = 0; pi < 4; ++pi) {
            std::printf("%dx%d TOTAL %-6s %.0f ms (%+.0f vs Stable)\n",
                        rect.width(), rect.height(), profiles[pi].name, totals[pi], totals[pi] - totals[0]);
        }
    }
    CHECK(sawNineReversed);
    CHECK(worstDBevV2 < worstDBevStab && worstDBevV2 <= worstDBevV1);
    CHECK(worstBJoinBev2 <= 2.55 && worstBBowlBev2 <= 2.55 && worstBCrossBev2 <= 2.55 && worstBEndBev2 <= 2.56);
    std::printf("1.0.36 Summary: worstD_bevel Stab=%.2f Bev1=%.2f Bev2=%.2f | B_closure Stab=%.2f/%.2f/%.2f/%.2f Bev2=%.2f/%.2f/%.2f/%.2f\n",
                worstDBevStab, worstDBevV1, worstDBevV2,
                worstBJoinStab, worstBBowlStab, worstBCrossStab, worstBEndStab,
                worstBJoinBev2, worstBBowlBev2, worstBCrossBev2, worstBEndBev2);
}

void profileVertexBudgets1038() {
    const md::TimingConfig stab = md::makeTimingPreset(md::TimingProfile::SamplingClosurePrecision);

    const md::ScreenRect rects[] = {
        {10, 570, 155, 715},  // 145x145
        {25, 838, 242, 1056}, // 217x218
        {20, 740, 310, 1030}, // 290x290
    };
    const wchar_t* phrases[] = {
        L"LS59BDB UFEAGQ",
        L"BDBDBDB",
        L"IIIIHHHH",
        L"EEEEFFFF",
        L"BUY BKB",
        L"STOP FEEDING MID",
        L"I HAVE A BIG DICK",
        L"UNDERSTAND",
        L"LS59LS59 UFEAGQ",
    };

    auto turnCos = [](const md::Stroke& s, size_t vi) {
        if (vi == 0 || vi + 1 >= s.size()) return 1.0;
        const double ax = s[vi].x - s[vi - 1].x, ay = s[vi].y - s[vi - 1].y;
        const double bx = s[vi + 1].x - s[vi].x, by = s[vi + 1].y - s[vi].y;
        const double la = std::hypot(ax, ay), lb = std::hypot(bx, by);
        if (la < 1e-6 || lb < 1e-6) return 1.0;
        return std::clamp((ax * bx + ay * by) / (la * lb), -1.0, 1.0);
    };

    struct PhaseStats {
        int corners = 0, bevels = 0, collinear = 0, endpoints = 0;
        int floorLeakVerts = 0;
        double floorLeakMs = 0.0;
        int unappliedDepVerts = 0;
        double unappliedDepMs = 0.0;
        int endFloorOverrunVerts = 0;
        double endFloorOverrunMs = 0.0;
        int dupAnchorSkipVerts = 0;
        double stabTotalMs = 0.0, stabMoveMs = 0.0, stabDwellMs = 0.0, stabTransMs = 0.0;
        double cornerSum = 0.0, cornerMax = 0.0;
        double bevelSum = 0.0, bevelMax = 0.0;
        double endSum = 0.0, endMax = 0.0;
        double nearPreSum = 0.0, dwellAtVSum = 0.0, retraceMoveSum = 0.0, departHoldSum = 0.0;
    } agg;

    std::printf("\n=== 1.0.38 Step 1: Per-Vertex Budget Profiling (Stable) ===\n");
    for (const auto& rect : rects) {
        PhaseStats sz;
        for (const wchar_t* text : phrases) {
            const auto plan = md::planDrawing(text, rect, stab.glyphSet);
            const auto stabEst = md::estimateExecution(plan, stab);
            const auto events = md::collectScheduledEventsForTest(plan, stab, POINT{10, 10}, true);

            sz.stabTotalMs += stabEst.durationMs;
            sz.stabMoveMs += stabEst.moveDurationMs;
            sz.stabDwellMs += stabEst.dwellDurationMs;
            sz.stabTransMs += stabEst.transitionDurationMs;

            std::vector<std::vector<size_t>> strokeEvIdx;
            std::vector<size_t> cur;
            bool inStroke = false;
            for (size_t ei = 0; ei < events.size(); ++ei) {
                const auto& ev = events[ei];
                if (ev.input.type == INPUT_MOUSE && (ev.input.mi.dwFlags & MOUSEEVENTF_LEFTDOWN) != 0) {
                    inStroke = true;
                    cur.clear();
                    cur.push_back(ei);
                } else if (inStroke) {
                    cur.push_back(ei);
                    if (ev.input.type == INPUT_MOUSE && (ev.input.mi.dwFlags & MOUSEEVENTF_LEFTUP) != 0) {
                        strokeEvIdx.push_back(std::move(cur));
                        inStroke = false;
                    }
                }
            }

            for (size_t si = 0; si < plan.strokes.size() && si < strokeEvIdx.size(); ++si) {
                const auto& stroke = plan.strokes[si];
                const auto& evIds = strokeEvIdx[si];
                struct Step { int x, y; double dtMs; };
                std::vector<Step> steps;
                for (size_t k = 0; k + 1 < evIds.size(); ++k) {
                    steps.push_back({events[evIds[k]].px, events[evIds[k]].py,
                                     events[evIds[k + 1]].timestampMs - events[evIds[k]].timestampMs});
                }

                size_t stepCursor = 1; // after LEFTDOWN
                for (size_t vi = 1; vi < stroke.size(); ++vi) {
                    const double segLen = std::hypot(stroke[vi].x - stroke[vi - 1].x, stroke[vi].y - stroke[vi - 1].y);
                    if (segLen < 0.4) continue;
                    const bool isTerm = (vi + 1 >= stroke.size());
                    const double eCos = isTerm ? 1.0 : turnCos(stroke, vi);
                    const double entryCos = (vi >= 2) ? turnCos(stroke, vi - 1) : 1.0;
                    const int vx = static_cast<int>(std::lround(stroke[vi].x));
                    const int vy = static_cast<int>(std::lround(stroke[vi].y));
                    const double nextLen = isTerm ? 1e6 : std::hypot(stroke[vi + 1].x - stroke[vi].x, stroke[vi + 1].y - stroke[vi].y);

                    double nearPreMs = 0.0, dwellMs = 0.0, retraceMs = 0.0, departMs = 0.0;
                    size_t arriveIdx = stepCursor;
                    while (arriveIdx < steps.size()) {
                        const double dToV = std::hypot(static_cast<double>(steps[arriveIdx].x - vx),
                                                       static_cast<double>(steps[arriveIdx].y - vy));
                        if (steps[arriveIdx].x == vx && steps[arriveIdx].y == vy) break;
                        if (dToV <= 2.3) nearPreMs += steps[arriveIdx].dtMs;
                        ++arriveIdx;
                    }
                    if (arriveIdx < steps.size()) {
                        if (isTerm) {
                            for (size_t j = arriveIdx; j < steps.size(); ++j) {
                                if (steps[j].x == vx && steps[j].y == vy) dwellMs += steps[j].dtMs;
                                else retraceMs += steps[j].dtMs;
                            }
                            stepCursor = steps.size();
                        } else {
                            dwellMs += steps[arriveIdx].dtMs;
                            size_t afterDwell = arriveIdx + 1;
                            if (afterDwell + 1 < steps.size() &&
                                steps[afterDwell + 1].x == vx && steps[afterDwell + 1].y == vy) {
                                retraceMs += steps[afterDwell].dtMs;
                                dwellMs += steps[afterDwell + 1].dtMs;
                                afterDwell += 2;
                            }
                            if (afterDwell < steps.size()) {
                                departMs = steps[afterDwell].dtMs;
                                stepCursor = afterDwell;
                            } else {
                                stepCursor = steps.size();
                            }
                        }
                    } else {
                        ++sz.dupAnchorSkipVerts;
                    }

                    if (!isTerm && eCos < 0.90) {
                        const double minSeg = std::min(segLen, nextLen);
                        const double maxSeg = std::max(segLen, nextLen);
                        const bool mvEligible = (eCos < stab.cornerCosThreshold || minSeg <= 18.0 || maxSeg <= 24.0);
                        if (mvEligible) {
                            const int targetTotal = (eCos < -0.75) ? (stab.cornerBudgetMs + 4)
                                                                   : (eCos < stab.cornerCosThreshold ? stab.cornerBudgetMs : stab.bevelBudgetMs);
                            const int minDw = (eCos < stab.cornerCosThreshold) ? 16 : 9;
                            const int nearInt = static_cast<int>(std::floor(nearPreMs));
                            const int dwellRaw = std::clamp(targetTotal - nearInt - 4, minDw, 40);
                            const bool nextIsTerm = (vi + 2 == stroke.size());
                            const int depEdge = (nextLen >= (nextIsTerm ? 5.5 : 3.5)) ? 8 : 0;
                            const int remDw = std::max(minDw, dwellRaw - depEdge);
                            const int actualTrim = dwellRaw - remDw;
                            const bool nextEntryApplies = !(nextIsTerm && !(eCos < stab.cornerCosThreshold));
                            if (nextEntryApplies && depEdge > actualTrim) {
                                ++sz.floorLeakVerts;
                                sz.floorLeakMs += static_cast<double>(depEdge - actualTrim);
                            } else if (!nextEntryApplies && actualTrim > 0) {
                                // Vertex dwell trimmed by actualTrim expecting departure transfer, but terminal non-post-turn skipped entry protection.
                                ++sz.unappliedDepVerts;
                                sz.unappliedDepMs += static_cast<double>(actualTrim);
                            }
                        }
                    } else if (isTerm && nearPreMs + dwellMs + retraceMs > stab.endBudgetMs + 0.5) {
                        ++sz.endFloorOverrunVerts;
                        sz.endFloorOverrunMs += (nearPreMs + dwellMs + retraceMs - stab.endBudgetMs);
                    }

                    const double effProt = nearPreMs + dwellMs + retraceMs;
                    sz.nearPreSum += nearPreMs;
                    sz.dwellAtVSum += dwellMs;
                    sz.retraceMoveSum += retraceMs;
                    sz.departHoldSum += std::max(0.0, departMs - 8.0);
                    if (isTerm) {
                        ++sz.endpoints;
                        sz.endSum += effProt;
                        sz.endMax = std::max(sz.endMax, effProt);
                    } else if (eCos < stab.cornerCosThreshold) {
                        ++sz.corners;
                        sz.cornerSum += effProt;
                        sz.cornerMax = std::max(sz.cornerMax, effProt);
                    } else if (eCos < 0.90) {
                        ++sz.bevels;
                        sz.bevelSum += effProt;
                        sz.bevelMax = std::max(sz.bevelMax, effProt);
                    } else {
                        ++sz.collinear;
                    }
                    (void)entryCos;
                }
            }
        }
        std::printf("%dx%d Tot=%.0f (M=%.0f D=%.0f T=%.0f) | near=%.0f dwell=%.0f rtr=%.0f depX=%.0f | C(%d)=%.1f/%.0f Bv(%d)=%.1f/%.0f End(%d)=%.1f/%.0f | Leak=%d(+%.0fms) SkipDep=%d(-%.0fms) EndOvr=%d(+%.0fms) MissV=%d\n",
                    rect.width(), rect.height(),
                    sz.stabTotalMs, sz.stabMoveMs, sz.stabDwellMs, sz.stabTransMs,
                    sz.nearPreSum, sz.dwellAtVSum, sz.retraceMoveSum, sz.departHoldSum,
                    sz.corners, sz.corners ? sz.cornerSum / sz.corners : 0.0, sz.cornerMax,
                    sz.bevels, sz.bevels ? sz.bevelSum / sz.bevels : 0.0, sz.bevelMax,
                    sz.endpoints, sz.endpoints ? sz.endSum / sz.endpoints : 0.0, sz.endMax,
                    sz.floorLeakVerts, sz.floorLeakMs, sz.unappliedDepVerts, sz.unappliedDepMs,
                    sz.endFloorOverrunVerts, sz.endFloorOverrunMs, sz.dupAnchorSkipVerts);
        agg.stabTotalMs += sz.stabTotalMs;
        agg.nearPreSum += sz.nearPreSum;
        agg.dwellAtVSum += sz.dwellAtVSum;
        agg.retraceMoveSum += sz.retraceMoveSum;
        agg.departHoldSum += sz.departHoldSum;
        agg.floorLeakVerts += sz.floorLeakVerts;
        agg.floorLeakMs += sz.floorLeakMs;
        agg.unappliedDepVerts += sz.unappliedDepVerts;
        agg.unappliedDepMs += sz.unappliedDepMs;
        agg.endFloorOverrunVerts += sz.endFloorOverrunVerts;
        agg.endFloorOverrunMs += sz.endFloorOverrunMs;
        agg.dupAnchorSkipVerts += sz.dupAnchorSkipVerts;
    }
    std::printf("TOTAL 27 runs (%.0f ms): near=%.0fms dwell=%.0fms rtrMove=%.0fms extraDep=%.0fms | Leak=%d(+%.0fms) SkipDep=%d(-%.0fms) EndOverBudget=%d(+%.0fms)\n",
                agg.stabTotalMs, agg.nearPreSum, agg.dwellAtVSum, agg.retraceMoveSum, agg.departHoldSum,
                agg.floorLeakVerts, agg.floorLeakMs, agg.unappliedDepVerts, agg.unappliedDepMs,
                agg.endFloorOverrunVerts, agg.endFloorOverrunMs);
    CHECK(agg.dupAnchorSkipVerts == 0);
    CHECK(agg.floorLeakMs <= 250.0 && (agg.floorLeakMs - agg.unappliedDepMs) <= 150.0);
}

void testResolutionAndLayout1037() {
    using Profile = md::TimingProfile;
    const struct { const char* name; md::TimingConfig cfg; } profiles[] = {
        {"Stable", md::makeTimingPreset(Profile::SamplingClosurePrecision)},
        {"A_Res",  md::makeTimingPreset(Profile::SamplingResolutionAdaptive)},
        {"B_Cost", md::makeTimingPreset(Profile::SamplingCostAwareLayout)},
        {"C_F21",  md::makeTimingPreset(Profile::SamplingFastStrokeStart21)},
    };

    for (size_t pi = 0; pi < 4; ++pi) {
        const auto& c = profiles[pi].cfg;
        CHECK(c.version == 45 && c.interpolationMode == 10);
        CHECK(c.cruiseStepPx == 12.0 && c.moveStepMs == 6);
        CHECK(c.glyphSet == md::GlyphSet::GlyphPrecision);
        CHECK(c.precisionExperiment == md::PrecisionExperiment::GlyphPrecision);
        CHECK(c.glyphLod == md::GlyphLod::Original && !c.holdCtrlThroughout);
        CHECK(c.activeVertexProtection && c.reduceActiveVertexDwell && c.closurePrecision);
        CHECK(!c.bevelPrecision && !c.bevelPrecisionV2 && !c.strokeDirectionOptimization);
        CHECK(c.resolutionAdaptive == (pi == 1));
        CHECK(c.costAwareLayout == (pi == 2));
        CHECK(c.initialSettleMs == 52 && c.prePressSettleMs == 22 && c.ctrlSettleMs == 15);
        CHECK(c.postPressSettleMs == (pi == 3 ? 21 : 24));
        CHECK(c.releaseGapMs == 12 && c.postReleaseSettleMs == 36 && c.finalSettleMs == 14);
    }

    // Retired 1.0.36 experiments remain callable directly for offline regression comparisons.
    CHECK(md::makeTimingPreset(Profile::SamplingBevelPrecisionV2).bevelPrecisionV2);
    CHECK(md::makeTimingPreset(Profile::SamplingStrokeDirection).strokeDirectionOptimization);
    CHECK(md::makeTimingPreset(Profile::SamplingFastStrokeStart).postPressSettleMs == 18);

    const md::ScreenRect rects[] = {
        {25, 838, 242, 1056}, // 217x218 calibrated reference
        {10, 570, 155, 715},  // 145x145 compact
        {20, 740, 310, 1030}, // 290x290 large
        {15, 700, 295, 920},  // 280x220 non-square
    };
    const wchar_t* phrases[] = {
        L"BUY BKB",
        L"FEEDER",
        L"UNDERSTAND",
        L"STOP FEEDING MID",
        L"I HAVE A BIG DICK",
        L"LS59LS59 UFEAGQ",
        L"BDBDBDB",
        L"99999999",
        L"IIIIHHHH",
        L"UUUULLLL",
        L"EEEEFFFF",
    };

    const struct { const wchar_t* text; double ms; } expectedStable217[] = {
        {L"BUY BKB", 3965.0},
        {L"FEEDER", 3444.0},
        {L"UNDERSTAND", 4997.0},
        {L"STOP FEEDING MID", 6396.0},
        {L"I HAVE A BIG DICK", 5968.0},
        {L"LS59LS59 UFEAGQ", 6589.0},
        {L"BDBDBDB", 4843.0},
        {L"99999999", 3888.0},
        {L"IIIIHHHH", 3348.0},
        {L"UUUULLLL", 2568.0},
        {L"EEEEFFFF", 4192.0},
    };
    for (const auto& ex : expectedStable217) {
        const auto plan = md::planDrawing(ex.text, rects[0], profiles[0].cfg.glyphSet);
        CHECK(md::estimateExecution(plan, profiles[0].cfg).durationMs == ex.ms);
    }

    const SyntheticClientLagConfig delayedPress{"LeftDown22", 0.0, 0.0, 0.0, 22.0, 0.0, 0.0};
    const SyntheticClientLagConfig lags[] = {
        {"Nominal"},
        delayedPress,
        {"Delayed24", 24.0, 12.0, 4.0, 0.0, 8.0, 0.0},
        {"Polled", 20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0},
    };
    const TestHypothesis models[] = {
        TestHypothesis::Coalesce50, TestHypothesis::Elapsed46, TestHypothesis::Displacement3
    };

    LARGE_INTEGER qpf{};
    QueryPerformanceFrequency(&qpf);
    double costAwarePlanMsSum = 0.0;
    size_t costAwarePlanCount = 0;

    std::printf("\n=== 1.0.37 Resolution Adaptation & Cost-Aware Layout Verification ===\n");
    for (const auto& rect : rects) {
        std::array<double, 4> totals{};
        double worstErr145Stab = 0.0, worstErr145Res = 0.0;
        double worstTip145Stab = 0.0, worstTip145Res = 0.0;
        double minCov290Stab = 100.0, minCov290Res = 100.0;

        for (const wchar_t* text : phrases) {
            const auto& stabCfg = profiles[0].cfg;
            const auto stabPlan = md::planDrawing(text, rect, stabCfg);
            const auto stabEvents = md::collectScheduledEventsForTest(stabPlan, stabCfg, POINT{10, 10}, true);
            const auto stabEst = md::estimateExecution(stabPlan, stabCfg);
            const std::uint64_t stabPlanHash = planFingerprint(stabPlan);
            const std::uint64_t stabSchedHash = scheduleFingerprint(stabEvents);

            for (size_t pi = 0; pi < 4; ++pi) {
                const auto& [name, cfg] = profiles[pi];
                LARGE_INTEGER t0{}, t1{};
                QueryPerformanceCounter(&t0);
                const auto plan = md::planDrawing(text, rect, cfg);
                QueryPerformanceCounter(&t1);
                if (pi == 2 && qpf.QuadPart > 0) {
                    costAwarePlanMsSum +=
                        static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(qpf.QuadPart);
                    ++costAwarePlanCount;
                }

                const auto est = md::estimateExecution(plan, cfg);
                const auto events = md::collectScheduledEventsForTest(plan, cfg, POINT{10, 10}, true);
                double minGap = 1e9;
                const auto traces = extractStrokeTraces(plan, cfg, minGap);
                CHECK(!plan.strokes.empty() && traces.size() == plan.strokes.size());
                if (plan.strokes.size() > 1) {
                    CHECK(minGap >= 48.0);
                }
                totals[pi] += est.durationMs;

                // Verify cruise speed never exceeds 2,000 px/s in any resolution-adapted or baseline schedule.
                CHECK(est.nominalCruisePxPerSec <= 2000.0 + 1e-6);
                bool penDown = false;
                bool hasPrevMove = false;
                md::ScheduledInputEvent prevMove{};
                for (const auto& ev : events) {
                    if (ev.input.type == INPUT_MOUSE && (ev.input.mi.dwFlags & MOUSEEVENTF_LEFTDOWN) != 0) {
                        penDown = true;
                        hasPrevMove = false;
                    } else if (ev.input.type == INPUT_MOUSE && (ev.input.mi.dwFlags & MOUSEEVENTF_LEFTUP) != 0) {
                        penDown = false;
                        hasPrevMove = false;
                    } else if (penDown && ev.input.type == INPUT_MOUSE &&
                               (ev.input.mi.dwFlags & MOUSEEVENTF_MOVE) != 0) {
                        if (hasPrevMove) {
                            const double dt = ev.timestampMs - prevMove.timestampMs;
                            const double step = std::hypot(
                                static_cast<double>(ev.px - prevMove.px),
                                static_cast<double>(ev.py - prevMove.py));
                            if (dt >= 5.5) {
                                // Integer pixel quantization on diagonals adds at most ~1.42 px to a <= 12.0 px step.
                                CHECK(step <= 13.5);
                                if (rect.width() == 145 && pi == 1) {
                                    CHECK(step <= 9.6);
                                }
                            }
                        }
                        prevMove = ev;
                        hasPrevMove = true;
                    }
                }

                if (pi == 1) { // Exp A: Resolution Adaptive
                    if (rect.width() == 217 && rect.height() == 218) {
                        CHECK(planFingerprint(plan) == stabPlanHash);
                        CHECK(scheduleFingerprint(events) == stabSchedHash);
                        CHECK(est.durationMs == stabEst.durationMs);
                    }
                } else if (pi == 2) { // Exp B: Cost-Aware Layout
                    // Deterministic repeatability (preview == execution pipeline).
                    const auto repeatPlan = md::planDrawing(text, rect, cfg);
                    CHECK(planFingerprint(plan) == planFingerprint(repeatPlan));
                    CHECK(est.durationMs <= stabEst.durationMs + 1e-6);
                    if (rect.width() == 145 && rect.height() == 145) {
                        CHECK(plan.glyphHeightPx >= stabPlan.glyphHeightPx - 1e-6);
                    }
                    if (rect.width() == 217 && rect.height() == 218) {
                        if (std::wcscmp(text, L"BUY BKB") == 0 || std::wcscmp(text, L"UNDERSTAND") == 0) {
                            CHECK(est.durationMs <= stabEst.durationMs - 90.0);
                        }
                        if (std::wcscmp(text, L"IIIIHHHH") == 0) {
                            CHECK(planFingerprint(plan) == stabPlanHash);
                        }
                    }
                    if (rect.width() == 290 && rect.height() == 290 && std::wcscmp(text, L"UNDERSTAND") == 0) {
                        CHECK(plan.lines.size() == 1 && plan.lines[0] == L"UNDERSTAND");
                    }
                } else if (pi == 3) { // Exp C: Fast Stroke Start 21
                    CHECK(planFingerprint(plan) == stabPlanHash);
                    const double expectedSave = 3.0 * static_cast<double>(traces.size());
                    CHECK(est.moveDurationMs == stabEst.moveDurationMs && est.dwellDurationMs == stabEst.dwellDurationMs);
                    CHECK(est.transitionDurationMs + expectedSave == stabEst.transitionDurationMs);
                    CHECK(est.durationMs + expectedSave == stabEst.durationMs);
                    checkStrokeTransitions1035(events, traces.size(), 21, stabSchedHash);
                }

                double minCov = 100.0, maxErr = 0.0, maxTip = 0.0, maxStartNom = 0.0, maxStartLd22 = 0.0;
                for (const auto m : models) {
                    const auto met = evaluateHypothesis(traces, m, false, true, 0, plan.glyphHeightPx);
                    minCov = std::min(minCov, met.segmentCoveragePct);
                    maxErr = std::max(maxErr, met.normGeoError);
                    maxTip = std::max(maxTip, met.worstTipPx);

                    auto delayed = traces;
                    for (auto& tr : delayed) {
                        tr.tDown += delayedPress.leftDownDelayMs;
                        const auto after = std::upper_bound(tr.moves.begin(), tr.moves.end(), tr.tDown,
                                                            [](double t, const auto& mv) { return t < mv.tMs; });
                        tr.moves.erase(tr.moves.begin(), after - 1);
                        tr.moves.front().tMs = tr.tDown;
                    }
                    for (size_t i = 0; i < traces.size(); ++i) {
                        const auto pred = sampleHypothesis(traces[i], m);
                        const auto dPred = sampleHypothesis(delayed[i], m);
                        if (!pred.empty()) {
                            maxStartNom = std::max(maxStartNom, traceDist(pred.front(), traces[i].intended.front()));
                        }
                        if (!dPred.empty()) {
                            maxStartLd22 = std::max(maxStartLd22, traceDist(dPred.front(), delayed[i].intended.front()));
                        }
                    }
                }

                if (rect.width() == 145 && rect.height() == 145) {
                    if (pi == 0) {
                        worstErr145Stab = std::max(worstErr145Stab, maxErr);
                        worstTip145Stab = std::max(worstTip145Stab, maxTip);
                    } else if (pi == 1) {
                        worstErr145Res = std::max(worstErr145Res, maxErr);
                        worstTip145Res = std::max(worstTip145Res, maxTip);
                    }
                } else if (rect.width() == 290 && rect.height() == 290) {
                    if (pi == 0) minCov290Stab = std::min(minCov290Stab, minCov);
                    else if (pi == 1) minCov290Res = std::min(minCov290Res, minCov);
                }

                size_t connNom = 0, connDel = 0, connPol = 0;
                for (size_t li = 0; li < std::size(lags); ++li) {
                    const auto rm = evaluateFullStreamTransitionRobustness(plan, cfg, lags[li]);
                    if (li == 0) {
                        connNom = rm.unintendedConnectorCount;
                        CHECK(rm.unintendedConnectorCount == 0);
                    } else if (li == 2) {
                        connDel = rm.unintendedConnectorCount;
                    } else if (li == 3) {
                        connPol = rm.unintendedConnectorCount;
                    }
                }

                std::printf("%dx%d %-18ls %-6s L=%zu %.1fx%.1f ms=%5.0f(%+4.0f) cov=%.1f err=%.4f tip=%.2f st=%.2f(ld22=%.2f) conn=%zu/%zu/%zu\n",
                            rect.width(), rect.height(), text, name, plan.lines.size(),
                            plan.glyphWidthScalePx, plan.glyphHeightPx,
                            est.durationMs, est.durationMs - stabEst.durationMs,
                            minCov, maxErr, maxTip, maxStartNom, maxStartLd22, connNom, connDel, connPol);
            }
        }
        if (rect.width() == 145 && rect.height() == 145) {
            CHECK(worstErr145Res <= worstErr145Stab);
            CHECK(worstTip145Res <= worstTip145Stab + 0.05);
        }
        if (rect.width() == 290 && rect.height() == 290) {
            CHECK(minCov290Res >= minCov290Stab);
        }
        for (size_t pi = 0; pi < 4; ++pi) {
            std::printf("%dx%d TOTAL %-6s %.0f ms (%+.0f vs Stable)\n",
                        rect.width(), rect.height(), profiles[pi].name, totals[pi], totals[pi] - totals[0]);
        }
    }
    const double avgPlanMs = costAwarePlanCount > 0 ? costAwarePlanMsSum / static_cast<double>(costAwarePlanCount) : 0.0;
    std::printf("Cost-Aware Layout average planning overhead: %.3f ms/phrase (%zu calls)\n",
                avgPlanMs, costAwarePlanCount);
    CHECK(avgPlanMs < 5.0);
}

void testAdaptiveFast1038() {
    using Profile = md::TimingProfile;
    const md::TimingConfig stabCfg = md::makeTimingPreset(Profile::SamplingClosurePrecision);
    const md::TimingConfig resCfg = md::makeTimingPreset(Profile::SamplingResolutionAdaptive);
    const md::TimingConfig adapFastCfg = md::makeTimingPreset(Profile::SamplingAdaptiveFast);

    CHECK(stabCfg.version == 45 && !stabCfg.resolutionAdaptive && !stabCfg.costAwareLayout && stabCfg.postPressSettleMs == 24);
    CHECK(adapFastCfg.version == 45 && adapFastCfg.interpolationMode == 10);
    CHECK(adapFastCfg.cruiseStepPx == 12.0 && adapFastCfg.moveStepMs == 6);
    CHECK(adapFastCfg.glyphSet == md::GlyphSet::GlyphPrecision);
    CHECK(adapFastCfg.precisionExperiment == md::PrecisionExperiment::GlyphPrecision);
    CHECK(adapFastCfg.glyphLod == md::GlyphLod::Original && !adapFastCfg.holdCtrlThroughout);
    CHECK(adapFastCfg.activeVertexProtection && adapFastCfg.reduceActiveVertexDwell && adapFastCfg.closurePrecision);
    CHECK(adapFastCfg.resolutionAdaptive && !adapFastCfg.costAwareLayout);
    CHECK(adapFastCfg.initialSettleMs == 52 && adapFastCfg.prePressSettleMs == 22 && adapFastCfg.ctrlSettleMs == 15);
    CHECK(adapFastCfg.postPressSettleMs == 21 && adapFastCfg.releaseGapMs == 12 &&
          adapFastCfg.postReleaseSettleMs == 36 && adapFastCfg.finalSettleMs == 14);

    // Retired 1.0.37 profiles remain preserved internally for regression tests.
    CHECK(resCfg.resolutionAdaptive && resCfg.postPressSettleMs == 24);
    CHECK(md::makeTimingPreset(Profile::SamplingCostAwareLayout).costAwareLayout);
    CHECK(md::makeTimingPreset(Profile::SamplingFastStrokeStart21).postPressSettleMs == 21);

    const md::ScreenRect rects[] = {
        {10, 570, 155, 715},  // 145x145
        {25, 838, 242, 1056}, // 217x218 reference
        {20, 740, 310, 1030}, // 290x290
    };
    const wchar_t* phrases[] = {
        L"LS59BDB UFEAGQ",
        L"BDBDBDB",
        L"IIIIHHHH",
        L"EEEEFFFF",
        L"BUY BKB",
        L"STOP FEEDING MID",
        L"I HAVE A BIG DICK",
        L"UNDERSTAND",
        L"LS59LS59 UFEAGQ",
    };

    const struct { const wchar_t* text; double ms; } expectedStable217[] = {
        {L"BDBDBDB", 4843.0},
        {L"LS59LS59 UFEAGQ", 6589.0},
        {L"STOP FEEDING MID", 6396.0},
        {L"I HAVE A BIG DICK", 5968.0},
        {L"UNDERSTAND", 4997.0},
        {L"BUY BKB", 3965.0},
    };
    for (const auto& ex : expectedStable217) {
        const auto plan = md::planDrawing(ex.text, rects[1], stabCfg.glyphSet);
        CHECK(md::estimateExecution(plan, stabCfg).durationMs == ex.ms);
    }

    const SyntheticClientLagConfig delayedPress{"LeftDown22", 0.0, 0.0, 0.0, 22.0, 0.0, 0.0};
    const SyntheticClientLagConfig lags[] = {
        {"Nominal"},
        delayedPress,
        {"Delayed24", 24.0, 12.0, 4.0, 0.0, 8.0, 0.0},
        {"Polled", 20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0},
    };
    const TestHypothesis models[] = {
        TestHypothesis::Coalesce50, TestHypothesis::Elapsed46, TestHypothesis::Displacement3
    };

    std::printf("\n=== 1.0.38 Stable vs Experimental A (Adaptive Fast) Verification ===\n");
    for (const auto& rect : rects) {
        double totStab = 0.0, totRes = 0.0, totAdFast = 0.0;
        double totStabM = 0.0, totStabD = 0.0, totStabT = 0.0;
        double totAdM = 0.0, totAdD = 0.0, totAdT = 0.0;
        for (const wchar_t* text : phrases) {
            const auto plan = md::planDrawing(text, rect, stabCfg.glyphSet);
            const auto stabEst = md::estimateExecution(plan, stabCfg);
            const auto resEst = md::estimateExecution(plan, resCfg);
            const auto adEst = md::estimateExecution(plan, adapFastCfg);

            const auto stabEvs = md::collectScheduledEventsForTest(plan, stabCfg, POINT{10, 10}, true);
            const auto resEvs = md::collectScheduledEventsForTest(plan, resCfg, POINT{10, 10}, true);
            const auto adEvs = md::collectScheduledEventsForTest(plan, adapFastCfg, POINT{10, 10}, true);
            const std::uint64_t resSchedHash = scheduleFingerprint(resEvs);

            double minGap = 1e9;
            const auto traces = extractStrokeTraces(plan, adapFastCfg, minGap);
            CHECK(traces.size() == plan.strokes.size());
            if (plan.strokes.size() > 1) {
                CHECK(minGap >= 48.0);
            }

            const double expectedSave = 3.0 * static_cast<double>(traces.size());
            CHECK(adEst.moveDurationMs == resEst.moveDurationMs);
            CHECK(adEst.dwellDurationMs == resEst.dwellDurationMs);
            CHECK(adEst.transitionDurationMs + expectedSave == resEst.transitionDurationMs);
            CHECK(adEst.durationMs + expectedSave == resEst.durationMs);
            checkStrokeTransitions1035(adEvs, traces.size(), 21, resSchedHash);

            if (rect.width() == 217 && rect.height() == 218) {
                CHECK(resSchedHash == scheduleFingerprint(stabEvs));
                CHECK(adEst.moveDurationMs == stabEst.moveDurationMs);
                CHECK(adEst.dwellDurationMs == stabEst.dwellDurationMs);
                CHECK(adEst.durationMs + expectedSave == stabEst.durationMs);
            }

            totStab += stabEst.durationMs;
            totRes += resEst.durationMs;
            totAdFast += adEst.durationMs;
            totStabM += stabEst.moveDurationMs;
            totStabD += stabEst.dwellDurationMs;
            totStabT += stabEst.transitionDurationMs;
            totAdM += adEst.moveDurationMs;
            totAdD += adEst.dwellDurationMs;
            totAdT += adEst.transitionDurationMs;

            double minCov = 100.0, maxErr = 0.0, maxTip = 0.0, minCorner = 100.0;
            double maxStartNom = 0.0, maxStartLd22 = 0.0;
            double maxBJoin = 0.0, maxBBowl11 = 0.0, maxBCrossGap = 0.0, maxBEnd = 0.0;
            const bool hasB = std::wcschr(text, L'B') != nullptr;
            for (const auto m : models) {
                const auto met = evaluateHypothesis(traces, m, false, true, 0, plan.glyphHeightPx);
                minCov = std::min(minCov, met.segmentCoveragePct);
                maxErr = std::max(maxErr, met.normGeoError);
                maxTip = std::max(maxTip, met.worstTipPx);
                minCorner = std::min(minCorner, met.corner25Pct);

                auto delayed = traces;
                for (auto& tr : delayed) {
                    tr.tDown += delayedPress.leftDownDelayMs;
                    const auto after = std::upper_bound(tr.moves.begin(), tr.moves.end(), tr.tDown,
                                                        [](double t, const auto& mv) { return t < mv.tMs; });
                    tr.moves.erase(tr.moves.begin(), after - 1);
                    tr.moves.front().tMs = tr.tDown;
                }
                for (size_t i = 0; i < traces.size(); ++i) {
                    const auto pred = sampleHypothesis(traces[i], m);
                    const auto dPred = sampleHypothesis(delayed[i], m);
                    if (!pred.empty()) maxStartNom = std::max(maxStartNom, traceDist(pred.front(), traces[i].intended.front()));
                    if (!dPred.empty()) maxStartLd22 = std::max(maxStartLd22, traceDist(dPred.front(), delayed[i].intended.front()));
                    if (pred.empty()) continue;
                    if (plan.strokeGlyphs[i] == 'B' && traces[i].intended.size() == 13) {
                        maxBEnd = std::max(maxBEnd, traceDist(pred.back(), traces[i].intended.back()));
                        const auto& s = traces[i].intended;
                        auto passIt = std::find_if(pred.begin(), pred.end(), [&](md::Vec2 p) {
                            return p.x >= (s[1].x + s[2].x) * 0.5;
                        });
                        std::vector<md::Vec2> head(pred.begin(), passIt != pred.end() ? passIt + 1 : pred.end());
                        maxBJoin = std::max(maxBJoin, tracePolyDist(s[1], head));
                        auto botIt = std::find_if(pred.begin(), pred.end(), [&](md::Vec2 p) {
                            return traceDist(p, s[8]) <= 4.0 || p.y > (s[1].y + s[7].y) * 0.5;
                        });
                        if (botIt != pred.end()) {
                            std::vector<md::Vec2> tail(botIt, pred.end());
                            maxBBowl11 = std::max(maxBBowl11, tracePolyDist(s[11], tail));
                            double crossGap = 1e9;
                            for (const auto& q : tail) crossGap = std::min(crossGap, traceSegDist(q, s[1], s[2]));
                            maxBCrossGap = std::max(maxBCrossGap, crossGap);
                        }
                    }
                }
            }
            if (hasB && rect.width() <= 218) {
                CHECK(maxBJoin <= 2.55 && maxBBowl11 <= 2.55 && maxBCrossGap <= 2.55 && maxBEnd <= 2.56);
            } else if (hasB) {
                CHECK(maxBJoin <= 2.75 && maxBBowl11 <= 2.75 && maxBCrossGap <= 2.75 && maxBEnd <= 2.75);
            }
            if (rect.width() == 290) {
                CHECK(minCov >= 99.9);
            }

            size_t connNom = 0, connDel = 0, connPol = 0;
            for (size_t li = 0; li < std::size(lags); ++li) {
                const auto rm = evaluateFullStreamTransitionRobustness(plan, adapFastCfg, lags[li]);
                if (li == 0) {
                    connNom = rm.unintendedConnectorCount;
                    CHECK(rm.unintendedConnectorCount == 0);
                } else if (li == 2) connDel = rm.unintendedConnectorCount;
                else if (li == 3) connPol = rm.unintendedConnectorCount;
            }
            std::printf("%dx%d %-18ls St=%5.0f(M=%.0f D=%.0f T=%.0f) AdF=%5.0f(%+4.0f M=%.0f D=%.0f T=%.0f) cov=%.1f cr=%.1f err=%.4f tip=%.2f st=%.2f(ld22=%.2f) B=%.2f/%.2f/%.2f/%.2f conn=%zu/%zu/%zu\n",
                        rect.width(), rect.height(), text,
                        stabEst.durationMs, stabEst.moveDurationMs, stabEst.dwellDurationMs, stabEst.transitionDurationMs,
                        adEst.durationMs, adEst.durationMs - stabEst.durationMs,
                        adEst.moveDurationMs, adEst.dwellDurationMs, adEst.transitionDurationMs,
                        minCov, minCorner, maxErr, maxTip, maxStartNom, maxStartLd22,
                        maxBJoin, maxBBowl11, maxBCrossGap, maxBEnd, connNom, connDel, connPol);
        }
        std::printf("%dx%d TOTAL Stable=%.0f (M=%.0f D=%.0f T=%.0f) | A_Res=%.0f (%+.0f) | AdFast=%.0f (%+.0f vs St; M=%.0f D=%.0f T=%.0f)\n",
                    rect.width(), rect.height(),
                    totStab, totStabM, totStabD, totStabT,
                    totRes, totRes - totStab,
                    totAdFast, totAdFast - totStab, totAdM, totAdD, totAdT);
    }
}

void testLoopClosureAndAdaptiveVertex1039() {
    using Profile = md::TimingProfile;
    const md::TimingConfig stabCfg = md::makeTimingPreset(Profile::SamplingClosurePrecision);
    const md::TimingConfig loopCfg = md::makeTimingPreset(Profile::SamplingLoopClosurePrecision);
    const md::TimingConfig avMotCfg = md::makeTimingPreset(Profile::SamplingAdaptiveVertexMotion);

    // 1. Validate independent preset derivations & 52/22/15/24/12/36/14 transitions.
    const md::TimingConfig* activeCfgs[] = {&stabCfg, &loopCfg, &avMotCfg};
    for (size_t i = 0; i < 3; ++i) {
        const auto& c = *activeCfgs[i];
        CHECK(c.version == 45 && c.interpolationMode == 10);
        CHECK(c.cruiseStepPx == 12.0 && c.moveStepMs == 6);
        CHECK(c.glyphSet == md::GlyphSet::GlyphPrecision);
        CHECK(c.precisionExperiment == md::PrecisionExperiment::GlyphPrecision);
        CHECK(c.glyphLod == md::GlyphLod::Original && !c.holdCtrlThroughout);
        CHECK(c.activeVertexProtection && c.reduceActiveVertexDwell && c.closurePrecision);
        CHECK(c.loopClosurePrecision == (i == 1));
        CHECK(c.adaptiveVertexMotion == (i == 2));
        CHECK(!c.resolutionAdaptive && !c.costAwareLayout);
        CHECK(c.initialSettleMs == 52 && c.prePressSettleMs == 22 && c.ctrlSettleMs == 15);
        CHECK(c.postPressSettleMs == 24 && c.releaseGapMs == 12 &&
              c.postReleaseSettleMs == 36 && c.finalSettleMs == 14);
    }
    CHECK(md::makeTimingPreset(Profile::SamplingAdaptiveFast).resolutionAdaptive);
    CHECK(md::makeTimingPreset(Profile::SamplingAdaptiveFast).postPressSettleMs == 21);

    // 2. Synthetic loop-closure accounting, min dwell, micro-retrace, and rounded duplicate-coordinate safety.
    {
        auto makeLoopPlan = [](md::Vec2 p4, md::Vec2 p5) {
            md::DrawingPlan p;
            p.targetRect = {0, 0, 120, 120};
            p.glyphWidthScalePx = 40.0;
            p.glyphHeightPx = 40.0;
            p.strokes = {{{20.0, 40.0}, {20.0, 20.0}, {46.0, 20.0}, {46.0, 60.0}, p4, p5}};
            p.strokeGlyphs = {'O'};
            p.totalInkPx = 150.0;
            return p;
        };
        auto strokeMoveSteps = [](const std::vector<md::ScheduledInputEvent>& evs) {
            struct Step { int x, y; double dt; };
            std::vector<Step> out;
            bool inS = false;
            size_t downIdx = 0;
            for (size_t i = 0; i < evs.size(); ++i) {
                if (evs[i].input.type == INPUT_MOUSE && (evs[i].input.mi.dwFlags & MOUSEEVENTF_LEFTDOWN)) {
                    inS = true;
                    downIdx = i;
                } else if (inS && evs[i].input.type == INPUT_MOUSE && (evs[i].input.mi.dwFlags & MOUSEEVENTF_MOVE)) {
                    out.push_back({evs[i].px, evs[i].py, 0.0});
                } else if (inS && evs[i].input.type == INPUT_MOUSE && (evs[i].input.mi.dwFlags & MOUSEEVENTF_LEFTUP)) {
                    break;
                }
            }
            (void)downIdx;
            return out;
        };
        // Normal loop closure: total vertex+departure duration stays conserved on exact transfer when non-floor-clamped.
        const auto normalPlan = makeLoopPlan({20.0, 60.0}, {20.0, 34.0});
        const auto stabEv = md::collectScheduledEventsForTest(normalPlan, stabCfg, POINT{0, 0}, false);
        const auto loopEv = md::collectScheduledEventsForTest(normalPlan, loopCfg, POINT{0, 0}, false);
        CHECK(!strokeMoveSteps(loopEv).empty());
        CHECK(stabEv.back().timestampMs < loopEv.back().timestampMs);
        // Rounded duplicate terminal coordinate: (20.4, 60.4) -> (19.8, 59.8) has Euclidean length 0.85px >= 0.4px
        // so it reaches pixel rounding (both round to (20, 60)); must NOT deduct departure dwell or invent extra wait.
        const auto dupPlan = makeLoopPlan({20.4, 60.4}, {19.8, 59.8});
        const auto dupStabEst = md::estimateExecution(dupPlan, stabCfg);
        const auto dupLoopEst = md::estimateExecution(dupPlan, loopCfg);
        const auto dupBalEst = md::estimateExecution(dupPlan, md::makeTimingPreset(Profile::SamplingBalanced));
        CHECK(dupLoopEst.durationMs >= dupStabEst.durationMs);
        CHECK(dupLoopEst.dwellDurationMs == dupStabEst.dwellDurationMs + 8.0 ||
              dupLoopEst.dwellDurationMs >= dupStabEst.dwellDurationMs);
        CHECK(dupBalEst.dwellDurationMs >= dupStabEst.dwellDurationMs &&
              dupBalEst.durationMs >= dupStabEst.durationMs);
        // Tiny sub-5.5px closing segment onto seam (no 8ms departure) leaves identical duration.
        const auto tinyLoop = makeLoopPlan({20.0, 44.0}, {20.0, 40.0});
        CHECK(md::estimateExecution(tinyLoop, loopCfg).dwellDurationMs ==
              md::estimateExecution(tinyLoop, stabCfg).dwellDurationMs);
    }

    // 3. Matrix verification across brief-prioritized phrases + compact size + phase variations.
    const md::ScreenRect rects[] = {
        {10, 570, 155, 715},  // 145x145 compact
        {25, 838, 242, 1056}, // 217x218 medium reference
        {20, 740, 310, 1030}, // 290x290 large
    };
    const wchar_t* phrases[] = {
        L"DO U GET IT?",
        L"OOOOOO DDDDDD",
        L"OOOOOOOO",
        L"DDDDDDDD",
        L"QQQQQQ 000000",
        L"BDBDBDB",
        L"LLLLSSSS 55559999",
        L"LS59BDB UFEAGQ",
        L"STOP FEEDING MID",
        L"I HAVE A BIG DICK",
        L"UNDERSTAND",
        L"BUY BKB",
        L"QQQQQQQQ 00000000 DDDDDDDD",
    };

    const TestHypothesis models[] = {
        TestHypothesis::Global33, TestHypothesis::Global38, TestHypothesis::Global40,
        TestHypothesis::Stroke495, TestHypothesis::Elapsed46, TestHypothesis::Coalesce50,
        TestHypothesis::Displacement3,
    };
    const SyntheticClientLagConfig lags[] = {
        {"Nominal"},
        {"Delayed24", 24.0, 12.0, 4.0, 0.0, 8.0, 0.0},
        {"Polled", 20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0},
    };

    std::printf("\n=== 1.0.39 Loop Closure Precision (A) & Adaptive Vertex Motion (B) Matrix ===\n");
    for (const auto& rect : rects) {
        double totDur[3] = {}, totMove[3] = {}, totDwell[3] = {}, totTrans[3] = {};
        double worstLL[3] = {}, maxGap[3] = {}, worstSpread[3] = {};
        size_t llHit[3] = {}, llTot[3] = {}, closHit[3] = {}, closTot[3] = {};
        size_t crHit[3] = {}, crTot[3] = {}, c50Hit[3] = {}, c50Tot[3] = {};
        size_t segHit[3] = {}, segTot[3] = {};
        double normErrSum[3] = {};
        size_t normErrN[3] = {};

        for (const wchar_t* text : phrases) {
            const auto plan = md::planDrawing(text, rect, stabCfg.glyphSet);
            const auto stabEvs = md::collectScheduledEventsForTest(plan, stabCfg, POINT{10, 10}, true);
            const std::uint64_t stabHash = scheduleFingerprint(stabEvs);
            const bool hasODQ0 = std::wcspbrk(text, L"ODQ0") != nullptr;

            for (size_t pi = 0; pi < 3; ++pi) {
                const auto& cfg = *activeCfgs[pi];
                const auto est = md::estimateExecution(plan, cfg);
                const auto evs = md::collectScheduledEventsForTest(plan, cfg, POINT{10, 10}, true);
                totDur[pi] += est.durationMs;
                totMove[pi] += est.moveDurationMs;
                totDwell[pi] += est.dwellDurationMs;
                totTrans[pi] += est.transitionDurationMs;

                if (pi == 1 && !hasODQ0) {
                    CHECK(scheduleFingerprint(evs) == stabHash);
                }
                if (pi == 2) {
                    // Experiment B preserves exact move, dwell, transition, and total durations and identical pixel coordinates.
                    const auto stabEst = md::estimateExecution(plan, stabCfg);
                    CHECK(est.durationMs == stabEst.durationMs);
                    CHECK(est.moveDurationMs == stabEst.moveDurationMs);
                    CHECK(est.dwellDurationMs == stabEst.dwellDurationMs);
                    CHECK(est.transitionDurationMs == stabEst.transitionDurationMs);
                    CHECK(evs.size() == stabEvs.size());
                    if (evs.size() == stabEvs.size()) {
                        for (size_t k = 0; k < evs.size(); ++k) {
                            CHECK(evs[k].input.type == stabEvs[k].input.type);
                            if (evs[k].input.type == INPUT_MOUSE) {
                                CHECK(evs[k].input.mi.dwFlags == stabEvs[k].input.mi.dwFlags);
                                CHECK(evs[k].px == stabEvs[k].px && evs[k].py == stabEvs[k].py);
                            }
                        }
                    }
                }

                double minGap = 1e9;
                const auto traces = extractStrokeTraces(plan, cfg, minGap);
                CHECK(traces.size() == plan.strokes.size());
                if (plan.strokes.size() > 1) CHECK(minGap >= 48.0);

                // Verify B closure invariants remain intact & unchanged in Experimental A.
                for (size_t si = 0; si < traces.size(); ++si) {
                    if (plan.strokeGlyphs[si] == 'B' && pi == 1) {
                        const auto stabTraces = extractStrokeTraces(plan, stabCfg, minGap);
                        CHECK(sameStrokeTiming(stabTraces[si], traces[si]));
                    }
                }

                // Verify Active Vertex interior postDwell >= 1ms (and >= 5ms whenever Stable >= 5ms) in Experiment B,
                // and exact departure matching on O/D/Q/0 pre-closure vertices in Experiment A.
                if (pi == 1) {
                    for (size_t si = 0; si < traces.size(); ++si) {
                        const char g = plan.strokeGlyphs[si];
                        if ((g != 'O' && g != 'D' && g != 'Q' && g != '0') || plan.strokes[si].size() < 6) continue;
                        const auto& tr = traces[si];
                        const auto& st = plan.strokes[si];
                        const size_t llVi = st.size() - 2;
                        const int vx = static_cast<int>(std::lround(st[llVi].x));
                        const int vy = static_cast<int>(std::lround(st[llVi].y));
                        const double outLen = std::hypot(st[llVi + 1].x - st[llVi].x, st[llVi + 1].y - st[llVi].y);
                        if (outLen >= 5.5) {
                            size_t k = 1;
                            while (k + 4 < tr.moves.size()) {
                                if (static_cast<int>(tr.moves[k].x) == vx && static_cast<int>(tr.moves[k].y) == vy &&
                                    static_cast<int>(tr.moves[k + 2].x) == vx && static_cast<int>(tr.moves[k + 2].y) == vy) {
                                    const double firstOutDt = tr.moves[k + 4].tMs - tr.moves[k + 3].tMs;
                                    CHECK(firstOutDt >= 8.0);
                                    break;
                                }
                                ++k;
                            }
                        }
                    }
                }
                if (pi == 2) {
                    for (const auto& tr : traces) {
                        for (size_t k = 1; k + 3 < tr.moves.size(); ++k) {
                            if (tr.moves[k].x == tr.moves[k + 2].x && tr.moves[k].y == tr.moves[k + 2].y &&
                                (tr.moves[k].x != tr.moves[k + 1].x || tr.moves[k].y != tr.moves[k + 1].y)) {
                                const double postDt = tr.moves[k + 3].tMs - tr.moves[k + 2].tMs;
                                CHECK(postDt >= 1.0);
                            }
                        }
                    }
                }

                for (const auto m : models) {
                    const auto met = evaluateHypothesis(traces, m, false, true, 0, plan.glyphHeightPx);
                    normErrSum[pi] += met.normGeoError;
                    ++normErrN[pi];
                    segHit[pi] += met.segSampleHits;
                    segTot[pi] += met.segSampleTrials;

                    const bool mp = (m == TestHypothesis::Global33 || m == TestHypothesis::Global38 || m == TestHypothesis::Global40);
                    const int nPh = mp ? 10 : 1;
                    for (int ph = 0; ph < nPh; ++ph) {
                        for (size_t si = 0; si < traces.size(); ++si) {
                            const auto& tr = traces[si];
                            const char g = plan.strokeGlyphs[si];
                            const auto pred = sampleHypothesis(tr, m, static_cast<double>(ph) / nPh);
                            for (size_t vi = 1; vi + 1 < tr.intended.size(); ++vi) {
                                double bestPt = 999.0;
                                for (const auto& q : pred) bestPt = std::min(bestPt, traceDist(q, tr.intended[vi]));
                                ++crTot[pi];
                                if (bestPt <= 2.5) ++crHit[pi];
                                if (m == TestHypothesis::Coalesce50) {
                                    ++c50Tot[pi];
                                    if (bestPt <= 2.5) ++c50Hit[pi];
                                }
                                if ((g == 'O' || g == 'D' || g == 'Q' || g == '0') &&
                                    tr.intended.size() >= 6 && vi + 2 == tr.intended.size()) {
                                    const double dLL = tracePolyDist(tr.intended[vi], pred);
                                    worstLL[pi] = std::max(worstLL[pi], dLL);
                                    ++llTot[pi];
                                    if (dLL <= 2.5) ++llHit[pi];
                                }
                            }
                            if ((g == 'O' || g == 'D' || g == 'Q' || g == '0') && tr.intended.size() >= 6 && pred.size() >= 4) {
                                const size_t headEnd = std::max<size_t>(2, pred.size() / 4);
                                const size_t tailStart = std::max(headEnd + 1, (pred.size() * 2) / 3);
                                double closeToOpen = 1e9;
                                for (size_t k = tailStart; k < pred.size(); ++k) {
                                    for (size_t h = 0; h + 1 < headEnd; ++h) {
                                        closeToOpen = std::min(closeToOpen, traceSegDist(pred[k], pred[h], pred[h + 1]));
                                    }
                                }
                                double openStartToClose = 1e9;
                                for (size_t k = tailStart; k + 1 < pred.size(); ++k) {
                                    openStartToClose = std::min(openStartToClose, traceSegDist(pred[0], pred[k], pred[k + 1]));
                                }
                                const double gap = std::max(closeToOpen, openStartToClose);
                                maxGap[pi] = std::max(maxGap[pi], gap);
                                ++closTot[pi];
                                if (gap <= 1.5 && !pred.empty() && traceDist(pred.back(), tr.intended.back()) <= 2.5) {
                                    ++closHit[pi];
                                }
                            }
                        }
                    }
                }
                const auto g33 = evaluateHypothesis(traces, TestHypothesis::Global33, false, false, 1, plan.glyphHeightPx);
                worstSpread[pi] = std::max(worstSpread[pi], g33.worstStrokeSpreadPx);

                for (size_t li = 0; li < std::size(lags); ++li) {
                    const auto rm = evaluateFullStreamTransitionRobustness(plan, cfg, lags[li]);
                    if (li == 0) CHECK(rm.unintendedConnectorCount == 0);
                }
            }
        }

        CHECK(llHit[1] >= llHit[0] && worstLL[1] <= worstLL[0] + 1e-9);
        CHECK(maxGap[1] <= 2.05 && maxGap[1] <= maxGap[0] + 1e-9 && closHit[1] + 5 >= closHit[0]);
        CHECK(c50Hit[2] > c50Hit[0] && crHit[2] >= crHit[0]);

        const char* names[] = {"Stable", "ExpA_Loop", "ExpB_AVMot"};
        for (size_t pi = 0; pi < 3; ++pi) {
            std::printf("%dx%d %-10s Tot=%5.0f(%+4.0f M=%.0f D=%.0f T=%.0f) LL=%5.2f%%(max=%.2f) Clos=%5.2f%%(gap=%.2f) Cr=%5.2f%% C50=%5.2f%% Cov=%6.2f%% err=%.4f spr=%.2f\n",
                        rect.width(), rect.height(), names[pi],
                        totDur[pi], totDur[pi] - totDur[0], totMove[pi], totDwell[pi], totTrans[pi],
                        llTot[pi] ? 100.0 * llHit[pi] / llTot[pi] : 100.0, worstLL[pi],
                        closTot[pi] ? 100.0 * closHit[pi] / closTot[pi] : 100.0, maxGap[pi],
                        100.0 * crHit[pi] / crTot[pi],
                        100.0 * c50Hit[pi] / c50Tot[pi],
                        100.0 * segHit[pi] / segTot[pi],
                        normErrN[pi] ? normErrSum[pi] / normErrN[pi] : 0.0,
                        worstSpread[pi]);
        }
    }
    std::printf("ALL LOOP CLOSURE & ADAPTIVE VERTEX CHECKS COMPLETED.\n");
}

void checkProductionTransitions(const md::DrawingPlan& plan, const md::TimingConfig& cfg) {
    const POINT restore{10, 10};
    const auto events = md::collectScheduledEventsForTest(plan, cfg, restore, true);
    const auto mouse = [](const auto& event, DWORD flag) {
        return event.input.type == INPUT_MOUSE && (event.input.mi.dwFlags & flag) != 0;
    };
    const auto ctrl = [](const auto& event, bool up) {
        return event.input.type == INPUT_KEYBOARD && event.input.ki.wVk == VK_CONTROL &&
               ((event.input.ki.dwFlags & KEYEVENTF_KEYUP) != 0) == up;
    };
    CHECK(events.size() >= 6);
    if (events.size() < 6) return;
    const size_t cleanup = events.size() - 3;
    CHECK(mouse(events[0], MOUSEEVENTF_LEFTUP) && ctrl(events[1], true));
    CHECK(mouse(events[cleanup], MOUSEEVENTF_LEFTUP) && ctrl(events[cleanup + 1], true));
    CHECK(mouse(events.back(), MOUSEEVENTF_MOVE) && events.back().px == restore.x && events.back().py == restore.y);
    CHECK(events[cleanup].timestampMs - events[cleanup - 1].timestampMs == cfg.finalSettleMs);
    size_t strokes = 0;
    double lastUp = events.front().timestampMs;
    bool drawing = false;
    for (size_t i = 2; i < cleanup; ++i) {
        const auto& ev = events[i];
        if (mouse(ev, MOUSEEVENTF_LEFTDOWN)) {
            CHECK(!drawing && strokes < plan.strokes.size() && i + 1 < cleanup);
            if (strokes >= plan.strokes.size() || i + 1 >= cleanup) return;
            const auto& move = events[i - 2];
            CHECK(mouse(move, MOUSEEVENTF_MOVE) && ctrl(events[i - 1], false));
            CHECK(move.px == std::lround(plan.strokes[strokes].front().x));
            CHECK(move.py == std::lround(plan.strokes[strokes].front().y));
            CHECK(move.timestampMs - lastUp == (strokes == 0 ? 0 : cfg.releaseGapMs + cfg.postReleaseSettleMs));
            CHECK(events[i - 1].timestampMs - move.timestampMs == (strokes == 0 ? cfg.initialSettleMs : cfg.prePressSettleMs));
            CHECK(ev.timestampMs - events[i - 1].timestampMs == cfg.ctrlSettleMs);
            CHECK(mouse(events[i + 1], MOUSEEVENTF_MOVE));
            CHECK(events[i + 1].timestampMs - ev.timestampMs >= cfg.postPressSettleMs);
            drawing = true;
            ++strokes;
        } else if (mouse(ev, MOUSEEVENTF_LEFTUP)) {
            CHECK(drawing && ctrl(events[i + 1], true));
            CHECK(events[i + 1].timestampMs - ev.timestampMs == cfg.releaseGapMs);
            lastUp = ev.timestampMs;
            drawing = false;
        }
    }
    CHECK(!drawing && strokes == plan.strokes.size());
}

void benchmarkProductionPriorityCorpus() {
    const md::ScreenRect rects[] = {{10, 570, 155, 715}, {25, 838, 242, 1056}, {20, 740, 310, 1030}};
    const wchar_t* phrases[] = {
        L"I HAVE A BIG DICK", L"DO U GET IT?", L"BDBDBDB", L"BBBBBB DDDDDD", L"OOOOOO QQQQQQ 000000",
        L"VVVVWWWW CCCCCCCC", L"IIIIHHHH EEEEFFFF", L"LLLLSSSS 55559999", L"STOP FEEDING MID", L"BUY BKB",
    };
    using Profile = md::TimingProfile;
    using Model = TestHypothesis;
    const auto profiles = {Profile::SamplingQuality, Profile::SamplingBalanced, Profile::SamplingFastMode};
    const std::pair<Model, const char*> models[] = {
        {Model::Global33, "Global33"}, {Model::Global38, "Global38"}, {Model::Global40, "Global40"},
        {Model::Stroke495, "Stroke495"}, {Model::Elapsed46, "Elapsed46"}, {Model::Coalesce50, "Coalesce50"},
        {Model::Displacement3, "Displacement3"},
    };
    const SyntheticClientLagConfig lags[] = {
        {"Nominal"}, {"Delayed24", 24.0, 12.0, 4.0, 0.0, 8.0, 0.0},
        {"Polled", 20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0},
    };

    std::printf("\n=== Production priority corpus (virtual schedule and offline sampling, not Dota 2) ===\n"
                "px|profile|phrase|strokes|total/move/dwell/transition/cruise ms|inputs/moves/keys/buttons|"
                "local returns / return-leg ms (small A-B-A proxy, included in move)|"
                "min start/junction/ink-end/final-near/segment %% within 2.5px|ink-closure hits/trials|"
                "max final/path/repeat-RMSE spread px|worst path model/glyph|"
                "nominal/delayed/polled connectors; nominal/delayed/polled missing start/end\n");
    for (const auto& rect : rects) {
        for (const auto profile : profiles) {
            const auto cfg = md::makeTimingPreset(profile);
            for (const auto* text : phrases) {
                const auto plan = md::planDrawing(text, rect, cfg);
                CHECK(!plan.strokes.empty() && plan.strokes.size() == plan.strokeGlyphs.size());
                if (plan.strokes.empty() || plan.strokes.size() != plan.strokeGlyphs.size()) continue;
                checkProductionTransitions(plan, cfg);
                const auto est = md::estimateExecution(plan, cfg);
                double gap = 0.0;
                const auto traces = extractStrokeTraces(plan, cfg, gap);
                CHECK(traces.size() == plan.strokes.size());
                if (traces.size() != plan.strokes.size()) continue;

                std::vector<size_t> repeatGroups(traces.size());
                size_t returns = 0;
                double returnMs = 0.0;
                for (size_t i = 0; i < traces.size(); ++i) {
                    const auto& tr = traces[i];
                    const auto& shape = tr.intended;
                    repeatGroups[i] = i;
                    for (size_t j = 0; j < i; ++j) {
                        const auto& prior = traces[j].intended;
                        if (plan.strokeGlyphs[i] != plan.strokeGlyphs[j] || shape.size() != prior.size()) continue;
                        const md::Vec2 delta{shape[0].x - prior[0].x, shape[0].y - prior[0].y};
                        if (std::equal(shape.begin(), shape.end(), prior.begin(), [&](auto a, auto b) {
                                return traceDist(a, {b.x + delta.x, b.y + delta.y}) < 1e-6;
                            })) {
                            repeatGroups[i] = repeatGroups[j];
                            break;
                        }
                    }
                    const auto& moves = tr.moves;
                    for (size_t k = 2; k < moves.size(); ++k) {
                        const double hop = std::hypot(moves[k - 1].x - moves[k].x, moves[k - 1].y - moves[k].y);
                        if (hop > 0.0 && hop <= 4.5 && moves[k].x == moves[k - 2].x && moves[k].y == moves[k - 2].y) {
                            ++returns;
                            returnMs += moves[k].tMs - moves[k - 1].tMs;
                        }
                    }
                }

                double start = 100.0, join = 100.0, end = 100.0, finalNear = 100.0, segment = 100.0;
                double worstFinal = 0.0, worstPath = -1.0, repeatSpread = 0.0;
                size_t closureHits = 0, closureTrials = 0;
                const char* worstModel = "-";
                char worstGlyph = '-';
                for (const auto& [model, name] : models) {
                    const auto m = evaluateHypothesis(traces, model, false, false, 0, 0.0, &repeatGroups);
                    start = std::min(start, m.start25Pct);
                    join = std::min(join, m.corner25Pct);
                    end = std::min(end, m.end25Pct);
                    finalNear = std::min(finalNear, 100.0 * m.finalNearHits / m.strokeTrials);
                    segment = std::min(segment, m.segmentCoveragePct);
                    closureHits += m.inkClosureHits;
                    closureTrials += m.inkClosureTrials;
                    worstFinal = std::max(worstFinal, m.worstFinalPx);
                    repeatSpread = std::max(repeatSpread, m.worstStrokeSpreadPx);
                    if (m.worstPathPx > worstPath) {
                        worstPath = m.worstPathPx;
                        worstModel = name;
                        worstGlyph = plan.strokeGlyphs[m.worstPathStroke];
                    }
                }

                FullStreamMetrics lag[std::size(lags)];
                for (size_t li = 0; li < std::size(lags); ++li) {
                    lag[li] = evaluateFullStreamTransitionRobustness(plan, cfg, lags[li]);
                }
                std::printf("%dx%d|%ls|%ls|%zu|%.0f/%.0f/%.0f/%.0f/%.0f|%zu/%zu/%zu/%zu|%zu/%.0f|"
                            "%.2f/%.2f/%.2f/%.2f/%.2f|%zu/%zu|%.2f/%.2f/%.2f|%s/%c|%zu/%zu/%zu;%zu/%zu,%zu/%zu,%zu/%zu\n",
                            rect.width(), rect.height(), md::timingProfileKeyName(profile), text, traces.size(),
                            est.durationMs, est.moveDurationMs, est.dwellDurationMs, est.transitionDurationMs,
                            est.cruiseDurationMs, est.inputEvents, est.moveEvents, est.keyEvents, est.mouseButtonEvents,
                            returns, returnMs, start, join, end, finalNear, segment, closureHits, closureTrials,
                            worstFinal, worstPath, repeatSpread, worstModel, worstGlyph,
                            lag[0].unintendedConnectorCount, lag[1].unintendedConnectorCount, lag[2].unintendedConnectorCount,
                            lag[0].missingStarts, lag[0].missingEndpoints, lag[1].missingStarts, lag[1].missingEndpoints,
                            lag[2].missingStarts, lag[2].missingEndpoints);
                for (const auto& m : lag) CHECK(m.unintendedConnectorCount == 0);
                CHECK(lag[0].missingStarts == 0 && lag[0].missingEndpoints == 0);
                CHECK(lag[1].missingStarts == 0 && lag[1].missingEndpoints == 0);
            }
        }
    }
}

void testProductionProfiles1042() {
    using Profile = md::TimingProfile;
    const md::TimingConfig loop1039Cfg = md::makeTimingPreset(Profile::SamplingLoopClosurePrecision);
    const md::TimingConfig qualityCfg  = md::makeTimingPreset(Profile::SamplingQuality);
    const md::TimingConfig balancedCfg = md::makeTimingPreset(Profile::SamplingBalanced);
    const md::TimingConfig fastCfg     = md::makeTimingPreset(Profile::SamplingFastMode);

    // 1. Validate production profile presets, defaults, and shared pen-up transitions.
    CHECK(md::TimingConfig{}.version == 45);
    const md::TimingConfig* prodCfgs[] = {&qualityCfg, &balancedCfg, &fastCfg};
    for (size_t i = 0; i < 3; ++i) {
        const auto& c = *prodCfgs[i];
        CHECK(c.version == 45 && c.interpolationMode == 10);
        CHECK(c.moveStepMs == 6);
        CHECK(c.glyphSet == md::GlyphSet::GlyphPrecision);
        CHECK(c.precisionExperiment == md::PrecisionExperiment::GlyphPrecision);
        CHECK(!c.holdCtrlThroughout && c.holdCtrlMoveToPressMs == -1);
        CHECK(c.activeVertexProtection && c.closurePrecision && c.loopClosurePrecision);
        CHECK(c.closureAccountingAudit);
        CHECK(!c.bevelPrecision && !c.bevelPrecisionV2 && !c.strokeDirectionOptimization);
        CHECK(!c.resolutionAdaptive && !c.adaptiveVertexMotion);
        CHECK(c.initialSettleMs == 52 && c.prePressSettleMs == 22 && c.ctrlSettleMs == 15);
        CHECK(c.postPressSettleMs == (i == 2 ? 21 : 24));
        CHECK(c.releaseGapMs == 12 && c.postReleaseSettleMs == 36 && c.finalSettleMs == 14);
    }
    CHECK(qualityCfg.selectiveQualityPrecision && !qualityCfg.reduceActiveVertexDwell &&
          !qualityCfg.fastSelectivePrecision && !qualityCfg.costAwareLayout &&
          qualityCfg.glyphLod == md::GlyphLod::Original && std::abs(qualityCfg.cruiseStepPx - 9.8) < 1e-9);
    CHECK(!balancedCfg.selectiveQualityPrecision && balancedCfg.reduceActiveVertexDwell &&
          !balancedCfg.fastSelectivePrecision && !balancedCfg.costAwareLayout &&
          balancedCfg.glyphLod == md::GlyphLod::Original && std::abs(balancedCfg.cruiseStepPx - 12.0) < 1e-9);
    CHECK(!fastCfg.selectiveQualityPrecision && fastCfg.reduceActiveVertexDwell &&
          fastCfg.fastSelectivePrecision && fastCfg.costAwareLayout &&
          fastCfg.glyphLod == md::GlyphLod::Original && std::abs(fastCfg.cruiseStepPx - 12.0) < 1e-9);

    // 2. Verify Balanced == 1.0.39A bit-for-bit on unaffected glyphs, and verify P/R/6/8/B/? accounting audit.
    const md::ScreenRect refRect{25, 838, 242, 1056};
    for (const wchar_t* text : {
             L"OOOOOO DDDDDD", L"QQQQQQ 000000", L"LLLLSSSS 55559999", L"9999",
             L"AAAA", L"UAGQ", L"UUUU KKKK GGGG"}) {
        const auto plan = md::planDrawing(text, refRect, balancedCfg);
        const auto est1039 = md::estimateExecution(plan, loop1039Cfg);
        const auto estBal = md::estimateExecution(plan, balancedCfg);
        const auto ev1039 = md::collectScheduledEventsForTest(plan, loop1039Cfg, POINT{10, 10}, true);
        const auto evBal = md::collectScheduledEventsForTest(plan, balancedCfg, POINT{10, 10}, true);
        CHECK(estBal.durationMs == est1039.durationMs);
        CHECK(estBal.moveDurationMs == est1039.moveDurationMs);
        CHECK(estBal.dwellDurationMs == est1039.dwellDurationMs);
        CHECK(estBal.transitionDurationMs == est1039.transitionDurationMs);
        CHECK(scheduleFingerprint(evBal) == scheduleFingerprint(ev1039));
    }
    {
        const auto plan = md::planDrawing(L"EF", refRect, balancedCfg);
        double gap = 0.0;
        const auto prior = extractStrokeTraces(plan, loop1039Cfg, gap);
        const auto now = extractStrokeTraces(plan, balancedCfg, gap);
        CHECK(prior.size() == 4 && now.size() == 4);
        if (prior.size() == 4 && now.size() == 4) {
            for (size_t si : {size_t{1}, size_t{3}}) {
                const auto& moves = now[si].moves;
                CHECK(moves.size() >= 3);
                if (moves.size() < 3) continue;
                CHECK(moves[1].x > moves[0].x && moves[1].x - moves[0].x <= 2.0);
                CHECK(moves[1].y == moves[0].y && moves[2].x == moves[0].x && moves[2].y == moves[0].y);
                CHECK(moves[2].tMs > moves[1].tMs && moves[1].tMs - moves[0].tMs >= balancedCfg.postPressSettleMs);
                CHECK(prior[si].moves.size() >= 3 && prior[si].moves[2].x > prior[si].moves[0].x);
                CHECK(moves.back().x == prior[si].moves.back().x && moves.back().y == prior[si].moves.back().y);
            }
        }
    }
    {
        const auto plan = md::planDrawing(L"IQ", refRect, qualityCfg);
        double gap = 0.0;
        const auto traces = extractStrokeTraces(plan, qualityCfg, gap);
        CHECK(traces.size() == 3);
        if (traces.size() == 3) for (const size_t si : {size_t{0}, size_t{2}}) {
            const auto& tail = traces[si];
            const md::Vec2 tip{std::round(tail.intended.back().x), std::round(tail.intended.back().y)};
            const auto isTip = [&](const auto& m) { return m.x == tip.x && m.y == tip.y; };
            const auto first = std::find_if(tail.moves.begin(), tail.moves.end(), isTip);
            CHECK(first != tail.moves.end() && isTip(tail.moves.back()));
            if (first != tail.moves.end()) {
                bool backedUp = false;
                for (auto it = first + 1; it != tail.moves.end(); ++it) {
                    const md::Vec2 p{it->x, it->y};
                    backedUp |= !isTip(*it);
                    CHECK(traceSegDist(p, tail.intended.front(), tail.intended.back()) <= 0.72);
                    CHECK(traceDist(p, tip) <= 4.5);
                }
                CHECK(backedUp && tail.tUp > tail.moves.back().tMs);
            }
        }
    }
    for (const wchar_t* fixedText : {L"PPPP", L"RRRR", L"6666", L"8888", L"BBBB", L"DO U GET IT?"}) {
        const auto plan = md::planDrawing(fixedText, refRect, balancedCfg);
        const auto est1039 = md::estimateExecution(plan, loop1039Cfg);
        const auto estBal = md::estimateExecution(plan, balancedCfg);
        // Removing unmatched 8ms departure deduction at RedundantInteriorSeam / LoopClosure middle bar / bevel post-turn
        // restores the lost junction dwell & Active Vertex micro-retrace (retrace splits into Move + Dwell).
        CHECK(estBal.durationMs > est1039.durationMs);
        CHECK((estBal.moveDurationMs + estBal.dwellDurationMs) >
              (est1039.moveDurationMs + est1039.dwellDurationMs));
        CHECK(estBal.moveDurationMs >= est1039.moveDurationMs);
        CHECK(estBal.transitionDurationMs == est1039.transitionDurationMs);
    }

    // The real overlay preview and a fresh execution-time plan both use the active timing.
    {
        const wchar_t* text = L"BUY BKB UNDERSTAND";
        md::InputOverlay overlay;
        CHECK(overlay.create(GetModuleHandleW(nullptr)));
        overlay.showForMinimap(refRect, {0, 0, 1920, 1080}, text, fastCfg);
        const auto pA = overlay.cachedPlan();
        overlay.destroy();
        const auto pB = md::planDrawing(text, refRect, fastCfg);
        auto unoptimized = fastCfg;
        unoptimized.costAwareLayout = false;
        CHECK(planFingerprint(pA) == planFingerprint(pB));
        CHECK(md::estimateExecution(pB, fastCfg).durationMs <=
              md::estimateExecution(md::planDrawing(text, refRect, unoptimized), fastCfg).durationMs);
    }

    // 3. Full 3-size x 11-phrase production comparison matrix across Quality, Balanced, Fast vs 1.0.39A.
    const md::ScreenRect rects[] = {
        {10, 570, 155, 715},  // 145x145 compact
        {25, 838, 242, 1056}, // 217x218 medium reference
        {20, 740, 310, 1030}, // 290x290 large
    };
    const wchar_t* phrases[] = {
        L"DO U GET IT?",
        L"OOOOOO DDDDDD",
        L"QQQQQQ 000000",
        L"BDBDBDB",
        L"LLLLSSSS 55559999",
        L"LS59BDB UFEAGQ",
        L"STOP FEEDING MID",
        L"I HAVE A BIG DICK",
        L"UNDERSTAND",
        L"BUY BKB",
        L"PPPP RRRR 6666 8888",
    };
    const struct { const char* name; md::TimingConfig cfg; } profiles[] = {
        {"1.0.39A", loop1039Cfg},
        {"Quality", qualityCfg},
        {"Balanced", balancedCfg},
        {"Fast", fastCfg},
    };
    const TestHypothesis models[] = {
        TestHypothesis::Global33, TestHypothesis::Global38, TestHypothesis::Global40,
        TestHypothesis::Stroke495, TestHypothesis::Elapsed46, TestHypothesis::Coalesce50,
        TestHypothesis::Displacement3,
    };
    const SyntheticClientLagConfig lags[] = {
        {"Nominal"},
        {"Delayed24", 24.0, 12.0, 4.0, 0.0, 8.0, 0.0},
        {"Polled", 20.0, 10.0, 4.0, 0.0, 6.0, 1000.0 / 30.0},
    };

    std::printf("\n=== 1.0.42 Production Profiles Matrix (Quality / Balanced / Fast vs 1.0.39A) ===\n");
    struct FocusStat { size_t crHit = 0, crTot = 0; };
    FocusStat focus217[4][128]{};

    for (size_t ri = 0; ri < std::size(rects); ++ri) {
        const auto& rect = rects[ri];
        double totDur[4] = {}, totMove[4] = {}, totDwell[4] = {}, totTrans[4] = {};
        double maxGap[4] = {}, worstSpread[4] = {}, normErrSum[4] = {};
        size_t crHit[4] = {}, crTot[4] = {}, endHit[4] = {}, endTot[4] = {};
        size_t closHit[4] = {}, closTot[4] = {}, segHit[4] = {}, segTot[4] = {}, normErrN[4] = {};

        for (const wchar_t* text : phrases) {
            for (size_t pi = 0; pi < 4; ++pi) {
                const auto& cfg = profiles[pi].cfg;
                const auto plan = md::planDrawing(text, rect, cfg);
                if (pi > 0) checkProductionTransitions(plan, cfg);
                const auto est = md::estimateExecution(plan, cfg);
                totDur[pi] += est.durationMs;
                totMove[pi] += est.moveDurationMs;
                totDwell[pi] += est.dwellDurationMs;
                totTrans[pi] += est.transitionDurationMs;

                double minGap = 1e9;
                const auto traces = extractStrokeTraces(plan, cfg, minGap);
                CHECK(traces.size() == plan.strokes.size());
                if (plan.strokes.size() > 1) CHECK(minGap >= 48.0);

                for (const auto m : models) {
                    const auto met = evaluateHypothesis(traces, m, false, true, 0, plan.glyphHeightPx);
                    normErrSum[pi] += met.normGeoError;
                    ++normErrN[pi];
                    segHit[pi] += met.segSampleHits;
                    segTot[pi] += met.segSampleTrials;

                    const bool mp = (m == TestHypothesis::Global33 || m == TestHypothesis::Global38 || m == TestHypothesis::Global40);
                    const int nPh = mp ? 10 : 1;
                    for (int ph = 0; ph < nPh; ++ph) {
                        for (size_t si = 0; si < traces.size(); ++si) {
                            const auto& tr = traces[si];
                            const unsigned char g = static_cast<unsigned char>(plan.strokeGlyphs[si]);
                            const auto pred = sampleHypothesis(tr, m, static_cast<double>(ph) / nPh);
                            for (size_t vi = 1; vi + 1 < tr.intended.size(); ++vi) {
                                double bestPt = 999.0;
                                for (const auto& q : pred) bestPt = std::min(bestPt, traceDist(q, tr.intended[vi]));
                                ++crTot[pi];
                                if (bestPt <= 2.5) ++crHit[pi];
                                if (ri == 1 && g < 128) {
                                    ++focus217[pi][g].crTot;
                                    if (bestPt <= 2.5) ++focus217[pi][g].crHit;
                                }
                            }
                            if (!pred.empty()) {
                                ++endTot[pi];
                                if (traceDist(pred.back(), tr.intended.back()) <= 2.5) ++endHit[pi];
                            }
                            if ((g == 'O' || g == 'D' || g == 'Q' || g == '0') && tr.intended.size() >= 6 && pred.size() >= 4) {
                                const size_t headEnd = std::max<size_t>(2, pred.size() / 4);
                                const size_t tailStart = std::max(headEnd + 1, (pred.size() * 2) / 3);
                                double closeToOpen = 1e9;
                                for (size_t k = tailStart; k < pred.size(); ++k) {
                                    for (size_t h = 0; h + 1 < headEnd; ++h) {
                                        closeToOpen = std::min(closeToOpen, traceSegDist(pred[k], pred[h], pred[h + 1]));
                                    }
                                }
                                double openStartToClose = 1e9;
                                for (size_t k = tailStart; k + 1 < pred.size(); ++k) {
                                    openStartToClose = std::min(openStartToClose, traceSegDist(pred[0], pred[k], pred[k + 1]));
                                }
                                const double gap = std::max(closeToOpen, openStartToClose);
                                maxGap[pi] = std::max(maxGap[pi], gap);
                                ++closTot[pi];
                                if (gap <= 1.5 && !pred.empty() && traceDist(pred.back(), tr.intended.back()) <= 2.5) {
                                    ++closHit[pi];
                                }
                            }
                        }
                    }
                }
                const auto g33 = evaluateHypothesis(traces, TestHypothesis::Global33, false, false, 1, plan.glyphHeightPx);
                worstSpread[pi] = std::max(worstSpread[pi], g33.worstStrokeSpreadPx);

                for (const auto& lag : lags) {
                    const auto rm = evaluateFullStreamTransitionRobustness(plan, cfg, lag);
                    if (rm.unintendedConnectorCount != 0) {
                        std::fprintf(stderr, "1.0.42 trace %ls %dx%d %s %s connectors=%zu\n",
                                     text, rect.width(), rect.height(), profiles[pi].name, lag.name, rm.unintendedConnectorCount);
                    }
                    CHECK(rm.unintendedConnectorCount == 0);
                }
            }
        }

        const double qCr = 100.0 * crHit[1] / crTot[1];
        const double bCr = 100.0 * crHit[2] / crTot[2];
        const double fClos = 100.0 * closHit[3] / closTot[3];
        const double fCov = 100.0 * segHit[3] / segTot[3];
        const double bClos = 100.0 * closHit[2] / closTot[2];
        const double bCov = 100.0 * segHit[2] / segTot[2];
        CHECK(qCr > bCr && qCr >= 94.0);
        CHECK(maxGap[1] <= 1.05 && closHit[1] >= closHit[0] && segHit[1] == segTot[1]);
        CHECK(maxGap[2] <= 1.05 && closHit[2] >= closHit[0] && bClos >= 99.0 && bCov >= 99.9);
        CHECK(maxGap[3] <= 1.05 && fClos >= 99.5 && fCov >= 99.5);

        for (size_t pi = 0; pi < 4; ++pi) {
            std::printf("%dx%d %-8s Tot=%5.0f(%+5.1f%% M=%5.0f D=%5.0f T=%5.0f) Cr=%5.2f%% End=%5.2f%% Clos=%5.2f%%(gap=%.2f) Cov=%6.2f%% err=%.5f spr=%.2f\n",
                        rect.width(), rect.height(), profiles[pi].name,
                        totDur[pi], 100.0 * (totDur[pi] - totDur[2]) / totDur[2],
                        totMove[pi], totDwell[pi], totTrans[pi],
                        100.0 * crHit[pi] / crTot[pi],
                        100.0 * endHit[pi] / endTot[pi],
                        100.0 * closHit[pi] / closTot[pi], maxGap[pi],
                        100.0 * segHit[pi] / segTot[pi],
                        normErrN[pi] ? normErrSum[pi] / normErrN[pi] : 0.0,
                        worstSpread[pi]);
        }
    }
    std::printf("--- 217x218 Focus Glyph Corners (Quality / Balanced / Fast vs 1.0.39A) ---\n");
    for (char g : {'O', 'D', 'Q', '0', 'B', 'P', 'R', '6', '8', '9', 'L', 'U', 'S', '5'}) {
        const auto ug = static_cast<unsigned char>(g);
        if (focus217[2][ug].crTot == 0) continue;
        std::printf("  '%c': 39A=%.2f%% Q=%.2f%% B=%.2f%% F=%.2f%%\n", g,
                    100.0 * focus217[0][ug].crHit / focus217[0][ug].crTot,
                    100.0 * focus217[1][ug].crHit / focus217[1][ug].crTot,
                    100.0 * focus217[2][ug].crHit / focus217[2][ug].crTot,
                    100.0 * focus217[3][ug].crHit / focus217[3][ug].crTot);
    }
    // Test each timing candidate independently against the same Balanced plan and lag models.
    const auto transitionPlan = md::planDrawing(L"I HAVE A BIG DICK", refRect, balancedCfg);
    const auto transitionBase = md::estimateExecution(transitionPlan, balancedCfg);
    for (const auto& [releaseExtra, pressExtra] : {std::pair{0, 0}, std::pair{4, 0}, std::pair{0, 5}}) {
        auto candidate = balancedCfg;
        candidate.postReleaseSettleMs += releaseExtra;
        candidate.prePressSettleMs += pressExtra;
        checkProductionTransitions(transitionPlan, candidate);
        const auto est = md::estimateExecution(transitionPlan, candidate);
        CHECK(est.moveDurationMs == transitionBase.moveDurationMs && est.dwellDurationMs == transitionBase.dwellDurationMs);
        CHECK(est.durationMs - transitionBase.durationMs ==
              (releaseExtra + pressExtra) * static_cast<double>(transitionPlan.strokes.size() - 1));
        size_t connectors = 0;
        for (const auto& lag : lags) connectors += evaluateFullStreamTransitionRobustness(transitionPlan, candidate, lag).unintendedConnectorCount;
        CHECK(connectors == 0);
        std::printf("Candidate release=%d press=%d duration=%.0f ms (%+.0f) modeled connectors=%zu\n",
                    candidate.releaseGapMs + candidate.postReleaseSettleMs,
                    candidate.prePressSettleMs + candidate.ctrlSettleMs,
                    est.durationMs, est.durationMs - transitionBase.durationMs, connectors);
    }

    // Report sampled path completeness (not merely the final reported cursor)
    // and bidirectional shape error, so missing legs and corner cutting are visible.
    struct GlyphAudit {
        size_t strokes = 0, starts = 0, ends = 0, vertices = 0, retained = 0;
        size_t finalNear = 0, covered = 0, coverageTrials = 0;
        double worstPx = 0.0, worstFinal = -1.0;
        md::Vec2 finalSample{}, finalTarget{};
    };
    const char focus[] = "VWCBD";
    for (const auto& rect : rects) {
        for (size_t pi = 1; pi < std::size(profiles); ++pi) {
            const auto& cfg = profiles[pi].cfg;
            GlyphAudit glyphs[128]{};
            for (const auto* text : {L"ABCDEF", L"GHIJKL", L"MNOPQR", L"STUVWX", L"YZ0123", L"456789",
                                      L"VVVVWWWW CCCCCCCC", L"BBBBBB DDDDDD", L"IIIIHHHH EEEEFFFF",
                                      L"OOOOOO QQQQQQ 000000"}) {
                const auto plan = md::planDrawing(text, rect, cfg);
                checkProductionTransitions(plan, cfg);
                double unusedGap = 0.0;
                const auto traces = extractStrokeTraces(plan, cfg, unusedGap);
                CHECK(traces.size() == plan.strokeGlyphs.size());
                if (traces.size() != plan.strokeGlyphs.size()) continue;
                for (const auto& lag : lags) {
                    const auto count = evaluateFullStreamTransitionRobustness(plan, cfg, lag).unintendedConnectorCount;
                    if (count != 0) {
                        std::fprintf(stderr, "1.0.42 glyph audit %ls %dx%d %s %s connectors=%zu\n",
                                     text, rect.width(), rect.height(), profiles[pi].name, lag.name, count);
                    }
                    CHECK(count == 0);
                }
                for (size_t si = 0; si < traces.size(); ++si) {
                    const auto& tr = traces[si];
                    const auto g = static_cast<unsigned char>(plan.strokeGlyphs[si]);
                    CHECK(g < std::size(glyphs));
                    if (g >= std::size(glyphs)) continue;
                    auto& stat = glyphs[g];
                    for (const auto model : models) {
                        const bool phased = model == TestHypothesis::Global33 || model == TestHypothesis::Global38 ||
                                            model == TestHypothesis::Global40;
                        const int phases = phased ? 10 : 1;
                        for (int k = 0; k < phases; ++k) {
                            const auto pred = sampleHypothesis(tr, model, static_cast<double>(k) / phases);
                            ++stat.strokes;
                            CHECK(!pred.empty());
                            if (pred.empty()) continue;
                            const auto& intended = tr.intended;
                            stat.starts += tracePolyDist(intended.front(), pred) <= 2.5;
                            stat.ends += tracePolyDist(intended.back(), pred) <= 2.5;
                            const double finalError = traceDist(pred.back(), intended.back());
                            stat.finalNear += finalError <= 2.5;
                            if (finalError > stat.worstFinal) {
                                stat.worstFinal = finalError;
                                stat.finalSample = pred.back();
                                stat.finalTarget = intended.back();
                            }
                            for (size_t vi = 0; vi < intended.size(); ++vi) {
                                const double miss = tracePolyDist(intended[vi], pred);
                                stat.worstPx = std::max(stat.worstPx, miss);
                                if (vi > 0) {
                                    const auto& a = intended[vi - 1];
                                    const auto& b = intended[vi];
                                    for (double f : {0.25, 0.50, 0.75}) {
                                        ++stat.coverageTrials;
                                        const md::Vec2 point{a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f};
                                        stat.covered += tracePolyDist(point, pred) <= 2.5;
                                    }
                                }
                                if (vi > 0 && vi + 1 < intended.size()) {
                                    ++stat.vertices;
                                    stat.retained += miss <= 2.5;
                                }
                            }
                            for (const auto& point : pred) {
                                stat.worstPx = std::max(stat.worstPx, tracePolyDist(point, intended));
                            }
                        }
                    }
                }
            }
            char worstGlyph = 0;
            double worstPx = -1.0;
            for (const char key : std::string_view{"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"}) {
                const auto& stat = glyphs[static_cast<unsigned char>(key)];
                CHECK(stat.strokes > 0);
                if (stat.worstPx > worstPx) {
                    worstPx = stat.worstPx;
                    worstGlyph = key;
                }
            }
            std::printf("Glyph audit %dx%d %-8s A-Z/0-9 worst=%c %.2fpx\n",
                        rect.width(), rect.height(), profiles[pi].name, worstGlyph, worstPx);
            for (const char key : std::string_view{focus}) {
                const auto& stat = glyphs[static_cast<unsigned char>(key)];
                std::printf("  %c start=%5.2f%% ink-end=%5.2f%% corners=%5.2f%% segment=%5.2f%% worst=%.2fpx "
                            "final-near=%5.2f%% worst-final=%.2fpx at (%.1f,%.1f) vs (%.1f,%.1f)\n",
                            key, 100.0 * stat.starts / stat.strokes, 100.0 * stat.ends / stat.strokes,
                            100.0 * stat.retained / stat.vertices, 100.0 * stat.covered / stat.coverageTrials, stat.worstPx,
                            100.0 * stat.finalNear / stat.strokes, stat.worstFinal,
                            stat.finalSample.x, stat.finalSample.y, stat.finalTarget.x, stat.finalTarget.y);
            }
        }
    }

    // Isolate LOD with identical timing and fixed layout. Original geometry is
    // preserved, while the legacy simplification removes actual B/D vertices.
    auto original = fastCfg;
    original.costAwareLayout = false;
    auto adaptive = original;
    adaptive.glyphLod = md::GlyphLod::Adaptive;
    const auto originalPlan = md::planDrawing(L"BBBBBB DDDDDD", rects[0], original);
    const auto adaptivePlan = md::planDrawing(L"BBBBBB DDDDDD", rects[0], adaptive);
    const auto standardPlan = md::planDrawing(L"BBBBBB DDDDDD", rects[0], balancedCfg);
    CHECK(planFingerprint(originalPlan) == planFingerprint(standardPlan));
    CHECK(originalPlan.strokes.size() == adaptivePlan.strokes.size());
    CHECK(adaptivePlan.totalInkPx < originalPlan.totalInkPx);
    std::printf("Fast compact B/D LOD-only: original %.0f ms / adaptive %.0f ms; original %.2f px / adaptive %.2f px ink\n",
                md::estimateExecution(originalPlan, original).durationMs, md::estimateExecution(adaptivePlan, adaptive).durationMs,
                originalPlan.totalInkPx, adaptivePlan.totalInkPx);
    std::printf("ALL 1.0.42 PRODUCTION PROFILE CHECKS COMPLETED.\n");
}

void testFastExposedUTerminalReturn() {
    const auto timing = md::makeTimingPreset(md::TimingProfile::SamplingFastMode);
    for (const md::ScreenRect rect : {md::ScreenRect{10, 565, 155, 710},
                                    md::ScreenRect{15, 847, 232, 1065},
                                    md::ScreenRect{15, 811, 269, 1065}}) {
        const auto plan = md::planDrawing(L"BUY BKB", rect, timing);
        const auto match = std::find(plan.strokeGlyphs.begin(), plan.strokeGlyphs.end(), 'U');
        CHECK(match != plan.strokeGlyphs.end());
        if (match == plan.strokeGlyphs.end()) continue;
        const auto u = static_cast<size_t>(match - plan.strokeGlyphs.begin());
        const auto& tip = plan.strokes[u].back();
        const auto& rail = plan.strokes[u][plan.strokes[u].size() - 2];
        CHECK(rail.y > tip.y + 12.0);
        const auto schedule = md::collectScheduledEventsForTest(plan, timing, {50, 50});
        std::vector<md::ScheduledInputEvent> moves;
        size_t si = 0;
        bool held = false, checked = false;
        for (const auto& ev : schedule) {
            if (ev.input.type != INPUT_MOUSE) continue;
            const DWORD flags = ev.input.mi.dwFlags;
            if (flags & MOUSEEVENTF_LEFTDOWN) held = true;
            if (held && si == u && (flags & MOUSEEVENTF_MOVE)) moves.push_back(ev);
            if ((flags & MOUSEEVENTF_LEFTUP) && held) {
                held = false;
                if (si++ != u) continue;
                CHECK(moves.size() >= 3);
                if (moves.size() < 3) break;
                const auto& arrival = moves[moves.size() - 3];
                const auto& retrace = moves[moves.size() - 2];
                const auto& final = moves.back();
                const auto x = std::lround(tip.x), y = std::lround(tip.y);
                CHECK(arrival.px == x && arrival.py == y);
                CHECK(final.px == x && final.py == y);
                CHECK(retrace.px == x && retrace.py > y && retrace.py <= y + 5);
                CHECK(retrace.timestampMs - arrival.timestampMs == 15.0);
                CHECK(final.timestampMs - retrace.timestampMs == 17.0);
                CHECK(ev.timestampMs - final.timestampMs >= 16.0);
                checked = true;
                break;
            }
        }
        CHECK(checked);
    }
}

void testEmojiCatalogAndPicker() {
    const auto& catalog=md::emojiCatalog();
    CHECK(catalog.size()==30);
    for (size_t e=0;e<catalog.size();++e) {
        const int index=static_cast<int>(e);
        CHECK(md::emojiIndex(catalog[e].id)==index);
        CHECK(md::emojiIconHasInk(index));
    }
    for (int index : {0,1,2,3,4,5,20,25}) CHECK(md::emojiIconHasColor(index));
    CHECK(md::emojiIndex("not-a-catalog-id")==md::kNoEmoji);
    CHECK(md::planEmoji(md::kNoEmoji,{0,0,217,218}).strokes.empty());
    CHECK(md::planEmoji(0,{0,0,0,36}).strokes.empty());
    CHECK(md::defaultEmojiPins()==(md::EmojiPins{"like","dislike","love","haha","sad","angry"}));
    md::EmojiPins pins{"invalid","like","like","haha","","star"};
    const auto repaired=md::normalizeEmojiPins(pins);
    auto sorted=repaired;
    std::sort(sorted.begin(),sorted.end());
    CHECK(std::adjacent_find(sorted.begin(),sorted.end())==sorted.end());
    CHECK(repaired[1]=="like" && repaired[5]=="star");
    for (const auto& pin : repaired) CHECK(md::emojiIndex(pin)>=0);
    pins=md::defaultEmojiPins();
    CHECK(md::replaceEmojiPin(pins,0,md::emojiIndex("sad")));
    CHECK(pins[0]=="sad" && pins[4]=="like");
    CHECK(md::replaceEmojiPin(pins,5,md::emojiIndex("wow")));
    CHECK(pins[5]=="wow");
    CHECK(!md::replaceEmojiPin(pins,6,0));

    md::PickerClickGuard click;
    CHECK(!click.handle(0,true,false,0,1).consume);
    CHECK(!click.handle(0,false,true,md::ConfirmDraw,1).consume);
    auto r=click.handle(0,true,true,md::ConfirmDraw,1);
    CHECK(r.consume && !r.activate && click.pending());
    r=click.handle(0,false,true,md::ConfirmDraw,1);
    CHECK(r.consume && r.activate==md::ConfirmDraw && !click.pending());
    click.handle(0,true,true,md::ConfirmDraw,1);
    r=click.handle(0,false,false,0,1);
    CHECK(r.consume && !r.activate && !click.pending());
    click.handle(0,true,true,md::ConfirmDraw,1);
    r=click.handle(0,false,true,md::ConfirmDraw,2);
    CHECK(r.consume && !r.activate);
    click.handle(0,true,true,md::ConfirmDraw,2);
    CHECK(click.handle(1,true,true,md::ConfirmDraw,2).consume);
    CHECK(!click.handle(0,false,true,md::ConfirmDraw,2).activate && click.pending());
    CHECK(click.handle(1,false,false,0,3).consume && !click.pending());

    constexpr md::ScreenRect maps[]={{10,565,155,710},{15,847,232,1065},{1648,811,1902,1065},{10,100,230,240}};
    constexpr SyntheticClientLagConfig lags[]={{"nominal",0,0,0,0,0,0},
        {"delayed",6,8,7,10,12,0},{"polled",6,8,7,10,12,16}};
    const md::TimingProfile profiles[]={md::TimingProfile::SamplingQuality,md::TimingProfile::SamplingBalanced,
                                         md::TimingProfile::SamplingFastMode};
    for (size_t i=0;i<catalog.size();++i) {
        const int e=static_cast<int>(i);
        double aspect=-1;
        for (const auto& map : maps) {
            const auto plan=md::planEmoji(e,map);
            CHECK(plan.lines.empty() && plan.strokeGlyphs.empty());
            CHECK(plan.strokes.size()==catalog[i].paths.size());
            CHECK(plan.glyphHeightPx>0 && plan.glyphWidthScalePx>=0);
            const double a=plan.glyphWidthScalePx/plan.glyphHeightPx;
            if (aspect>=0) CHECK(std::abs(a-aspect)<1e-9);
            aspect=a;
            for (const auto& stroke : plan.strokes) {
                CHECK(stroke.size()>=2);
                for (size_t j=0;j<stroke.size();++j) {
                    const auto pt=stroke[j];
                    CHECK(std::isfinite(pt.x) && std::isfinite(pt.y));
                    CHECK(pt.x>=map.left+2 && pt.x<map.right-2 && pt.y>=map.top+2 && pt.y<map.bottom-2);
                    if (j) CHECK(std::lround(pt.x)!=std::lround(stroke[j-1].x) ||
                                 std::lround(pt.y)!=std::lround(stroke[j-1].y));
                }
            }
            for (auto profile : profiles) {
                const auto cfg=md::makeTimingPreset(profile);
                CHECK(md::estimateExecution(plan,cfg).durationMs>0);
                checkProductionTransitions(plan,cfg);
                for (const auto& lag : lags)
                    CHECK(evaluateFullStreamTransitionRobustness(plan,cfg,lag).unintendedConnectorCount==0);
            }
        }
    }

    md::initOverlayGraphics();
    md::InputOverlay input;
    const HWND fg=GetForegroundWindow();
    CHECK(input.create(GetModuleHandleW(nullptr)));
    const auto cfg=md::makeTimingPreset(md::TimingProfile::SamplingBalanced);
    input.beginSession(md::defaultEmojiPins(),true);
    input.showForMinimap(maps[1],{0,0,1920,1080},L"GO",cfg);
    const auto textPlan=planFingerprint(input.cachedPlan());
    input.applyAction(md::MoreEmojis);
    for (size_t i=0;i<catalog.size();++i) {
        const int e=static_cast<int>(i);
        input.applyAction(md::FirstEmoji+e);
        CHECK(input.isEmoji() && input.cachedPlan().strokeGlyphs.empty());
        CHECK(planFingerprint(input.cachedPlan())==planFingerprint(md::planEmoji(e,maps[1])));
    }
    input.updatePlacement(maps[2],{0,0,1920,1080});
    CHECK(planFingerprint(input.cachedPlan())==planFingerprint(md::planEmoji(29,maps[2])));
    input.updatePlacement(maps[1],{0,0,1920,1080});
    input.applyAction(md::TextField);
    CHECK(!input.isEmoji() && planFingerprint(input.cachedPlan())==textPlan);
    input.applyAction(md::EditPins);
    CHECK(input.isEditing());
    input.applyAction(md::FirstPin);
    CHECK(input.applyAction(md::FirstEmoji+2));
    CHECK(input.pins()[0]=="love" && input.pins()[2]=="like");
    CHECK(input.applyAction(md::ResetPins) && input.pins()==md::defaultEmojiPins());
    CHECK(GetForegroundWindow()==fg);
    input.destroy();
    md::shutdownOverlayGraphics();
    std::printf("Emoji catalog, color icons, picker latch and 360 full-profile layouts verified.\n");
}

void printEmojiMetrics() {
    std::printf("id,profile,strokes,vertices,scheduled_ms\n");
    const auto& catalog=md::emojiCatalog();
    for (size_t i=0;i<catalog.size();++i) {
        const auto plan=md::planEmoji(static_cast<int>(i),{15,847,232,1065});
        size_t vertices=0;
        for (const auto& s : plan.strokes) vertices+=s.size();
        for (const auto profile : {md::TimingProfile::SamplingQuality, md::TimingProfile::SamplingBalanced,
                                   md::TimingProfile::SamplingFastMode}) {
            const auto cfg=md::makeTimingPreset(profile);
            std::printf("%s,%d,%zu,%zu,%.3f\n",catalog[i].id,static_cast<int>(profile),plan.strokes.size(),
                        vertices,md::estimateExecution(plan,cfg).durationMs);
        }
    }
}

void testKeyboardEmojiNavigation() {
    CHECK(md::emojiIndex("smirk")==md::kNoEmoji);
    CHECK(md::emojiIndex("bullseye")==15);
    md::PickerEnterGate enter;
    enter.begin(true);  // RegisterHotKey delivered while the opening Enter is still down.
    CHECK(!enter.press());
    CHECK(!enter.press());
    enter.release();
    CHECK(!enter.press(true)); // Ctrl+Shift+Enter is not confirmation, even with the dialog open.
    CHECK(!enter.press());     // Releasing Ctrl/Shift alone doesn't re-arm it.
    enter.release();
    CHECK(enter.press());
    enter.begin(false);        // A new session doesn't re-arm a physically owned press.
    CHECK(!enter.press());
    enter.release();
    enter.begin(true);
    CHECK(enter.press(false,false)); // Missed opener up, but async state confirms a new press.
    CHECK(!enter.press(false,false)); // Our own suppressed down stays held regardless of async state.
    enter.release();

    md::initOverlayGraphics();
    md::InputOverlay input;
    const auto module=GetModuleHandleW(nullptr);
    const HWND foreground=GetForegroundWindow();
    POINT cursorBefore{},cursorAfter{};
    CHECK(GetCursorPos(&cursorBefore)!=FALSE);
    constexpr md::ScreenRect map{15,847,232,1065}, client{0,0,1920,1080};
    const auto cfg=md::makeTimingPreset(md::TimingProfile::SamplingBalanced);
    CHECK(input.create(module));
    auto start=[&](const md::EmojiPins& pins,bool mouse) {
        input.beginSession(pins,mouse);
        input.showForMinimap(map,client,L"GO",cfg);
        CHECK(input.focusedAction()==md::TextField && !input.isEmoji() && !input.libraryOpen());
    };
    auto expect=[&](int action,int emoji) {
        CHECK(input.focusedAction()==action);
        CHECK(input.isEmoji()==(emoji!=md::kNoEmoji));
        if (emoji!=md::kNoEmoji)
            CHECK(planFingerprint(input.cachedPlan())==planFingerprint(md::planEmoji(emoji,map)));
    };

    start(md::defaultEmojiPins(),true);
    const auto text=planFingerprint(input.cachedPlan());
    input.moveFocus(VK_UP);
    CHECK(input.confirmFocus()==md::InputConfirmation::Text);
    struct Shortcut { UINT first,second; int slot; };
    for (const auto entry : {Shortcut{VK_RIGHT,0,0},{VK_RIGHT,VK_RIGHT,1},{VK_DOWN,VK_LEFT,2},
                             {VK_DOWN,0,3},{VK_DOWN,VK_RIGHT,4},{VK_LEFT,VK_LEFT,5}}) {
        start(md::defaultEmojiPins(),true);
        input.moveFocus(entry.first);
        if (entry.second) input.moveFocus(entry.second);
        expect(md::FirstPin+entry.slot,entry.slot);
        CHECK(input.confirmFocus()==md::InputConfirmation::Emoji);
        input.moveFocus(VK_DOWN);
        expect(md::FirstPin+entry.slot,entry.slot);
        input.moveFocus(VK_UP);
        expect(md::TextField,md::kNoEmoji);
        CHECK(planFingerprint(input.cachedPlan())==text);
    }
    input.moveFocus(VK_LEFT);
    expect(md::MoreEmojis,md::kNoEmoji);
    CHECK(input.cachedPlan().strokes.empty());
    input.moveFocus(VK_RIGHT);
    expect(md::FirstPin,0);
    input.moveFocus(VK_LEFT);
    expect(md::MoreEmojis,md::kNoEmoji);

    // Keyboard access doesn't depend on successful installation of WH_MOUSE_LL.
    const md::EmojiPins custom{"star","dislike","love","smirk","sad","angry"};
    start(custom,false);
    input.moveFocus(VK_RIGHT);
    expect(md::FirstPin,md::emojiIndex("star"));
    input.moveFocus(VK_UP);
    input.moveFocus(VK_DOWN);
    expect(md::FirstPin+3,md::emojiIndex("bullseye"));
    input.moveFocus(VK_UP);
    input.moveFocus(VK_LEFT);
    CHECK(enter.press());
    CHECK(input.confirmFocus()==md::InputConfirmation::None);
    CHECK(input.libraryOpen());
    expect(md::FirstEmoji,0);
    for (int i=0;i<30;++i) CHECK(!enter.press());
    enter.release();
    CHECK(enter.press() && input.confirmFocus()==md::InputConfirmation::Emoji);
    enter.release();
    input.moveFocus(VK_LEFT);
    expect(md::FirstEmoji,0);
    for (int row=0;row<5;++row) {
        for (int col=0;col<6;++col) {
            const int index=6*row+col;
            expect(md::FirstEmoji+index,index);
            input.moveFocus(VK_RIGHT); // Clamps at the last column.
        }
        if (row<4) {
            for (int col=0;col<5;++col) input.moveFocus(VK_LEFT);
            input.moveFocus(VK_DOWN);
        }
    }
    input.moveFocus(VK_DOWN);
    expect(md::FirstEmoji+29,29);
    for (int row=0;row<5;++row) input.moveFocus(VK_UP);
    expect(md::MoreEmojis,md::kNoEmoji);
    CHECK(!input.libraryOpen() && input.cachedPlan().strokes.empty());
    input.moveFocus(VK_UP);
    CHECK(planFingerprint(input.cachedPlan())==text);
    CHECK(input.hitAction({0,0})==md::NoAction);

    start(custom,true);
    input.applyAction(md::FirstPin+3);
    expect(md::FirstPin+3,md::emojiIndex("bullseye"));
    input.moveFocus(VK_LEFT);
    expect(md::FirstPin+2,2);
    input.updateText(L"GO!");
    expect(md::TextField,md::kNoEmoji);
    CHECK(planFingerprint(input.cachedPlan())==planFingerprint(md::planDrawing(L"GO!",map,cfg)));
    input.applyAction(md::MoreEmojis);
    input.applyAction(md::FirstEmoji+15);
    expect(md::FirstEmoji+15,15);
    input.moveFocus(VK_RIGHT);
    expect(md::FirstEmoji+16,16);
    CHECK(GetForegroundWindow()==foreground);
    CHECK(GetCursorPos(&cursorAfter)!=FALSE);
    CHECK(cursorBefore.x==cursorAfter.x && cursorBefore.y==cursorAfter.y);
    input.destroy();
    md::shutdownOverlayGraphics();
    std::printf("Keyboard picker: shortcut positions, all 30 cells, mouse-off operation, Enter edges, and pointer stability verified.\n");
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "--emoji-metrics") == 0) {
        printEmojiMetrics();
        return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "--emoji-offline") == 0) {
        testEmojiCatalogAndPicker();
        testKeyboardEmojiNavigation();
        return g_failures == 0 ? 0 : 1;
    }
    if (argc == 2 && std::strcmp(argv[1], "--canvas-profile") == 0) {
        testSimulatedCanvasExecution(true);
        return g_failures == 0 ? 0 : 1;
    }
    if (argc == 2 && std::strcmp(argv[1], "--schedule-fingerprints") == 0) {
        const md::ScreenRect rects[] = {{10, 570, 155, 715}, {25, 838, 242, 1056}, {20, 740, 310, 1030}};
        for (const auto profile : {md::TimingProfile::SamplingQuality, md::TimingProfile::SamplingBalanced,
                                   md::TimingProfile::SamplingFastMode}) {
            const auto cfg = md::makeTimingPreset(profile);
            for (const auto& rect : rects) {
                for (const auto* phrase : {L"I HAVE A BIG DICK", L"DO U GET IT?", L"STOP FEEDING MID",
                                           L"BDBDBDB", L"OOOOOO QQQQQQ 000000", L"IIIIHHHH EEEEFFFF",
                                           L"LS59BDB UFEAGQ", L"VVVVWWWW CCCCCCCC", L"BUY BKB",
                                           L"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"}) {
                    const auto plan = md::planDrawing(phrase, rect, cfg);
                    const auto events = md::collectScheduledEventsForTest(plan, cfg, POINT{10, 10}, true);
                    const auto estimate = md::estimateExecution(plan, cfg);
                    std::printf("%d|%dx%d|%ls|%016llx|%016llx|%.0f|%zu\n", static_cast<int>(profile),
                                rect.width(), rect.height(), phrase,
                                static_cast<unsigned long long>(planFingerprint(plan)),
                                static_cast<unsigned long long>(scheduleFingerprint(events)),
                                estimate.durationMs, estimate.moveEvents);
                }
            }
        }
        return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "--production-benchmark") == 0) {
        benchmarkProductionPriorityCorpus();
        return g_failures == 0 ? 0 : 1;
    }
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
    testEndpointFidelityDiagnostics();
    testSamplingAwareEngine1022();
    testSamplingFastEngine1023();
    testFullStreamTransitionAndAbComparison1024();
    testBalancedPromotionAndFast1800_2000_1025();
    testGeometryAwareEngine1026();
    testSamplingPrecisionProfiles();
    testFullAlphabetAndDigits1030();
    testScaleAwarePrecision1031();
    testPrecisionEfficiency1032();
    testTransitionSettling1034();
    testActiveVertexDwell1034();
    testGlyphLod1034();
    testExperimentMatrix1035();
    testStableClosurePromotionAndExperiments1036();
    testResolutionAndLayout1037();
    profileVertexBudgets1038();
    testAdaptiveFast1038();
    testLoopClosureAndAdaptiveVertex1039();
    testProductionProfiles1042();
    testFastExposedUTerminalReturn();
    testEmojiCatalogAndPicker();
    testKeyboardEmojiNavigation();
    benchmarkProductionPriorityCorpus();

    Gdiplus::GdiplusShutdown(token);

    if (g_failures == 0) {
        std::printf("ALL UNIT TESTS PASSED.\n");
        return 0;
    }
    std::fprintf(stderr, "TESTS FAILED: %d\n", g_failures);
    return 1;
}
