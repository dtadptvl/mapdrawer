#include "input_engine.hpp"
#include "dota_window.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace md {
namespace {

struct ScopedTimerPeriod {
    bool active = false;
    explicit ScopedTimerPeriod(UINT ms = 1) {
        active = (timeBeginPeriod(ms) == TIMERR_NOERROR);
    }
    ~ScopedTimerPeriod() {
        if (active) {
            timeEndPeriod(1);
        }
    }
    ScopedTimerPeriod(const ScopedTimerPeriod&) = delete;
    ScopedTimerPeriod& operator=(const ScopedTimerPeriod&) = delete;
};

// Buffered per draw, with no file I/O or extra cursor observations on the normal path.
// These are Win32 submission/observation times, not Dota input-consumption times.
struct DrawTrace {
    struct Row {
        LONGLONG qpc;
        size_t stroke;
        const char* event;
        int x, y, value;
        double actualMs;
    };
    wchar_t path[MAX_PATH]{};
    const DrawingPlan& plan;
    const TimingConfig& timing;
    const LONGLONG frequency;
    size_t stroke = 0;
    bool enabled = false;
    std::vector<Row> rows;

    DrawTrace(const DrawingPlan& plan_, const TimingConfig& timing_, LONGLONG frequency_)
        : plan(plan_), timing(timing_), frequency(frequency_) {
        const DWORD len = GetEnvironmentVariableW(L"MAPDRAWER_DRAW_TRACE", path, MAX_PATH);
        enabled = len != 0 && len < MAX_PATH;
        if (enabled) rows.reserve(plan.strokes.size() * 192);
    }
    void add(const char* event, int x = 0, int y = 0, int value = 0, double actualMs = 0.0) {
        if (!enabled) return;
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        rows.push_back({now.QuadPart, stroke, event, x, y, value, actualMs});
    }
    template <typename Submit>
    bool submit(const char* event, int x, int y, Submit&& call) {
        if (!enabled) return call();
        LARGE_INTEGER begin{}, end{};
        QueryPerformanceCounter(&begin);
        const bool sent = call();
        QueryPerformanceCounter(&end);
        add(event, x, y, sent, (end.QuadPart - begin.QuadPart) * 1000.0 / frequency);
        return sent;
    }
    ~DrawTrace() {
        if (!enabled) return;
        FILE* out = nullptr;
        if (_wfopen_s(&out, path, L"ab") != 0 || !out) return;
        std::fprintf(out, "draw\tprofile=%d\tqpc_hz=%lld\nqpc\tstroke\tglyph\tevent\tx\ty\tvalue\tactual_ms\n",
                     static_cast<int>(timing.profile), frequency);
        for (const auto& row : rows) {
            const int glyph = row.stroke < plan.strokeGlyphs.size() ? plan.strokeGlyphs[row.stroke] : '-';
            std::fprintf(out, "%lld\t%zu\t%c\t%s\t%d\t%d\t%d\t%.3f\n",
                         row.qpc, row.stroke, glyph, row.event, row.x, row.y, row.value, row.actualMs);
        }
        std::fclose(out);
    }
};

bool sendSingleInput(const INPUT& in, DrawStats& stats) {
    UINT sent = SendInput(1, const_cast<INPUT*>(&in), sizeof(INPUT));
    if (sent == 1) {
        ++stats.inputEventsSent;
        return true;
    }
    ++stats.failedInputEvents;
    stats.inputSendFailed = true;
    return false;
}

bool sendMouseFlags(DWORD flags, DrawStats& stats, int32_t ax = 0, int32_t ay = 0) {
    return sendSingleInput(makeTaggedMouseInput(flags, ax, ay), stats);
}

bool sendKey(WORD vk, bool keyUp, DrawStats& stats) {
    return sendSingleInput(makeTaggedKeyInput(vk, keyUp), stats);
}

bool sendAbsoluteMove(int px, int py, DrawStats& stats) {
    int32_t ax = 0, ay = 0;
    screenPixelToVirtualAbsolute(px, py, ax, ay);
    return sendMouseFlags(
        MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | MOUSEEVENTF_MOVE_NOCOALESCE,
        stats, ax, ay);
}

INPUT buildCursorRestoreInput(POINT pt) {
    int32_t ax = 0, ay = 0;
    screenPixelToVirtualAbsolute(pt.x, pt.y, ax, ay);
    return makeTaggedMouseInput(
        MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | MOUSEEVENTF_MOVE_NOCOALESCE,
        ax, ay);
}

bool cursorNear(POINT a, POINT b) {
    return std::abs(a.x - b.x) <= 1 && std::abs(a.y - b.y) <= 1;
}

void restoreCursorPosition(POINT pt, DrawTrace& trace) {
    POINT before{};
    const bool hadPosition = GetCursorPos(&before) != FALSE;
    INPUT in = buildCursorRestoreInput(pt);
    const UINT sent = SendInput(1, &in, sizeof(INPUT));
    trace.add("restore", pt.x, pt.y, static_cast<int>(sent));
    POINT pos{};
    bool observed = GetCursorPos(&pos) != FALSE;
    if (sent == 1 && hadPosition) {
        // SendInput may return before the desktop commits the restoration move.
        // Wait only while the pointer is still at the draw endpoint, not if the
        // user has already moved it somewhere else.
        for (int i = 0; i < 3 && observed && !cursorNear(pos, pt) &&
             cursorNear(pos, before) && isDotaForeground(); ++i) {
            Sleep(1);
            observed = GetCursorPos(&pos) != FALSE;
        }
    }
    if (sent != 1 || (observed && hadPosition && !cursorNear(pos, pt) &&
                     cursorNear(pos, before) && isDotaForeground())) {
        const BOOL restored = SetCursorPos(pt.x, pt.y);
        trace.add("restore-fallback", pt.x, pt.y, restored != FALSE);
        observed = GetCursorPos(&pos) != FALSE;
    }
    trace.add("restore-observed", pos.x, pos.y, observed);
}

struct InputCleanupGuard {
    DrawTrace& trace;
    bool mouseHeld = false;
    bool ctrlHeld = false;
    bool restoreCursor = false;
    POINT origCursor{0, 0};

    void releaseAllBestEffort() {
        if (mouseHeld) {
            INPUT in = makeTaggedMouseInput(MOUSEEVENTF_LEFTUP);
            mouseHeld = SendInput(1, &in, sizeof(INPUT)) != 1;
            trace.add("cleanup-leftup", 0, 0, !mouseHeld);
        }
        if (ctrlHeld) {
            INPUT in = makeTaggedKeyInput(VK_CONTROL, true);
            ctrlHeld = SendInput(1, &in, sizeof(INPUT)) != 1;
            trace.add("cleanup-ctrlup", 0, 0, !ctrlHeld);
        }
    }

    ~InputCleanupGuard() {
        releaseAllBestEffort();
        if (restoreCursor && !mouseHeld) {
            restoreCursorPosition(origCursor, trace);
        }
    }
};

bool isPhysicallyDown(int vk) {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

void waitModifiersClear(int maxWaitMs, std::atomic<bool>& abortFlag) {
    if (maxWaitMs <= 0) {
        return;
    }
    LARGE_INTEGER freq{}, now{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    const double deadlineTick =
        static_cast<double>(now.QuadPart) + static_cast<double>(maxWaitMs) * static_cast<double>(freq.QuadPart) / 1000.0;

    while (!abortFlag.load(std::memory_order_relaxed)) {
        if (!isPhysicallyDown(VK_CONTROL) && !isPhysicallyDown(VK_SHIFT) &&
            !isPhysicallyDown(VK_MENU) && !isPhysicallyDown(VK_LBUTTON) &&
            !isPhysicallyDown(VK_RETURN)) {
            return;
        }
        QueryPerformanceCounter(&now);
        if (static_cast<double>(now.QuadPart) >= deadlineTick) {
            return;
        }
        Sleep(2);
    }
}

void sleepInterruptible(int ms, std::atomic<bool>& abortFlag) {
    if (ms <= 0 || abortFlag.load(std::memory_order_relaxed)) {
        return;
    }
    LARGE_INTEGER freq{}, now{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    const double targetTick =
        static_cast<double>(now.QuadPart) + static_cast<double>(ms) * static_cast<double>(freq.QuadPart) / 1000.0;

    while (!abortFlag.load(std::memory_order_relaxed)) {
        if (!isDotaForeground()) {
            abortFlag.store(true, std::memory_order_relaxed);
            return;
        }
        QueryPerformanceCounter(&now);
        const double remMs =
            (targetTick - static_cast<double>(now.QuadPart)) * 1000.0 / static_cast<double>(freq.QuadPart);
        if (remMs <= 0.0) {
            return;
        }
        if (remMs <= 1.35) {
            // Precision finish: eliminate ~1.1ms OS Sleep(1) overshoot during active drawing while checking focus.
            YieldProcessor();
            continue;
        }
        DWORD sl = 1;
        if (remMs > 5.2) {
            sl = 3;
        } else if (remMs > 2.4) {
            sl = static_cast<DWORD>(remMs - 1.4);
        }
        Sleep(sl);
    }
}

// Exact historical 1.0.9 GetTickCount()-based wait implementation (15.625 ms tick clock quantization).
void sleepInterruptibleLegacy109(int ms, std::atomic<bool>& abortFlag) {
    if (ms <= 0 || abortFlag.load(std::memory_order_relaxed)) {
        return;
    }
    if (ms <= 4) {
        Sleep(static_cast<DWORD>(ms));
        return;
    }
    DWORD start = GetTickCount();
    while (!abortFlag.load(std::memory_order_relaxed)) {
        if (!isDotaForeground()) {
            abortFlag.store(true, std::memory_order_relaxed);
            return;
        }
        DWORD elapsed = GetTickCount() - start;
        if (static_cast<int>(elapsed) >= ms) {
            return;
        }
        DWORD rem = static_cast<DWORD>(ms) - elapsed;
        Sleep(rem > 4 ? 4 : rem);
    }
}

enum class WaitPhase {
    Transition,
    Move,
    CruiseMove,
    Dwell,
    Retrace
};

double vertexTurnCosine(const Stroke& stroke, size_t vertexIdx) {
    if (vertexIdx == 0 || vertexIdx + 1 >= stroke.size()) {
        return 1.0;
    }
    const double dx0 = stroke[vertexIdx].x - stroke[vertexIdx - 1].x;
    const double dy0 = stroke[vertexIdx].y - stroke[vertexIdx - 1].y;
    const double dx1 = stroke[vertexIdx + 1].x - stroke[vertexIdx].x;
    const double dy1 = stroke[vertexIdx + 1].y - stroke[vertexIdx].y;
    const double l0 = std::hypot(dx0, dy0);
    const double l1 = std::hypot(dx1, dy1);
    if (l0 <= 0.1 || l1 <= 0.1) {
        return 0.0;
    }
    return std::clamp((dx0 * dx1 + dy0 * dy1) / (l0 * l1), -1.0, 1.0);
}

void classifyPrecisionBoundary(bool isStrokeEndpoint,
                               double turnCos,
                               bool isExitSide,
                               const TimingConfig& timing,
                               double& outZonePx,
                               double& outStepPx,
                               int& outStepMs) {
    const double zone = std::max(2.0, timing.precisionZonePx);
    if (isStrokeEndpoint) {
        outZonePx = isExitSide ? (zone * 1.15) : zone;
        outStepPx = std::max(1.0, timing.endpointStepPx);
        outStepMs = timing.moveStepMs;
        return;
    }
    if (turnCos < -0.75) {
        outZonePx = zone;
        outStepPx = std::max(1.0, timing.reversalStepPx);
        outStepMs = std::max(timing.moveStepMs, timing.reversalStepMs);
        return;
    }
    if (turnCos < timing.cornerCosThreshold) {
        outZonePx = zone;
        outStepPx = std::max(1.0, timing.cornerStepPx);
        outStepMs = timing.moveStepMs;
        return;
    }
    if (turnCos < 0.85) {
        outZonePx = zone * 0.65;
        outStepPx = std::max(1.0, timing.nearCornerStepPx);
        outStepMs = timing.moveStepMs;
        return;
    }
    outZonePx = 0.0;
    outStepPx = std::max(1.0, timing.cruiseStepPx);
    outStepMs = timing.moveStepMs;
}

template <typename OnMove, typename OnWait>
bool emitAdaptiveSegment(const Stroke& stroke,
                         size_t vi,
                         double x0,
                         double y0,
                         double x1,
                         double y1,
                         double segLen,
                         const TimingConfig& timing,
                         int& lastSentX,
                         int& lastSentY,
                         OnMove& onMove,
                         OnWait& onWait) {
    // Avoid dividing tiny segments into excessive micro-steps.
    if (segLen <= std::max(1.0, timing.cornerStepPx) * 1.25) {
        const int px = static_cast<int>(std::lround(x1));
        const int py = static_cast<int>(std::lround(y1));
        if (px != lastSentX || py != lastSentY) {
            if (!onMove(px, py)) return false;
            lastSentX = px;
            lastSentY = py;
        }
        return true;
    }

    double entryZonePx = 0.0, entryStepPx = 3.0;
    int entryStepMs = timing.moveStepMs;
    double exitZonePx = 0.0, exitStepPx = 3.0;
    int exitStepMs = timing.moveStepMs;

    classifyPrecisionBoundary(
        vi == 1, (vi == 1) ? 1.0 : vertexTurnCosine(stroke, vi - 1), false,
        timing, entryZonePx, entryStepPx, entryStepMs);
    classifyPrecisionBoundary(
        vi + 1 >= stroke.size(), (vi + 1 >= stroke.size()) ? 1.0 : vertexTurnCosine(stroke, vi), true,
        timing, exitZonePx, exitStepPx, exitStepMs);

    // On short segments, scale precision windows proportionally so adaptive mode never
    // crawls slower than the 3 px / 10 ms reference step across short small-glyph strokes.
    entryZonePx = std::min(entryZonePx, segLen * 0.28);
    exitZonePx = std::min(exitZonePx, segLen * 0.30);

    const double cruiseStep = std::max(1.0, timing.cruiseStepPx);
    const double cruiseEnd = std::max(0.0, segLen - exitZonePx);

    double d = 0.0;
    while (d < segLen - 1e-6) {
        double stepPx = cruiseStep;
        int stepMs = timing.moveStepMs;

        if (entryZonePx > 0.0 && d < entryZonePx) {
            stepPx = std::min(stepPx, entryStepPx);
            stepMs = std::max(stepMs, entryStepMs);
        }
        if (exitZonePx > 0.0 && (segLen - d) <= exitZonePx + 1e-6) {
            stepPx = std::min(stepPx, exitStepPx);
            stepMs = std::max(stepMs, exitStepMs);
        } else if (exitZonePx > 0.0 && d < cruiseEnd && d + stepPx > cruiseEnd) {
            stepPx = std::min(stepPx, std::max(exitStepPx, cruiseEnd - d));
        }

        const double rem = segLen - d;
        double nextD = segLen;
        if (rem > stepPx + 1e-6) {
            if (rem <= stepPx * 1.4 && (rem - stepPx) < 0.5 * stepPx) {
                nextD = d + rem * 0.5;
            } else {
                nextD = d + stepPx;
            }
        }
        d = nextD;

        const double t = d / segLen;
        const int px = static_cast<int>(std::lround(x0 + (x1 - x0) * t));
        const int py = static_cast<int>(std::lround(y0 + (y1 - y0) * t));
        if (px != lastSentX || py != lastSentY) {
            const double hopPx = std::hypot(static_cast<double>(px - lastSentX),
                                            static_cast<double>(py - lastSentY));
            if (!onMove(px, py)) return false;
            lastSentX = px;
            lastSentY = py;
            if (d < segLen - 1e-6) {
                if (!onWait(stepMs, WaitPhase::Move, hopPx)) return false;
            }
        }
    }
    return true;
}

double pointToSegmentDistSq(Vec2 p, Vec2 a, Vec2 b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double l2 = dx * dx + dy * dy;
    if (l2 <= 1e-12) {
        const double ex = p.x - a.x;
        const double ey = p.y - a.y;
        return ex * ex + ey * ey;
    }
    const double u = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l2, 0.0, 1.0);
    const double px = a.x + dx * u - p.x;
    const double py = a.y + dy * u - p.y;
    return px * px + py * py;
}

struct ResolutionAdaptation {
    bool active = false;
    double mapScale = 1.0;
    double segScale = 1.0;
    double zoneScale = 1.0;
    double stepScale = 1.0;
    double cruiseStepPx = 12.0;
    double baselineCruisePx = 10.8;
    double anchorOffsetPx = 1.6;
    double anchorRemMinPx = 2.3;
    double nearVertexPx = 2.2;
    double minClampPx = 2.0;
    double endRetracePx = 2.0;
    double gpRetracePx = 3.0;
    double minRetraceSegPx = 4.5;
    double seamDistSq = 1.44;
    double activeRetracePx = 1.6;
    double spineRetracePx = 2.0;
    int maxActiveHopSq = 4;
};

ResolutionAdaptation makeResolutionAdaptation(const DrawingPlan& plan, const TimingConfig& timing) {
    ResolutionAdaptation ra;
    ra.cruiseStepPx = std::max(1.0, timing.cruiseStepPx);
    const bool usesFastBaseline =
        timing.interpolationMode == 10 &&
        (timing.profile == TimingProfile::SamplingMovementFast ||
         timing.precisionExperiment == PrecisionExperiment::GlyphPrecision ||
         timing.precisionExperiment == PrecisionExperiment::ScaleAwarePrecision ||
         timing.precisionExperiment == PrecisionExperiment::PrecisionEfficiency);
    ra.baselineCruisePx = usesFastBaseline ? 10.8 : ra.cruiseStepPx;
    ra.endRetracePx = timing.endRetracePx;
    ra.minRetraceSegPx = timing.endRetraceMinSegPx;
    if (!timing.resolutionAdaptive || timing.interpolationMode != 10 || !plan.targetRect.isValid(16)) {
        return ra;
    }
    const double rawMapScale = std::sqrt(
        (static_cast<double>(plan.targetRect.width()) * static_cast<double>(plan.targetRect.height())) /
        (217.0 * 218.0));
    if (std::abs(rawMapScale - 1.0) <= 0.03) {
        return ra; // Exact 217x218 px reference behavior preserved.
    }
    const double ms = std::clamp(rawMapScale, 0.55, 1.85);
    ra.active = true;
    ra.mapScale = ms;
    ra.zoneScale = (ms < 1.0) ? std::max(0.72, ms) : std::min(1.08, 1.0 + (ms - 1.0) * 0.15);
    ra.stepScale = (ms < 1.0) ? std::max(0.80, ms) : std::min(1.06, 1.0 + (ms - 1.0) * 0.12);

    double segScale = std::clamp(ms, 0.72, 1.38);
    if (plan.glyphWidthScalePx > 1.0 && plan.glyphHeightPx > 1.0) {
        const double glyphMean = std::sqrt(plan.glyphWidthScalePx * plan.glyphHeightPx);
        const double expectedGlyphMean = 46.0 * ms;
        if (ms > 1.0 && glyphMean < expectedGlyphMean) {
            const double glyphFactor = std::clamp(glyphMean / 46.0, 1.0, ms);
            segScale = 0.5 * (segScale + glyphFactor);
        }
    }
    ra.segScale = segScale;
    ra.cruiseStepPx = (ms < 1.0) ? std::max(6.5, timing.cruiseStepPx * ms) : timing.cruiseStepPx;
    ra.baselineCruisePx = (ms < 1.0) ? std::max(6.0, ra.baselineCruisePx * ms)
                                     : std::min(13.5, ra.baselineCruisePx * (0.5 + 0.5 * segScale));
    ra.anchorOffsetPx = (ms < 1.0) ? std::max(1.4, 1.6 * ms) : 1.6;
    ra.anchorRemMinPx = (ms < 1.0) ? std::max(1.9, 2.3 * ms) : 2.3;
    ra.nearVertexPx = (ms < 1.0) ? std::max(1.8, 2.2 * ms) : 2.2;
    ra.minClampPx = (ms < 1.0) ? std::max(1.5, 2.0 * ms) : 2.0;
    ra.endRetracePx = (ms < 1.0) ? std::max(1.5, timing.endRetracePx * ms) : timing.endRetracePx;
    ra.gpRetracePx = (ms < 1.0) ? std::max(2.0, 3.0 * ms) : 3.0;
    ra.minRetraceSegPx = std::clamp(timing.endRetraceMinSegPx * ms, 3.0, 6.5);
    const double seamTol = std::clamp(1.2 * ms, 1.0, 1.8);
    ra.seamDistSq = seamTol * seamTol;
    ra.activeRetracePx = (ms < 1.0) ? std::max(1.3, 1.6 * ms) : 1.6;
    ra.spineRetracePx = (ms < 1.0) ? std::max(1.5, 2.0 * ms) : 2.0;
    ra.maxActiveHopSq = (ms > 1.15) ? 9 : 4;
    return ra;
}

bool isSeamOverlapEndpoint(const Stroke& stroke, size_t vi, double segLen, double segScale = 1.0, double seamDistSq = 1.44) {
    if (stroke.size() < 4 || vi + 1 < stroke.size() || segLen > 16.0 * segScale) {
        return false;
    }
    const Vec2& endPt = stroke[vi];
    for (size_t j = 0; j + 2 < vi; ++j) {
        if (pointToSegmentDistSq(endPt, stroke[j], stroke[j + 1]) <= seamDistSq) {
            return true;
        }
    }
    return false;
}

enum class GeoTerminalRole {
    ExposedTip,
    LoopClosure,
    RedundantInteriorSeam
};

// Distinguishes P/R/O/D bowl/loop closures (which close onto initial stems and must hold exact coordinates)
// from B's short overrun along its already-drawn interior horizontal crossbar segment (j >= 1).
GeoTerminalRole classifyGeoTerminalRole(const Stroke& stroke,
                                        size_t vi,
                                        double segLen,
                                        bool endpointExperiment = false,
                                        double segScale = 1.0,
                                        double seamDistSq = 1.44) {
    if (stroke.size() < 4 || vi + 1 < stroke.size() || vi < 3) {
        return GeoTerminalRole::ExposedTip;
    }
    const Vec2& endPt = stroke[vi];
    if (segLen <= 12.0 * segScale || endpointExperiment) {
        for (size_t j = 1; j + 2 < vi; ++j) {
            if (pointToSegmentDistSq(endPt, stroke[j], stroke[j + 1]) <= seamDistSq &&
                pointToSegmentDistSq(stroke[vi - 1], stroke[j], stroke[j + 1]) <= seamDistSq) {
                return GeoTerminalRole::RedundantInteriorSeam;
            }
        }
    }
    for (size_t j = 0; j + 2 < vi; ++j) {
        if (pointToSegmentDistSq(endPt, stroke[j], stroke[j + 1]) <= seamDistSq) {
            return GeoTerminalRole::LoopClosure;
        }
    }
    return GeoTerminalRole::ExposedTip;
}

bool isVulnerableLoopClosureGlyph(char glyph) {
    return glyph == 'O' || glyph == 'D' || glyph == 'Q' || glyph == '0';
}

bool isQualityFocusGlyph(char glyph) {
    return glyph == 'B' || glyph == 'D' || glyph == 'S' || glyph == '5' ||
           glyph == '9' || glyph == 'O' || glyph == 'Q' || glyph == '0' ||
           glyph == 'L' || glyph == 'U';
}

bool isVulnerableLoopClosureSegment(const Stroke& stroke,
                                    size_t vi,
                                    double segLen,
                                    char glyph,
                                    const TimingConfig& timing,
                                    const ResolutionAdaptation& ra) {
    return timing.interpolationMode == 10 && timing.loopClosurePrecision &&
           isVulnerableLoopClosureGlyph(glyph) &&
           vi + 1 == stroke.size() && vi >= 2 &&
           vertexTurnCosine(stroke, vi - 1) < timing.cornerCosThreshold &&
           classifyGeoTerminalRole(stroke, vi, segLen, false, ra.segScale, ra.seamDistSq) == GeoTerminalRole::LoopClosure;
}

bool isTerminalSeamForSchedule(const Stroke& stroke,
                               size_t vi,
                               double segLen,
                               char glyph,
                               const TimingConfig& timing,
                               bool closureEndpoint,
                               bool isGeoAware,
                               bool endpointExperiment,
                               GeoTerminalRole geoRole,
                               const ResolutionAdaptation& ra) {
    if (isGeoAware || endpointExperiment) {
        return geoRole == GeoTerminalRole::RedundantInteriorSeam;
    }
    if (!timing.selectiveSeamRetrace || vi + 1 < stroke.size() || closureEndpoint ||
        isVulnerableLoopClosureSegment(stroke, vi, segLen, glyph, timing, ra)) {
        return false;
    }
    // Reversed loop glyphs like '9' terminate at a perpendicular T-junction rather than a collinear seam overlap.
    if (timing.strokeDirectionOptimization && glyph == '9') {
        return classifyGeoTerminalRole(stroke, vi, segLen, false, ra.segScale, ra.seamDistSq) == GeoTerminalRole::RedundantInteriorSeam;
    }
    return isSeamOverlapEndpoint(stroke, vi, segLen, ra.segScale, ra.seamDistSq);
}

bool protectsBClosure(const Stroke& stroke, size_t vi, double segLen, char glyph, const TimingConfig& timing, const ResolutionAdaptation& ra) {
    return timing.interpolationMode == 10 && timing.closurePrecision && glyph == 'B' &&
           vi + 1 == stroke.size() && vi >= 3 && segLen <= 16.0 * ra.segScale &&
           vertexTurnCosine(stroke, vi - 1) < 0.90 &&
           classifyGeoTerminalRole(stroke, vi, segLen, true, ra.segScale, ra.seamDistSq) == GeoTerminalRole::RedundantInteriorSeam;
}

bool isBSpineJoin(const Stroke& stroke, size_t vi, char glyph, const TimingConfig& timing, double seamDistSq = 1.44) {
    if (timing.interpolationMode != 10 || !timing.closurePrecision || glyph != 'B' || vi != 1) return false;
    for (size_t j = 2; j + 1 < stroke.size(); ++j) {
        if (pointToSegmentDistSq(stroke[0], stroke[j], stroke[j + 1]) <= seamDistSq &&
            pointToSegmentDistSq(stroke[1], stroke[j], stroke[j + 1]) <= seamDistSq) return true;
    }
    return false;
}

bool protectsDenseBevel(const Stroke& stroke, size_t vi, char glyph, double glyphHeightPx, const TimingConfig& timing) {
    if (timing.interpolationMode != 10 || !timing.bevelPrecision || (glyph != 'B' && glyph != 'D') ||
        vi == 0 || vi + 2 >= stroke.size()) return false;
    const auto isBevel = [&](size_t j) {
        const double cos = vertexTurnCosine(stroke, j);
        return cos >= timing.cornerCosThreshold && cos < 0.90;
    };
    if (!isBevel(vi)) return false;
    const double maxGap = std::min(18.0, glyphHeightPx * 0.38);
    const auto hasNeighbor = [&](size_t j) {
        return j > 0 && j + 1 < stroke.size() && isBevel(j) &&
               std::hypot(stroke[j].x - stroke[vi].x, stroke[j].y - stroke[vi].y) <= maxGap;
    };
    return hasNeighbor(vi - 1) || hasNeighbor(vi + 1);
}

bool isMovementPrecisionVertex(const Stroke& stroke, size_t vi, double turnCos, const TimingConfig& timing, double segScale = 1.0) {
    if (vi == 0 || vi + 1 >= stroke.size() || turnCos >= 0.90) return false;

    const auto& a = stroke[vi - 1];
    const auto& b = stroke[vi];
    const auto& c = stroke[vi + 1];
    const double incoming = std::hypot(b.x - a.x, b.y - a.y);
    const double outgoing = std::hypot(c.x - b.x, c.y - b.y);
    return turnCos < timing.cornerCosThreshold || std::min(incoming, outgoing) <= 18.0 * segScale ||
           std::max(incoming, outgoing) <= 24.0 * segScale;
}

bool usesMovementPrecision(const TimingConfig& timing) {
    return timing.interpolationMode == 10 && (timing.precisionExperiment == PrecisionExperiment::Movement ||
                                              timing.precisionExperiment == PrecisionExperiment::MovementOptimized ||
                                              timing.precisionExperiment == PrecisionExperiment::GlyphPrecision ||
                                              timing.precisionExperiment == PrecisionExperiment::ScaleAwarePrecision ||
                                              timing.precisionExperiment == PrecisionExperiment::PrecisionEfficiency);
}

int movementDepartureDelayMs(double segLen, bool isTerminal, double segScale = 1.0) {
    return segLen >= (isTerminal ? 5.5 * segScale : 3.5 * segScale) ? 8 : 0;
}

bool isTerminalPostTurn(size_t vi, double entryCos, bool isSeam, bool isLoop, const TimingConfig& timing) {
    return vi >= 2 && entryCos < timing.cornerCosThreshold && !isSeam && !isLoop;
}

bool usesAuditedDeparture(const TimingConfig& timing) {
    return timing.interpolationMode == 10 && timing.closureAccountingAudit &&
           timing.precisionExperiment == PrecisionExperiment::GlyphPrecision;
}

bool isQualityDiagonalReversal(const Stroke& stroke, size_t vi, double turnCos) {
    if (vi == 0 || vi + 1 >= stroke.size() || turnCos >= -0.55) return false;
    const Vec2& a = stroke[vi - 1];
    const Vec2& b = stroke[vi];
    const Vec2& c = stroke[vi + 1];
    return (b.y - a.y) * (c.y - b.y) < 0.0 &&
           std::abs(b.x - a.x) >= 0.8 && std::abs(c.x - b.x) >= 0.8;
}

bool isFastExposedU(const Stroke& stroke, size_t vi, char glyph, double length,
                    const TimingConfig& timing) {
    if (!timing.fastSelectivePrecision || glyph != 'U' || vi < 2 ||
        vi + 1 != stroke.size() || length < 12.0) return false;
    const auto& a = stroke[vi - 1];
    const auto& b = stroke[vi];
    return b.y < a.y && std::abs(b.x - a.x) <= 0.12 * length &&
           std::abs(vertexTurnCosine(stroke, vi - 1)) <= 0.30;
}

bool isHorizontalLeg(const Stroke& stroke, size_t vi) {
    return std::abs(stroke[vi].y - stroke[vi - 1].y) <= 0.05 *
           std::abs(stroke[vi].x - stroke[vi - 1].x);
}

enum class PrecisionTier { Open, Ordinary, Critical };

PrecisionTier productionVertexTier(const Stroke& stroke, size_t vi, double cosine,
                                   double glyphHeight, bool join) {
    if (join || cosine < -0.75) return PrecisionTier::Critical;
    if (vi == 0 || vi + 1 >= stroke.size() || cosine >= 0.90) return PrecisionTier::Open;
    const Vec2& a = stroke[vi - 1];
    const Vec2& b = stroke[vi];
    const Vec2& c = stroke[vi + 1];
    const double compactLimit = std::clamp(glyphHeight * 0.35, 8.0, 19.0);
    const double adjacent = std::min(std::hypot(b.x - a.x, b.y - a.y), std::hypot(c.x - b.x, c.y - b.y));
    return cosine < 0.84 && adjacent <= compactLimit ? PrecisionTier::Critical : PrecisionTier::Ordinary;
}

bool startsAtPriorJunction(const DrawingPlan& plan, size_t si, const TimingConfig& timing) {
    if (!usesAuditedDeparture(timing) || si == 0 || si >= plan.strokeGlyphs.size()) return false;
    const auto& stroke = plan.strokes[si];
    const double dx = stroke[1].x - stroke[0].x, dy = stroke[1].y - stroke[0].y;
    const double length = std::hypot(dx, dy);
    const bool upright = std::abs(dx) <= 0.1 * std::abs(dy);
    const bool shortCrossbar = !timing.fastSelectivePrecision && stroke.size() == 2 &&
        length <= 0.75 * plan.glyphWidthScalePx && isHorizontalLeg(stroke, 1);
    if (length < 4.0 || !(upright || shortCrossbar || timing.selectiveQualityPrecision)) return false;
    for (size_t back = 1; back <= std::min<size_t>(si, 2); ++back) {
        if (plan.strokeGlyphs[si - back] != plan.strokeGlyphs[si]) break;
        const auto& previous = plan.strokes[si - back];
        for (size_t j = 1; j < previous.size(); ++j) {
            const double ax = previous[j].x - previous[j - 1].x, ay = previous[j].y - previous[j - 1].y;
            if (std::abs(dx * ax + dy * ay) > 0.25 * length * std::hypot(ax, ay)) continue;
            if (pointToSegmentDistSq(stroke.front(), previous[j - 1], previous[j]) <= 1.44) return true;
        }
    }
    return false;
}

double glyphPostTurnCap(const Stroke& stroke, size_t vi, char glyph, double glyphWidthScalePx,
                        const TimingConfig& timing, const ResolutionAdaptation& ra) {
    if (!timing.selectiveQualityPrecision) return 28.0 * ra.segScale;
    const double priorCap = (glyph == 'U') ? 68.0 :
                            (glyph == 'L' || glyph == 'S' || glyph == '5' || glyph == '9') ? 42.0 : 28.0;
    // A terminal bar can span the full glyph width without being a low-risk cruise.
    return std::max(priorCap * ra.segScale, isHorizontalLeg(stroke, vi) ? 0.75 * glyphWidthScalePx : 0.0);
}

struct SegmentScaleContext {
    bool hasGlyphScale = false;
    bool isHorizontal = false;
    bool isVertical = false;
    bool isDiagonal = false;
    bool isCompactScale = false;
    bool isVeryCompactScale = false;
    double dirScalePx = 0.0;
    double relLen = 0.0;
};

SegmentScaleContext classifySegmentScaleContext(double x0,
                                                double y0,
                                                double x1,
                                                double y1,
                                                double segLen,
                                                double glyphWidthScalePx,
                                                double glyphHeightPx,
                                                bool useNormalizedFontLen = false) {
    SegmentScaleContext ctx;
    const double dx = std::abs(x1 - x0);
    const double dy = std::abs(y1 - y0);
    ctx.isHorizontal = (dx >= dy * 1.8);
    ctx.isVertical = (dy >= dx * 1.8);
    ctx.isDiagonal = (!ctx.isHorizontal && !ctx.isVertical);
    ctx.hasGlyphScale = (glyphWidthScalePx > 1.0 && glyphHeightPx > 1.0);
    ctx.isCompactScale = ctx.hasGlyphScale && (glyphHeightPx <= 38.0 || glyphWidthScalePx <= 26.5);
    ctx.isVeryCompactScale = ctx.hasGlyphScale && (glyphHeightPx <= 30.0 || glyphWidthScalePx <= 21.0);
    if (ctx.hasGlyphScale && segLen > 1e-6) {
        const double ux = dx / segLen;
        const double uy = dy / segLen;
        ctx.dirScalePx = std::hypot(ux * glyphWidthScalePx, uy * glyphHeightPx);
        if (useNormalizedFontLen) {
            ctx.relLen = std::hypot(dx / glyphWidthScalePx, dy / glyphHeightPx);
        } else {
            ctx.relLen = (ctx.dirScalePx > 1.0) ? (segLen / ctx.dirScalePx) : 0.0;
        }
    }
    return ctx;
}

bool isScaleAwareShortIndependent(const Stroke& stroke,
                                  double x0,
                                  double y0,
                                  double x1,
                                  double y1,
                                  double segLen,
                                  double glyphWidthScalePx,
                                  double glyphHeightPx,
                                  bool useNormalizedFontLen = false) {
    if (stroke.size() != 2 || segLen < 1.5) {
        return false;
    }
    const SegmentScaleContext sc = classifySegmentScaleContext(
        x0, y0, x1, y1, segLen, glyphWidthScalePx, glyphHeightPx, useNormalizedFontLen);
    if (sc.isHorizontal) {
        return segLen <= 24.5 && (!sc.hasGlyphScale || sc.relLen <= 0.64);
    }
    if (!sc.hasGlyphScale) {
        return segLen <= 24.5;
    }
    if (sc.isVertical) {
        return sc.relLen <= 0.72 && segLen <= 24.5;
    }
    return (sc.relLen <= 0.45 && segLen <= 37.0) || (sc.relLen <= 0.72 && segLen <= 26.5);
}

bool isScaleAwareDepartureEligible(const Stroke& stroke,
                                   size_t junctionVi,
                                   double turnCos,
                                   double nextSegLen,
                                   const TimingConfig& timing,
                                   double glyphWidthScalePx,
                                   double glyphHeightPx) {
    if (junctionVi == 0 || junctionVi + 1 >= stroke.size() || turnCos >= 0.90) {
        return false;
    }
    const bool nextIsTerm = (junctionVi + 2 >= stroke.size());
    if (nextIsTerm &&
        classifyGeoTerminalRole(stroke, junctionVi + 1, nextSegLen, false) == GeoTerminalRole::RedundantInteriorSeam) {
        return false;
    }
    if (isMovementPrecisionVertex(stroke, junctionVi, turnCos, timing)) {
        return true;
    }
    const double prevLen = std::hypot(stroke[junctionVi].x - stroke[junctionVi - 1].x,
                                      stroke[junctionVi].y - stroke[junctionVi - 1].y);
    const bool isCompact = (glyphWidthScalePx > 1.0 && glyphHeightPx > 1.0) &&
                           (glyphHeightPx <= 38.0 || glyphWidthScalePx <= 26.5);
    return (turnCos < 0.65 && std::min(prevLen, nextSegLen) <= 26.5) ||
           (isCompact && std::min(prevLen, nextSegLen) <= 18.0);
}

bool isEndpointPrecisionTarget(const Stroke& stroke, size_t vi, double segLen, GeoTerminalRole role) {
    if (role == GeoTerminalRole::LoopClosure) return true;
    if (role == GeoTerminalRole::RedundantInteriorSeam) return false;

    const auto& a = stroke[vi - 1];
    const auto& b = stroke[vi];
    const bool axial = std::min(std::abs(b.x - a.x), std::abs(b.y - a.y)) <= 0.5;
    return segLen <= 18.0 || (axial && (segLen <= 26.0 || stroke.size() == 2));
}

// Pure geometric segment speed tier for Mode 11 (decoupled from cruiseStepPx):
//   2 = truly short leg (<= minPrecisionSegPx, e.g. G crossbar, E crossbar, P/R closure, short lobes)
//   1 = compact dense multi-bend chain leg (e.g. S legs, P/G bowls, E horizontal bars)
//   0 = open straight segment eligible for full 2000 px/s cruise
int classifyGeoSegmentTier(const Stroke& stroke,
                           size_t vi,
                           double segLen,
                           double entryTurnCos,
                           double exitTurnCos,
                           const TimingConfig& timing) {
    if (segLen <= timing.minPrecisionSegPx) {
        return 2;
    }
    if (segLen > 25.5) {
        return 0;
    }
    if (segLen <= 22.5) {
        return 1;
    }
    const bool isTerm = (vi + 1 >= stroke.size());
    const double prevLen = (vi >= 2) ? std::hypot(stroke[vi - 1].x - stroke[vi - 2].x,
                                                  stroke[vi - 1].y - stroke[vi - 2].y)
                                     : 1e6;
    const double nextLen = (!isTerm) ? std::hypot(stroke[vi + 1].x - stroke[vi].x,
                                                  stroke[vi + 1].y - stroke[vi].y)
                                     : 1e6;
    const double entryThresh = isTerm ? 0.55 : 0.70;
    const double exitThresh = (vi == 1) ? 0.55 : 0.70;
    if ((vi >= 2 && entryTurnCos < entryThresh && prevLen <= 25.5) ||
        (!isTerm && exitTurnCos < exitThresh && nextLen <= 25.5)) {
        return 1;
    }
    return 0;
}

void classifyGeoBoundary(bool isStrokeEndpoint,
                         double turnCos,
                         bool isExitSide,
                         GeoTerminalRole termRole,
                         const TimingConfig& timing,
                         double& outCoreZonePx,
                         double& outShoulderZonePx,
                         double& outStepPx,
                         int& outStepMs) {
    if (isStrokeEndpoint) {
        if (!isExitSide) {
            outCoreZonePx = 2.0;
            outShoulderZonePx = 5.0;
            outStepPx = std::max(1.0, (timing.startTakeoffStepPx > 0.0) ? timing.startTakeoffStepPx : timing.endpointStepPx);
            outStepMs = std::max(1, (timing.startTakeoffStepMs > 0) ? timing.startTakeoffStepMs : timing.endpointStepMs);
            return;
        }
        if (termRole == GeoTerminalRole::RedundantInteriorSeam) {
            outCoreZonePx = 0.0;
            outShoulderZonePx = 0.0;
            outStepPx = std::max(1.0, timing.approachStepPx);
            outStepMs = std::max(1, timing.approachStepMs);
            return;
        }
        outCoreZonePx = (termRole == GeoTerminalRole::LoopClosure) ? 2.4 : 2.8;
        outShoulderZonePx = (termRole == GeoTerminalRole::LoopClosure) ? 5.0 : 6.5;
        outStepPx = std::max(1.0, timing.endpointStepPx);
        outStepMs = std::max(1, timing.endpointStepMs);
        return;
    }
    if (turnCos < -0.75) {
        outCoreZonePx = isExitSide ? 2.8 : 2.8;
        outShoulderZonePx = isExitSide ? 6.5 : 3.2;
        outStepPx = std::max(1.0, timing.reversalStepPx);
        outStepMs = std::max(1, timing.reversalStepMs);
        return;
    }
    if (turnCos < timing.cornerCosThreshold) {
        outCoreZonePx = isExitSide ? 2.6 : 2.8;
        outShoulderZonePx = isExitSide ? 6.5 : 3.0;
        outStepPx = std::max(1.0, timing.cornerStepPx);
        outStepMs = std::max(1, timing.cornerStepMs);
        return;
    }
    if (turnCos < 0.90) {
        outCoreZonePx = 2.0;
        outShoulderZonePx = 4.5;
        outStepPx = std::max(1.0, timing.nearCornerStepPx);
        outStepMs = std::max(1, timing.bevelStepMs);
        return;
    }
    outCoreZonePx = 0.0;
    outShoulderZonePx = 0.0;
    outStepPx = std::max(1.0, timing.cruiseStepPx);
    outStepMs = std::max(1, timing.moveStepMs);
}

void classifyEnvelopeBoundary(bool isStrokeEndpoint,
                              double turnCos,
                              bool isExitSide,
                              const TimingConfig& timing,
                              const ResolutionAdaptation& ra,
                              double& outCoreZonePx,
                              double& outShoulderZonePx,
                              double& outStepPx,
                              int& outStepMs) {
    if (timing.interpolationMode == 10) {
        const double z = ra.zoneScale;
        const auto scaleStep = [&](double px) {
            return ra.active ? std::clamp(px * ra.stepScale, 1.8, 3.5) : std::max(1.0, px);
        };
        if (isStrokeEndpoint && !isExitSide) {
            outCoreZonePx = ra.active ? std::max(1.5, 2.2 * z) : 2.2;
            outShoulderZonePx = ra.active ? std::max(1.5, 2.2 * z) : 2.2;
            outStepPx = scaleStep((timing.startTakeoffStepPx > 0.0) ? timing.startTakeoffStepPx : timing.endpointStepPx);
            outStepMs = std::max(1, (timing.startTakeoffStepMs > 0) ? timing.startTakeoffStepMs : timing.endpointStepMs);
            return;
        }
        if (isStrokeEndpoint) {
            outCoreZonePx = 2.6 * z;
            outShoulderZonePx = 5.5 * z;
            outStepPx = scaleStep(timing.endpointStepPx);
            outStepMs = std::max(1, timing.endpointStepMs);
            return;
        }
        if (turnCos < -0.75) {
            outCoreZonePx = (isExitSide ? 2.6 : 1.8) * z;
            outShoulderZonePx = (isExitSide ? 4.0 : 1.8) * z;
            outStepPx = scaleStep(timing.cornerStepPx);
            outStepMs = std::max(1, timing.cornerStepMs);
            return;
        }
        if (turnCos < timing.cornerCosThreshold) {
            outCoreZonePx = (isExitSide ? 2.6 : 1.6) * z;
            outShoulderZonePx = (isExitSide ? 3.5 : 1.6) * z;
            outStepPx = scaleStep(timing.cornerStepPx);
            outStepMs = std::max(1, timing.cornerStepMs);
            return;
        }
        if (turnCos < 0.90) {
            outCoreZonePx = (isExitSide ? 1.8 : 1.2) * z;
            outShoulderZonePx = (isExitSide ? 2.2 : 1.2) * z;
            outStepPx = scaleStep(timing.nearCornerStepPx);
            outStepMs = std::max(1, timing.bevelStepMs);
            return;
        }
        outCoreZonePx = 0.0;
        outShoulderZonePx = 0.0;
        outStepPx = ra.cruiseStepPx;
        outStepMs = std::max(1, timing.moveStepMs);
        return;
    }

    if (isStrokeEndpoint) {
        outCoreZonePx = isExitSide ? 4.0 : 3.0;
        outShoulderZonePx = isExitSide ? 8.0 : 3.0;
        outStepPx = std::max(1.0, timing.endpointStepPx);
        outStepMs = std::max(1, timing.endpointStepMs);
        return;
    }
    if (turnCos < -0.75) {
        outCoreZonePx = isExitSide ? 4.5 : 3.5;
        outShoulderZonePx = isExitSide ? 8.0 : 3.5;
        outStepPx = std::max(1.0, timing.reversalStepPx);
        outStepMs = std::max(1, timing.reversalStepMs);
        return;
    }
    if (turnCos < timing.cornerCosThreshold) {
        outCoreZonePx = isExitSide ? 4.0 : 3.0;
        outShoulderZonePx = isExitSide ? 8.0 : 3.0;
        outStepPx = std::max(1.0, timing.cornerStepPx);
        outStepMs = std::max(1, timing.cornerStepMs);
        return;
    }
    if (turnCos < 0.90) {
        outCoreZonePx = isExitSide ? 3.0 : 2.5;
        outShoulderZonePx = isExitSide ? 5.0 : 2.5;
        outStepPx = std::max(1.0, timing.nearCornerStepPx);
        outStepMs = std::max(1, timing.bevelStepMs);
        return;
    }
    outCoreZonePx = 0.0;
    outShoulderZonePx = 0.0;
    outStepPx = std::max(1.0, timing.cruiseStepPx);
    outStepMs = std::max(1, timing.moveStepMs);
}

double nextStrokeTickWaitMs(double nowMs, double strokeDownMs, double periodMs) {
    const double t = std::max(1.0, periodMs);
    const double elapsed = std::max(0.0, nowMs - strokeDownMs);
    const double nextTick = (std::floor(elapsed / t) + 1.0) * t;
    return nextTick - elapsed;
}

int computePreArrivalSplitMs(const TimingConfig& timing,
                             bool isTerminalEndpoint,
                             double exitTurnCos,
                             double nowMs,
                             double strokeDownMs) {
    if (timing.interpolationMode < 8) {
        return 0;
    }
    const int base = std::max(0, timing.vertexPreSplitMs);
    if (timing.interpolationMode == 9) {
        // Skip pre-arrival delay when an estimated stroke-relative tick is <= 6ms away so arrival lands right before the sample.
        if (nextStrokeTickWaitMs(nowMs, strokeDownMs, timing.strokePeriodMs) <= 6.0) {
            return 0;
        }
        if (isTerminalEndpoint) return base;
        return (exitTurnCos < timing.cornerCosThreshold) ? base : std::max(0, base - 4);
    }
    if (isTerminalEndpoint) {
        return base + 2;
    }
    const int bevelTrim = (timing.interpolationMode == 10) ? 4 : 5;
    return (exitTurnCos < timing.cornerCosThreshold) ? base : std::max(0, base - bevelTrim);
}

// 1.0.18..1.0.22 continuous velocity envelope: brief vertex takeoff, ~830-855 px/s interior cruise,
// proportional corner/end deceleration shoulders, optional short-segment full precision (mode 5+),
// dedicated terminal endpoint landing zone (mode 6+), and sampling-aware split/budget protection (mode 8/9).
template <typename OnMove, typename OnWait, typename OnNowMs>
bool emitVelocityEnvelopeSegment(const Stroke& stroke,
                                 size_t vi,
                                 double x0,
                                 double y0,
                                 double x1,
                                 double y1,
                                 double segLen,
                                 double glyphWidthScalePx,
                                 double glyphHeightPx,
                                 char glyph,
                                 const TimingConfig& timing,
                                 const ResolutionAdaptation& ra,
                                 bool fullPrecisionShortSegments,
                                 bool endpointHardened,
                                 bool startJunction,
                                 double strokeDownMs,
                                 int& transferredDepartureMs,
                                 int& lastSentX,
                                 int& lastSentY,
                                 OnMove& onMove,
                                 OnWait& onWait,
                                 OnNowMs& onNowMs,
                                 double& outApproachNearMs) {
    outApproachNearMs = 0.0;
    const bool isTerminalEndpoint = (vi + 1 >= stroke.size());
    const bool isSamplingAware = (timing.interpolationMode >= 8);
    const bool isGeoAware = (timing.interpolationMode == 11);
    const bool isFastSampling = (timing.interpolationMode == 10);
    const bool endpointExperiment = isFastSampling && isTerminalEndpoint &&
                                    timing.precisionExperiment == PrecisionExperiment::EndpointClosure;
    const GeoTerminalRole geoRole = ((isGeoAware && isTerminalEndpoint) || endpointExperiment)
                                        ? classifyGeoTerminalRole(stroke, vi, segLen, endpointExperiment, ra.segScale, ra.seamDistSq)
                                        : GeoTerminalRole::ExposedTip;
    const bool closureEndpoint = protectsBClosure(stroke, vi, segLen, glyph, timing, ra);
    const bool isSeam = isTerminalSeamForSchedule(stroke, vi, segLen, glyph, timing,
                                                  closureEndpoint, isGeoAware, endpointExperiment, geoRole, ra);
    const double entryTurnCos = (vi == 1) ? 1.0 : vertexTurnCosine(stroke, vi - 1);
    const double exitTurnCos = isTerminalEndpoint ? 1.0 : vertexTurnCosine(stroke, vi);
    const bool bevelEntry = !isTerminalEndpoint && protectsDenseBevel(stroke, vi - 1, glyph, glyphHeightPx, timing);
    const bool bevelExit = protectsDenseBevel(stroke, vi, glyph, glyphHeightPx, timing);
    const bool movementExperiment = usesMovementPrecision(timing);
    const bool glyphPrecision = isFastSampling && timing.precisionExperiment == PrecisionExperiment::GlyphPrecision;
    const bool origScaleAware = isFastSampling && timing.precisionExperiment == PrecisionExperiment::ScaleAwarePrecision;
    const bool precisionEfficiency = isFastSampling && timing.precisionExperiment == PrecisionExperiment::PrecisionEfficiency;
    const bool scaleAwarePrecision = origScaleAware || precisionEfficiency;
    const bool loopClosureEntry = isVulnerableLoopClosureSegment(stroke, vi, segLen, glyph, timing, ra);
    const bool transferDeparture = (movementExperiment &&
                                    (timing.precisionExperiment == PrecisionExperiment::MovementOptimized || scaleAwarePrecision)) ||
                                   loopClosureEntry || usesAuditedDeparture(timing);
    const double nextLen = (!isTerminalEndpoint)
                               ? std::hypot(stroke[vi + 1].x - x1, stroke[vi + 1].y - y1)
                               : 1e6;
    const double mvSegScale = (timing.selectiveQualityPrecision && isQualityFocusGlyph(glyph)) ? 1.25 : ra.segScale;
    const bool protectEntry = scaleAwarePrecision
                                  ? isScaleAwareDepartureEligible(stroke, vi - 1, entryTurnCos, segLen, timing,
                                                                  glyphWidthScalePx, glyphHeightPx)
                                  : (movementExperiment && isMovementPrecisionVertex(stroke, vi - 1, entryTurnCos, timing, mvSegScale));
    const bool protectExit = scaleAwarePrecision
                                 ? (!isTerminalEndpoint &&
                                    isScaleAwareDepartureEligible(stroke, vi, exitTurnCos, nextLen, timing,
                                                                  glyphWidthScalePx, glyphHeightPx))
                                 : (movementExperiment && isMovementPrecisionVertex(stroke, vi, exitTurnCos, timing, mvSegScale));
    const bool isLoopClosure = isTerminalEndpoint &&
                               classifyGeoTerminalRole(stroke, vi, segLen, false, ra.segScale, ra.seamDistSq) == GeoTerminalRole::LoopClosure;
    const bool terminalPostTurn = isTerminalEndpoint && isTerminalPostTurn(vi, entryTurnCos, isSeam, isLoopClosure, timing);
    const SegmentScaleContext saScale = (scaleAwarePrecision || ra.active || timing.selectiveQualityPrecision)
                                            ? classifySegmentScaleContext(x0, y0, x1, y1, segLen,
                                                                          glyphWidthScalePx, glyphHeightPx,
                                                                          precisionEfficiency || ra.active)
                                            : SegmentScaleContext{};
    const bool isShortCrossbar = scaleAwarePrecision
                                     ? isScaleAwareShortIndependent(stroke, x0, y0, x1, y1, segLen,
                                                                    glyphWidthScalePx, glyphHeightPx,
                                                                    precisionEfficiency)
                                     : (ra.active
                                            ? (stroke.size() == 2 && segLen <= 24.5 * ra.segScale &&
                                               (!saScale.hasGlyphScale || saScale.relLen <= 0.68))
                                            : (stroke.size() == 2 &&
                                               (segLen <= 24.5 || (timing.selectiveQualityPrecision && glyph == 'Q'))));
    const bool isShortPostTurn = terminalPostTurn &&
                                 (scaleAwarePrecision
                                      ? (segLen <= 28.0 || (saScale.isCompactScale && saScale.relLen <= 0.72))
                                      : (segLen <= glyphPostTurnCap(stroke, vi, glyph, glyphWidthScalePx, timing, ra)));
    const bool qualityReversalEntry = timing.selectiveQualityPrecision &&
                                      isQualityDiagonalReversal(stroke, vi - 1, entryTurnCos);
    const bool qualityReversalExit = timing.selectiveQualityPrecision &&
                                     isQualityDiagonalReversal(stroke, vi, exitTurnCos);
    const bool qualityRiskyStart = timing.selectiveQualityPrecision && vi == 1 &&
                                   (qualityReversalExit || (exitTurnCos < timing.cornerCosThreshold &&
                                                           isHorizontalLeg(stroke, vi)));
    const bool fastTiered = timing.fastSelectivePrecision && !timing.bevelPrecisionV2;
    const auto entryTier = fastTiered ? productionVertexTier(stroke, vi - 1, entryTurnCos, glyphHeightPx,
                          loopClosureEntry || (vi > 1 && isBSpineJoin(stroke, vi - 1, glyph, timing, ra.seamDistSq)))
                          : PrecisionTier::Open;
    const auto exitTier = fastTiered ? productionVertexTier(stroke, vi, exitTurnCos, glyphHeightPx,
                          closureEndpoint || isBSpineJoin(stroke, vi, glyph, timing, ra.seamDistSq))
                          : PrecisionTier::Open;
    const bool fastCriticalLeg = fastTiered &&
        (closureEndpoint || loopClosureEntry || isShortCrossbar ||
         (segLen <= std::clamp(glyphHeightPx * 0.35, 8.0, 19.0) &&
          (entryTier != PrecisionTier::Open || exitTier != PrecisionTier::Open || isTerminalEndpoint)));
    const bool fastOrdinaryLanding = fastTiered && !fastCriticalLeg && !isTerminalEndpoint &&
                                     exitTier == PrecisionTier::Open;
    const bool sparseCruise = timing.fastSelectivePrecision && !fastCriticalLeg && !loopClosureEntry && !closureEndpoint;
    const bool qualityVulnerableEntry = timing.selectiveQualityPrecision && vi > 1 &&
        productionVertexTier(stroke, vi - 1, entryTurnCos, glyphHeightPx, loopClosureEntry) == PrecisionTier::Critical;
    const bool qualityVulnerableExit = timing.selectiveQualityPrecision && !isTerminalEndpoint &&
        productionVertexTier(stroke, vi, exitTurnCos, glyphHeightPx, isBSpineJoin(stroke, vi, glyph, timing, ra.seamDistSq)) == PrecisionTier::Critical;
    const bool qualityCompactBend = timing.selectiveQualityPrecision && vi >= 2 && !isTerminalEndpoint &&
                                    entryTurnCos < 0.82 && exitTurnCos < 0.82 &&
                                    segLen <= std::min(28.0, glyphHeightPx * 0.76);
    const bool exactQualityZones = timing.selectiveQualityPrecision &&
        (qualityRiskyStart || qualityReversalEntry || qualityReversalExit || qualityVulnerableEntry ||
         qualityVulnerableExit || qualityCompactBend || isShortPostTurn || isShortCrossbar || closureEndpoint || loopClosureEntry ||
         (vi == 1 && startJunction));

    double entryCorePx = 0.0, entryShoulderPx = 0.0, entryStepPx = 2.5;
    int entryStepMs = 10;
    double exitCorePx = 0.0, exitShoulderPx = 0.0, exitStepPx = 2.5;
    int exitStepMs = 10;

    if (isGeoAware) {
        classifyGeoBoundary(
            vi == 1, entryTurnCos, false, GeoTerminalRole::ExposedTip,
            timing, entryCorePx, entryShoulderPx, entryStepPx, entryStepMs);
        classifyGeoBoundary(
            isTerminalEndpoint, exitTurnCos, true, geoRole,
            timing, exitCorePx, exitShoulderPx, exitStepPx, exitStepMs);
    } else {
        classifyEnvelopeBoundary(
            vi == 1, entryTurnCos, false,
            timing, ra, entryCorePx, entryShoulderPx, entryStepPx, entryStepMs);
        if ((timing.interpolationMode == 8 || timing.interpolationMode == 9) && vi == 1) {
            entryCorePx = 3.5;
            entryShoulderPx = 4.0;
        }
        classifyEnvelopeBoundary(
            isTerminalEndpoint, exitTurnCos, true,
            timing, ra, exitCorePx, exitShoulderPx, exitStepPx, exitStepMs);
    }

    const double cruisePx = ra.cruiseStepPx;
    const int cruiseMs = std::max(1, timing.moveStepMs);
    const double baseApproachPx = ra.active ? std::clamp(timing.approachStepPx * ra.stepScale, 2.8, 5.2)
                                            : std::max(1.0, timing.approachStepPx);
    const int baseApproachMs = std::max(1, timing.approachStepMs);

    const double scaledLandingZone = timing.endLandingZonePx * ra.zoneScale;
    if (!isGeoAware && endpointHardened && isTerminalEndpoint && !isSeam &&
        scaledLandingZone > (isFastSampling ? exitShoulderPx : 8.0)) {
        // Adapt extended endpoint landing zone strictly on stroke endpoints without shrinking entry or forcing cruise on short segments.
        const double floorPx = isFastSampling ? (4.5 * ra.zoneScale) : 8.0;
        const double frac = isFastSampling ? 0.20 : 0.38;
        exitShoulderPx = std::min(scaledLandingZone, std::max(floorPx, segLen * frac));
        exitCorePx = std::min(timing.endCoreZonePx * ra.zoneScale, exitShoulderPx * 0.55);
    }

    const double baselineCruisePx = ra.baselineCruisePx;
    const int geoTier = isGeoAware ? classifyGeoSegmentTier(stroke, vi, segLen, entryTurnCos, exitTurnCos, timing) : 0;

    bool applyEntryProtection = false;
    bool protectEndpoint = false;
    bool isShortPrecisionSegment = false;
    if (scaleAwarePrecision) {
        // 1. Finalize required entry and exit protection zones before classifying cruise eligibility.
        applyEntryProtection = protectEntry;
        if (applyEntryProtection) {
            entryShoulderPx = std::max(entryShoulderPx, std::min(4.0, segLen * 0.40));
        }
        if (protectExit) {
            exitCorePx = std::max(exitCorePx, std::min(3.8, segLen * 0.40));
            exitShoulderPx = std::max(exitShoulderPx, std::min(5.5, segLen * 0.55));
        }
        if (isShortCrossbar) {
            entryShoulderPx = std::max(entryShoulderPx, std::min(2.4, segLen * 0.18));
        }
        const bool compactExposedTip = isTerminalEndpoint && !isSeam && !isLoopClosure &&
                                       saScale.isCompactScale && segLen <= 22.0;
        const bool saEndpoint = isTerminalEndpoint && (isShortCrossbar || isShortPostTurn || compactExposedTip);
        protectEndpoint = saEndpoint;
        if (saEndpoint) {
            exitShoulderPx = std::max(exitShoulderPx, std::min(6.0, segLen * 0.42));
            exitCorePx = std::max(exitCorePx, std::min(2.6, exitShoulderPx * 0.55));
        } else if (isTerminalEndpoint && !isSeam && isLoopClosure && saScale.isCompactScale && segLen <= 22.0) {
            exitShoulderPx = std::max(exitShoulderPx, std::min(5.0, segLen * 0.42));
            exitCorePx = std::max(exitCorePx, std::min(2.4, exitShoulderPx * 0.55));
        }

        // 2. Resolve only genuine overlaps (do not shrink essential zones just to force short cruise).
        const double totalBoundary = entryShoulderPx + exitShoulderPx;
        if (totalBoundary > segLen && totalBoundary > 1e-6) {
            const double scale = segLen / totalBoundary;
            entryShoulderPx *= scale;
            exitCorePx *= scale;
            exitShoulderPx *= scale;
        }

        // 3. Measure remaining usable cruise distance after final protection zones.
        const double remainingCruisePx = std::max(0.0, segLen - (entryShoulderPx + exitShoulderPx));

        // 4. Keep short, high-risk, and two-sided bounded bend segments in precision traversal.
        const bool isFullHeightStem = saScale.isVertical && saScale.hasGlyphScale && saScale.relLen >= 0.85 && segLen > 24.0;
        const bool boundedBendLeg = (stroke.size() >= 3 && !isFullHeightStem &&
                                     vi >= 2 && entryTurnCos < 0.70 &&
                                     !isTerminalEndpoint && exitTurnCos < 0.70);
        const bool compactBendPrecision = boundedBendLeg &&
                                          ((saScale.isVeryCompactScale && (segLen <= 25.0 || remainingCruisePx < 16.0)) ||
                                           (saScale.isCompactScale && (!saScale.hasGlyphScale || saScale.relLen <= 0.78) && remainingCruisePx < 15.0) ||
                                           (entryTurnCos < 0.65 && exitTurnCos < 0.65 && remainingCruisePx < 14.0));
        isShortPrecisionSegment = fullPrecisionShortSegments &&
                                  (isShortCrossbar || remainingCruisePx < baselineCruisePx || compactBendPrecision);
    } else {
        const double z = ra.zoneScale;
        const bool targetedBevelV2 = isFastSampling && timing.bevelPrecisionV2 && (bevelEntry || bevelExit);
        const double scaledMinSeg = endpointHardened ? (timing.minPrecisionSegPx * ra.segScale) : 0.0;
        const double shortCeilingPx = std::max(
            entryShoulderPx + exitShoulderPx + std::max(baselineCruisePx, isFastSampling ? (3.0 * ra.stepScale) : 6.0),
            scaledMinSeg);
        if (!targetedBevelV2) {
            isShortPrecisionSegment =
                fullPrecisionShortSegments &&
                (isGeoAware
                     ? (geoTier > 0)
                     : (segLen <= shortCeilingPx || (glyphPrecision && isShortCrossbar) || qualityCompactBend ||
                        (ra.active && saScale.hasGlyphScale && saScale.relLen <= 0.42 && segLen <= 28.0 * ra.segScale)));
        }

        applyEntryProtection = protectEntry && (!isTerminalEndpoint || (glyphPrecision && (terminalPostTurn || loopClosureEntry)));
        if (applyEntryProtection) {
            entryShoulderPx = std::max(entryShoulderPx, std::min(4.0 * z, segLen * 0.40));
        }
        if (protectExit) {
            exitCorePx = std::max(exitCorePx, std::min(3.8 * z, segLen * 0.40));
            exitShoulderPx = std::max(exitShoulderPx, std::min(5.5 * z, segLen * 0.55));
        }
        if (timing.selectiveQualityPrecision && (glyph == 'B' || glyph == 'D') && !isTerminalEndpoint) {
            if (vi >= 2 && entryTurnCos >= timing.cornerCosThreshold && entryTurnCos < 0.90) {
                entryShoulderPx = std::max(entryShoulderPx, std::min(3.4 * z, segLen * 0.36));
            }
            if (exitTurnCos >= timing.cornerCosThreshold && exitTurnCos < 0.90) {
                exitCorePx = std::max(exitCorePx, std::min(2.8 * z, segLen * 0.36));
                exitShoulderPx = std::max(exitShoulderPx, std::min(4.2 * z, segLen * 0.48));
            }
        }
        const bool gpEndpoint = glyphPrecision && isTerminalEndpoint && (isShortCrossbar || isShortPostTurn);
        const bool epEndpoint = endpointExperiment && isEndpointPrecisionTarget(stroke, vi, segLen, geoRole);
        protectEndpoint = epEndpoint || gpEndpoint || closureEndpoint;
        if (glyphPrecision && isShortCrossbar) {
            entryShoulderPx = std::max(entryShoulderPx, std::min(2.4 * z, segLen * 0.18));
        }
        if (epEndpoint || closureEndpoint) {
            exitShoulderPx = std::max(exitShoulderPx, std::min(7.5 * z, segLen * 0.55));
            exitCorePx = std::max(exitCorePx, std::min(3.2 * z, exitShoulderPx * 0.60));
        } else if (gpEndpoint) {
            exitShoulderPx = std::max(exitShoulderPx, std::min(6.0 * z, segLen * 0.42));
            exitCorePx = std::max(exitCorePx, std::min(2.6 * z, exitShoulderPx * 0.55));
        }

        if (bevelEntry) entryShoulderPx = std::max(entryShoulderPx, std::min(5.0 * z, segLen * 0.55));
        if (bevelExit) {
            exitCorePx = std::max(exitCorePx, std::min(3.8 * z, segLen * 0.45));
            exitShoulderPx = std::max(exitShoulderPx, std::min(6.0 * z, segLen * 0.60));
        }
        if (qualityReversalEntry || qualityVulnerableEntry) {
            entryShoulderPx = std::max(entryShoulderPx, std::min(6.0 * z, segLen * 0.36));
        }
        if (qualityRiskyStart) {
            // Let the first samples trace the opening leg rather than leaping over its tip.
            entryShoulderPx = std::max(entryShoulderPx, std::min(4.0 * z, segLen * 0.40));
            entryStepPx = std::min(entryStepPx, 1.2);
            entryStepMs = std::max(entryStepMs, 13);
        }
        if (vi == 1 && startJunction && (timing.selectiveQualityPrecision || std::abs(x1 - x0) <= 0.1 * std::abs(y1 - y0))) {
            entryShoulderPx = std::max(entryShoulderPx, std::min(3.5 * z, segLen * 0.40));
            entryStepPx = std::min(entryStepPx, 1.2);
            if (timing.selectiveQualityPrecision) entryStepMs = std::max(entryStepMs, 13);
        }
        if (qualityReversalExit || qualityVulnerableExit) {
            exitCorePx = std::max(exitCorePx, std::min(4.5 * z, segLen * 0.40));
            exitShoulderPx = std::max(exitShoulderPx, std::min(7.0 * z, segLen * 0.55));
        }
        if ((qualityReversalEntry || qualityReversalExit) && fullPrecisionShortSegments &&
            segLen - entryShoulderPx - exitShoulderPx < baselineCruisePx) {
            isShortPrecisionSegment = true;
        }
        const double totalBoundary = entryShoulderPx + exitShoulderPx;
        if (exactQualityZones || fastTiered || targetedBevelV2) {
            // Bevel Precision V2: resolve genuine overlap only (no 55% shrink), then classify cruise eligibility.
            if (totalBoundary > segLen && totalBoundary > 1e-6) {
                const double scale = segLen / totalBoundary;
                entryShoulderPx *= scale;
                exitCorePx *= scale;
                exitShoulderPx *= scale;
            }
            const double remainingCruisePx = std::max(0.0, segLen - (entryShoulderPx + exitShoulderPx));
            const double finalizedShortCeilingPx =
                std::max(entryShoulderPx + exitShoulderPx + baselineCruisePx,
                         endpointHardened ? timing.minPrecisionSegPx : 0.0);
            const bool closeBevelVertices = !isTerminalEndpoint && entryTurnCos < 0.75 && exitTurnCos < 0.75 &&
                                            remainingCruisePx < 14.0;
            if (fastTiered) {
                const double minCruise = fastCriticalLeg ? baselineCruisePx
                    : (entryTier == PrecisionTier::Open && exitTier == PrecisionTier::Open) ? 6.0 : 8.0;
                isShortPrecisionSegment = fullPrecisionShortSegments &&
                    (isShortCrossbar || remainingCruisePx < minCruise);
            } else if (exactQualityZones) {
                isShortPrecisionSegment = fullPrecisionShortSegments &&
                    (isShortCrossbar || qualityCompactBend || segLen <= scaledMinSeg || remainingCruisePx < baselineCruisePx);
            } else {
                isShortPrecisionSegment = fullPrecisionShortSegments &&
                    (segLen <= finalizedShortCeilingPx || remainingCruisePx < baselineCruisePx || closeBevelVertices);
            }
        } else if (isShortPrecisionSegment) {
            // Keep short bevel/chamfer/hook/spur segments completely out of high-speed cruise.
            if (totalBoundary > segLen && totalBoundary > 1e-6) {
                const double scale = segLen / totalBoundary;
                entryShoulderPx *= scale;
                exitCorePx *= scale;
                exitShoulderPx *= scale;
            }
        } else {
            const double nonShortFrac = (isFastSampling || isGeoAware) ? 0.55 : 0.65;
            if (totalBoundary > segLen * nonShortFrac && totalBoundary > 1e-6) {
                const double scale = (segLen * nonShortFrac) / totalBoundary;
                entryShoulderPx *= scale;
                exitCorePx *= scale;
                exitShoulderPx *= scale;
            }
        }
    }

    double approachPx = isGeoAware ? 6.5 : baseApproachPx;
    int approachMs = isGeoAware ? 6 : baseApproachMs;
    if (isGeoAware) {
        if (geoTier == 2) {
            approachPx = std::max(1.0, timing.shortApproachStepPx);
            approachMs = std::max(1, timing.shortApproachStepMs);
        } else if (geoTier == 1) {
            approachPx = 7.8;
            approachMs = 6;
        }
    } else if (endpointHardened && isTerminalEndpoint && !isSeam && !isShortPrecisionSegment && timing.endApproachStepPx > 0.0) {
        approachPx = ra.active ? std::clamp(timing.endApproachStepPx * ra.stepScale, 3.8, 7.5)
                               : std::max(1.0, timing.endApproachStepPx);
        approachMs = std::max(1, timing.endApproachStepMs);
    } else if (endpointHardened && isShortPrecisionSegment && timing.shortApproachStepPx > 0.0) {
        approachPx = ((glyphPrecision || scaleAwarePrecision) && isShortCrossbar)
                         ? (ra.active ? std::clamp(4.2 * ra.stepScale, 3.0, 5.8) : 4.2)
                         : (ra.active ? std::clamp(timing.shortApproachStepPx * ra.stepScale, 3.4, 6.5)
                                      : std::max(1.0, timing.shortApproachStepPx));
        approachMs = ((glyphPrecision || scaleAwarePrecision) && isShortCrossbar) ? 6 : std::max(1, timing.shortApproachStepMs);
    }
    const double shoulderEntryStart = std::max(0.0, segLen - exitShoulderPx);
    const double shortPostTurnCruise = (ra.active && ra.mapScale < 1.0) ? std::max(5.5, 9.0 * ra.mapScale) : 9.0;
    const double segCruisePx =
        ((glyphPrecision || scaleAwarePrecision) && isShortPostTurn)
            ? shortPostTurnCruise
            : cruisePx;

    const int targetX = static_cast<int>(std::lround(x1));
    const int targetY = static_cast<int>(std::lround(y1));
    const bool accountSubmittedApproach = usesAuditedDeparture(timing);
    double nearVertexEnterMs = -1.0;
    double exactVertexEnterMs = -1.0;
    int departureMs = transferDeparture ? transferredDepartureMs :
                      (glyphPrecision ? applyEntryProtection : protectEntry)
                          ? movementDepartureDelayMs(segLen, isTerminalEndpoint, ra.segScale) : 0;
    transferredDepartureMs = 0;
    if (vi == 1 && (startJunction || (qualityRiskyStart && segLen >= 4.0))) {
        const double lead = std::min(timing.selectiveQualityPrecision ? 2.0 : 1.4, segLen * 0.25) / segLen;
        const int leadX = static_cast<int>(std::lround(x0 + (x1 - x0) * lead));
        const int leadY = static_cast<int>(std::lround(y0 + (y1 - y0) * lead));
        if (leadX != lastSentX || leadY != lastSentY) {
            if (!onMove(leadX, leadY) || !onWait(11, WaitPhase::Retrace, 0.0) ||
                !onMove(lastSentX, lastSentY) || !onWait(15, WaitPhase::Dwell, 0.0)) return false;
        }
    }
    if (fastTiered && entryTier == PrecisionTier::Critical) {
        entryStepPx = std::min(entryStepPx, 2.1);
        entryStepMs = std::max(entryStepMs, 8);
    }
    if (fastTiered && (exitTier == PrecisionTier::Critical ||
                       (isTerminalEndpoint && !isSeam && (!loopClosureEntry || segLen <= 18.0)))) {
        exitStepPx = std::min(exitStepPx, 2.1);
        exitStepMs = std::max(exitStepMs, 8);
    }
    if (fastCriticalLeg && isShortPrecisionSegment) {
        approachPx = std::min(approachPx, 4.2);
        approachMs = std::max(approachMs, 7);
    } else if (fastTiered && isShortPrecisionSegment) {
        approachPx = std::max(approachPx, 6.2);
    }
    if (timing.fastSelectivePrecision && !fastTiered) {
        // The measured production loop baseline keeps its validated approach.
        if (closureEndpoint || loopClosureEntry) {
            entryStepPx = std::min(entryStepPx, 2.1);
            exitStepPx = std::min(exitStepPx, 2.1);
            entryStepMs = std::max(entryStepMs, 8);
            exitStepMs = std::max(exitStepMs, 8);
        }
        if ((bevelEntry || bevelExit) && isShortPrecisionSegment) {
            approachPx = std::min(approachPx, 4.4);
            approachMs = std::max(approachMs, 7);
            entryStepMs = std::max(entryStepMs, 7);
            exitStepMs = std::max(exitStepMs, 7);
        }
    }
    double d = 0.0;
    while (d < segLen - 1e-6) {
        const double rem = segLen - d;
        const bool sparseInterior = sparseCruise && !isShortPrecisionSegment &&
            d >= entryShoulderPx + segCruisePx && rem >= exitShoulderPx + 2.0 * segCruisePx;
        const double cruiseStride = sparseInterior ? std::min(1.5 * segCruisePx, 18.0) : segCruisePx;
        double stepPx = isShortPrecisionSegment ? approachPx : cruiseStride;
        int stepMs = isShortPrecisionSegment ? approachMs : static_cast<int>(std::lround(cruiseMs * cruiseStride / segCruisePx));
        bool isCruiseStep = !isShortPrecisionSegment;

        bool clampedToShoulder = false;
        if (entryShoulderPx > 0.0 && d < entryShoulderPx) {
            isCruiseStep = false;
            if (entryStepPx < stepPx || (std::abs(entryStepPx - stepPx) < 1e-6 && entryStepMs > stepMs)) {
                stepPx = entryStepPx;
                stepMs = entryStepMs;
            }
        }
        if (exitShoulderPx > 0.0 && rem <= exitShoulderPx + 1e-6) {
            isCruiseStep = false;
            if (rem <= exitCorePx + 1e-6) {
                if (exitStepPx < stepPx || (std::abs(exitStepPx - stepPx) < 1e-6 && exitStepMs > stepMs)) {
                    stepPx = exitStepPx;
                    stepMs = exitStepMs;
                }
            } else if (approachPx < stepPx || (std::abs(approachPx - stepPx) < 1e-6 && approachMs > stepMs)) {
                stepPx = approachPx;
                stepMs = approachMs;
            }
        } else if (!isShortPrecisionSegment &&
                   exitShoulderPx > 0.0 &&
                   d < shoulderEntryStart &&
                   d + stepPx > shoulderEntryStart) {
            const double clampStep = shoulderEntryStart - d;
            if (clampStep >= (endpointHardened ? ra.minClampPx : 1.5)) {
                stepPx = clampStep;
                stepMs = std::max((isFastSampling || isGeoAware) ? 2 : 3,
                                  static_cast<int>(std::lround(static_cast<double>(cruiseMs) * (stepPx / baselineCruisePx))));
                clampedToShoulder = true;
            } else if (endpointHardened) {
                // Avoid blasting a full high-speed cruise hop deep into the exit landing zone when < 2 px from shoulderEntryStart.
                isCruiseStep = false;
                stepPx = approachPx;
                stepMs = approachMs;
            }
        }

        double nextD = segLen;
        if (precisionEfficiency) {
            const bool hasVertexAnchor = (isTerminalEndpoint || exitTurnCos < 0.90) && !isSeam;
            const bool withinCoreApproach = (stepPx <= std::max(4.2, exitCorePx) + 1e-6);
            if (clampedToShoulder) {
                nextD = d + stepPx;
            } else if (rem > stepPx + 1e-6) {
                if (hasVertexAnchor && !isCruiseStep && withinCoreApproach &&
                    rem <= stepPx + 1.6 + 1e-6 &&
                    rem > 1.6 + 0.8) {
                    // Land cleanly once on the 1.6 px pre-arrival anchor instead of double-splitting into an extra hop.
                    nextD = segLen - 1.6;
                } else if (rem <= stepPx * 1.35) {
                    const double halfRem = rem * 0.5;
                    if (hasVertexAnchor && !isCruiseStep && withinCoreApproach && rem > 4.6 && halfRem > 2.3) {
                        nextD = d + stepPx;
                    } else {
                        nextD = d + halfRem;
                        if (isCruiseStep && !hasVertexAnchor) {
                            stepMs = std::max(2, static_cast<int>(std::lround(
                                static_cast<double>(cruiseMs) * (halfRem / baselineCruisePx))));
                        }
                    }
                } else {
                    nextD = d + stepPx;
                }
            }
        } else if (sparseInterior || ((exactQualityZones || fastTiered) && clampedToShoulder)) {
            nextD = d + stepPx;
        } else {
            if (rem > stepPx + 1e-6) {
                if (rem <= stepPx * 1.35) {
                    // Open and ordinary legs can use the existing landing anchor rather
                    // than first inserting another short hop toward it.
                    nextD = fastTiered && !fastCriticalLeg && exitTier == PrecisionTier::Open &&
                            !isTerminalEndpoint ? segLen : d + rem * 0.5;
                } else {
                    nextD = d + stepPx;
                }
            }
        }

        const double exitGuardRemMin = (ra.active && ra.mapScale < 1.0) ? std::max(2.5, 3.2 * ra.mapScale) : 3.2;
        const double exitGuardSlack = (ra.active && ra.mapScale < 1.0) ? std::max(1.2, 1.5 * ra.mapScale) : 1.5;
        const double exitGuardOffset = (ra.active && ra.mapScale < 1.0) ? std::max(1.6, 2.0 * ra.mapScale) : 2.0;
        // Once an ordinary interior turn is within one precision step, land
        // on the real vertex instead of paying for a second near-vertex event.
        const bool landDirectly = fastOrdinaryLanding && !clampedToShoulder && rem <= 4.6;
        if (landDirectly) {
            nextD = segLen;
            isCruiseStep = false;
        }
        if (!landDirectly && (protectExit || protectEndpoint) && rem >= exitGuardRemMin && segLen - nextD < exitGuardSlack) {
            nextD = segLen - exitGuardOffset;
            isCruiseStep = false;
            stepMs = exitStepMs;
        } else if (!landDirectly && isFastSampling && (isTerminalEndpoint || exitTurnCos < 0.90) && !isSeam &&
                   nextD >= segLen - 1e-6 && rem > ra.anchorRemMinPx) {
            // Anchor final approach step ~1.6 px (scaled across minimap sizes) before non-seam corners/endpoints.
            nextD = segLen - ra.anchorOffsetPx;
            isCruiseStep = false;
            stepMs = std::min(stepMs, std::max(1, timing.cornerStepMs));
        } else if (isGeoAware && (isTerminalEndpoint || exitTurnCos < 0.90) && !isSeam &&
                   nextD >= segLen - 1e-6 && rem > 2.6) {
            // Avoid leaping straight over the core radius on non-collinear corners and non-seam endpoints; land once inside 1.8 px before vertex.
            nextD = segLen - 1.8;
            isCruiseStep = false;
            stepMs = exitStepMs;
        }

        if (precisionEfficiency && nextD < segLen - 1e-6) {
            const double preT = nextD / segLen;
            const int preX = static_cast<int>(std::lround(x0 + (x1 - x0) * preT));
            const int preY = static_cast<int>(std::lround(y0 + (y1 - y0) * preT));
            if (preX == lastSentX && preY == lastSentY) {
                d = nextD;
                if (nearVertexEnterMs < 0.0 && (segLen - d) <= 2.2) {
                    nearVertexEnterMs = onNowMs();
                }
                continue;
            }
        }

        if (isFastSampling && nearVertexEnterMs < 0.0 && (segLen - d) <= ra.nearVertexPx) {
            nearVertexEnterMs = onNowMs();
        }
        if (isSamplingAware && !isSeam && nextD >= segLen - 1e-6 && rem >= 0.8 && (isTerminalEndpoint || exitTurnCos < 0.90)) {
            int preMs = computePreArrivalSplitMs(timing, isTerminalEndpoint, exitTurnCos, onNowMs(), strokeDownMs);
            if (bevelExit && !timing.bevelPrecisionV2) preMs = std::max(0, preMs - 4);
            if (preMs > 0) {
                if (!onWait(preMs, WaitPhase::Dwell, 0.0)) return false;
            }
        }

        d = nextD;
        if (!accountSubmittedApproach && isSamplingAware && nearVertexEnterMs < 0.0 &&
            (segLen - d) <= (isFastSampling ? ra.nearVertexPx : 2.3)) {
            nearVertexEnterMs = onNowMs();
        }

        const double t = d / segLen;
        const int px = static_cast<int>(std::lround(x0 + (x1 - x0) * t));
        const int py = static_cast<int>(std::lround(y0 + (y1 - y0) * t));
        if (px != lastSentX || py != lastSentY) {
            const double hopPx = std::hypot(static_cast<double>(px - lastSentX),
                                            static_cast<double>(py - lastSentY));
            if (!onMove(px, py)) return false;
            lastSentX = px;
            lastSentY = py;
            if (accountSubmittedApproach && nearVertexEnterMs < 0.0 && (segLen - d) <= ra.nearVertexPx) {
                nearVertexEnterMs = onNowMs();
            }
            if (isGeoAware && exactVertexEnterMs < 0.0 && px == targetX && py == targetY) {
                exactVertexEnterMs = onNowMs();
            }
            if (d < segLen - 1e-6) {
                const WaitPhase ph = isCruiseStep ? WaitPhase::CruiseMove : WaitPhase::Move;
                if (!onWait(stepMs + departureMs, ph, hopPx)) return false;
                departureMs = 0;
            } else if (transferDeparture && departureMs > 0) {
                if (!onWait(departureMs, WaitPhase::Move, 0.0)) return false;
                departureMs = 0;
            }
        }
    }
    if (isGeoAware) {
        outApproachNearMs = (exactVertexEnterMs >= 0.0) ? std::max(0.0, onNowMs() - exactVertexEnterMs) : 0.0;
    } else if (isSamplingAware && nearVertexEnterMs >= 0.0) {
        outApproachNearMs = std::max(0.0, onNowMs() - nearVertexEnterMs);
    }
    return !transferDeparture || departureMs == 0 || onWait(departureMs, WaitPhase::Move, 0.0);
}

int computeStepsForSegment(double segLen, const TimingConfig& timing) {
    if (timing.interpolationMode == 1) {
        // Vertex-only mode: single jump directly to next geometric vertex
        return 1;
    }
    const double stepLimit = std::max(1.0, timing.moveStepPx);
    if (segLen <= stepLimit) {
        return 1;
    }
    return std::max(2, static_cast<int>(std::ceil(segLen / stepLimit)));
}

// Retraces strictly backward along existing final stroke geometry while LEFTDOWN remains held
// so additional movement deltas register at/near the endpoint without creating visible off-stroke lines.
template <typename OnMove, typename OnWait>
bool emitEndpointRetrace(double x0,
                         double y0,
                         double x1,
                         double y1,
                         double segLen,
                         const TimingConfig& timing,
                         int preDwellMs,
                         int postDwellMs,
                         int& lastSentX,
                         int& lastSentY,
                         OnMove& onMove,
                         OnWait& onWait,
                         bool returnToEndpoint = false,
                         double retraceDistOverride = -1.0,
                         double retraceStepOverride = -1.0) {
    if (!onWait(preDwellMs, WaitPhase::Dwell, 0.0)) return false;

    const double baseRetrace = (retraceDistOverride > 0.0)
                                   ? retraceDistOverride
                                   : (returnToEndpoint ? 3.2 : timing.endRetracePx);
    const double maxSafeRetrace = std::min(baseRetrace, segLen * 0.35);
    const double stepPx = std::max(1.0, (retraceStepOverride > 0.0) ? retraceStepOverride : timing.endRetraceStepPx);
    const double ux = (x1 - x0) / segLen;
    const double uy = (y1 - y0) / segLen;
    const int retraceStepWaitMs = (returnToEndpoint && retraceDistOverride > 0.0)
                                      ? std::min(6, timing.endRetraceStepMs)
                                      : timing.endRetraceStepMs;
    double b = 0.0;
    while (b < maxSafeRetrace - 1e-6) {
        b = std::min(maxSafeRetrace, b + stepPx);
        const int rx = static_cast<int>(std::lround(x1 - ux * b));
        const int ry = static_cast<int>(std::lround(y1 - uy * b));
        if (rx != lastSentX || ry != lastSentY) {
            if (!onMove(rx, ry)) return false;
            lastSentX = rx;
            lastSentY = ry;
            if (b < maxSafeRetrace - 1e-6) {
                if (!onWait(retraceStepWaitMs, WaitPhase::Retrace, 0.0)) return false;
            }
        }
    }
    if (returnToEndpoint) {
        const int endX = static_cast<int>(std::lround(x1));
        const int endY = static_cast<int>(std::lround(y1));
        if (lastSentX != endX || lastSentY != endY) {
            const double hopPx = std::hypot(static_cast<double>(endX - lastSentX),
                                            static_cast<double>(endY - lastSentY));
            const int returnMs = std::max(1, retraceStepWaitMs);
            if (!onWait(returnMs, WaitPhase::Retrace, hopPx) || !onMove(endX, endY)) return false;
            lastSentX = endX;
            lastSentY = endY;
            postDwellMs = std::max(8, postDwellMs - returnMs);
        }
    }
    return onWait(postDwellMs, WaitPhase::Dwell, 0.0);
}

int classifyVertexDwellMs(const Stroke& stroke, size_t vi,
                          double x0, double y0, double x1, double y1,
                          const TimingConfig& timing) {
    if (vi + 1 >= stroke.size()) {
        return timing.endDwellMs;
    }
    const double nx0 = x1 - x0;
    const double ny0 = y1 - y0;
    const double nx1 = stroke[vi + 1].x - x1;
    const double ny1 = stroke[vi + 1].y - y1;
    const double l0 = std::hypot(nx0, ny0);
    const double l1 = std::hypot(nx1, ny1);
    if (l0 <= 0.1 || l1 <= 0.1) {
        return timing.cornerPauseMs;
    }
    const double cosA = (nx0 * nx1 + ny0 * ny1) / (l0 * l1);
    if (cosA < -0.75) {
        return timing.reversalPauseMs; // direction reversal (~>138 deg / 180 deg)
    }
    if (cosA < timing.cornerCosThreshold) {
        return timing.cornerPauseMs;   // sharp corner (~61-138 deg in mode 7+, ~70-138 deg in <=6)
    }
    if (cosA < 0.90) {
        return timing.bevelPauseMs;    // polygon bevel (~25-70 deg)
    }
    return std::min(4, timing.bevelPauseMs); // nearly collinear continuation
}

template <typename OnMove, typename OnWait, typename OnNowMs>
bool finishSamplingAwareBoundary(const Stroke& stroke,
                                 size_t vi,
                                 double x0,
                                 double y0,
                                 double x1,
                                 double y1,
                                 double segLen,
                                 double glyphWidthScalePx,
                                 double glyphHeightPx,
                                 char glyph,
                                 const TimingConfig& timing,
                                 const ResolutionAdaptation& ra,
                                 double strokeDownMs,
                                 double approachNearMs,
                                 int& transferredDepartureMs,
                                 int& lastSentX,
                                 int& lastSentY,
                                 OnMove& onMove,
                                 OnWait& onWait,
                                 OnNowMs& onNowMs) {
    transferredDepartureMs = 0;
    const bool isTerm = (vi + 1 >= stroke.size());
    const double exitCos = isTerm ? 1.0 : vertexTurnCosine(stroke, vi);
    const int nearInt = static_cast<int>(std::floor(std::max(0.0, approachNearMs)));
    const bool isFast = (timing.interpolationMode == 10);
    const bool isGeoAware = (timing.interpolationMode == 11);
    const bool glyphPrecision = isFast && timing.precisionExperiment == PrecisionExperiment::GlyphPrecision;
    const bool origScaleAware = isFast && timing.precisionExperiment == PrecisionExperiment::ScaleAwarePrecision;
    const bool precisionEfficiency = isFast && timing.precisionExperiment == PrecisionExperiment::PrecisionEfficiency;
    const bool scaleAwarePrecision = origScaleAware || precisionEfficiency;
    const bool endpointExperiment = isFast && isTerm &&
                                    timing.precisionExperiment == PrecisionExperiment::EndpointClosure;
    const GeoTerminalRole geoRole = ((isGeoAware && isTerm) || endpointExperiment)
                                        ? classifyGeoTerminalRole(stroke, vi, segLen, endpointExperiment, ra.segScale, ra.seamDistSq)
                                        : GeoTerminalRole::ExposedTip;
    const bool closureEndpoint = protectsBClosure(stroke, vi, segLen, glyph, timing, ra);
    const bool isSeam = isTerminalSeamForSchedule(stroke, vi, segLen, glyph, timing,
                                                  closureEndpoint, isGeoAware, endpointExperiment, geoRole, ra);
    const double entryCos = (vi >= 2) ? vertexTurnCosine(stroke, vi - 1) : 1.0;
    const bool isLoop = isTerm && (classifyGeoTerminalRole(stroke, vi, segLen, false, ra.segScale, ra.seamDistSq) == GeoTerminalRole::LoopClosure);
    const SegmentScaleContext saScale = (scaleAwarePrecision || ra.active)
                                            ? classifySegmentScaleContext(x0, y0, x1, y1, segLen,
                                                                          glyphWidthScalePx, glyphHeightPx,
                                                                          precisionEfficiency || ra.active)
                                            : SegmentScaleContext{};
    const bool saShortCrossbar = scaleAwarePrecision &&
                                 isScaleAwareShortIndependent(stroke, x0, y0, x1, y1, segLen,
                                                                glyphWidthScalePx, glyphHeightPx,
                                                                precisionEfficiency);
    const bool saShortPostTurn = scaleAwarePrecision && !isLoop && vi >= 2 &&
                                 entryCos < timing.cornerCosThreshold &&
                                 (segLen <= 28.0 || (saScale.isCompactScale && saScale.relLen <= 0.72));
    const bool saCompactTip = scaleAwarePrecision && !isSeam && !isLoop &&
                              saScale.isCompactScale && segLen <= 22.0;
    const bool saTarget = isTerm && (saShortCrossbar || saShortPostTurn || saCompactTip);
    const double minRetraceSegPx = (origScaleAware && !isSeam && !isLoop && saTarget)
                                       ? std::min(timing.endRetraceMinSegPx, 8.0)
                                       : ra.minRetraceSegPx;
    const double raRetraceStep = ra.active ? std::clamp(timing.endRetraceStepPx * ra.stepScale, 1.8, 2.8) : -1.0;
    const bool allowRetrace = !isSeam &&
                              !(isGeoAware && geoRole == GeoTerminalRole::LoopClosure) &&
                              (ra.endRetracePx > 0.0) &&
                              (segLen >= minRetraceSegPx) &&
                              (!timing.endRetraceIndependentOnly || stroke.size() == 2);

    if (isGeoAware) {
        // In Mode 11, nearInt measures time already spent on exact vertex coordinates (targetX, targetY).
        const double nextLen = (!isTerm) ? std::hypot(stroke[vi + 1].x - stroke[vi].x,
                                                      stroke[vi + 1].y - stroke[vi].y)
                                         : 1e6;
        const double minAdjLen = std::min(segLen, nextLen);
        if (isTerm) {
            if (geoRole == GeoTerminalRole::RedundantInteriorSeam) {
                return onWait(std::max(8, timing.seamEndDwellMs), WaitPhase::Dwell, 0.0);
            }
            if (geoRole == GeoTerminalRole::LoopClosure) {
                const int targetExact = (segLen <= 16.0) ? 35 : 32;
                return onWait(std::clamp(targetExact - nearInt, 18, 42), WaitPhase::Dwell, 0.0);
            }
            const bool isShortExposed = (segLen <= 24.0);
            const int targetExact = (segLen <= 19.0) ? 39 : (isShortExposed ? 37 : 35);
            const int preD = std::clamp(targetExact - nearInt, 20, 42);
            if (allowRetrace) {
                const int postD = isShortExposed ? 10 : 9;
                return emitEndpointRetrace(x0, y0, x1, y1, segLen, timing, preD, postD, lastSentX, lastSentY, onMove, onWait);
            }
            return onWait(preD, WaitPhase::Dwell, 0.0);
        }
        if (exitCos >= 0.90) {
            return onWait(2, WaitPhase::Dwell, 0.0);
        }
        int targetExact = 0;
        int minDw = 18;
        int maxDw = 46;
        if (exitCos < timing.cornerCosThreshold) {
            targetExact = (exitCos < -0.75) ? (timing.cornerBudgetMs + 2) : timing.cornerBudgetMs;
            if (minAdjLen <= 25.5) {
                targetExact += 2;
            }
            if (vi + 2 == stroke.size() && nextLen <= 18.0 &&
                classifyGeoTerminalRole(stroke, vi + 1, nextLen) == GeoTerminalRole::ExposedTip) {
                targetExact += 2;
            }
            minDw = 22;
        } else {
            targetExact = timing.bevelBudgetMs + ((minAdjLen <= 22.0) ? 5 : 2);
            maxDw = 38;
        }
        return onWait(std::clamp(targetExact - nearInt, minDw, maxDw), WaitPhase::Dwell, 0.0);
    }

    if (timing.interpolationMode == 8 || isFast) {
        const bool fastTiered = timing.fastSelectivePrecision && !timing.bevelPrecisionV2;
        if (isTerm) {
            if (isSeam) {
                return onWait(std::max(8, timing.seamEndDwellMs), WaitPhase::Dwell, 0.0);
            }
            const int remBudget = std::max(16, timing.endBudgetMs - nearInt);
            if (closureEndpoint && segLen >= 3.0 * ra.segScale) {
                const int preD = std::clamp(remBudget - 14, 16, 30);
                return emitEndpointRetrace(x0, y0, x1, y1, segLen, timing, preD,
                                           std::max(14, remBudget - preD), lastSentX, lastSentY,
                                           onMove, onWait, true, ra.spineRetracePx, raRetraceStep);
            }
            if (allowRetrace) {
                const int preD = std::clamp(remBudget - (isFast ? 11 : 12), 18, 30);
                const int postD = std::max(11, timing.endBudgetMs - nearInt - preD);
                if (glyphPrecision || scaleAwarePrecision) {
                    const bool raCrossbar = ra.active && stroke.size() == 2 && segLen <= 24.5 * ra.segScale &&
                                            (!saScale.hasGlyphScale || saScale.relLen <= 0.68);
                    const bool gpTarget = glyphPrecision
                                              ? ((ra.active ? raCrossbar
                                                            : (stroke.size() == 2 && (segLen <= 24.5 || (timing.selectiveQualityPrecision && glyph == 'Q')))) ||
                                                 (isTerminalPostTurn(vi, entryCos, isSeam, isLoop, timing) &&
                                                  segLen <= glyphPostTurnCap(stroke, vi, glyph, glyphWidthScalePx, timing, ra)))
                                              : saTarget;
                    // Revisit an exposed Fast U rail without slowing
                    // ordinary movement or touching the pen-up schedule.
                    if (isFastExposedU(stroke, vi, glyph, segLen, timing)) {
                        const double distance = std::min(4.5, segLen * 0.30);
                        const int vx = static_cast<int>(std::lround(x1));
                        const int vy = static_cast<int>(std::lround(y1));
                        const int rx = static_cast<int>(std::lround(x1 - (x1 - x0) * distance / segLen));
                        const int ry = static_cast<int>(std::lround(y1 - (y1 - y0) * distance / segLen));
                        if ((rx != vx || ry != vy) && vx == lastSentX && vy == lastSentY) {
                            const int budget = std::max(48, (gpTarget ? std::max(19, preD) : preD) + postD);
                            return onWait(15, WaitPhase::Dwell, 0.0) && onMove(rx, ry) &&
                                   onWait(17, WaitPhase::Retrace, std::hypot(rx - vx, ry - vy)) &&
                                   onMove(vx, vy) && onWait(budget - 32, WaitPhase::Dwell, 0.0);
                        }
                    }
                    const bool qualityTip = timing.selectiveQualityPrecision && !isLoop;
                    const double gpRetracePx = (gpTarget || qualityTip) ? ra.gpRetracePx : ra.endRetracePx;
                    return emitEndpointRetrace(x0, y0, x1, y1, segLen, timing,
                                               gpTarget ? std::max(19, preD) : preD,
                                               qualityTip ? std::max(25, postD) : postD,
                                               lastSentX, lastSentY, onMove, onWait,
                                               gpTarget || qualityTip, gpRetracePx, raRetraceStep);
                }
                const bool returnToEndpoint = endpointExperiment && isEndpointPrecisionTarget(stroke, vi, segLen, geoRole);
                return emitEndpointRetrace(x0, y0, x1, y1, segLen, timing,
                                           returnToEndpoint ? std::max(16, preD - 8) : preD, postD,
                                           lastSentX, lastSentY, onMove, onWait, returnToEndpoint);
            }
            return onWait(std::max(28, remBudget), WaitPhase::Dwell, 0.0);
        }
        if (exitCos >= 0.90) {
            if (fastTiered && exitCos >= 0.98) return true;
            return onWait(std::min(isFast ? 3 : 4, timing.bevelPauseMs), WaitPhase::Dwell, 0.0);
        }
        const double nextLen = std::hypot(stroke[vi + 1].x - x1, stroke[vi + 1].y - y1);
        const bool nextLoopClosure = isVulnerableLoopClosureSegment(stroke, vi + 1, nextLen, glyph, timing, ra);
        const bool spineJoin = isBSpineJoin(stroke, vi, glyph, timing, ra.seamDistSq);
        const auto tier = fastTiered
            ? productionVertexTier(stroke, vi, exitCos, glyphHeightPx, spineJoin || nextLoopClosure)
            : PrecisionTier::Open;
        int targetTotal = (exitCos < -0.75)
                                    ? (timing.cornerBudgetMs + 4)
                                    : (exitCos < timing.cornerCosThreshold ? timing.cornerBudgetMs : timing.bevelBudgetMs);
        const bool qualityCritical = timing.selectiveQualityPrecision &&
            (isQualityDiagonalReversal(stroke, vi, exitCos) ||
             productionVertexTier(stroke, vi, exitCos, glyphHeightPx, spineJoin || nextLoopClosure) == PrecisionTier::Critical);
        if (qualityCritical) targetTotal += 12;
        if (fastTiered) {
            if (tier == PrecisionTier::Critical) targetTotal += exitCos < timing.cornerCosThreshold ? 1 : 5;
            else targetTotal -= exitCos >= 0.85 ? 13 : 9;
        }
        const int minDw = isFast
                              ? ((exitCos < timing.cornerCosThreshold)
                                     ? (timing.fastSelectivePrecision ? 15 : 16)
                                     : (timing.fastSelectivePrecision ? 8 : 9))
                              : 13;
        const int dwell = std::clamp(targetTotal - nearInt - (isFast ? 4 : 5), minDw, qualityCritical ? 52 : 40);
        int departureMs = 0;
        const bool nextHasDistinctPixel =
            std::lround(stroke[vi + 1].x) != std::lround(x1) ||
            std::lround(stroke[vi + 1].y) != std::lround(y1);
        const double mvSegScale = (timing.selectiveQualityPrecision && isQualityFocusGlyph(glyph)) ? 1.25 : ra.segScale;
        const bool departureEligible = scaleAwarePrecision
            ? isScaleAwareDepartureEligible(stroke, vi, exitCos, nextLen, timing, glyphWidthScalePx, glyphHeightPx)
            : (usesMovementPrecision(timing) && isMovementPrecisionVertex(stroke, vi, exitCos, timing, mvSegScale));
        const bool applyLoopClosureDeparture = nextLoopClosure && nextLen >= 0.4 && nextHasDistinctPixel;
        const bool nextIsTerm = (vi + 2 == stroke.size());
        bool nextTerminalEntryApplies = !nextIsTerm || applyLoopClosureDeparture;
        const bool auditedDeparture = usesAuditedDeparture(timing);
        if (nextIsTerm && !applyLoopClosureDeparture && auditedDeparture) {
            const bool nextClosureEndpoint = protectsBClosure(stroke, vi + 1, nextLen, glyph, timing, ra);
            const bool nextIsSeam = isTerminalSeamForSchedule(stroke, vi + 1, nextLen, glyph, timing,
                                                              nextClosureEndpoint, isGeoAware, false,
                                                              GeoTerminalRole::ExposedTip, ra);
            const bool nextIsLoop = classifyGeoTerminalRole(stroke, vi + 1, nextLen, false, ra.segScale, ra.seamDistSq) == GeoTerminalRole::LoopClosure;
            nextTerminalEntryApplies = isTerminalPostTurn(vi + 1, exitCos, nextIsSeam, nextIsLoop, timing);
        }
        if (departureEligible && (!nextLoopClosure || applyLoopClosureDeparture) &&
            (!auditedDeparture || (nextTerminalEntryApplies && nextHasDistinctPixel && nextLen >= 0.4))) {
            departureMs = movementDepartureDelayMs(nextLen, nextIsTerm, ra.segScale);
        }
        int remainingDwellMs = std::max(minDw, dwell - departureMs);
        if (nextLoopClosure) {
            if (applyLoopClosureDeparture && departureEligible && dwell >= minDw + 4 && remainingDwellMs < minDw + 4) {
                remainingDwellMs = minDw + 4;
            }
            transferredDepartureMs = dwell - remainingDwellMs;
        } else if (auditedDeparture || timing.precisionExperiment == PrecisionExperiment::MovementOptimized || scaleAwarePrecision) {
            transferredDepartureMs = dwell - remainingDwellMs;
        }
        const bool denseBevel = protectsDenseBevel(stroke, vi, glyph, glyphHeightPx, timing);
        const bool fastKeepAV = !timing.fastSelectivePrecision ||
            (fastTiered ? tier == PrecisionTier::Critical :
             spineJoin || denseBevel || nextLoopClosure || glyph == 'B' || glyph == 'D' ||
             exitCos < -0.75 || std::min(segLen, nextLen) <= 20.0 * ra.segScale);
        if (isFast && timing.activeVertexProtection && fastKeepAV && remainingDwellMs > minDw &&
            segLen >= 1.0 && nextLen >= 0.4 &&
            (denseBevel || isMovementPrecisionVertex(stroke, vi, exitCos, timing, mvSegScale))) {
            const int vx = static_cast<int>(std::lround(x1));
            const int vy = static_cast<int>(std::lround(y1));
            if (lastSentX == vx && lastSentY == vy) {
                const int retraceBudgetMs = std::min(remainingDwellMs - minDw, (remainingDwellMs - 1) / 2);
                const double cornerStepDenom = ra.active
                    ? std::clamp(timing.cornerStepPx * ra.stepScale, 1.8, 3.4)
                    : std::max(1.0, timing.cornerStepPx);
                for (double retracePx : {std::min(spineJoin ? ra.spineRetracePx : ra.activeRetracePx, segLen), 1.0}) {
                    const double t = retracePx / segLen;
                    const int rx = static_cast<int>(std::lround(x1 - (x1 - x0) * t));
                    const int ry = static_cast<int>(std::lround(y1 - (y1 - y0) * t));
                    const int dx = rx - vx;
                    const int dy = ry - vy;
                    const int hopSq = dx * dx + dy * dy;
                    if (hopSq == 0 || hopSq > ra.maxActiveHopSq) continue;
                    const double hopPx = std::sqrt(hopSq);
                    const double requiredMs = hopPx * std::max(1, timing.cornerStepMs) / cornerStepDenom;
                    if (requiredMs > retraceBudgetMs) continue;
                    const int retraceMs = static_cast<int>(std::ceil(requiredMs));
                    int preDwellMs = std::max(retraceMs, (remainingDwellMs - retraceMs) / 2);
                    int postDwellMs = remainingDwellMs - preDwellMs - retraceMs;
                    if (timing.reduceActiveVertexDwell && !spineJoin && !denseBevel) {
                        postDwellMs -= std::min({4, remainingDwellMs - retraceMs - minDw, postDwellMs - 1});
                    }
                    if (timing.adaptiveVertexMotion && exitCos < timing.cornerCosThreshold && postDwellMs > 5) {
                        const int shiftMs = std::min(3, postDwellMs - 5);
                        preDwellMs += shiftMs;
                        postDwellMs -= shiftMs;
                    }
                    if (!onWait(preDwellMs, WaitPhase::Dwell, 0.0) || !onMove(rx, ry) ||
                        !onWait(retraceMs, WaitPhase::Retrace, hopPx) || !onMove(vx, vy)) return false;
                    return onWait(postDwellMs, WaitPhase::Dwell, 0.0);
                }
            }
        }
        return onWait(remainingDwellMs, WaitPhase::Dwell, 0.0);
    }

    // Mode 9: QPC/virtual stroke-relative timing origin anchored at LEFTDOWN.
    const double nowMs = onNowMs();
    const double period = std::max(1.0, timing.strokePeriodMs);
    const double remToTick = nextStrokeTickWaitMs(nowMs, strokeDownMs, period);
    const int tickTargetMs = static_cast<int>(std::ceil(remToTick + timing.strokePhaseMarginMs));

    if (isTerm) {
        const int holdToTick = std::clamp(tickTargetMs, 20, 52);
        if (allowRetrace) {
            const int preD = std::clamp(holdToTick, 18, 42);
            const int postD = std::max(12, 38 - preD);
            return emitEndpointRetrace(x0, y0, x1, y1, segLen, timing, preD, postD, lastSentX, lastSentY, onMove, onWait);
        }
        return onWait(std::max(holdToTick, std::max(30, timing.endDwellMs)), WaitPhase::Dwell, 0.0);
    }

    if (exitCos >= 0.90) {
        return onWait(std::min(4, timing.bevelPauseMs), WaitPhase::Dwell, 0.0);
    }
    const int minDw = (exitCos < timing.cornerCosThreshold) ? 14 : 9;
    const int maxDw = (exitCos < -0.75) ? 45 : (exitCos < timing.cornerCosThreshold ? 42 : 36);
    return onWait(std::clamp(tickTargetMs, minDw, maxDw), WaitPhase::Dwell, 0.0);
}

// Drives both live execution and exact duration/event estimation for QPC schedules.
template <typename OnInitialClean, typename OnMove, typename OnKey, typename OnMouse, typename OnWait, typename OnNowMs>
bool runSchedule(const DrawingPlan& plan,
                 const TimingConfig& timing,
                 OnInitialClean&& onInitialClean,
                 OnMove&& onMove,
                 OnKey&& onKey,
                 OnMouse&& onMouse,
                 OnWait&& onWait,
                 OnNowMs&& onNowMs) {
    if (!onInitialClean()) return false;

    const ResolutionAdaptation ra = makeResolutionAdaptation(plan, timing);
    TimingConfig loopControlTiming = timing;
    // The more aggressive envelope regressed modeled closing gaps. Keep the
    // 1.0.41 contour schedule for closed O/D/Q/0 strokes, not their separate tails.
    loopControlTiming.bevelPrecision = true;
    loopControlTiming.bevelPrecisionV2 = true;
    const bool preserveHoldCtrlTiming = timing.holdCtrlThroughout && timing.interpolationMode == 10;
    const Vec2& firstPt = plan.strokes[0][0];
    if (!onMove(static_cast<int>(std::lround(firstPt.x)),
                static_cast<int>(std::lround(firstPt.y)))) {
        return false;
    }
    if (!onWait(timing.initialSettleMs, WaitPhase::Transition, 0.0)) return false;

    if (timing.holdCtrlThroughout) {
        if (!onKey(VK_CONTROL, false)) return false;
        if (!onWait(timing.ctrlSettleMs, WaitPhase::Transition, 0.0)) return false;
    }

    for (size_t si = 0; si < plan.strokes.size(); ++si) {
        const Stroke& stroke = plan.strokes[si];
        if (stroke.size() < 2) {
            continue;
        }

        const char glyph = si < plan.strokeGlyphs.size() ? plan.strokeGlyphs[si] : 0;
        const bool startJunction = startsAtPriorJunction(plan, si, timing);
        const auto& end = stroke.back();
        const auto& beforeEnd = stroke[stroke.size() - 2];
        const bool preserveLoop = timing.fastSelectivePrecision && isVulnerableLoopClosureGlyph(glyph) &&
            isVulnerableLoopClosureSegment(stroke, stroke.size() - 1,
                std::hypot(end.x - beforeEnd.x, end.y - beforeEnd.y), glyph, timing, ra);
        const TimingConfig& strokeTiming = preserveLoop ? loopControlTiming : timing;
        const int sx = static_cast<int>(std::lround(stroke[0].x));
        const int sy = static_cast<int>(std::lround(stroke[0].y));
        if (si > 0) {
            if (!onMove(sx, sy)) return false;
            if (preserveHoldCtrlTiming && timing.holdCtrlMoveToPressMs >= 0) {
                if (!onWait(timing.holdCtrlMoveToPressMs, WaitPhase::Transition, 0.0)) return false;
            } else {
                if (!onWait(timing.prePressSettleMs, WaitPhase::Transition, 0.0)) return false;
                if (preserveHoldCtrlTiming && !onWait(timing.ctrlSettleMs, WaitPhase::Transition, 0.0)) return false;
            }
        }

        if (!timing.holdCtrlThroughout) {
            if (!onKey(VK_CONTROL, false)) return false;
            if (!onWait(timing.ctrlSettleMs, WaitPhase::Transition, 0.0)) return false;
        }

        if (!onMouse(MOUSEEVENTF_LEFTDOWN)) return false;
        const double strokeDownMs = onNowMs();
        if (!onWait(timing.postPressSettleMs, WaitPhase::Transition, 0.0)) return false;

        int lastSentX = sx;
        int lastSentY = sy;
        int transferredDepartureMs = 0;

        for (size_t vi = 1; vi < stroke.size(); ++vi) {
            const double x0 = stroke[vi - 1].x;
            const double y0 = stroke[vi - 1].y;
            const double x1 = stroke[vi].x;
            const double y1 = stroke[vi].y;
            const double segLen = std::hypot(x1 - x0, y1 - y0);
            if (segLen < 0.4) {
                if (timing.interpolationMode == 10 &&
                    (timing.precisionExperiment == PrecisionExperiment::MovementOptimized ||
                     timing.precisionExperiment == PrecisionExperiment::ScaleAwarePrecision ||
                     timing.precisionExperiment == PrecisionExperiment::PrecisionEfficiency ||
                     timing.loopClosurePrecision || usesAuditedDeparture(timing)) &&
                    transferredDepartureMs > 0) {
                    if (!onWait(transferredDepartureMs, WaitPhase::Move, 0.0)) return false;
                    transferredDepartureMs = 0;
                }
                continue;
            }

            double approachNearMs = 0.0;
            if (timing.interpolationMode >= 4 && timing.interpolationMode <= 11) {
                const bool fullPrecisionShort = (timing.interpolationMode >= 5);
                const bool endpointHardened = (timing.interpolationMode >= 6);
                if (!emitVelocityEnvelopeSegment(stroke, vi, x0, y0, x1, y1, segLen,
                                                 plan.glyphWidthScalePx, plan.glyphHeightPx, glyph,
                                                 strokeTiming, ra, fullPrecisionShort, endpointHardened, startJunction,
                                                 strokeDownMs, transferredDepartureMs, lastSentX, lastSentY,
                                                 onMove, onWait, onNowMs, approachNearMs)) {
                    return false;
                }
            } else if (timing.interpolationMode == 3) {
                if (!emitAdaptiveSegment(stroke, vi, x0, y0, x1, y1, segLen,
                                         timing, lastSentX, lastSentY, onMove, onWait)) {
                    return false;
                }
            } else {
                const int steps = computeStepsForSegment(segLen, timing);
                for (int step = 1; step <= steps; ++step) {
                    const double t = static_cast<double>(step) / static_cast<double>(steps);
                    const int px = static_cast<int>(std::lround(x0 + (x1 - x0) * t));
                    const int py = static_cast<int>(std::lround(y0 + (y1 - y0) * t));
                    if (px != lastSentX || py != lastSentY) {
                        const double hopPx = std::hypot(static_cast<double>(px - lastSentX),
                                                        static_cast<double>(py - lastSentY));
                        if (!onMove(px, py)) return false;
                        lastSentX = px;
                        lastSentY = py;
                        if (step < steps) {
                            if (!onWait(timing.moveStepMs, WaitPhase::CruiseMove, hopPx)) return false;
                        }
                    }
                }
            }

            if (timing.interpolationMode >= 8) {
                if (!finishSamplingAwareBoundary(stroke, vi, x0, y0, x1, y1, segLen,
                                                 plan.glyphWidthScalePx, plan.glyphHeightPx, glyph, strokeTiming, ra,
                                                 strokeDownMs, approachNearMs, transferredDepartureMs, lastSentX, lastSentY,
                                                 onMove, onWait, onNowMs)) {
                    return false;
                }
            } else if (vi + 1 >= stroke.size() &&
                       timing.interpolationMode >= 6 &&
                       timing.endRetracePx > 0.0 &&
                       segLen >= timing.endRetraceMinSegPx &&
                       (!timing.endRetraceIndependentOnly || stroke.size() == 2)) {
                if (!emitEndpointRetrace(x0, y0, x1, y1, segLen, timing,
                                         timing.endRetracePreDwellMs, timing.endRetracePostDwellMs,
                                         lastSentX, lastSentY, onMove, onWait)) {
                    return false;
                }
            } else {
                const int dwellMs = classifyVertexDwellMs(stroke, vi, x0, y0, x1, y1, timing);
                if (!onWait(dwellMs, WaitPhase::Dwell, 0.0)) return false;
            }
        }

        if (!onMouse(MOUSEEVENTF_LEFTUP)) return false;

        if (!timing.holdCtrlThroughout || preserveHoldCtrlTiming) {
            if (!onWait(timing.releaseGapMs, WaitPhase::Transition, 0.0)) return false;
        }
        if (!timing.holdCtrlThroughout) {
            if (!onKey(VK_CONTROL, true)) return false;
        }

        if (si + 1 < plan.strokes.size()) {
            if (!onWait(timing.postReleaseSettleMs, WaitPhase::Transition, 0.0)) return false;
        }
    }

    if (preserveHoldCtrlTiming && !onKey(VK_CONTROL, true)) return false;
    if (!onWait(timing.finalSettleMs, WaitPhase::Transition, 0.0)) return false;
    if (timing.holdCtrlThroughout && !preserveHoldCtrlTiming) {
        if (!onKey(VK_CONTROL, true)) return false;
    }
    return true;
}

// Reproduces the exact historical 1.0.9 execution step/dwell/transition sequence.
template <typename OnInitialClean, typename OnMove, typename OnKey, typename OnMouse, typename OnWait>
bool runLegacy109Schedule(const DrawingPlan& plan,
                          const TimingConfig& timing,
                          OnInitialClean&& onInitialClean,
                          OnMove&& onMove,
                          OnKey&& onKey,
                          OnMouse&& onMouse,
                          OnWait&& onWait) {
    if (!onInitialClean()) return false;

    const Vec2& firstPt = plan.strokes[0][0];
    if (!onMove(static_cast<int>(std::lround(firstPt.x)),
                static_cast<int>(std::lround(firstPt.y)))) {
        return false;
    }
    if (!onWait(timing.initialSettleMs, WaitPhase::Transition, 0.0)) return false;

    for (size_t si = 0; si < plan.strokes.size(); ++si) {
        const Stroke& stroke = plan.strokes[si];
        if (stroke.size() < 2) {
            continue;
        }

        const int sx = static_cast<int>(std::lround(stroke[0].x));
        const int sy = static_cast<int>(std::lround(stroke[0].y));
        if (si > 0) {
            if (!onMove(sx, sy)) return false;
            if (!onWait(timing.prePressSettleMs, WaitPhase::Transition, 0.0)) return false;
        }

        if (!onKey(VK_CONTROL, false)) return false;
        if (!onWait(timing.ctrlSettleMs, WaitPhase::Transition, 0.0)) return false;

        if (!onMouse(MOUSEEVENTF_LEFTDOWN)) return false;
        if (!onWait(timing.postPressSettleMs, WaitPhase::Transition, 0.0)) return false;

        int lastSentX = sx;
        int lastSentY = sy;

        for (size_t vi = 1; vi < stroke.size(); ++vi) {
            const double x0 = stroke[vi - 1].x;
            const double y0 = stroke[vi - 1].y;
            const double x1 = stroke[vi].x;
            const double y1 = stroke[vi].y;
            const double segLen = std::hypot(x1 - x0, y1 - y0);
            if (segLen < 0.4) {
                continue;
            }

            int steps = 1;
            if (segLen > timing.moveStepPx) {
                steps = std::max(2, static_cast<int>(std::ceil(segLen / timing.moveStepPx)));
            } else if (segLen > 7.0) {
                steps = 2;
            }

            for (int step = 1; step <= steps; ++step) {
                const double t = static_cast<double>(step) / static_cast<double>(steps);
                const int px = static_cast<int>(std::lround(x0 + (x1 - x0) * t));
                const int py = static_cast<int>(std::lround(y0 + (y1 - y0) * t));
                if (px != lastSentX || py != lastSentY) {
                    const double hopPx = std::hypot(static_cast<double>(px - lastSentX),
                                                    static_cast<double>(py - lastSentY));
                    if (!onMove(px, py)) return false;
                    lastSentX = px;
                    lastSentY = py;
                    if (step < steps) {
                        if (!onWait(timing.moveStepMs, WaitPhase::CruiseMove, hopPx)) return false;
                    }
                }
            }

            if (timing.cornerPauseMs > 0) {
                int pauseMs = std::min(3, timing.cornerPauseMs);
                if (vi + 1 >= stroke.size()) {
                    pauseMs = timing.cornerPauseMs;
                } else {
                    const double nx0 = x1 - x0;
                    const double ny0 = y1 - y0;
                    const double nx1 = stroke[vi + 1].x - x1;
                    const double ny1 = stroke[vi + 1].y - y1;
                    const double l0 = std::hypot(nx0, ny0);
                    const double l1 = std::hypot(nx1, ny1);
                    if (l0 > 0.1 && l1 > 0.1) {
                        const double cosA = (nx0 * nx1 + ny0 * ny1) / (l0 * l1);
                        if (cosA < 0.35) {
                            pauseMs = timing.cornerPauseMs;
                        } else if (cosA < 0.82) {
                            pauseMs = std::min(6, timing.cornerPauseMs);
                        }
                    }
                }
                if (pauseMs > 0) {
                    if (!onWait(pauseMs, WaitPhase::Dwell, 0.0)) return false;
                }
            }
        }

        if (!onMouse(MOUSEEVENTF_LEFTUP)) return false;
        if (!onWait(timing.releaseGapMs, WaitPhase::Transition, 0.0)) return false;
        if (!onKey(VK_CONTROL, true)) return false;
        // Historical 1.0.9 slept postReleaseSettleMs after every stroke before finalSettleMs.
        if (!onWait(timing.postReleaseSettleMs, WaitPhase::Transition, 0.0)) return false;
    }

    if (!onWait(timing.finalSettleMs, WaitPhase::Transition, 0.0)) return false;
    return true;
}

template <typename OnInitialClean, typename OnMove, typename OnKey, typename OnMouse, typename OnWait, typename OnNowMs>
bool runSelectedSchedule(const DrawingPlan& plan,
                         const TimingConfig& timing,
                         OnInitialClean&& onInitialClean,
                         OnMove&& onMove,
                         OnKey&& onKey,
                         OnMouse&& onMouse,
                         OnWait&& onWait,
                         OnNowMs&& onNowMs) {
    if (timing.executionMode == ExecutionMode::Legacy109Gtc) {
        return runLegacy109Schedule(plan, timing,
                                    onInitialClean, onMove, onKey, onMouse, onWait);
    }
    return runSchedule(plan, timing,
                       onInitialClean, onMove, onKey, onMouse, onWait, onNowMs);
}

double advanceVirtualClockMs(int ms, bool gtcQuantized, double& virtualTickClockMs) {
    const double nom = static_cast<double>(ms);
    if (!gtcQuantized) {
        return nom;
    }
    constexpr double kOsTickMs = 15.625;
    if (ms <= 4) {
        virtualTickClockMs += nom;
        return nom;
    }
    // Model GetTickCount() phase lock across consecutive >=5ms waits (15.625ms OS tick).
    const double startTick = std::floor(virtualTickClockMs / kOsTickMs + 1e-9);
    const double ticksNeeded = std::ceil(nom / kOsTickMs);
    const double nextClock = (startTick + ticksNeeded) * kOsTickMs;
    const double eff = std::max(nom, nextClock - virtualTickClockMs);
    virtualTickClockMs = nextClock;
    return eff;
}

} // namespace

void screenPixelToVirtualAbsolute(int px, int py, int32_t& outAx, int32_t& outAy) {
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN));
    const int vh = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));

    const int cx = std::clamp(px, vx, vx + vw - 1);
    const int cy = std::clamp(py, vy, vy + vh - 1);

    if (vw == 1) {
        outAx = 0;
    } else {
        outAx = static_cast<int32_t>(std::lround(static_cast<double>(cx - vx) * 65535.0 / static_cast<double>(vw - 1)));
    }
    if (vh == 1) {
        outAy = 0;
    } else {
        outAy = static_cast<int32_t>(std::lround(static_cast<double>(cy - vy) * 65535.0 / static_cast<double>(vh - 1)));
    }
}

ExecutionEstimate estimateExecution(const DrawingPlan& plan, const TimingConfig& timing) {
    ExecutionEstimate est;
    if (plan.strokes.empty() || !plan.targetRect.isValid(36)) {
        return est;
    }

    double virtualTickClockMs = 0.0;
    double virtualClockMs = 0.0;
    const bool gtcQuantized = (timing.executionMode == ExecutionMode::Legacy109Gtc);

    runSelectedSchedule(
        plan, timing,
        [&]() {
            est.mouseButtonEvents += 1; // initial LMB up
            est.keyEvents += 1;         // initial Ctrl up
            est.inputEvents += 2;
            return true;
        },
        [&](int, int) {
            ++est.moveEvents;
            ++est.inputEvents;
            return true;
        },
        [&](WORD, bool) {
            ++est.keyEvents;
            ++est.inputEvents;
            return true;
        },
        [&](DWORD) {
            ++est.mouseButtonEvents;
            ++est.inputEvents;
            return true;
        },
        [&](int ms, WaitPhase phase, double cruiseHopPx) {
            if (ms <= 0) {
                return true;
            }
            est.nominalDurationMs += static_cast<double>(ms);
            const double eff = advanceVirtualClockMs(ms, gtcQuantized, virtualTickClockMs);
            virtualClockMs += eff;
            est.durationMs += eff;
            if (phase == WaitPhase::CruiseMove) {
                est.moveDurationMs += eff;
                est.cruiseDurationMs += eff;
                est.cruiseInkPx += cruiseHopPx;
            } else if (phase == WaitPhase::Move || phase == WaitPhase::Retrace) {
                est.moveDurationMs += eff;
            } else if (phase == WaitPhase::Dwell) {
                est.dwellDurationMs += eff;
            } else {
                est.transitionDurationMs += eff;
            }
            return true;
        },
        [&]() {
            return virtualClockMs;
        });

    const double stepPxNom = (timing.executionMode != ExecutionMode::Legacy109Gtc &&
                              (timing.interpolationMode >= 3 && timing.interpolationMode <= 11))
                                 ? timing.cruiseStepPx
                                 : timing.moveStepPx;
    if (timing.moveStepMs > 0) {
        est.nominalCruisePxPerSec = stepPxNom * 1000.0 / static_cast<double>(timing.moveStepMs);
    }
    if (est.cruiseDurationMs > 0.0) {
        est.expectedStraightPxPerSec = est.cruiseInkPx * 1000.0 / est.cruiseDurationMs;
    }
    const double drawMs = est.moveDurationMs + est.dwellDurationMs;
    if (drawMs > 0.0) {
        est.averageDrawPxPerSec = plan.totalInkPx * 1000.0 / drawMs;
    }
    return est;
}

DrawStats executeDrawingPlan(const DrawingPlan& plan,
                               const TimingConfig& timing,
                               std::atomic<bool>& abortFlag,
                               bool restoreCursorOnAbort) {
    DrawStats stats;
    if (plan.strokes.empty() || !plan.targetRect.isValid(36)) {
        return stats;
    }

    if (abortFlag.load(std::memory_order_relaxed) || !isDotaForeground()) {
        stats.abortedFocusLost = true;
        return stats;
    }

    LARGE_INTEGER freq{}, tStart{}, tEnd{};
    QueryPerformanceFrequency(&freq);
    DrawTrace trace(plan, timing, freq.QuadPart);
    if (trace.enabled) {
        trace.add("estimate", timing.releaseGapMs + timing.postReleaseSettleMs,
                  timing.prePressSettleMs + timing.ctrlSettleMs, static_cast<int>(plan.strokes.size()),
                  estimateExecution(plan, timing).durationMs);
    }
    QueryPerformanceCounter(&tStart);

    ScopedTimerPeriod timerPeriod(1);

    InputCleanupGuard guard{trace};
    if (GetCursorPos(&guard.origCursor)) {
        guard.restoreCursor = true;
    }

    auto checkFocus = [&]() -> bool {
        if (abortFlag.load(std::memory_order_relaxed) || !isDotaForeground()) {
            abortFlag.store(true, std::memory_order_relaxed);
            stats.abortedFocusLost = true;
            return false;
        }
        return true;
    };

    waitModifiersClear(timing.waitModifiersMs, abortFlag);
    if (!checkFocus()) {
        guard.restoreCursor = guard.restoreCursor && restoreCursorOnAbort;
        return stats;
    }

    const bool useLegacyWait = (timing.executionMode == ExecutionMode::Legacy109Gtc);
    const bool checkTransitions = usesAuditedDeparture(timing);
    POINT requested{};

    const bool ok = runSelectedSchedule(
        plan, timing,
        [&]() -> bool {
            if (!checkFocus()) return false;
            const bool up = trace.submit("initial-leftup", 0, 0, [&] { return sendMouseFlags(MOUSEEVENTF_LEFTUP, stats); });
            if (!up) return false;
            return trace.submit("initial-ctrlup", 0, 0, [&] { return sendKey(VK_CONTROL, true, stats); });
        },
        [&](int px, int py) -> bool {
            if (!checkFocus()) return false;
            if (!guard.mouseHeld) trace.stroke = stats.strokesDrawn;
            if (checkTransitions && !guard.mouseHeld && stats.strokesDrawn != 0 && isPhysicallyDown(VK_LBUTTON)) {
                stats.unsafeTransition = true;
                trace.add("blocked-pen-up-move", px, py, 1);
                return false;
            }
            requested = POINT{px, py};
            return trace.submit(guard.mouseHeld ? "move" : "stroke-start-move", px, py,
                                [&] { return sendAbsoluteMove(px, py, stats); });
        },
        [&](WORD vk, bool keyUp) -> bool {
            if (!checkFocus()) return false;
            const bool sent = trace.submit(keyUp ? "ctrlup" : "ctrldown", 0, 0, [&] { return sendKey(vk, keyUp, stats); });
            if (!sent) return false;
            if (vk == VK_CONTROL) {
                guard.ctrlHeld = !keyUp;
            }
            return true;
        },
        [&](DWORD flags) -> bool {
            if (!checkFocus()) return false;
            const bool isDown = (flags & MOUSEEVENTF_LEFTDOWN) != 0;
            const bool isUp = (flags & MOUSEEVENTF_LEFTUP) != 0;
            if (isDown && (checkTransitions || trace.enabled)) {
                POINT actual{};
                const bool observed = GetCursorPos(&actual) != FALSE;
                const bool alreadyDown = isPhysicallyDown(VK_LBUTTON);
                trace.add("pre-press-cursor", actual.x, actual.y, observed);
                if (checkTransitions && (!observed || alreadyDown || !cursorNear(actual, requested))) {
                    stats.unsafeTransition = true;
                    trace.add("blocked-leftdown", requested.x, requested.y, alreadyDown);
                    return false;
                }
            }
            const bool sent = trace.submit(isDown ? "leftdown" : "leftup", requested.x, requested.y,
                                           [&] { return sendMouseFlags(flags, stats); });
            if (!sent) return false;
            if (isDown) {
                guard.mouseHeld = true;
            } else if (isUp) {
                guard.mouseHeld = false;
                ++stats.strokesDrawn;
            }
            return true;
        },
        [&](int ms, WaitPhase phase, double cruiseHopPx) -> bool {
            LARGE_INTEGER w0{}, w1{};
            QueryPerformanceCounter(&w0);
            if (useLegacyWait) {
                sleepInterruptibleLegacy109(ms, abortFlag);
            } else {
                sleepInterruptible(ms, abortFlag);
            }
            QueryPerformanceCounter(&w1);
            const double waitedMs =
                static_cast<double>(w1.QuadPart - w0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
            trace.add("wait", static_cast<int>(phase), 0, ms, waitedMs);
            if (phase == WaitPhase::CruiseMove) {
                stats.moveElapsedMs += waitedMs;
                stats.cruiseElapsedMs += waitedMs;
                stats.cruiseInkPx += cruiseHopPx;
            } else if (phase == WaitPhase::Move || phase == WaitPhase::Retrace) {
                stats.moveElapsedMs += waitedMs;
            } else if (phase == WaitPhase::Dwell) {
                stats.dwellElapsedMs += waitedMs;
            } else {
                stats.transitionElapsedMs += waitedMs;
            }
            return checkFocus();
        },
        [&]() -> double {
            LARGE_INTEGER now{};
            QueryPerformanceCounter(&now);
            return static_cast<double>(now.QuadPart - tStart.QuadPart) * 1000.0 /
                   static_cast<double>(freq.QuadPart);
        });

    if (!ok) {
        guard.releaseAllBestEffort();
        guard.restoreCursor = guard.restoreCursor && (restoreCursorOnAbort || stats.inputSendFailed);
        QueryPerformanceCounter(&tEnd);
        stats.elapsedMs = static_cast<double>(tEnd.QuadPart - tStart.QuadPart) * 1000.0 /
                          static_cast<double>(freq.QuadPart);
        trace.add("aborted", stats.abortedFocusLost, stats.inputSendFailed, stats.unsafeTransition, stats.elapsedMs);
        return stats;
    }

    guard.releaseAllBestEffort();
    if (guard.restoreCursor) {
        restoreCursorPosition(guard.origCursor, trace);
        guard.restoreCursor = false;
    }

    QueryPerformanceCounter(&tEnd);
    stats.elapsedMs = static_cast<double>(tEnd.QuadPart - tStart.QuadPart) * 1000.0 /
                      static_cast<double>(freq.QuadPart);
    if (stats.cruiseElapsedMs > 0.0) {
        stats.actualStraightPxPerSec = stats.cruiseInkPx * 1000.0 / stats.cruiseElapsedMs;
    }
    const double drawMs = stats.moveElapsedMs + stats.dwellElapsedMs;
    if (drawMs > 0.0) {
        stats.averageDrawPxPerSec = plan.totalInkPx * 1000.0 / drawMs;
    }
    stats.completed = true;
    trace.add("completed", 0, 0, static_cast<int>(stats.strokesDrawn), stats.elapsedMs);
    return stats;
}

std::vector<ScheduledInputEvent> collectScheduledEventsForTest(const DrawingPlan& plan,
                                                               const TimingConfig& timing,
                                                               POINT restoreCursorPt,
                                                               bool includeCleanup) {
    std::vector<ScheduledInputEvent> out;
    if (plan.strokes.empty() || !plan.targetRect.isValid(36)) {
        return out;
    }

    double virtualTickClockMs = 0.0;
    double simClockMs = 0.0;
    const bool gtcQuantized = (timing.executionMode == ExecutionMode::Legacy109Gtc);

    runSelectedSchedule(
        plan, timing,
        [&]() {
            out.push_back({simClockMs, makeTaggedMouseInput(MOUSEEVENTF_LEFTUP), 0, 0});
            out.push_back({simClockMs, makeTaggedKeyInput(VK_CONTROL, true), 0, 0});
            return true;
        },
        [&](int px, int py) {
            int32_t ax = 0, ay = 0;
            screenPixelToVirtualAbsolute(px, py, ax, ay);
            out.push_back({simClockMs, makeTaggedMouseInput(
                MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | MOUSEEVENTF_MOVE_NOCOALESCE,
                ax, ay), px, py});
            return true;
        },
        [&](WORD vk, bool keyUp) {
            out.push_back({simClockMs, makeTaggedKeyInput(vk, keyUp), 0, 0});
            return true;
        },
        [&](DWORD flags) {
            out.push_back({simClockMs, makeTaggedMouseInput(flags), 0, 0});
            return true;
        },
        [&](int ms, WaitPhase, double) {
            if (ms <= 0) {
                return true;
            }
            simClockMs += advanceVirtualClockMs(ms, gtcQuantized, virtualTickClockMs);
            return true;
        },
        [&]() {
            return simClockMs;
        });

    if (includeCleanup) {
        out.push_back({simClockMs, makeTaggedMouseInput(MOUSEEVENTF_LEFTUP), 0, 0});
        out.push_back({simClockMs, makeTaggedKeyInput(VK_CONTROL, true), 0, 0});
        out.push_back({simClockMs, buildCursorRestoreInput(restoreCursorPt), restoreCursorPt.x, restoreCursorPt.y});
    }
    return out;
}

std::vector<INPUT> collectDrawingInputsForTest(const DrawingPlan& plan,
                                               const TimingConfig& timing,
                                               POINT restoreCursorPt,
                                               bool includeCleanup) {
    const auto trace = collectScheduledEventsForTest(plan, timing, restoreCursorPt, includeCleanup);
    std::vector<INPUT> out;
    out.reserve(trace.size());
    for (const auto& ev : trace) {
        out.push_back(ev.input);
    }
    return out;
}

} // namespace md
