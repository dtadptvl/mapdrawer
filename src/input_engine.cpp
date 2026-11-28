#include "input_engine.hpp"
#include "dota_window.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <cmath>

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

void sendMouseFlags(DWORD flags, int32_t ax = 0, int32_t ay = 0) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dx = ax;
    in.mi.dy = ay;
    in.mi.dwFlags = flags;
    SendInput(1, &in, sizeof(INPUT));
}

void sendKey(WORD vk, bool keyUp) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in.ki.dwFlags = keyUp ? KEYEVENTF_KEYUP : 0;
    SendInput(1, &in, sizeof(INPUT));
}

void sendAbsoluteMove(int px, int py) {
    int32_t ax = 0, ay = 0;
    screenPixelToVirtualAbsolute(px, py, ax, ay);
    sendMouseFlags(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | MOUSEEVENTF_MOVE_NOCOALESCE,
                   ax, ay);
}

struct InputCleanupGuard {
    bool mouseHeld = false;
    bool ctrlHeld = false;
    bool restoreCursor = false;
    POINT origCursor{0, 0};

    void releaseMouse() {
        if (mouseHeld) {
            sendMouseFlags(MOUSEEVENTF_LEFTUP);
            mouseHeld = false;
        }
    }

    void releaseCtrl() {
        if (ctrlHeld) {
            sendKey(VK_CONTROL, true);
            ctrlHeld = false;
        }
    }

    void releaseAll() {
        releaseMouse();
        releaseCtrl();
    }

    ~InputCleanupGuard() {
        releaseAll();
        if (restoreCursor) {
            SetCursorPos(origCursor.x, origCursor.y);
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
    DWORD start = GetTickCount();
    while (!abortFlag.load(std::memory_order_relaxed)) {
        if (!isPhysicallyDown(VK_CONTROL) && !isPhysicallyDown(VK_SHIFT) &&
            !isPhysicallyDown(VK_MENU) && !isPhysicallyDown(VK_LBUTTON) &&
            !isPhysicallyDown(VK_RETURN)) {
            return;
        }
        if (static_cast<int>(GetTickCount() - start) >= maxWaitMs) {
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
    // Use QPC instead of GetTickCount() so short waits (6-32 ms) avoid 15.6 ms OS tick quantization.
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
        DWORD sl = 1;
        if (remMs > 5.0) {
            sl = 4;
        } else if (remMs > 2.2) {
            sl = static_cast<DWORD>(remMs - 1.2);
        }
        Sleep(sl);
    }
}

} // namespace

void screenPixelToVirtualAbsolute(int px, int py, int32_t& outAx, int32_t& outAy) {
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN));
    const int vh = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));

    const int cx = std::clamp(px, vx, vx + vw - 1);
    const int cy = std::clamp(py, vy, vy + vh - 1);

    // Win32 maps [0..65535] onto [0..vw-1] with center-biased scaling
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
    QueryPerformanceCounter(&tStart);

    ScopedTimerPeriod timerPeriod(1);

    InputCleanupGuard guard;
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
        guard.restoreCursor = restoreCursorOnAbort;
        return stats;
    }

    // Ensure clean initial state before moving onto the minimap
    sendMouseFlags(MOUSEEVENTF_LEFTUP);
    sendKey(VK_CONTROL, true);
    stats.inputEventsSent += 2;

    const Vec2& firstPt = plan.strokes[0][0];
    sendAbsoluteMove(static_cast<int>(std::lround(firstPt.x)),
                     static_cast<int>(std::lround(firstPt.y)));
    ++stats.inputEventsSent;

    // Initial hover settle inside minimap before first stroke
    sleepInterruptible(timing.initialSettleMs, abortFlag);
    if (!checkFocus()) {
        guard.restoreCursor = restoreCursorOnAbort;
        return stats;
    }

    for (size_t si = 0; si < plan.strokes.size(); ++si) {
        const Stroke& stroke = plan.strokes[si];
        if (stroke.size() < 2) {
            continue;
        }
        if (!checkFocus()) {
            guard.releaseAll();
            guard.restoreCursor = restoreCursorOnAbort;
            return stats;
        }

        const int sx = static_cast<int>(std::lround(stroke[0].x));
        const int sy = static_cast<int>(std::lround(stroke[0].y));
        if (si > 0) {
            // Move while BOTH LMB and Ctrl are released so Dota never bridges strokes
            sendAbsoluteMove(sx, sy);
            ++stats.inputEventsSent;
            sleepInterruptible(timing.prePressSettleMs, abortFlag);
            if (!checkFocus()) {
                guard.releaseAll();
                guard.restoreCursor = restoreCursorOnAbort;
                return stats;
            }
        }

        // Always press Ctrl before LMB so a click never registers as a hero-move command
        sendKey(VK_CONTROL, false);
        guard.ctrlHeld = true;
        ++stats.inputEventsSent;
        sleepInterruptible(timing.ctrlSettleMs, abortFlag);
        if (!checkFocus()) {
            guard.releaseAll();
            guard.restoreCursor = restoreCursorOnAbort;
            return stats;
        }

        sendMouseFlags(MOUSEEVENTF_LEFTDOWN);
        guard.mouseHeld = true;
        ++stats.inputEventsSent;
        sleepInterruptible(timing.postPressSettleMs, abortFlag);
        if (!checkFocus()) {
            guard.releaseAll();
            guard.restoreCursor = restoreCursorOnAbort;
            return stats;
        }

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
                if (!checkFocus()) {
                    guard.releaseAll();
                    guard.restoreCursor = restoreCursorOnAbort;
                    return stats;
                }
                const double t = static_cast<double>(step) / static_cast<double>(steps);
                const int px = static_cast<int>(std::lround(x0 + (x1 - x0) * t));
                const int py = static_cast<int>(std::lround(y0 + (y1 - y0) * t));
                if (px != lastSentX || py != lastSentY) {
                    sendAbsoluteMove(px, py);
                    ++stats.inputEventsSent;
                    lastSentX = px;
                    lastSentY = py;
                    if (step < steps) {
                        sleepInterruptible(timing.moveStepMs, abortFlag);
                    }
                }
            }

            // Pause full cornerPauseMs at sharp corners (>70 deg) and final endpoints so 60Hz VSync
            // never clips tips (V, A, K, M, W, Z), use moderate pause at polygon bevels (35-70 deg),
            // and keep smooth segments fast.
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
                            pauseMs = timing.cornerPauseMs; // sharp >~70 deg
                        } else if (cosA < 0.90) {
                            pauseMs = std::min(10, timing.cornerPauseMs); // polygon bevel 25-70 deg
                        }
                    }
                }
                if (pauseMs > 0) {
                    sleepInterruptible(pauseMs, abortFlag);
                }
            }
        }

        // Release LMB first, brief settle, then release Ctrl so Dota cleanly closes the stroke
        guard.releaseMouse();
        ++stats.inputEventsSent;
        if (timing.releaseGapMs > 0) {
            sleepInterruptible(timing.releaseGapMs, abortFlag);
        }
        guard.releaseCtrl();
        ++stats.inputEventsSent;
        ++stats.strokesDrawn;

        sleepInterruptible(timing.postReleaseSettleMs, abortFlag);
    }

    sleepInterruptible(timing.finalSettleMs, abortFlag);

    if (guard.restoreCursor) {
        SetCursorPos(guard.origCursor.x, guard.origCursor.y);
        guard.restoreCursor = false; // already restored before destructor
    }

    QueryPerformanceCounter(&tEnd);
    stats.elapsedMs = static_cast<double>(tEnd.QuadPart - tStart.QuadPart) * 1000.0 /
                      static_cast<double>(freq.QuadPart);
    stats.completed = !stats.abortedFocusLost;
    return stats;
}

} // namespace md
