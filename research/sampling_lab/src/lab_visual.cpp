#include "lab_visual.hpp"

#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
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

std::vector<uint8_t> extractInkMask(const CapturedImage& afterImg,
                                    const CapturedImage* preBaseline,
                                    double medLuma,
                                    int& outInkCount) {
    const int w = afterImg.width;
    const int h = afterImg.height;
    const size_t n = static_cast<size_t>(w) * h;
    std::vector<uint8_t> mask(n, 0);
    outInkCount = 0;

    const bool hasBase = (preBaseline != nullptr &&
                          preBaseline->capturedOk &&
                          preBaseline->validContent &&
                          preBaseline->width == w &&
                          preBaseline->height == h);
    const double absThresh = std::max(165.0, std::min(228.0, medLuma + 80.0));

    for (size_t i = 0; i < n; ++i) {
        const size_t off = i * 4;
        const uint8_t b = afterImg.bgra[off + 0];
        const uint8_t g = afterImg.bgra[off + 1];
        const uint8_t r = afterImg.bgra[off + 2];
        const uint8_t maxC = std::max({b, g, r});
        const uint8_t minC = std::min({b, g, r});
        const int chroma = static_cast<int>(maxC) - static_cast<int>(minC);
        const double lum = pixelLuma(b, g, r);

        bool isInk = false;
        if (hasBase) {
            const uint8_t b0 = preBaseline->bgra[off + 0];
            const uint8_t g0 = preBaseline->bgra[off + 1];
            const uint8_t r0 = preBaseline->bgra[off + 2];
            const double lum0 = pixelLuma(b0, g0, r0);
            const int dMax = std::max({
                std::abs(static_cast<int>(b) - static_cast<int>(b0)),
                std::abs(static_cast<int>(g) - static_cast<int>(g0)),
                std::abs(static_cast<int>(r) - static_cast<int>(r0))
            });
            // Differential detector isolates newly drawn white/bright-cyan lines on terrain cleanly
            if ((lum - lum0 >= 26.0 && maxC >= 135) ||
                (dMax >= 42 && lum >= 145.0 && chroma <= 80)) {
                isInk = true;
            }
        } else {
            if (lum >= absThresh || (maxC >= 185 && chroma <= 50)) {
                isInk = true;
            }
        }
        if (isInk) {
            mask[i] = 1;
            ++outInkCount;
        }
    }
    return mask;
}

double computeMedianLuminance(const CapturedImage& img) {
    const int w = img.width;
    const int h = img.height;
    if (w <= 0 || h <= 0) return 0.0;
    std::vector<double> lumas;
    const size_t count = img.bgra.size() / 4;
    const size_t stride = std::max<size_t>(1, count / 4096);
    for (size_t i = 0; i < count; i += stride) {
        const size_t off = i * 4;
        lumas.push_back(pixelLuma(img.bgra[off + 0], img.bgra[off + 1], img.bgra[off + 2]));
    }
    if (lumas.empty()) return 0.0;
    std::nth_element(lumas.begin(), lumas.begin() + lumas.size() / 2, lumas.end());
    return lumas[lumas.size() / 2];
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

double checkCorridorContamination(const CapturedImage* preBaseline,
                                  const CapturedImage* cleanBaseline,
                                  const std::vector<SampledPt>& allCorridorPts) {
    if (!preBaseline || !preBaseline->capturedOk || allCorridorPts.empty()) return 0.0;
    const int w = preBaseline->width;
    const int h = preBaseline->height;
    if (w <= 0 || h <= 0) return 0.0;

    int dummy = 0;
    const CapturedImage* cmpRef = (cleanBaseline && cleanBaseline->capturedOk &&
                                   cleanBaseline->width == w && cleanBaseline->height == h)
        ? cleanBaseline
        : nullptr;
    const double med = computeMedianLuminance(*preBaseline);
    const auto baseMask = extractInkMask(*preBaseline, cmpRef, med, dummy);

    int dirty = 0;
    for (const auto& pt : allCorridorPts) {
        double d = 0.0;
        if (findNearestInk(baseMask, w, h, pt.x, pt.y, 3.5, d)) {
            ++dirty;
        }
    }
    return static_cast<double>(dirty) / static_cast<double>(allCorridorPts.size());
}

} // namespace

VisualTrialMetrics evaluateVisualTrial(const TrialSpec& spec,
                                       const md::ScreenRect& targetRect,
                                       const CapturedImage& afterImg,
                                       const CapturedImage* preBaselineImg,
                                       const CapturedImage* sessionCleanBaseline,
                                       double captureDelayMs,
                                       CapturedImage* outOverlayImg) {
    VisualTrialMetrics out;
    out.trialId = spec.trialId;
    out.experimentId = spec.experimentId;
    out.captureValid = afterImg.capturedOk && afterImg.validContent;
    out.captureMethod = afterImg.method;
    out.invalidReason = afterImg.invalidReason;
    out.captureDelayMs = captureDelayMs;
    out.fadeWarning = (captureDelayMs > 3000.0);

    if (outOverlayImg) *outOverlayImg = {};
    const auto compatible = [&](const CapturedImage* img) {
        return !img || (img->capturedOk && img->validContent && img->hasPixels() &&
                        img->width == afterImg.width && img->height == afterImg.height);
    };
    if (!out.captureValid || !afterImg.hasPixels() || targetRect.width() != afterImg.width || targetRect.height() != afterImg.height) {
        out.captureValid = false;
        if (out.invalidReason.empty()) out.invalidReason = "invalid_capture";
        return out;
    }
    if (!compatible(preBaselineImg) || (preBaselineImg && !compatible(sessionCleanBaseline))) {
        out.captureValid = false;
        out.invalidReason = "invalid_baseline";
        return out;
    }

    const int w = afterImg.width;
    const int h = afterImg.height;
    const double ox = static_cast<double>(targetRect.left);
    const double oy = static_cast<double>(targetRect.top);

    std::vector<SampledPt> allCorridor;
    for (const auto& st : spec.intendedStrokes) {
        std::vector<md::Vec2> relPts;
        relPts.reserve(st.size());
        for (const auto& p : st) relPts.push_back({p.x - ox, p.y - oy});
        auto dense = densifyPolyline(relPts, 1.5);
        allCorridor.insert(allCorridor.end(), dense.begin(), dense.end());
    }

    out.baselineContaminationRatio = checkCorridorContamination(preBaselineImg, sessionCleanBaseline, allCorridor);
    out.contaminationDetected = (out.baselineContaminationRatio > 0.10);

    const double medLum = computeMedianLuminance(afterImg);
    const auto inkMask = extractInkMask(afterImg, preBaselineImg, medLum, out.detectedInkPixels);

    constexpr double kMatchRadiusPx = 4.0;

    // Group intended vertices by strokeId
    std::vector<std::vector<IntendedVertex>> vtxByStroke(spec.intendedStrokes.size());
    for (const auto& v : spec.intendedVertices) {
        if (v.strokeId < 0 || static_cast<size_t>(v.strokeId) >= vtxByStroke.size()) continue;
        vtxByStroke[static_cast<size_t>(v.strokeId)].push_back(v);
    }

    // Prepare annotated overlay bitmap using GDI+ if requested
    std::unique_ptr<Gdiplus::Bitmap> visBmp;
    std::unique_ptr<Gdiplus::Graphics> visG;
    std::vector<uint8_t> visBuf;
    if (outOverlayImg != nullptr) {
        ensureGdiplusInitialized();
        visBuf = afterImg.bgra;
        visBmp = std::make_unique<Gdiplus::Bitmap>(w, h, w * 4, PixelFormat32bppARGB, visBuf.data());
        visG = std::make_unique<Gdiplus::Graphics>(visBmp.get());
        visG->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    }

    bool havePrevEnd = false;
    md::Vec2 prevEndRel{0.0, 0.0};

    double sumCompleteness = 0.0;
    double sumInitLoss = 0.0;
    double sumTermLoss = 0.0;
    double sumEndErr = 0.0;
    int validStrokeCount = 0;

    std::vector<double> allVertexRetained;
    std::vector<double> allCornerDevs;
    std::vector<double> allAmpRetentions;

    for (size_t si = 0; si < spec.intendedStrokes.size(); ++si) {
        const auto& st = spec.intendedStrokes[si];
        if (st.empty()) continue;

        std::vector<md::Vec2> relPts;
        relPts.reserve(st.size());
        for (const auto& p : st) relPts.push_back({p.x - ox, p.y - oy});
        const auto dense = densifyPolyline(relPts, 1.0);
        if (dense.empty()) continue;

        VisualStrokeMetrics sm;
        sm.strokeId = static_cast<int>(si);
        sm.intendedLengthPx = dense.back().arc;

        std::vector<uint8_t> hits(dense.size(), 0);
        int hitCnt = 0;
        for (size_t i = 0; i < dense.size(); ++i) {
            double d = 0.0;
            if (findNearestInk(inkMask, w, h, dense[i].x, dense[i].y, kMatchRadiusPx, d)) {
                hits[i] = 1;
                ++hitCnt;
            }
        }
        sm.strokeCompletenessRatio = static_cast<double>(hitCnt) / static_cast<double>(dense.size());
        sm.missingWholeStroke = (sm.strokeCompletenessRatio < 0.15);
        if (sm.missingWholeStroke) ++out.missingStrokes;

        double firstArc = sm.intendedLengthPx;
        for (size_t i = 0; i < dense.size(); ++i) {
            if (hits[i]) {
                firstArc = dense[i].arc;
                break;
            }
        }
        double lastArc = 0.0;
        for (size_t i = dense.size(); i-- > 0;) {
            if (hits[i]) {
                lastArc = dense[i].arc;
                break;
            }
        }
        sm.missingInitialPx = hitCnt > 0 ? firstArc : sm.intendedLengthPx;
        sm.missingTerminalPx = hitCnt > 0 ? std::max(0.0, sm.intendedLengthPx - lastArc) : sm.intendedLengthPx;

        double endDist = 1e9;
        findNearestInk(inkMask, w, h, relPts.back().x, relPts.back().y, kMatchRadiusPx * 4.0, endDist);
        sm.endpointErrorPx = (endDist < 1e6) ? endDist : sm.intendedLengthPx;

        // Check interior zigzag / polygon vertices
        if (si < vtxByStroke.size()) {
            int vtxTotal = 0;
            int vtxOk = 0;
            double devSum = 0.0;
            double minPeakY = 1e9, maxPeakY = -1e9;
            double obsMinY = 1e9, obsMaxY = -1e9;

            for (const auto& v : vtxByStroke[si]) {
                const bool isInteriorPeak = (v.role == "vertex_peak" || v.role == "vertex_trough");
                if (!isInteriorPeak || v.vertexIndex < 0 || static_cast<size_t>(v.vertexIndex) >= relPts.size()) continue;
                const auto& vertex = relPts[static_cast<size_t>(v.vertexIndex)];
                const double vx = vertex.x;
                const double vy = vertex.y;
                minPeakY = std::min(minPeakY, vy);
                maxPeakY = std::max(maxPeakY, vy);

                double dv = 1e9;
                const bool ok = findNearestInk(inkMask, w, h, vx, vy, kMatchRadiusPx, dv);
                ++vtxTotal;
                if (ok) ++vtxOk;
                devSum += (dv < 1e6) ? dv : kMatchRadiusPx * 3.0;

                // Measure vertical ink span near this vertex X column to assess amplitude clipping
                const int cx = std::max(0, std::min(w - 1, static_cast<int>(std::llround(vx))));
                for (int px = std::max(0, cx - 3); px <= std::min(w - 1, cx + 3); ++px) {
                    for (int py = 0; py < h; ++py) {
                        if (inkMask[static_cast<size_t>(py) * w + px]) {
                            obsMinY = std::min(obsMinY, static_cast<double>(py));
                            obsMaxY = std::max(obsMaxY, static_cast<double>(py));
                        }
                    }
                }
                if (visG) {
                    Gdiplus::SolidBrush vb(ok ? Gdiplus::Color(255, 80, 235, 110) : Gdiplus::Color(255, 255, 70, 70));
                    visG->FillEllipse(&vb, static_cast<Gdiplus::REAL>(vx - 3.0), static_cast<Gdiplus::REAL>(vy - 3.0), 6.0f, 6.0f);
                }
            }
            if (vtxTotal > 0) {
                sm.retainedVertexPct = (100.0 * static_cast<double>(vtxOk)) / static_cast<double>(vtxTotal);
                sm.cornerDeviationPx = devSum / static_cast<double>(vtxTotal);
                allVertexRetained.push_back(sm.retainedVertexPct);
                allCornerDevs.push_back(sm.cornerDeviationPx);
                const double intendedSpanY = maxPeakY - minPeakY;
                if (intendedSpanY > 4.0 && obsMaxY >= obsMinY) {
                    sm.amplitudeRetentionPct = std::min(125.0, (100.0 * (obsMaxY - obsMinY)) / intendedSpanY);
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
                        if (findNearestInk(inkMask, w, h, gp.x, gp.y, 2.5, d)) {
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

        prevEndRel = relPts.back();
        havePrevEnd = true;

        sumCompleteness += sm.strokeCompletenessRatio;
        sumInitLoss += sm.missingInitialPx;
        sumTermLoss += sm.missingTerminalPx;
        sumEndErr += sm.endpointErrorPx;
        ++validStrokeCount;
        out.strokes.push_back(std::move(sm));
    }

    if (validStrokeCount > 0) {
        out.strokeCompletenessRatio = sumCompleteness / static_cast<double>(validStrokeCount);
        out.missingInitialPx = sumInitLoss / static_cast<double>(validStrokeCount);
        out.missingTerminalPx = sumTermLoss / static_cast<double>(validStrokeCount);
        out.endpointErrorPx = sumEndErr / static_cast<double>(validStrokeCount);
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
        outOverlayImg->width = w;
        outOverlayImg->height = h;
        outOverlayImg->bgra = std::move(visBuf);
        outOverlayImg->capturedOk = true;
        outOverlayImg->qpcTimestamp = afterImg.qpcTimestamp;
        outOverlayImg->captureTimeMs = afterImg.captureTimeMs;
        outOverlayImg->method = "AnnotatedOverlay";
        evaluateImageValidity(*outOverlayImg);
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
