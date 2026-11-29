#include "lab_experiments.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <random>
#include <sstream>

namespace lab {

namespace {

int roundCoord(double v) {
    return static_cast<int>(std::llround(v));
}

int clampInt(int v, int lo, int hi) {
    return std::max(lo, std::min(hi, v));
}

double clampDouble(double v, double lo, double hi) {
    return std::max(lo, std::min(hi, v));
}

md::ScreenRect safeInteriorRect(const md::ScreenRect& targetRect, int marginPx = 14) {
    md::ScreenRect r = targetRect;
    const int mx = std::min(marginPx, std::max(4, targetRect.width() / 6));
    const int my = std::min(marginPx, std::max(4, targetRect.height() / 6));
    r.left += mx;
    r.top += my;
    r.right -= mx;
    r.bottom -= my;
    if (r.right <= r.left) {
        r.right = r.left + 1;
    }
    if (r.bottom <= r.top) {
        r.bottom = r.top + 1;
    }
    return r;
}

md::Vec2 orientationUnit(Orientation o) {
    constexpr double kInvSqrt2 = 0.70710678118654752440;
    switch (o) {
        case Orientation::Horizontal: return {1.0, 0.0};
        case Orientation::Vertical: return {0.0, 1.0};
        case Orientation::DiagDownRight: return {kInvSqrt2, kInvSqrt2};
        case Orientation::DiagUpRight: return {kInvSqrt2, -kInvSqrt2};
    }
    return {1.0, 0.0};
}

double laneOffsetScalar(int laneIndex, int totalLanes, double maxHalfSpanPx) {
    if (totalLanes <= 1 || maxHalfSpanPx <= 1.0) {
        return 0.0;
    }
    const int idx = ((laneIndex % totalLanes) + totalLanes) % totalLanes;
    const double t = (static_cast<double>(idx) / static_cast<double>(totalLanes - 1)) - 0.5;
    return t * 2.0 * maxHalfSpanPx;
}

struct LineEndpoints {
    md::Vec2 p0;
    md::Vec2 p1;
};

LineEndpoints computeStraightEndpoints(const md::ScreenRect& safe,
                                       Orientation orient,
                                       bool reverse,
                                       double requestedLenPx,
                                       int laneIndex,
                                       int totalLanes) {
    const double cx = 0.5 * (safe.left + safe.right);
    const double cy = 0.5 * (safe.top + safe.bottom);
    const double w = static_cast<double>(safe.width());
    const double h = static_cast<double>(safe.height());

    md::Vec2 dir = orientationUnit(orient);
    md::Vec2 perp{-dir.y, dir.x};

    double maxLen = w;
    double maxPerpSpan = h * 0.35;
    switch (orient) {
        case Orientation::Horizontal:
            maxLen = w;
            maxPerpSpan = h * 0.35;
            break;
        case Orientation::Vertical:
            maxLen = h;
            maxPerpSpan = w * 0.35;
            break;
        case Orientation::DiagDownRight:
        case Orientation::DiagUpRight:
            maxLen = std::min(w, h) * 1.15;
            maxPerpSpan = std::min(w, h) * 0.16;
            break;
    }

    const double len = clampDouble(requestedLenPx, 8.0, std::max(12.0, maxLen * 0.90));
    const double perpOffset = laneOffsetScalar(laneIndex, totalLanes, maxPerpSpan);

    auto fitPoint = [&](md::Vec2 p) -> md::Vec2 {
        return {clampDouble(p.x, static_cast<double>(safe.left), static_cast<double>(safe.right)),
                clampDouble(p.y, static_cast<double>(safe.top), static_cast<double>(safe.bottom))};
    };

    md::Vec2 a{cx - 0.5 * len * dir.x + perpOffset * perp.x,
               cy - 0.5 * len * dir.y + perpOffset * perp.y};
    md::Vec2 b{cx + 0.5 * len * dir.x + perpOffset * perp.x,
               cy + 0.5 * len * dir.y + perpOffset * perp.y};
    a = fitPoint(a);
    b = fitPoint(b);
    if (reverse) {
        std::swap(a, b);
    }
    return {a, b};
}

struct ScheduleBuilder {
    TrialSpec& spec;
    const md::ScreenRect& safe;
    double curUs = 0.0;
    bool ctrlDown = false;
    bool lmbDown = false;
    int nextEventId = 0;

    void push(int strokeId,
              LabEventType type,
              double intendedX,
              double intendedY,
              bool emitOsInput,
              const std::string& role) {
        const int sx = clampInt(roundCoord(intendedX), safe.left, safe.right);
        const int sy = clampInt(roundCoord(intendedY), safe.top, safe.bottom);
        ScheduledEvent ev;
        ev.strokeId = strokeId;
        ev.eventId = nextEventId++;
        ev.type = type;
        ev.scheduledOffsetUs = curUs;
        ev.intendedX = intendedX;
        ev.intendedY = intendedY;
        ev.screenX = sx;
        ev.screenY = sy;
        ev.emitOsInput = emitOsInput;
        ev.ctrlState = ctrlDown;
        ev.lmbState = lmbDown;
        ev.pointRole = role;
        spec.events.push_back(std::move(ev));
    }

    void recordVertex(int strokeId, int vtxIdx, double x, double y, const std::string& role) {
        IntendedVertex v;
        v.strokeId = strokeId;
        v.vertexIndex = vtxIdx;
        v.intendedX = x;
        v.intendedY = y;
        v.screenX = clampInt(roundCoord(x), safe.left, safe.right);
        v.screenY = clampInt(roundCoord(y), safe.top, safe.bottom);
        v.scheduledOffsetUs = curUs;
        v.role = role;
        spec.intendedVertices.push_back(std::move(v));
    }

    void stepSegment(int strokeId,
                     md::Vec2 p0,
                     md::Vec2 p1,
                     int numSteps,
                     double intervalMs,
                     LabEventType moveType,
                     const std::string& interiorRole,
                     const std::string& endRole) {
        const int steps = std::max(1, numSteps);
        const double stepUs = std::max(0.0, intervalMs) * 1000.0;
        for (int i = 1; i <= steps; ++i) {
            curUs += stepUs;
            const double t = static_cast<double>(i) / static_cast<double>(steps);
            const double ix = p0.x + (p1.x - p0.x) * t;
            const double iy = p0.y + (p1.y - p0.y) * t;
            push(strokeId, moveType, ix, iy, true, (i == steps) ? endRole : interiorRole);
        }
    }
};

void computeStepIntervalAndCount(const ExperimentConfig& cfg,
                                 double segmentLenPx,
                                 double& outIntervalMs,
                                 int& outSteps) {
    const double vel = std::max(10.0, cfg.velocityPxPerSec);
    const double iv = std::max(0.5, cfg.eventIntervalMs);
    const double disp = std::max(0.25, cfg.eventDisplacementPx);

    switch (cfg.spacingMode) {
        case ScheduleSpacingMode::VelocityAndInterval: {
            outIntervalMs = iv;
            const double stepPx = vel * (iv / 1000.0);
            outSteps = std::max(1, static_cast<int>(std::llround(segmentLenPx / std::max(0.25, stepPx))));
            break;
        }
        case ScheduleSpacingMode::DisplacementAndInterval: {
            outIntervalMs = iv;
            outSteps = std::max(1, static_cast<int>(std::llround(segmentLenPx / disp)));
            break;
        }
        case ScheduleSpacingMode::VelocityAndDisplacement: {
            outIntervalMs = (disp / vel) * 1000.0;
            outSteps = std::max(1, static_cast<int>(std::llround(segmentLenPx / disp)));
            break;
        }
    }
}

void buildStraightOrEndpointStroke(ScheduleBuilder& sb,
                                   int strokeId,
                                   md::Vec2 p0,
                                   md::Vec2 p1,
                                   const ExperimentConfig& cfg,
                                   bool applyEndpointMode,
                                   bool pressCtrl,
                                   bool releaseCtrl,
                                   bool firstStrokeOfTrial) {
    sb.spec.intendedStrokes.push_back({p0, p1});

    sb.push(strokeId, LabEventType::MovePenUp, p0.x, p0.y, true, "travel_to_start");
    if (!firstStrokeOfTrial) {
        sb.curUs += std::max(0.0, cfg.penUpMoveDelayMs) * 1000.0;
    }

    if (pressCtrl) {
        sb.ctrlDown = true;
        sb.push(strokeId, LabEventType::CtrlDown, p0.x, p0.y, true, "ctrl_down");
        sb.curUs += std::max(0.0, cfg.ctrlDownSettleMs) * 1000.0;
    }

    sb.lmbDown = true;
    sb.push(strokeId, LabEventType::LmbDown, p0.x, p0.y, true, "lmb_down");
    sb.recordVertex(strokeId, 0, p0.x, p0.y, "stroke_start");
    sb.curUs += std::max(0.0, cfg.lmbDownSettleMs) * 1000.0;

    if (cfg.initialMoveDelayMs > 0.0) {
        sb.curUs += cfg.initialMoveDelayMs * 1000.0;
    }

    const double segLen = std::hypot(p1.x - p0.x, p1.y - p0.y);
    double intervalMs = cfg.eventIntervalMs;
    int totalSteps = 1;
    computeStepIntervalAndCount(cfg, segLen, intervalMs, totalSteps);

    const bool matchedLanding = applyEndpointMode && cfg.endpointMode == EndpointMode::LandingZoneMatchedDuration && totalSteps >= 2 && segLen > 0.0;
    if (matchedLanding) {
        const int tailSteps = std::clamp(roundCoord(cfg.landingZonePx * totalSteps / segLen), 1, totalSteps - 1);
        const int mainSteps = totalSteps - tailSteps;
        const double split = static_cast<double>(mainSteps) / totalSteps;
        const md::Vec2 pSplit{p0.x + (p1.x - p0.x) * split, p0.y + (p1.y - p0.y) * split};
        sb.stepSegment(strokeId, p0, pSplit, mainSteps, intervalMs, LabEventType::MoveDraw, "stroke_interior", "landing_entry");
        const int landSteps = std::max(1, roundCoord(segLen * (1.0 - split) / std::max(0.5, cfg.landingStepPx)));
        const double landMs = tailSteps * intervalMs + cfg.endpointDwellMs;
        sb.stepSegment(strokeId, pSplit, p1, landSteps, landMs / landSteps, LabEventType::MoveLanding, "landing_step", "stroke_end");
    } else if (applyEndpointMode && cfg.endpointMode == EndpointMode::LandingZone &&
         segLen > cfg.landingZonePx + 4.0 && cfg.landingZonePx > 1.0) {
        const double fracSplit = (segLen - cfg.landingZonePx) / segLen;
        const md::Vec2 pSplit{p0.x + (p1.x - p0.x) * fracSplit, p0.y + (p1.y - p0.y) * fracSplit};
        int mainSteps = std::max(1, static_cast<int>(std::llround(static_cast<double>(totalSteps) * fracSplit)));
        sb.stepSegment(strokeId, p0, pSplit, mainSteps, intervalMs, LabEventType::MoveDraw, "stroke_interior", "landing_entry");
        const int landSteps = std::max(1, static_cast<int>(std::llround(cfg.landingZonePx / std::max(0.5, cfg.landingStepPx))));
        sb.stepSegment(strokeId, pSplit, p1, landSteps, cfg.landingStepMs, LabEventType::MoveLanding, "landing_step", "stroke_end");
    } else {
        sb.stepSegment(strokeId, p0, p1, totalSteps, intervalMs, LabEventType::MoveDraw, "stroke_interior", "stroke_end");
    }

    sb.recordVertex(strokeId, 1, p1.x, p1.y, "stroke_end");

    if (applyEndpointMode) {
        switch (cfg.endpointMode) {
            case EndpointMode::ImmediateRelease:
                break;
            case EndpointMode::LandingZoneMatchedDuration:
            case EndpointMode::StationaryDwell:
            case EndpointMode::LandingZone:
                if (!matchedLanding && cfg.endpointDwellMs > 0.0) {
                    sb.push(strokeId, LabEventType::DwellNoop, p1.x, p1.y, false, "endpoint_dwell");
                    sb.curUs += cfg.endpointDwellMs * 1000.0;
                }
                break;
            case EndpointMode::Retrace:
            case EndpointMode::RetraceMatchedDuration: {
                if (cfg.endpointMode == EndpointMode::RetraceMatchedDuration && cfg.endpointDwellMs > 0.0) {
                    // Split matched duration cleanly: reserve retrace motion time from total budget
                    const int rtSteps = std::max(1, static_cast<int>(std::llround(cfg.retraceDistPx / std::max(0.5, cfg.retraceStepPx))));
                    const double rtIntervalMs = std::clamp(cfg.retraceStepMs, 0.0, cfg.endpointDwellMs / rtSteps);
                    const double retraceDurMs = static_cast<double>(rtSteps) * rtIntervalMs;
                    const double remPreMs = std::max(0.0, (cfg.endpointDwellMs - retraceDurMs) * 0.5);
                    if (remPreMs > 0.0) {
                        sb.push(strokeId, LabEventType::DwellNoop, p1.x, p1.y, false, "retrace_pre_dwell");
                        sb.curUs += remPreMs * 1000.0;
                    }
                    const double backDist = std::min(cfg.retraceDistPx, std::max(1.0, segLen * 0.4));
                    const md::Vec2 dir{(p1.x - p0.x) / std::max(1.0, segLen), (p1.y - p0.y) / std::max(1.0, segLen)};
                    const md::Vec2 pBack{p1.x - dir.x * backDist, p1.y - dir.y * backDist};
                    sb.stepSegment(strokeId, p1, pBack, rtSteps, rtIntervalMs, LabEventType::MoveRetrace, "retrace_step", "retrace_end");
                    if (remPreMs > 0.0) {
                        sb.push(strokeId, LabEventType::DwellNoop, pBack.x, pBack.y, false, "retrace_post_dwell");
                        sb.curUs += remPreMs * 1000.0;
                    }
                } else if (segLen > 2.0 && cfg.retraceDistPx > 0.25) {
                    const double backDist = std::min(cfg.retraceDistPx, segLen * 0.4);
                    const md::Vec2 dir{(p1.x - p0.x) / segLen, (p1.y - p0.y) / segLen};
                    const md::Vec2 pBack{p1.x - dir.x * backDist, p1.y - dir.y * backDist};
                    const int rtSteps = std::max(1, static_cast<int>(std::llround(backDist / std::max(0.5, cfg.retraceStepPx))));
                    sb.stepSegment(strokeId, p1, pBack, rtSteps, cfg.retraceStepMs, LabEventType::MoveRetrace, "retrace_step", "retrace_end");
                }
                break;
            }
            case EndpointMode::RepeatedIdenticalCoords:
            case EndpointMode::RepeatedMovement: {
                const double dwellMs = std::max(0.0, cfg.endpointDwellMs);
                const double ivMs = std::max(1.0, cfg.eventIntervalMs);
                const int reps = static_cast<int>(std::floor(dwellMs / ivMs));
                const bool moving = cfg.endpointMode == EndpointMode::RepeatedMovement;
                const double shift = std::min(1.0, 2.0 / std::max(1.0, segLen));
                for (int r = 0; r < reps; ++r) {
                    sb.curUs += ivMs * 1000.0;
                    const double back = moving && r + 1 < reps ? shift * (r % 2 == 0 ? 1.0 : 0.5) : 0.0;
                    sb.push(strokeId, moving ? LabEventType::MoveRetrace : LabEventType::MoveRepeatCoord,
                            p1.x + back * (p0.x - p1.x), p1.y + back * (p0.y - p1.y), true,
                            moving ? "endpoint_motion" : "repeat_endpoint_coord");
                }
                sb.curUs += (dwellMs - reps * ivMs) * 1000.0;
                break;
            }
        }
    } else if (cfg.finalMoveToLmbUpMs > 0.0) {
        sb.push(strokeId, LabEventType::DwellNoop, p1.x, p1.y, false, "final_move_to_lmb_up");
        sb.curUs += cfg.finalMoveToLmbUpMs * 1000.0;
    }

    sb.lmbDown = false;
    const md::Vec2 releasePoint{sb.spec.events.back().intendedX, sb.spec.events.back().intendedY};
    sb.push(strokeId, LabEventType::LmbUp, releasePoint.x, releasePoint.y, true, "lmb_up");

    if (releaseCtrl) {
        sb.curUs += std::max(0.0, cfg.lmbUpToCtrlUpMs) * 1000.0;
        sb.ctrlDown = false;
        sb.push(strokeId, LabEventType::CtrlUp, releasePoint.x, releasePoint.y, true, "ctrl_up");
    }
}

void buildZigzagStroke(ScheduleBuilder& sb,
                       int strokeId,
                       const md::ScreenRect& safe,
                       const ExperimentConfig& cfg,
                       int laneIndex,
                       int totalLanes,
                       double strokePhaseMs = 0.0) {
    const int cycles = std::max(1, cfg.zigzagCycles);
    const int halfCycles = cycles * 2;
    const double safeW = static_cast<double>(safe.width());
    const double safeH = static_cast<double>(safe.height());

    const double requestedHalfStepX = std::max(4.0, cfg.zigzagSpacingPx);
    const double totalRequestedW = static_cast<double>(halfCycles) * requestedHalfStepX;
    const double actualW = std::min(totalRequestedW, safeW * 0.90);
    const double halfStepX = actualW / static_cast<double>(halfCycles);
    const double amp = clampDouble(cfg.zigzagAmplitudePx, 10.0, safeH * 0.72);
    const double cyOffset = laneOffsetScalar(laneIndex, totalLanes, std::max(0.0, (safeH - amp) * 0.35));
    const double startX = (0.5 * (safe.left + safe.right)) - 0.5 * actualW;
    const double midY = clampDouble((0.5 * (safe.top + safe.bottom)) + cyOffset,
                                    static_cast<double>(safe.top) + 0.5 * amp,
                                    static_cast<double>(safe.bottom) - 0.5 * amp);

    std::vector<md::Vec2> verts;
    if (cfg.impulseDurationMs > 0.0) {
        const double span = actualW / cycles;
        verts.push_back({startX, midY + amp * 0.5});
        for (int i = 0; i < cycles; ++i) {
            const double x = startX + (i + 0.5) * span;
            verts.push_back({x, midY + amp * 0.5});
            verts.push_back({x, midY - amp * 0.5});
            verts.push_back({x, midY + amp * 0.5});
        }
        verts.push_back({startX + actualW, midY + amp * 0.5});
    } else if (cfg.zigzagShape == ZigzagWaveShape::Triangular) {
        verts.reserve(static_cast<size_t>(halfCycles + 1));
        for (int i = 0; i <= halfCycles; ++i) {
            const int sign = (i % 2 == 0) ? -1 : 1;
            double x = startX + static_cast<double>(i) * halfStepX;
            double y = midY + static_cast<double>(sign) * (0.5 * amp);
            if (cfg.reverseDirection) {
                x = (0.5 * (safe.left + safe.right)) + (0.5 * actualW) - static_cast<double>(i) * halfStepX;
            }
            verts.push_back({x, y});
        }
    } else {
        // Sawtooth wave: diagonal ramp up + sharp vertical drop back down per cycle
        verts.reserve(static_cast<size_t>(cycles * 2 + 1));
        const double cycleW = actualW / static_cast<double>(cycles);
        for (int c = 0; c < cycles; ++c) {
            const double xBase = startX + static_cast<double>(c) * cycleW;
            verts.push_back({xBase, midY + 0.5 * amp});
            verts.push_back({xBase + cycleW, midY - 0.5 * amp});
        }
        verts.push_back({startX + actualW, midY + 0.5 * amp});
        if (cfg.reverseDirection) {
            std::reverse(verts.begin(), verts.end());
        }
    }

    sb.spec.intendedStrokes.push_back(verts);

    sb.push(strokeId, LabEventType::MovePenUp, verts[0].x, verts[0].y, true, "travel_to_start");
    sb.ctrlDown = true;
    sb.push(strokeId, LabEventType::CtrlDown, verts[0].x, verts[0].y, true, "ctrl_down");
    sb.curUs += std::max(0.0, cfg.ctrlDownSettleMs) * 1000.0;

    sb.lmbDown = true;
    sb.push(strokeId, LabEventType::LmbDown, verts[0].x, verts[0].y, true, "lmb_down");
    if (cfg.zigzagStepsPerSegment == 0) sb.recordVertex(strokeId, 0, verts[0].x, verts[0].y, "vertex_start");
    sb.curUs += (std::max(0.0, cfg.lmbDownSettleMs) + strokePhaseMs) * 1000.0;
    if (cfg.zigzagStepsPerSegment > 0) sb.recordVertex(strokeId, 0, verts[0].x, verts[0].y, "vertex_start");

    const double vertexMs = std::max(1.0, cfg.zigzagVertexIntervalMs);
    const double subIvMs = std::max(1.0, cfg.eventIntervalMs);
    const int subSteps = cfg.zigzagStepsPerSegment > 0 ? cfg.zigzagStepsPerSegment
        : std::max(1, static_cast<int>(std::llround(vertexMs / subIvMs)));
    const double actualStepMs = vertexMs / static_cast<double>(subSteps);
    if (cfg.zigzagStepsPerSegment > 0 && cfg.impulseDurationMs == 0.0) {
        const double legPx = std::hypot(verts[1].x - verts[0].x, verts[1].y - verts[0].y);
        sb.spec.params.eventDisplacementPx = legPx / subSteps;
        sb.spec.params.velocityPxPerSec = legPx * 1000.0 / vertexMs;
    }

    for (size_t k = 1; k < verts.size(); ++k) {
        const bool impulse = cfg.impulseDurationMs > 0.0;
        const std::string vRole = k + 1 == verts.size() ? "vertex_end"
            : impulse ? (k % 3 == 2 ? "vertex_peak" : "impulse_base")
            : (k % 2 == 1 ? "vertex_trough" : "vertex_peak");
        if (impulse && (k % 3 == 2 || k % 3 == 0) && k + 1 < verts.size()) {
            if (k % 3 == 2) {
                sb.curUs += subIvMs * 1000.0;
            } else {
                const int slots = std::max(1, roundCoord(cfg.impulseDurationMs / subIvMs));
                const double stepUs = cfg.impulseDurationMs * 1000.0 / slots;
                for (int hold = 1; hold < slots; ++hold) {
                    sb.curUs += stepUs;
                    if (cfg.repeatImpulsePeak)
                        sb.push(strokeId, LabEventType::MoveRepeatCoord, verts[k - 1].x, verts[k - 1].y, true, "repeat_impulse_peak");
                }
                sb.curUs += stepUs;
            }
            sb.push(strokeId, LabEventType::MoveDraw, verts[k].x, verts[k].y, true, vRole);
        } else {
            sb.stepSegment(strokeId, verts[k - 1], verts[k], subSteps, actualStepMs,
                           LabEventType::MoveDraw, "zigzag_interior", vRole);
        }
        sb.recordVertex(strokeId, static_cast<int>(k), verts[k].x, verts[k].y, vRole);
        if (cfg.vertexDwellMs > 0.0 && k + 1 < verts.size()) {
            sb.push(strokeId, LabEventType::DwellNoop, verts[k].x, verts[k].y, false, "vertex_dwell");
            sb.curUs += cfg.vertexDwellMs * 1000.0;
        }
    }

    if (cfg.endpointDwellMs > 0.0) {
        sb.push(strokeId, LabEventType::DwellNoop, verts.back().x, verts.back().y, false, "endpoint_dwell");
        sb.curUs += cfg.endpointDwellMs * 1000.0;
    }

    sb.lmbDown = false;
    sb.push(strokeId, LabEventType::LmbUp, verts.back().x, verts.back().y, true, "lmb_up");
    sb.curUs += std::max(0.0, cfg.lmbUpToCtrlUpMs) * 1000.0;
    sb.ctrlDown = false;
    sb.push(strokeId, LabEventType::CtrlUp, verts.back().x, verts.back().y, true, "ctrl_up");
}

void buildParallelTransitionsBatch(ScheduleBuilder& sb,
                                   const md::ScreenRect& safe,
                                   const ExperimentConfig& cfg,
                                   int laneIndex = 0,
                                   int totalLanes = 1) {
    const int count = clampInt(cfg.parallelStrokeCount, 2, 8);
    const double spacing = std::max(8.0, cfg.parallelStrokeSpacingPx);
    const double span = static_cast<double>(count - 1) * spacing;
    const bool horiz = (cfg.orientation != Orientation::Vertical);
    const double len = clampDouble(cfg.strokeLengthPx, 24.0, (horiz ? safe.width() : safe.height()) * 0.85);
    const double bandShift = laneOffsetScalar(
        laneIndex, totalLanes,
        std::max(0.0, ((horiz ? safe.height() : safe.width()) - span) * 0.34));
    const double cx = 0.5 * (safe.left + safe.right) + (horiz ? 0.0 : bandShift);
    const double cy = 0.5 * (safe.top + safe.bottom) + (horiz ? bandShift : 0.0);

    for (int i = 0; i < count; ++i) {
        const double offset = -0.5 * span + static_cast<double>(i) * spacing;
        md::Vec2 p0, p1;
        if (horiz) {
            const double y = clampDouble(cy + offset, static_cast<double>(safe.top), static_cast<double>(safe.bottom));
            p0 = {cx - 0.5 * len, y};
            p1 = {cx + 0.5 * len, y};
        } else {
            const double x = clampDouble(cx + offset, static_cast<double>(safe.left), static_cast<double>(safe.right));
            p0 = {x, cy - 0.5 * len};
            p1 = {x, cy + 0.5 * len};
        }
        if ((i % 2 == 1) ^ cfg.reverseDirection) {
            std::swap(p0, p1);
        }

        const bool pressCtrl = !cfg.holdCtrlThroughout || (i == 0);
        const bool releaseCtrl = !cfg.holdCtrlThroughout || (i + 1 == count);
        buildStraightOrEndpointStroke(sb, i, p0, p1, cfg, false, pressCtrl, releaseCtrl, i == 0);

        if (i + 1 < count && cfg.interStrokeGapMs > 0.0) {
            const ScheduledEvent& tail = sb.spec.events.back();
            sb.push(i, LabEventType::DwellNoop, tail.intendedX, tail.intendedY, false, "inter_stroke_gap");
            sb.curUs += cfg.interStrokeGapMs * 1000.0;
        }
    }
}

void buildSustainedDrawingTrial(ScheduleBuilder& sb,
                                const md::ScreenRect& safe,
                                const ExperimentConfig& cfg) {
    const int totalStrokes = clampInt(cfg.sustainedStrokeCount, 2, 48);
    const int cols = 2;
    const int rows = std::max(1, (totalStrokes + cols - 1) / cols);
    const double cellW = static_cast<double>(safe.width()) / static_cast<double>(cols);
    const double cellH = static_cast<double>(safe.height()) / static_cast<double>(rows);

    for (int i = 0; i < totalStrokes; ++i) {
        const int r = i / cols;
        const int c = i % cols;
        const double x0 = safe.left + static_cast<double>(c) * cellW + 6.0;
        const double x1 = safe.left + static_cast<double>(c + 1) * cellW - 6.0;
        const double yMid = safe.top + (static_cast<double>(r) + 0.5) * cellH;
        const md::Vec2 p0{(i % 2 == 0) ? x0 : x1, yMid};
        const md::Vec2 p1{(i % 2 == 0) ? x1 : x0, yMid};
        const bool pressCtrl = !cfg.holdCtrlThroughout || (i == 0);
        const bool releaseCtrl = !cfg.holdCtrlThroughout || (i + 1 == totalStrokes);
        buildStraightOrEndpointStroke(sb, i, p0, p1, cfg, false, pressCtrl, releaseCtrl, i == 0);

        // Insert periodic rest block halfway through sustained test if configured
        if (cfg.sustainedRestMs > 0.0 && i == totalStrokes / 2 && i + 1 < totalStrokes) {
            const ScheduledEvent& tail = sb.spec.events.back();
            sb.push(i, LabEventType::DwellNoop, tail.intendedX, tail.intendedY, false, "sustained_rest_interval");
            sb.curUs += cfg.sustainedRestMs * 1000.0;
        }
    }
}

void buildEnvironmentBenchmarkTrial(ScheduleBuilder& sb,
                                    const md::ScreenRect& safe,
                                    const ExperimentConfig& cfg) {
    // 1. Top long straight line (cruise fidelity & spacing)
    const double yTop = safe.top + safe.height() * 0.20;
    const md::Vec2 s0{static_cast<double>(safe.left), yTop};
    const md::Vec2 s1{static_cast<double>(safe.right), yTop};
    buildStraightOrEndpointStroke(sb, 0, s0, s1, cfg, false, true, true, true);

    // 2. Middle zigzag diagnostic wave (frequency resolution)
    ExperimentConfig zigCfg = cfg;
    zigCfg.zigzagCycles = 4;
    zigCfg.zigzagAmplitudePx = std::min(44.0, safe.height() * 0.28);
    zigCfg.zigzagSpacingPx = std::max(8.0, safe.width() * 0.09);
    zigCfg.zigzagVertexIntervalMs = 20.0;
    buildZigzagStroke(sb, 1, safe, zigCfg, 0, 1);

    // 3. Bottom endpoint & transition pair (0 ms vs 40 ms dwell)
    const double yBot1 = safe.top + safe.height() * 0.78;
    const double yBot2 = safe.top + safe.height() * 0.90;
    ExperimentConfig immCfg = cfg;
    immCfg.endpointMode = EndpointMode::ImmediateRelease;
    immCfg.endpointDwellMs = 0.0;
    buildStraightOrEndpointStroke(sb, 2, {static_cast<double>(safe.left), yBot1}, {static_cast<double>(safe.right), yBot1}, immCfg, true, true, true, false);

    ExperimentConfig dwellCfg = cfg;
    dwellCfg.endpointMode = EndpointMode::StationaryDwell;
    dwellCfg.endpointDwellMs = 40.0;
    buildStraightOrEndpointStroke(sb, 3, {static_cast<double>(safe.right), yBot2}, {static_cast<double>(safe.left), yBot2}, dwellCfg, true, true, true, false);
}

std::string fmtVal(double v) {
    char buf[64]{};
    if (std::abs(v - std::llround(v)) < 1e-3) {
        std::snprintf(buf, sizeof(buf), "%.0f", v);
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f", v);
    }
    return buf;
}

ExperimentConfig targetedZigzag(const ExperimentConfig& base, double vertexMs, int steps = 8) {
    ExperimentConfig c;
    c.experiment = ExperimentId::C_ZigzagSweep;
    c.staggerLanesAcrossTrials = false;
    c.emitDuplicateCoords = true;
    c.zigzagSpacingPx = 14.0;
    c.zigzagAmplitudePx = 32.0;
    c.zigzagVertexIntervalMs = vertexMs;
    c.zigzagStepsPerSegment = steps;
    c.eventIntervalMs = vertexMs / steps;
    c.seed = base.seed;
    c.interTrialPauseMs = base.interTrialPauseMs;
    return c;
}

std::vector<TrialSpec> buildTargetedBatch(const ExperimentConfig& cfg, const md::ScreenRect& rect) {
    struct Condition {
        ExperimentConfig params;
        const char* family;
        std::string label;
        const char* sweep;
        double value;
        int reps;
    };
    const bool evidenceCheck = cfg.experiment == ExperimentId::SamplingEvidenceCheck;
    const int primaryReps = evidenceCheck ? 5 : std::clamp(cfg.repetitions, 1, 100);
    const int subsetReps = std::min(4, primaryReps);
    std::vector<Condition> conditions;
    auto add = [&](const ExperimentConfig& c, const char* family, std::string label, const char* sweep, double value, int reps) {
        conditions.push_back({c, family, std::move(label), sweep, value, reps});
    };

    for (double ms : defaultSweepValues(cfg.experiment, SweepParameter::ZigzagVertexIntervalMs))
        add(targetedZigzag(cfg, ms), "SAMPLING_ZIGZAG", "vertex_" + fmtVal(ms) + "ms", "zigzag_vertex_interval_ms", ms, primaryReps);

    if (!evidenceCheck) {
    for (double vertexMs : {32.0, 40.0}) {
        for (double eventMs : {2.0, 4.0, 8.0}) {
            add(targetedZigzag(cfg, vertexMs, roundCoord(vertexMs / eventMs)), "SAMPLING_TIMING",
                "vertex_" + fmtVal(vertexMs) + "ms_event_" + fmtVal(eventMs) + "ms", "event_interval_ms", eventMs, subsetReps);
        }
    }
    for (double scale : {0.5, 1.0, 1.5}) {
        auto c = targetedZigzag(cfg, 40.0, 10);
        c.zigzagSpacingPx *= scale;
        c.zigzagAmplitudePx *= scale;
        add(c, "SAMPLING_SPACING", "geometry_" + fmtVal(scale) + "x", "geometry_scale", scale, subsetReps);
    }

    for (double duration : {8.0, 16.0, 25.0, 33.33, 38.0, 40.0, 50.0, 60.0}) {
        auto c = targetedZigzag(cfg, 40.0);
        c.impulseDurationMs = duration;
        add(c, "SAMPLING_IMPULSE", "impulse_" + fmtVal(duration) + "ms_stationary_peak", "impulse_duration_ms", duration, subsetReps);
        if (duration == 16.0 || duration == 38.0 || duration == 50.0) {
            c.repeatImpulsePeak = true;
            add(c, "SAMPLING_IMPULSE", "impulse_" + fmtVal(duration) + "ms_repeat_peak", "impulse_duration_ms", duration, subsetReps);
        }
    }
    for (bool afterLmbDown : {false, true}) {
        auto c = targetedZigzag(cfg, 39.0);
        c.phaseAfterLmbDown = afterLmbDown;
        add(c, "SAMPLING_PHASE", afterLmbDown ? "offset_after_lmb_down" : "offset_before_stroke",
            "phase_after_lmb_down", afterLmbDown ? 1.0 : 0.0, std::min(8, primaryReps));
    }

    auto line = targetedZigzag(cfg, 40.0);
    line.experiment = ExperimentId::A_ConstantVelocity;
    line.strokeLengthPx = std::clamp(std::floor(safeInteriorRect(rect).width() * 0.90 / 8.0) * 8.0, 8.0, 128.0);
    line.spacingMode = ScheduleSpacingMode::DisplacementAndInterval;
    for (double interval : {8.0, 16.0}) {
        for (double displacement : {2.0, 4.0, 8.0}) {
            line.eventIntervalMs = interval;
            line.eventDisplacementPx = displacement;
            line.velocityPxPerSec = 1000.0 * displacement / interval;
            add(line, "SAMPLING_CONTROL", "step_" + fmtVal(displacement) + "px_event_" + fmtVal(interval) + "ms",
                "event_displacement_px", displacement, subsetReps);
        }
    }

    auto end = line;
    end.experiment = ExperimentId::D_EndpointReg;
    end.spacingMode = ScheduleSpacingMode::VelocityAndInterval;
    end.eventIntervalMs = 10.0;
    end.landingZonePx = 16.0;
    auto endpoint = [&](EndpointMode mode, double dwellMs, double velocity) {
        end.endpointMode = mode;
        end.endpointDwellMs = dwellMs;
        end.velocityPxPerSec = velocity;
        add(end, "SAMPLING_ENDPOINT", std::string(endpointModeName(mode)) + "_" + fmtVal(dwellMs) + "ms_" + fmtVal(velocity) + "px_s",
            "endpoint_window_ms", dwellMs, std::min(3, primaryReps));
    };
    for (double velocity : {250.0, 450.0, 830.0}) {
        endpoint(EndpointMode::ImmediateRelease, 0.0, velocity);
        for (double ms : {20.0, 30.0, 35.0, 38.0, 40.0, 45.0, 50.0, 60.0, 80.0}) {
            if (velocity != 450.0 && ms != 40.0) continue;
            endpoint(EndpointMode::StationaryDwell, ms, velocity);
            if (ms == 20.0 || ms == 38.0 || ms == 40.0 || ms == 60.0) {
                for (EndpointMode mode : {EndpointMode::LandingZoneMatchedDuration, EndpointMode::RetraceMatchedDuration,
                                         EndpointMode::RepeatedIdenticalCoords, EndpointMode::RepeatedMovement})
                    endpoint(mode, ms, velocity);
            }
        }
    }

    }
    std::mt19937_64 rng(cfg.seed);
    std::vector<double> phases(static_cast<size_t>(primaryReps));
    if (cfg.randomizePhaseOffset) {
        for (int r = 0; r < primaryReps; ++r) {
            const double jitter = std::generate_canonical<double, 53>(rng);
            phases[static_cast<size_t>(r)] = (r + jitter) * std::max(0.0, cfg.maxPhaseOffsetMs) / primaryReps;
        }
        std::shuffle(phases.begin(), phases.end(), rng);
    }
    std::vector<TrialSpec> trials;
    for (size_t ci = 0; ci < conditions.size(); ++ci) {
        const auto& c = conditions[ci];
        for (int r = 0; r < c.reps; ++r)
            trials.push_back(buildTrialSpec(c.params, rect, c.family, 0, static_cast<int>(ci), r, 0, 1,
                                            phases[static_cast<size_t>(r)], c.label, c.sweep, c.value));
    }
    if (cfg.randomizeOrder) std::shuffle(trials.begin(), trials.end(), rng);
    for (size_t i = 0; i < trials.size(); ++i) {
        auto& t = trials[i];
        t.trialId = t.batchOrderIndex = t.clearGroupId = static_cast<int>(i);
    }
    return trials;
}

} // namespace

std::vector<double> resolveSweepValues(const ExperimentConfig& cfg) {
    if (!cfg.customSweepValues.empty()) {
        return cfg.customSweepValues;
    }
    return defaultSweepValues(cfg.experiment, cfg.sweepParam);
}

ExperimentConfig applySweepValue(const ExperimentConfig& cfg,
                                 SweepParameter param,
                                 double value) {
    ExperimentConfig out = cfg;
    switch (param) {
        case SweepParameter::None: break;
        case SweepParameter::VelocityPxPerSec: out.velocityPxPerSec = value; break;
        case SweepParameter::EventIntervalMs: out.eventIntervalMs = value; break;
        case SweepParameter::EventDisplacementPx: out.eventDisplacementPx = value; break;
        case SweepParameter::ZigzagVertexIntervalMs: out.zigzagVertexIntervalMs = value; break;
        case SweepParameter::EndpointDwellMs: out.endpointDwellMs = value; break;
        case SweepParameter::LandingZonePx: out.landingZonePx = value; break;
        case SweepParameter::RetraceDistPx: out.retraceDistPx = value; break;
        case SweepParameter::CtrlDownSettleMs: out.ctrlDownSettleMs = value; break;
        case SweepParameter::LmbDownSettleMs: out.lmbDownSettleMs = value; break;
        case SweepParameter::InitialMoveDelayMs: out.initialMoveDelayMs = value; break;
        case SweepParameter::FinalMoveToLmbUpMs: out.finalMoveToLmbUpMs = value; break;
        case SweepParameter::LmbUpToCtrlUpMs: out.lmbUpToCtrlUpMs = value; break;
        case SweepParameter::PenUpMoveDelayMs: out.penUpMoveDelayMs = value; break;
        case SweepParameter::InterStrokeGapMs: out.interStrokeGapMs = value; break;
        case SweepParameter::SustainedStrokeCount:
            out.sustainedStrokeCount = std::max(2, static_cast<int>(std::llround(value)));
            break;
    }
    return out;
}

TrialSpec buildTrialSpec(const ExperimentConfig& cfg,
                         const md::ScreenRect& targetRect,
                         const std::string& experimentId,
                         int trialId,
                         int conditionIndex,
                         int repetitionIndex,
                         int laneIndex,
                         int totalLanes,
                         double phaseOffsetMs,
                         const std::string& conditionLabel,
                         const std::string& sweepName,
                         double sweepValue) {
    TrialSpec spec;
    spec.experimentId = experimentId;
    spec.trialId = trialId;
    spec.conditionIndex = conditionIndex;
    spec.repetitionIndex = repetitionIndex;
    spec.conditionLabel = conditionLabel;
    spec.sweepParamName = sweepName;
    spec.sweepValue = sweepValue;
    spec.phaseOffsetMs = phaseOffsetMs;
    spec.params = cfg;

    const md::ScreenRect safe = safeInteriorRect(targetRect, 14);
    ScheduleBuilder sb{spec, safe};
    const double phaseMs = std::max(0.0, phaseOffsetMs);
    sb.curUs = cfg.phaseAfterLmbDown ? 0.0 : phaseMs * 1000.0;

    const int effLane = cfg.staggerLanesAcrossTrials ? laneIndex : 0;
    const int effTotalLanes = cfg.staggerLanesAcrossTrials ? std::max(1, totalLanes) : 1;

    switch (cfg.experiment) {
        case ExperimentId::A_ConstantVelocity:
        case ExperimentId::B_TimeVsDistance: {
            ExperimentConfig effective = cfg;
            if (cfg.experiment == ExperimentId::B_TimeVsDistance) {
                effective.spacingMode = (cfg.expBMode == ExpBSubMode::ConstantVelocityVaryInterval)
                    ? ScheduleSpacingMode::VelocityAndInterval
                    : ScheduleSpacingMode::DisplacementAndInterval;
            }
            const LineEndpoints ep = computeStraightEndpoints(
                safe, effective.orientation, effective.reverseDirection, effective.strokeLengthPx, effLane, effTotalLanes);
            buildStraightOrEndpointStroke(sb, 0, ep.p0, ep.p1, effective, false, true, true, true);
            break;
        }
        case ExperimentId::C_ZigzagSweep:
            buildZigzagStroke(sb, 0, safe, cfg, effLane, std::min(3, effTotalLanes), cfg.phaseAfterLmbDown ? phaseMs : 0.0);
            break;
        case ExperimentId::D_EndpointReg: {
            const LineEndpoints ep = computeStraightEndpoints(
                safe, cfg.orientation, cfg.reverseDirection, cfg.strokeLengthPx, effLane, effTotalLanes);
            buildStraightOrEndpointStroke(sb, 0, ep.p0, ep.p1, cfg, true, true, true, true);
            break;
        }
        case ExperimentId::E_StrokeTransitions:
            buildParallelTransitionsBatch(sb, safe, cfg, effLane, std::min(2, effTotalLanes));
            break;
        case ExperimentId::F_SustainedDrawing:
            buildSustainedDrawingTrial(sb, safe, cfg);
            break;
        case ExperimentId::G_EnvironmentBenchmark:
        case ExperimentId::QuickStartMatrix:
        case ExperimentId::FullEmpiricalMatrix:
        case ExperimentId::AutoResearchSuite:
        case ExperimentId::SamplingEvidenceCheck:
        case ExperimentId::SamplingIdentification:
            buildEnvironmentBenchmarkTrial(sb, safe, cfg);
            break;
    }

    spec.totalScheduledDurationMs = sb.curUs / 1000.0;
    return spec;
}

std::vector<TrialSpec> buildExperimentBatch(const ExperimentConfig& cfg,
                                            const md::ScreenRect& targetRect) {
    if (cfg.experiment == ExperimentId::SamplingIdentification || cfg.experiment == ExperimentId::SamplingEvidenceCheck)
        return buildTargetedBatch(cfg, targetRect);
    std::vector<TrialSpec> trials;
    std::mt19937_64 rng(cfg.seed);
    std::uniform_real_distribution<double> phaseDist(0.0, std::max(0.0, cfg.maxPhaseOffsetMs));

    auto nextPhase = [&]() -> double {
        return cfg.randomizePhaseOffset ? phaseDist(rng) : 0.0;
    };

    if (cfg.experiment == ExperimentId::AutoResearchSuite) {
        const int baseReps = (cfg.repetitions == 1) ? 1 : std::max(2, std::min(4, cfg.repetitions));
        int tid = 0;
        int clearGrp = 0;

        struct Entry {
            ExperimentConfig sub;
            std::string expId;
            std::string label;
            std::string sweepName;
            double sweepVal;
        };

        auto emitGroupClass = [&](std::vector<Entry> items, int lanesPerBlock) {
            std::vector<std::string> conditions;
            std::vector<int> counts;
            for (const auto& item : items) {
                const auto key = item.expId + ":" + item.label;
                if (std::find(conditions.begin(), conditions.end(), key) == conditions.end()) conditions.push_back(key);
            }
            counts.resize(conditions.size());
            if (cfg.randomizeOrder && items.size() > 1) {
                std::shuffle(items.begin(), items.end(), rng);
            }
            for (size_t i = 0; i < items.size(); ++i) {
                const int lane = static_cast<int>(i) % std::max(1, lanesPerBlock);
                if (i > 0 && lane == 0) {
                    ++clearGrp;
                }
                const auto key = items[i].expId + ":" + items[i].label;
                const auto ci = static_cast<size_t>(std::find(conditions.begin(), conditions.end(), key) - conditions.begin());
                TrialSpec t = buildTrialSpec(items[i].sub, targetRect, items[i].expId, tid++,
                                             static_cast<int>(ci), counts[ci]++, lane, lanesPerBlock, nextPhase(),
                                             items[i].label, items[i].sweepName, items[i].sweepVal);
                t.clearGroupId = clearGrp;
                t.captureScreenshot = true;
                trials.push_back(std::move(t));
            }
            ++clearGrp;
        };

        // 1. Exp A + Straight Exp B (5 spatially separated horizontal lanes per fade block)
        {
            std::vector<Entry> straightItems;
            for (double v : {200.0, 450.0, 830.0, 1100.0}) {
                for (int r = 0; r < baseReps; ++r) {
                    ExperimentConfig c = cfg;
                    c.experiment = ExperimentId::A_ConstantVelocity;
                    c.spacingMode = ScheduleSpacingMode::VelocityAndInterval;
                    c.velocityPxPerSec = v;
                    c.eventIntervalMs = 10.0;
                    c.reverseDirection = (r % 2 == 1);
                    c.staggerLanesAcrossTrials = true;
                    straightItems.push_back({c, "EXP_A_CONST_VEL", "v=" + fmtVal(v) + "px/s_iv=" + fmtVal(c.eventIntervalMs) + "ms", "velocity_px_s", v});
                }
            }
            for (double iv : {4.0, 16.67, 40.0}) {
                for (int r = 0; r < baseReps; ++r) {
                    ExperimentConfig cv = cfg;
                    cv.experiment = ExperimentId::B_TimeVsDistance;
                    cv.expBMode = ExpBSubMode::ConstantVelocityVaryInterval;
                    cv.velocityPxPerSec = 450.0;
                    cv.eventIntervalMs = iv;
                    cv.staggerLanesAcrossTrials = true;
                    straightItems.push_back({cv, "EXP_B_TIME_VS_DIST", "const_vel_450_iv=" + fmtVal(iv) + "ms", "event_interval_ms", iv});

                    ExperimentConfig cd = cfg;
                    cd.experiment = ExperimentId::B_TimeVsDistance;
                    cd.expBMode = ExpBSubMode::ConstantDisplacementVaryInterval;
                    cd.eventDisplacementPx = 3.0;
                    cd.eventIntervalMs = iv;
                    cd.staggerLanesAcrossTrials = true;
                    straightItems.push_back({cd, "EXP_B_TIME_VS_DIST", "const_disp_3px_iv=" + fmtVal(iv) + "ms", "event_interval_ms", iv});
                }
            }
            emitGroupClass(std::move(straightItems), 5);
        }

        // 2. Exp B Zigzag Time-vs-Distance decoupling + Exp C Zigzag Frequency Sweep (3 bands/block)
        {
            std::vector<Entry> zigItems;
            // Time-vs-distance corner probes (constant displacement pitch 10px vs 22px across fast/slow intervals)
            for (double sp : {10.0, 22.0}) {
                for (double iv : {6.0, 25.0}) {
                    for (int r = 0; r < baseReps; ++r) {
                        ExperimentConfig c = cfg;
                        c.experiment = ExperimentId::C_ZigzagSweep;
                        c.zigzagShape = ZigzagWaveShape::Triangular;
                        c.zigzagSpacingPx = sp;
                        c.zigzagAmplitudePx = 30.0;
                        c.zigzagCycles = 4;
                        c.zigzagVertexIntervalMs = iv;
                        c.eventIntervalMs = 3.0;
                        c.staggerLanesAcrossTrials = true;
                        zigItems.push_back({c, "EXP_B_ZIG_PROBE", "spc=" + fmtVal(sp) + "px_vtx=" + fmtVal(iv) + "ms", "zigzag_spacing_px", sp});
                    }
                }
            }
            // Full Exp C Nyquist frequency sweep
            for (double viv : {6.0, 10.0, 14.0, 18.0, 25.0, 35.0, 50.0, 70.0}) {
                for (int r = 0; r < baseReps; ++r) {
                    ExperimentConfig c = cfg;
                    c.experiment = ExperimentId::C_ZigzagSweep;
                    c.zigzagShape = ZigzagWaveShape::Triangular;
                    c.zigzagSpacingPx = 15.0;
                    c.zigzagAmplitudePx = 32.0;
                    c.zigzagCycles = 4;
                    c.zigzagVertexIntervalMs = viv;
                    c.eventIntervalMs = 3.0;
                    c.reverseDirection = (r % 2 == 1);
                    c.staggerLanesAcrossTrials = true;
                    zigItems.push_back({c, "EXP_C_ZIGZAG", "vtx_iv=" + fmtVal(viv) + "ms", "zigzag_vertex_interval_ms", viv});
                }
            }
            emitGroupClass(std::move(zigItems), 3);
        }

        // 3. Exp D Endpoint Registration (forward + reverse balanced, 5 lanes/block)
        {
            std::vector<Entry> endItems;
            const int endReps = std::max(baseReps, (cfg.repetitions == 1) ? 1 : 4);
            struct EndDef { EndpointMode m; double dwell; double land; double retrace; const char* lbl; double val; };
            const EndDef defs[] = {
                {EndpointMode::ImmediateRelease, 0.0, 0.0, 0.0, "immediate_0ms", 0.0},
                {EndpointMode::StationaryDwell, 20.0, 0.0, 0.0, "dwell_20ms", 20.0},
                {EndpointMode::StationaryDwell, 40.0, 0.0, 0.0, "dwell_40ms", 40.0},
                {EndpointMode::StationaryDwell, 80.0, 0.0, 0.0, "dwell_80ms", 80.0},
                {EndpointMode::LandingZone, 0.0, 12.0, 0.0, "landing_12px", 12.0},
                {EndpointMode::RetraceMatchedDuration, 40.0, 0.0, 4.0, "retrace_4px_matched_40ms", 4.0},
                {EndpointMode::RepeatedIdenticalCoords, 40.0, 0.0, 0.0, "repeat_coords_40ms", 1.0}
            };
            for (const auto& d : defs) {
                for (int r = 0; r < endReps; ++r) {
                    ExperimentConfig c = cfg;
                    c.experiment = ExperimentId::D_EndpointReg;
                    c.velocityPxPerSec = 450.0;
                    c.eventIntervalMs = 10.0;
                    c.endpointMode = d.m;
                    c.endpointDwellMs = d.dwell;
                    c.landingZonePx = d.land;
                    c.retraceDistPx = d.retrace;
                    c.reverseDirection = (r % 2 == 1);
                    c.staggerLanesAcrossTrials = true;
                    endItems.push_back({c, "EXP_D_ENDPOINT", d.lbl, "endpoint_mode_param", d.val});
                }
            }
            emitGroupClass(std::move(endItems), 5);
        }

        // 4. Exp E Stroke Initialization & Isolation (2 non-overlapping parallel 2-stroke pairs per block)
        {
            std::vector<Entry> transItems;
            struct TrDef { double ctrlDown; double lmbDown; double penUp; bool holdCtrl; const char* lbl; double val; };
            const TrDef defs[] = {
                {8.0, 4.0, 4.0, false, "tight_4ms_ctrl_sep", 4.0},
                {16.0, 12.0, 12.0, false, "med_12ms_ctrl_sep", 12.0},
                {35.0, 30.0, 35.0, false, "safe_35ms_ctrl_sep", 35.0},
                {8.0, 8.0, 8.0, true, "tight_8ms_ctrl_held", 8.0},
                {35.0, 35.0, 35.0, true, "safe_35ms_ctrl_held", 35.0}
            };
            for (const auto& d : defs) {
                for (int r = 0; r < baseReps; ++r) {
                    ExperimentConfig c = cfg;
                    c.experiment = ExperimentId::E_StrokeTransitions;
                    c.parallelStrokeCount = 2;
                    c.parallelStrokeSpacingPx = 18.0;
                    c.ctrlDownSettleMs = d.ctrlDown;
                    c.lmbDownSettleMs = d.lmbDown;
                    c.initialMoveDelayMs = d.lmbDown;
                    c.finalMoveToLmbUpMs = 30.0;
                    c.penUpMoveDelayMs = d.penUp;
                    c.interStrokeGapMs = d.penUp * 2.0;
                    c.holdCtrlThroughout = d.holdCtrl;
                    c.staggerLanesAcrossTrials = true;
                    transItems.push_back({c, "EXP_E_TRANSITIONS", d.lbl, "pen_up_move_delay_ms", d.val});
                }
            }
            emitGroupClass(std::move(transItems), 2);
        }

        // 5. Exp F Sustained Drawing Behavior (each gets its own clean full minimap block)
        {
            for (int seqIdx = 0; seqIdx < 2; ++seqIdx) {
                ExperimentConfig c = cfg;
                c.experiment = ExperimentId::F_SustainedDrawing;
                c.sustainedStrokeCount = (seqIdx == 0) ? 14 : 22;
                c.sustainedRestMs = (seqIdx == 0) ? 250.0 : 0.0;
                c.velocityPxPerSec = 550.0;
                c.eventIntervalMs = 8.0;
                TrialSpec t = buildTrialSpec(c, targetRect, "EXP_F_SUSTAINED", tid++, seqIdx, 0, 0, 1,
                                             nextPhase(), seqIdx == 0 ? "sustained_14_with_rest" : "sustained_22_continuous",
                                             "sustained_stroke_count", static_cast<double>(c.sustainedStrokeCount));
                t.clearGroupId = clearGrp++;
                t.captureScreenshot = true;
                trials.push_back(std::move(t));
            }
        }

        for (size_t i = 0; i < trials.size(); ++i) {
            trials[i].batchOrderIndex = static_cast<int>(i);
        }
        return trials;
    }

    if (cfg.experiment == ExperimentId::QuickStartMatrix || cfg.experiment == ExperimentId::FullEmpiricalMatrix) {
        const bool full = (cfg.experiment == ExperimentId::FullEmpiricalMatrix);
        const int reps = std::max(1, full ? std::max(20, cfg.repetitions) : cfg.repetitions);

        struct MatrixEntry {
            ExperimentConfig sub;
            std::string expId;
            std::string label;
            std::string sweepName;
            double sweepVal;
        };
        std::vector<MatrixEntry> entries;

        // Exp A: 3 velocities
        for (double v : full ? std::vector<double>{150, 300, 450, 600, 830, 1000} : std::vector<double>{200, 450, 830}) {
            ExperimentConfig c = cfg;
            c.experiment = ExperimentId::A_ConstantVelocity;
            c.spacingMode = ScheduleSpacingMode::VelocityAndInterval;
            c.velocityPxPerSec = v;
            c.eventIntervalMs = 10.0;
            entries.push_back({c, "EXP_A_VEL", "v=" + fmtVal(v) + "px/s_iv=10ms", "velocity_px_s", v});
        }
        // Exp B: constant disp vs constant vel comparison
        {
            ExperimentConfig c = cfg;
            c.experiment = ExperimentId::B_TimeVsDistance;
            c.expBMode = ExpBSubMode::ConstantDisplacementVaryInterval;
            c.eventDisplacementPx = 3.0;
            for (double iv : full ? std::vector<double>{4, 8, 12, 16.67, 25, 33.33, 50} : std::vector<double>{6, 16.67, 33.33}) {
                c.eventIntervalMs = iv;
                entries.push_back({c, "EXP_B_DIST", "disp=3px_iv=" + fmtVal(iv) + "ms", "event_interval_ms", iv});
            }
        }
        // Exp C: Zigzag frequency sweep (5..70 ms vertex interval)
        for (double viv : full ? std::vector<double>{5, 8, 12, 16.67, 25, 33.33, 50, 70} : std::vector<double>{8, 16.67, 33.33, 55}) {
            ExperimentConfig c = cfg;
            c.experiment = ExperimentId::C_ZigzagSweep;
            c.zigzagVertexIntervalMs = viv;
            c.eventIntervalMs = 4.0;
            entries.push_back({c, "EXP_C_ZIGZAG", "vtx_iv=" + fmtVal(viv) + "ms", "zigzag_vertex_interval_ms", viv});
        }
        // Exp D: Endpoint modes (0 ms vs 40 ms dwell vs 4px retrace matched duration vs repeat coords)
        {
            ExperimentConfig c = cfg;
            c.experiment = ExperimentId::D_EndpointReg;
            c.velocityPxPerSec = 450.0;
            c.eventIntervalMs = 10.0;

            c.endpointMode = EndpointMode::ImmediateRelease;
            c.endpointDwellMs = 0.0;
            entries.push_back({c, "EXP_D_END", "immediate_release_0ms", "endpoint_mode", 0});

            c.endpointMode = EndpointMode::StationaryDwell;
            c.endpointDwellMs = 40.0;
            entries.push_back({c, "EXP_D_END", "stationary_dwell_40ms", "endpoint_mode", 40});

            c.endpointMode = EndpointMode::RetraceMatchedDuration;
            c.retraceDistPx = 4.0;
            c.endpointDwellMs = 40.0;
            entries.push_back({c, "EXP_D_END", "retrace_4px_matched_40ms", "endpoint_mode", 4});

            c.endpointMode = EndpointMode::RepeatedIdenticalCoords;
            c.endpointDwellMs = 40.0;
            entries.push_back({c, "EXP_D_END", "repeat_coords_40ms", "endpoint_mode", 1});
        }
        // Exp E: Parallel transition gap sweep
        for (double gap : full ? std::vector<double>{4, 12, 24, 40} : std::vector<double>{5, 16, 40}) {
            ExperimentConfig c = cfg;
            c.experiment = ExperimentId::E_StrokeTransitions;
            c.penUpMoveDelayMs = gap;
            entries.push_back({c, "EXP_E_TRANS", "pen_up_delay=" + fmtVal(gap) + "ms", "pen_up_move_delay_ms", gap});
        }

        int tid = 0;
        const int condCount = static_cast<int>(entries.size());
        for (int ci = 0; ci < condCount; ++ci) {
            for (int r = 0; r < reps; ++r) {
                trials.push_back(buildTrialSpec(entries[ci].sub, targetRect, entries[ci].expId, tid++,
                                                ci, r, (ci * reps + r) % 7, 7, nextPhase(),
                                                entries[ci].label, entries[ci].sweepName, entries[ci].sweepVal));
            }
        }
    } else {
        const std::string expId = experimentShortName(cfg.experiment);
        const int reps = std::max(1, cfg.repetitions);
        const std::vector<double> sweepVals = resolveSweepValues(cfg);
        int tid = 0;

        if (cfg.sweepParam == SweepParameter::None || sweepVals.empty()) {
            const std::string lbl = expId + "_fixed";
            for (int r = 0; r < reps; ++r) {
                trials.push_back(buildTrialSpec(cfg, targetRect, expId, tid++, 0, r, r % 7, std::min(7, reps),
                                                nextPhase(), lbl, "none", 0.0));
            }
        } else {
            const std::string swName = sweepParamName(cfg.sweepParam);
            const int nCond = static_cast<int>(sweepVals.size());
            for (int ci = 0; ci < nCond; ++ci) {
                const double val = sweepVals[ci];
                const ExperimentConfig sub = applySweepValue(cfg, cfg.sweepParam, val);
                const std::string lbl = swName + "=" + fmtVal(val);
                for (int r = 0; r < reps; ++r) {
                    trials.push_back(buildTrialSpec(sub, targetRect, expId, tid++, ci, r,
                                                    (ci * reps + r) % 7, 7, nextPhase(),
                                                    lbl, swName, val));
                }
            }
        }
    }

    if (cfg.randomizeOrder && trials.size() > 1) {
        std::shuffle(trials.begin(), trials.end(), rng);
    }
    for (size_t i = 0; i < trials.size(); ++i) {
        trials[i].batchOrderIndex = static_cast<int>(i);
    }
    return trials;
}

std::vector<TrialSpec> buildAdaptiveExpCRefinementTrials(const ExperimentConfig& baseCfg,
                                                         const md::ScreenRect& targetRect,
                                                         double lowerMs,
                                                         double upperMs,
                                                         int startTrialId,
                                                         int clearGroupId,
                                                         int reps) {
    std::vector<TrialSpec> out;
    if (!std::isfinite(lowerMs) || !std::isfinite(upperMs) || lowerMs < 1.0 || upperMs <= lowerMs || upperMs > 1000.0)
        return out;
    const double span = upperMs - lowerMs;
    const std::array<double, 3> probes{lowerMs + span * 0.25, lowerMs + span * 0.5, lowerMs + span * 0.75};
    if (baseCfg.experiment == ExperimentId::SamplingIdentification) {
        std::mt19937_64 rng(baseCfg.seed ^ 0x75acd2a906a04d6bULL);
        const int nReps = std::clamp(reps, 1, 20);
        for (int r = 0; r < nReps; ++r) {
            const double phaseMs = baseCfg.randomizePhaseOffset
                ? (r + std::generate_canonical<double, 53>(rng)) * std::max(0.0, baseCfg.maxPhaseOffsetMs) / nReps : 0.0;
            for (size_t p = 0; p < probes.size(); ++p) {
                const double ms = probes[p];
                auto c = targetedZigzag(baseCfg, ms);
                out.push_back(buildTrialSpec(c, targetRect, "SAMPLING_ZIGZAG_REFINE", 0, startTrialId + static_cast<int>(p), r, 0, 1,
                                             phaseMs, "refine_vertex_" + fmtVal(ms) + "ms", "zigzag_vertex_interval_ms", ms));
            }
        }
        if (baseCfg.randomizeOrder) std::shuffle(out.begin(), out.end(), rng);
        for (size_t i = 0; i < out.size(); ++i) {
            out[i].trialId = out[i].batchOrderIndex = startTrialId + static_cast<int>(i);
            out[i].clearGroupId = clearGroupId + static_cast<int>(i);
        }
        return out;
    }
    const int nReps = std::max(1, reps);
    int tid = startTrialId;
    int grp = clearGroupId;
    for (int r = 0; r < nReps; ++r) {
        for (size_t pi = 0; pi < probes.size(); ++pi) {
            ExperimentConfig c = baseCfg;
            c.experiment = ExperimentId::C_ZigzagSweep;
            c.zigzagShape = ZigzagWaveShape::Triangular;
            c.zigzagSpacingPx = 15.0;
            c.zigzagAmplitudePx = 32.0;
            c.zigzagCycles = 4;
            c.zigzagVertexIntervalMs = probes[pi];
            c.eventIntervalMs = 3.0;
            c.staggerLanesAcrossTrials = true;
            TrialSpec spec = buildTrialSpec(
                c, targetRect, "EXP_C_ZIGZAG_REFINE", tid++, static_cast<int>(pi), r,
                static_cast<int>(pi), 3, 2.5 * static_cast<double>(r),
                "refine_vtx=" + fmtVal(probes[pi]) + "ms", "zigzag_vertex_interval_ms", probes[pi]);
            spec.clearGroupId = grp;
            spec.captureScreenshot = true;
            out.push_back(std::move(spec));
        }
        ++grp;
    }
    return out;
}

} // namespace lab
