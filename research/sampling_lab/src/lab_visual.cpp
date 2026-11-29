#include "lab_visual.hpp"

#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <locale>
#include <memory>
#include <sstream>

namespace lab {

namespace {

struct SampledPt {
    double x = 0.0;
    double y = 0.0;
    double arc = 0.0;
};

double pixelLuma(uint8_t b, uint8_t g, uint8_t r) {
    return 0.2126 * static_cast<double>(r) +
           0.7152 * static_cast<double>(g) +
           0.0722 * static_cast<double>(b);
}

std::vector<SampledPt> densifyPolyline(const std::vector<md::Vec2>& pts, double step = 1.0) {
    std::vector<SampledPt> out;
    if (pts.empty()) return out;
    out.push_back({pts[0].x, pts[0].y, 0.0});
    double cum = 0.0;
    for (size_t i = 1; i < pts.size(); ++i) {
        const double dx = pts[i].x - pts[i - 1].x;
        const double dy = pts[i].y - pts[i - 1].y;
        const double seg = std::hypot(dx, dy);
        if (seg <= 1e-6) continue;
        const int n = std::max(1, static_cast<int>(std::ceil(seg / step)));
        for (int k = 1; k <= n; ++k) {
            const double t = static_cast<double>(k) / static_cast<double>(n);
            out.push_back({pts[i - 1].x + dx * t, pts[i - 1].y + dy * t, cum + seg * t});
        }
        cum += seg;
    }
    return out;
}

constexpr double kMatchRadiusPx = 4.0;
constexpr double kAssignmentRadiusPx = 24.0;
constexpr double kMaxChangedFraction = 0.18;

bool usableFrame(const CapturedImage& image, const md::ScreenRect& rect) {
    return image.capturedOk && image.validContent && image.hasPixels() &&
           image.width == rect.width() && image.height == rect.height();
}

std::vector<uint8_t> extractInkMask(const CapturedImage& current, const CapturedImage& baseline,
                                    double deltaThreshold, int& inkCount, bool includeBlueInk = false) {
    const int w = current.width;
    const int h = current.height;
    std::vector<uint8_t> mask(current.bgra.size() / 4, 0);
    for (size_t i = 0; i < mask.size(); ++i) {
        const auto* p = &current.bgra[i * 4];
        const auto* b = &baseline.bgra[i * 4];
        const int db = p[0] - b[0], dg = p[1] - b[1], dr = p[2] - b[2];
        const double delta = pixelLuma(p[0], p[1], p[2]) - pixelLuma(b[0], b[1], b[2]);
        const bool blueGain = includeBlueInk && db >= deltaThreshold && dg >= 6 &&
                              p[0] - p[2] >= 45 && p[0] - p[1] >= 30;
        if (blueGain || (delta >= deltaThreshold && std::min({db, dg, dr}) >= -4 &&
            (std::min({db, dg, dr}) >= 5 || (db >= 12 && dg >= 12)))) mask[i] = 1;
    }

    std::vector<size_t> component;
    inkCount = 0;
    for (size_t i = 0; i < mask.size(); ++i) {
        if (mask[i] != 1) continue;
        component.clear();
        component.push_back(i);
        mask[i] = 2;
        int xmin = w, xmax = 0, ymin = h, ymax = 0;
        for (size_t j = 0; j < component.size(); ++j) {
            const int x = static_cast<int>(component[j] % w);
            const int y = static_cast<int>(component[j] / w);
            xmin = std::min(xmin, x); xmax = std::max(xmax, x);
            ymin = std::min(ymin, y); ymax = std::max(ymax, y);
            for (int py = std::max(0, y - 1); py <= std::min(h - 1, y + 1); ++py) {
                for (int px = std::max(0, x - 1); px <= std::min(w - 1, x + 1); ++px) {
                    const auto n = static_cast<size_t>(py) * w + px;
                    if (mask[n] == 1) { mask[n] = 2; component.push_back(n); }
                }
            }
        }
        if (component.size() < 4 || std::max(xmax - xmin, ymax - ymin) < 3) {
            for (const auto n : component) mask[n] = 0;
        } else {
            inkCount += static_cast<int>(component.size());
        }
    }
    for (auto& p : mask) p = p != 0;
    return mask;
}

std::vector<uint8_t> thinInk(std::vector<uint8_t> mask, int w, int h) {
    std::vector<size_t> remove;
    bool changed = true;
    for (int iter = 0; iter < 24 && changed; ++iter) {
        changed = false;
        for (int pass = 0; pass < 2; ++pass) {
            remove.clear();
            for (int y = 1; y < h - 1; ++y) {
                for (int x = 1; x < w - 1; ++x) {
                    const size_t i = static_cast<size_t>(y) * w + x;
                    if (!mask[i]) continue;
                    const int p[] = {mask[i-w], mask[i-w+1], mask[i+1], mask[i+w+1],
                                     mask[i+w], mask[i+w-1], mask[i-1], mask[i-w-1]};
                    int neighbors = 0, transitions = 0;
                    for (int j = 0; j < 8; ++j) {
                        neighbors += p[j];
                        transitions += !p[j] && p[(j + 1) % 8];
                    }
                    if (neighbors < 2 || neighbors > 6 || transitions != 1) continue;
                    if (pass == 0 ? (p[0] && p[2] && p[4]) || (p[2] && p[4] && p[6])
                                  : (p[0] && p[2] && p[6]) || (p[0] && p[4] && p[6])) continue;
                    remove.push_back(i);
                }
            }
            for (const auto i : remove) mask[i] = 0;
            changed |= !remove.empty();
        }
    }
    return mask;
}

bool findNearestInk(const std::vector<uint8_t>& mask,
                    int w,
                    int h,
                    double x,
                    double y,
                    double radiusPx,
                    double& outMinDist) {
    outMinDist = 1e9;
    const int rInt = std::max(1, static_cast<int>(std::ceil(radiusPx)));
    const int ix = static_cast<int>(std::llround(x));
    const int iy = static_cast<int>(std::llround(y));
    const int x0 = std::max(0, ix - rInt);
    const int x1 = std::min(w - 1, ix + rInt);
    const int y0 = std::max(0, iy - rInt);
    const int y1 = std::min(h - 1, iy + rInt);
    if (x1 < x0 || y1 < y0) return false;

    bool hit = false;
    for (int py = y0; py <= y1; ++py) {
        for (int px = x0; px <= x1; ++px) {
            if (mask[static_cast<size_t>(py) * w + px]) {
                const double d = std::hypot(static_cast<double>(px) - x, static_cast<double>(py) - y);
                if (d < outMinDist) outMinDist = d;
                if (d <= radiusPx) hit = true;
            }
        }
    }
    return hit;
}

std::vector<md::Vec2> localStroke(const md::Stroke& stroke, const md::ScreenRect& rect) {
    std::vector<md::Vec2> points;
    points.reserve(stroke.size());
    for (const auto& p : stroke) points.push_back({p.x - rect.left, p.y - rect.top});
    return points;
}

bool validGeometry(const TrialSpec& spec, const md::ScreenRect& rect) {
    return !spec.intendedStrokes.empty() && std::all_of(spec.intendedStrokes.begin(), spec.intendedStrokes.end(), [&](const auto& stroke) {
        return !stroke.empty() && std::all_of(stroke.begin(), stroke.end(), [&](const auto& p) {
            return p.x >= rect.left && p.x < rect.right && p.y >= rect.top && p.y < rect.bottom;
        });
    });
}

void paintMask(CapturedImage& image, const std::vector<uint8_t>& mask, uint8_t b, uint8_t g, uint8_t r) {
    for (size_t i = 0; i < mask.size(); ++i) {
        if (!mask[i]) continue;
        auto* pixel = &image.bgra[i * 4];
        pixel[0] = b; pixel[1] = g; pixel[2] = r; pixel[3] = 255;
    }
}

struct Projection {
    double distanceSquared = std::numeric_limits<double>::infinity();
    double arc = 0.0;
};

Projection project(const std::vector<md::Vec2>& stroke, double x, double y) {
    const auto sq = [](double a) { return a * a; };
    Projection best{sq(x - stroke.front().x) + sq(y - stroke.front().y), 0.0};
    double arc = 0.0;
    for (size_t i = 1; i < stroke.size(); ++i) {
        const auto& a = stroke[i - 1];
        const double dx = stroke[i].x - a.x, dy = stroke[i].y - a.y;
        const double len2 = dx * dx + dy * dy, len = std::sqrt(len2);
        const double f = len2 > 0 ? std::clamp(((x - a.x) * dx + (y - a.y) * dy) / len2, 0.0, 1.0) : 0.0;
        const double d = sq(x - a.x - f * dx) + sq(y - a.y - f * dy);
        if (d < best.distanceSquared) best = {d, arc + f * len};
        arc += len;
    }
    return best;
}

} // namespace

ResidualInkMetrics evaluateResidualInk(const TrialSpec& spec, const md::ScreenRect& rect,
                                       const CapturedImage& pre, const CapturedImage& reference,
                                       CapturedImage* overlay) {
    ResidualInkMetrics out;
    if (overlay) *overlay = {};
    if (!usableFrame(pre, rect) || !usableFrame(reference, rect)) {
        out.invalidReason = "invalid_baseline";
        return out;
    }
    if (!validGeometry(spec, rect)) {
        out.invalidReason = "invalid_intended_geometry";
        return out;
    }
    const auto diff = computeFrameDiff(reference, pre);
    out.changedPixelFraction = diff.changedPixelFraction;
    if (!diff.comparable || diff.changedPixelFraction > kMaxChangedFraction || diff.meanAbsRgbDiff > 12.0) {
        out.invalidReason = "unstable_baseline";
        return out;
    }
    out.evaluable = true;
    const auto mask = extractInkMask(pre, reference, 12.0, out.residualInkPixels, true);
    int seen = 0, hits = 0;
    for (const auto& stroke : spec.intendedStrokes) {
        double startArc = -1.0;
        for (const auto& p : densifyPolyline(localStroke(stroke, rect))) {
            double d = 0.0;
            ++seen;
            if (!findNearestInk(mask, pre.width, pre.height, p.x, p.y, kMatchRadiusPx, d)) {
                startArc = -1.0;
                continue;
            }
            ++hits;
            if (startArc < 0.0) startArc = p.arc;
            out.maxContaminatedRunPx = std::max(out.maxContaminatedRunPx, p.arc - startArc);
        }
    }
    out.corridorCoverageRatio = static_cast<double>(hits) / seen;
    out.contaminationDetected = out.corridorCoverageRatio > 0.08 || out.maxContaminatedRunPx >= 6.0;
    if (out.contaminationDetected) out.invalidReason = "residual_ink_in_corridor";
    if (overlay) {
        *overlay = pre;
        overlay->method = "ResidualInkOverlay";
        paintMask(*overlay, mask, 45, 75, 255);
    }
    return out;
}

VisualTrialMetrics evaluateVisualTrial(const TrialSpec& spec,
                                       const md::ScreenRect& targetRect,
                                       const CapturedImage& afterImg,
                                       const CapturedImage* preBaselineImg,
                                       const CapturedImage* sessionCleanBaseline,
                                       double captureDelayMs,
                                       CapturedImage* outOverlayImg,
                                       bool subtractResidualInk) {
    VisualTrialMetrics out;
    out.trialId = spec.trialId;
    out.experimentId = spec.experimentId;
    out.captureMethod = afterImg.method;
    out.captureDelayMs = captureDelayMs;
    out.fadeWarning = (captureDelayMs > 3000.0);

    if (outOverlayImg) *outOverlayImg = {};
    if (!usableFrame(afterImg, targetRect)) {
        out.invalidReason = afterImg.invalidReason.empty() ? "invalid_capture" : afterImg.invalidReason;
        return out;
    }
    if (!preBaselineImg || !sessionCleanBaseline) {
        out.invalidReason = "missing_baseline";
        return out;
    }
    out.residualInk = evaluateResidualInk(spec, targetRect, *preBaselineImg, *sessionCleanBaseline);
    out.baselineContaminationRatio = out.residualInk.corridorCoverageRatio;
    out.contaminationDetected = out.residualInk.contaminationDetected;
    if (!out.residualInk.evaluable || (out.contaminationDetected && !subtractResidualInk)) {
        out.invalidReason = out.residualInk.invalidReason;
        return out;
    }
    const auto frameDiff = computeFrameDiff(*preBaselineImg, afterImg);
    if (!frameDiff.comparable || frameDiff.changedPixelFraction > kMaxChangedFraction || frameDiff.meanAbsRgbDiff > 12.0) {
        out.invalidReason = "unstable_post_capture";
        return out;
    }
    if (out.fadeWarning || !std::isfinite(captureDelayMs) || captureDelayMs < 0.0) {
        out.invalidReason = out.fadeWarning ? "late_post_capture" : "invalid_capture_delay";
        return out;
    }

    const int w = afterImg.width;
    const int h = afterImg.height;
    const auto inkMask = extractInkMask(afterImg, *preBaselineImg, 24.0, out.detectedInkPixels, subtractResidualInk);
    const auto centerline = thinInk(inkMask, w, h);
    std::vector<std::vector<md::Vec2>> local;
    for (const auto& stroke : spec.intendedStrokes) local.push_back(localStroke(stroke, targetRect));
    std::vector<std::vector<size_t>> assigned(local.size());
    auto accepted = centerline;
    std::vector<uint8_t> ambiguous(centerline.size());
    int ambiguousCount = 0, assignedCount = 0;
    for (size_t i = 0; i < centerline.size(); ++i) {
        if (!centerline[i]) continue;
        ++out.centerlinePixels;
        const double x = static_cast<double>(i % w), y = static_cast<double>(i / w);
        double nearest = kAssignmentRadiusPx, second = kAssignmentRadiusPx;
        size_t best = local.size();
        for (size_t j = 0; j < local.size(); ++j) {
            const double d = std::sqrt(project(local[j], x, y).distanceSquared);
            if (d < nearest) { second = nearest; nearest = d; best = j; }
            else if (d < second) second = d;
        }
        if (best == local.size()) { accepted[i] = 0; continue; }
        if (nearest > kMatchRadiusPx && second - nearest < 1.5 && second < kAssignmentRadiusPx) {
            ++ambiguousCount;
            ambiguous[i] = 1;
            accepted[i] = 0;
            continue;
        }
        assigned[best].push_back(i);
        ++assignedCount;
    }
    if (ambiguousCount > std::max(8, assignedCount / 4)) {
        out.invalidReason = "ambiguous_stroke_assignment";
    } else if (out.centerlinePixels > std::max(8, assignedCount * 2)) {
        out.invalidReason = "ink_outside_trial_geometry";
    } else if (out.contaminationDetected) {
        const auto& points = assigned.front();
        const double expectedWidth = std::abs(local.front().back().x - local.front().front().x);
        std::vector<uint8_t> covered(static_cast<size_t>(w));
        const auto [lo, hi] = std::minmax(local.front().front().x, local.front().back().x);
        for (const auto point : points) {
            const auto x = point % w;
            if (static_cast<double>(x) >= lo - 1 && static_cast<double>(x) <= hi + 1) covered[x] = 1;
        }
        if (local.size() == 1 && expectedWidth >= 12 &&
            static_cast<double>(std::count(covered.begin(), covered.end(), 1)) >= 0.7 * expectedWidth) {
            out.contaminationDetected = false;
            out.captureValid = true;
        } else {
            out.invalidReason = "residual_ink_obscures_new_geometry";
        }
    } else {
        out.captureValid = true;
    }

    // Group intended vertices by strokeId
    std::vector<std::vector<IntendedVertex>> vtxByStroke(spec.intendedStrokes.size());
    for (const auto& v : spec.intendedVertices) {
        if (v.strokeId < 0 || static_cast<size_t>(v.strokeId) >= vtxByStroke.size()) continue;
        vtxByStroke[static_cast<size_t>(v.strokeId)].push_back(v);
    }

    // Prepare annotated overlay bitmap using GDI+ if requested
    std::unique_ptr<Gdiplus::Bitmap> visBmp;
    std::unique_ptr<Gdiplus::Graphics> visG;
    CapturedImage annotated;
    if (outOverlayImg != nullptr) {
        ensureGdiplusInitialized();
        annotated = afterImg;
        paintMask(annotated, inkMask, 120, 60, 150);
        visBmp = std::make_unique<Gdiplus::Bitmap>(w, h, w * 4, PixelFormat32bppARGB, annotated.bgra.data());
        visG = std::make_unique<Gdiplus::Graphics>(visBmp.get());
        visG->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    }

    bool havePrevEnd = false;
    md::Vec2 prevEndRel{0.0, 0.0};

    double sumCompleteness = 0.0;
    double sumInitLoss = 0.0;
    double sumTermLoss = 0.0;
    double sumEndErr = 0.0;
    int validStrokeCount = 0, endpointCount = 0;

    std::vector<double> allVertexRetained;
    std::vector<double> allCornerDevs;
    std::vector<double> allAmpRetentions;

    for (size_t si = 0; si < local.size(); ++si) {
        const auto& relPts = local[si];
        const auto dense = densifyPolyline(relPts);
        VisualStrokeMetrics sm;
        sm.strokeId = static_cast<int>(si);
        sm.intendedLengthPx = dense.back().arc;
        std::vector<uint8_t> strokeCenterline(centerline.size(), 0);
        double firstArc = sm.intendedLengthPx, lastArc = 0.0;
        double endDist = std::numeric_limits<double>::infinity();
        for (const auto i : assigned[si]) {
            strokeCenterline[i] = 1;
            const double x = static_cast<double>(i % w), y = static_cast<double>(i / w);
            const auto p = project(relPts, x, y);
            if (out.captureValid) sm.inkCenterline.push_back({x + targetRect.left, y + targetRect.top});
            const double d = std::hypot(x - relPts.back().x, y - relPts.back().y);
            if (p.distanceSquared <= kMatchRadiusPx * kMatchRadiusPx) {
                if (p.arc > lastArc) endDist = d;
                else if (p.arc == lastArc) endDist = std::min(endDist, d);
                firstArc = std::min(firstArc, p.arc);
                lastArc = std::max(lastArc, p.arc);
            }
        }
        int hits = 0;
        for (const auto& p : dense) {
            double d = 0.0;
            hits += findNearestInk(strokeCenterline, w, h, p.x, p.y, kMatchRadiusPx, d);
        }
        sm.strokeCompletenessRatio = static_cast<double>(hits) / static_cast<double>(dense.size());
        sm.missingWholeStroke = hits == 0;
        if (sm.missingWholeStroke) ++out.missingStrokes;
        sm.missingInitialPx = firstArc;
        sm.missingTerminalPx = std::max(0.0, sm.intendedLengthPx - lastArc);
        sm.endpointErrorPx = std::isfinite(endDist) ? endDist : -1.0;

        // Check interior zigzag / polygon vertices
        if (si < vtxByStroke.size()) {
            int vtxTotal = 0;
            int vtxOk = 0, devCount = 0;
            double devSum = 0.0;
            double intendedPeak = std::numeric_limits<double>::infinity();
            double intendedTrough = -intendedPeak;
            double obsPeak = intendedPeak, obsTrough = intendedTrough;

            for (const auto& v : vtxByStroke[si]) {
                const bool isInteriorPeak = (v.role == "vertex_peak" || v.role == "vertex_trough");
                if (!isInteriorPeak || v.vertexIndex < 0 || static_cast<size_t>(v.vertexIndex) >= relPts.size()) continue;
                const auto& vertex = relPts[static_cast<size_t>(v.vertexIndex)];
                const double vx = vertex.x;
                const double vy = vertex.y;
                const bool peak = v.role == "vertex_peak";
                if (peak) intendedPeak = std::min(intendedPeak, vy);
                else intendedTrough = std::max(intendedTrough, vy);
                double dv = std::numeric_limits<double>::infinity();
                for (const auto i : assigned[si]) {
                    const double x = static_cast<double>(i % w), y = static_cast<double>(i / w);
                    const double d = std::hypot(x - vx, y - vy);
                    if (d <= kAssignmentRadiusPx) dv = std::min(dv, d);
                    if (std::abs(x - vx) <= 3.0 && std::abs(y - vy) <= kAssignmentRadiusPx) {
                        if (peak) obsPeak = std::min(obsPeak, y);
                        else obsTrough = std::max(obsTrough, y);
                    }
                }
                const bool ok = dv <= kMatchRadiusPx;
                ++vtxTotal;
                if (ok) ++vtxOk;
                if (std::isfinite(dv)) { devSum += dv; ++devCount; }
                if (visG) {
                    Gdiplus::SolidBrush vb(ok ? Gdiplus::Color(255, 80, 235, 110) : Gdiplus::Color(255, 255, 70, 70));
                    visG->FillEllipse(&vb, static_cast<Gdiplus::REAL>(vx - 3.0), static_cast<Gdiplus::REAL>(vy - 3.0), 6.0f, 6.0f);
                }
            }
            if (vtxTotal > 0) {
                sm.retainedVertexPct = (100.0 * static_cast<double>(vtxOk)) / static_cast<double>(vtxTotal);
                allVertexRetained.push_back(sm.retainedVertexPct);
                if (devCount > 0) {
                    sm.cornerDeviationPx = devSum / static_cast<double>(devCount);
                    allCornerDevs.push_back(sm.cornerDeviationPx);
                }
                const double intendedSpanY = intendedTrough - intendedPeak;
                if (intendedSpanY > 4.0 && std::isfinite(obsPeak) && std::isfinite(obsTrough)) {
                    sm.amplitudeRetentionPct = 100.0 * std::max(0.0, obsTrough - obsPeak) / intendedSpanY;
                    allAmpRetentions.push_back(sm.amplitudeRetentionPct);
                }
            }
        }

        // Unintended connector check against previous stroke end
        if (havePrevEnd) {
            const double gapLen = std::hypot(relPts.front().x - prevEndRel.x, relPts.front().y - prevEndRel.y);
            if (gapLen > 12.0) {
                const auto gapDense = densifyPolyline({prevEndRel, relPts.front()}, 2.0);
                int checked = 0;
                int bridgeHits = 0;
                for (const auto& gp : gapDense) {
                    if (gp.arc > 6.0 && gp.arc < gapLen - 6.0) {
                        ++checked;
                        double d = 0.0;
                        if (findNearestInk(centerline, w, h, gp.x, gp.y, 2.5, d)) {
                            ++bridgeHits;
                        }
                    }
                }
                if (checked >= 3 && (static_cast<double>(bridgeHits) / static_cast<double>(checked)) >= 0.65) {
                    sm.unintendedConnectorAfterPrev = true;
                    ++out.unintendedConnectors;
                    if (visG) {
                        Gdiplus::Pen connPen(Gdiplus::Color(255, 255, 225, 0), 2.0f);
                        visG->DrawLine(&connPen,
                                       static_cast<Gdiplus::REAL>(prevEndRel.x), static_cast<Gdiplus::REAL>(prevEndRel.y),
                                       static_cast<Gdiplus::REAL>(relPts.front().x), static_cast<Gdiplus::REAL>(relPts.front().y));
                    }
                }
            }
        }

        if (visG && relPts.size() >= 2) {
            Gdiplus::Pen intendedPen(Gdiplus::Color(220, 0, 220, 255), 1.3f);
            std::vector<Gdiplus::PointF> gpts;
            gpts.reserve(relPts.size());
            for (const auto& p : relPts) {
                gpts.push_back({static_cast<Gdiplus::REAL>(p.x), static_cast<Gdiplus::REAL>(p.y)});
            }
            visG->DrawLines(&intendedPen, gpts.data(), static_cast<INT>(gpts.size()));
        }

        if (visG) {
            Gdiplus::SolidBrush missing(Gdiplus::Color(255, 240, 80, 70));
            for (const auto* point : {&relPts.front(), &relPts.back()}) {
                double d = 0.0;
                if (!findNearestInk(strokeCenterline, w, h, point->x, point->y, kMatchRadiusPx, d)) {
                    visG->FillEllipse(&missing, static_cast<Gdiplus::REAL>(point->x - 2.0),
                                      static_cast<Gdiplus::REAL>(point->y - 2.0), 4.0f, 4.0f);
                }
            }
        }
        prevEndRel = relPts.back();
        havePrevEnd = true;

        sumCompleteness += sm.strokeCompletenessRatio;
        sumInitLoss += sm.missingInitialPx;
        sumTermLoss += sm.missingTerminalPx;
        if (sm.endpointErrorPx >= 0.0) {
            sumEndErr += sm.endpointErrorPx;
            ++endpointCount;
        }
        ++validStrokeCount;
        out.strokes.push_back(std::move(sm));
    }

    if (validStrokeCount > 0) {
        out.strokeCompletenessRatio = sumCompleteness / static_cast<double>(validStrokeCount);
        out.missingInitialPx = sumInitLoss / static_cast<double>(validStrokeCount);
        out.missingTerminalPx = sumTermLoss / static_cast<double>(validStrokeCount);
        out.endpointErrorPx = endpointCount ? sumEndErr / static_cast<double>(endpointCount) : -1.0;
    }
    if (!allVertexRetained.empty()) {
        double s = 0.0;
        for (double v : allVertexRetained) s += v;
        out.retainedVertexPct = s / static_cast<double>(allVertexRetained.size());
    }
    if (!allCornerDevs.empty()) {
        double s = 0.0;
        for (double v : allCornerDevs) s += v;
        out.cornerDeviationPx = s / static_cast<double>(allCornerDevs.size());
    }
    if (!allAmpRetentions.empty()) {
        double s = 0.0;
        for (double v : allAmpRetentions) s += v;
        out.amplitudeRetentionPct = s / static_cast<double>(allAmpRetentions.size());
    }

    if (outOverlayImg != nullptr && visBmp) {
        visG.reset();
        visBmp.reset();
        paintMask(annotated, accepted, 70, 255, 110);
        paintMask(annotated, ambiguous, 30, 45, 255);
        annotated.method = out.captureValid ? "AnnotatedOverlay" : "ExcludedOverlay";
        *outOverlayImg = std::move(annotated);
    }

    return out;
}

std::string generateIntendedReferenceSvg(const std::vector<TrialSpec>& trials,
                                         const md::ScreenRect& targetRect,
                                         const std::string& title,
                                         int scale) {
    const int w = targetRect.width();
    const int h = targetRect.height();
    if (w <= 0 || h <= 0) return {};
    const double ox = static_cast<double>(targetRect.left);
    const double oy = static_cast<double>(targetRect.top);
    const int sc = std::max(1, scale);

    std::string escapedTitle;
    for (char ch : title) {
        switch (ch) {
            case '&': escapedTitle += "&amp;"; break;
            case '<': escapedTitle += "&lt;"; break;
            case '>': escapedTitle += "&gt;"; break;
            default: escapedTitle += ch; break;
        }
    }
    std::ostringstream ss;
    ss.imbue(std::locale::classic());
    ss << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << (int64_t(w) * sc)
       << "\" height=\"" << (int64_t(h) * sc) << "\" viewBox=\"0 0 " << w << " " << h << "\">\n"
       << "  <rect width=\"" << w << "\" height=\"" << h << "\" fill=\"#14181f\"/>\n"
       << "  <rect x=\"14\" y=\"14\" width=\"" << std::max(4, w - 28)
       << "\" height=\"" << std::max(4, h - 28)
       << "\" fill=\"none\" stroke=\"#3c6e47\" stroke-width=\"0.8\" stroke-dasharray=\"3,3\"/>\n"
       << "  <text x=\"6\" y=\"11\" fill=\"#ffd460\" font-family=\"monospace\" font-size=\"7\">"
               << escapedTitle << " (" << trials.size() << " trials) - INTENDED GEOMETRY</text>\n";

    static const char* kPalette[] = {"#50e1ff", "#ffaa44", "#88ff88", "#ff77aa", "#d099ff", "#ffee66", "#66ffd9"};
    const size_t limit = std::min<size_t>(trials.size(), 24);
    for (size_t ti = 0; ti < limit; ++ti) {
        const char* col = kPalette[ti % 7];
        const double op = (ti < 7) ? 0.92 : 0.35;
        for (const auto& st : trials[ti].intendedStrokes) {
            if (st.size() >= 2) {
                ss << "  <polyline points=\"";
                for (size_t pi = 0; pi < st.size(); ++pi) {
                    if (pi > 0) ss << " ";
                    ss << (st[pi].x - ox) << "," << (st[pi].y - oy);
                }
                ss << "\" fill=\"none\" stroke=\"" << col << "\" stroke-opacity=\"" << op
                   << "\" stroke-width=\"1.2\"/>\n";
            }
            if (!st.empty()) {
                ss << "  <circle cx=\"" << (st.front().x - ox) << "\" cy=\"" << (st.front().y - oy)
                   << "\" r=\"1.7\" fill=\"#55ee66\" fill-opacity=\"" << op << "\"/>\n";
                ss << "  <rect x=\"" << (st.back().x - ox - 1.4) << "\" y=\"" << (st.back().y - oy - 1.4)
                   << "\" width=\"2.8\" height=\"2.8\" fill=\"#ff5555\" fill-opacity=\"" << op << "\"/>\n";
            }
        }
    }
    ss << "</svg>\n";
    return ss.str();
}

CapturedImage renderIntendedReferencePng(const std::vector<TrialSpec>& trials,
                                         const md::ScreenRect& targetRect,
                                         const std::wstring& title,
                                         int scale) {
    const int sc = std::max(1, scale);
    const int64_t scaledW = int64_t(targetRect.width()) * sc;
    const int64_t scaledH = int64_t(targetRect.height()) * sc;
    if (scaledW <= 0 || scaledW > INT_MAX / 4 || scaledH <= 0 || scaledH > INT_MAX) return {};
    const int w = static_cast<int>(scaledW);
    const int h = static_cast<int>(scaledH);
    ensureGdiplusInitialized();
    const double ox = static_cast<double>(targetRect.left);
    const double oy = static_cast<double>(targetRect.top);

    CapturedImage img;
    img.width = w;
    img.height = h;
    img.bgra.resize(static_cast<size_t>(w) * h * 4, 255);

    {
        Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, img.bgra.data());
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.Clear(Gdiplus::Color(255, 20, 24, 31));

        Gdiplus::Pen safePen(Gdiplus::Color(180, 60, 110, 71), 1.0f);
        safePen.SetDashStyle(Gdiplus::DashStyleDash);
        const float ins = 14.0f * sc;
        g.DrawRectangle(&safePen, ins, ins, std::max(4.0f, static_cast<float>(w) - 2.0f * ins),
                        std::max(4.0f, static_cast<float>(h) - 2.0f * ins));

        Gdiplus::Pen linePen(Gdiplus::Color(230, 80, 225, 255), std::max(1.2f, 1.0f * sc));
        Gdiplus::SolidBrush startBr(Gdiplus::Color(255, 80, 235, 110));
        Gdiplus::SolidBrush endBr(Gdiplus::Color(255, 245, 95, 95));

        const size_t limit = std::min<size_t>(trials.size(), 21);
        for (size_t ti = 0; ti < limit; ++ti) {
            for (const auto& st : trials[ti].intendedStrokes) {
                if (st.size() >= 2) {
                    std::vector<Gdiplus::PointF> pts;
                    pts.reserve(st.size());
                    for (const auto& p : st) {
                        pts.push_back({static_cast<Gdiplus::REAL>((p.x - ox) * sc),
                                       static_cast<Gdiplus::REAL>((p.y - oy) * sc)});
                    }
                    g.DrawLines(&linePen, pts.data(), static_cast<INT>(pts.size()));
                }
                if (!st.empty()) {
                    const float sx = static_cast<float>((st.front().x - ox) * sc);
                    const float sy = static_cast<float>((st.front().y - oy) * sc);
                    const float ex = static_cast<float>((st.back().x - ox) * sc);
                    const float ey = static_cast<float>((st.back().y - oy) * sc);
                    g.FillEllipse(&startBr, sx - 3.0f, sy - 3.0f, 6.0f, 6.0f);
                    g.FillRectangle(&endBr, ex - 2.5f, ey - 2.5f, 5.0f, 5.0f);
                }
            }
        }

        Gdiplus::Font font(L"Segoe UI", 10.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush txtBr(Gdiplus::Color(255, 255, 212, 96));
        g.DrawString(title.c_str(), -1, &font, Gdiplus::PointF(6.0f, 4.0f), &txtBr);
    }

    img.capturedOk = true;
    img.method = "ReferenceRender";
    evaluateImageValidity(img);
    return img;
}

} // namespace lab
