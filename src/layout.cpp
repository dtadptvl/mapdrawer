#include "layout.hpp"
#include "font.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace md {
namespace {

constexpr double kSpaceWidthRatio = 0.42;
constexpr double kLineGapRatio = 0.24;

double charSpacingRatio(double glyphH) {
    return (glyphH < 24.0) ? 0.22 : 0.18;
}

double measureUnits(const std::wstring& s, double spacingRatio) {
    double width = 0.0;
    bool prevGlyph = false;
    for (wchar_t ch : s) {
        if (ch == L' ') {
            if (prevGlyph) {
                width += spacingRatio;
            }
            width += kSpaceWidthRatio;
            prevGlyph = false;
            continue;
        }
        const GlyphDef* g = getGlyph(ch);
        if (!g) {
            continue;
        }
        if (prevGlyph) {
            width += spacingRatio;
        }
        width += g->width;
        prevGlyph = true;
    }
    return width;
}

std::vector<std::wstring> splitWords(const std::wstring& text) {
    std::vector<std::wstring> words;
    std::wstring cur;
    for (wchar_t ch : text) {
        if (ch == L' ') {
            if (!cur.empty()) {
                words.push_back(cur);
                cur.clear();
            }
        } else {
            cur.push_back(ch);
        }
    }
    if (!cur.empty()) {
        words.push_back(cur);
    }
    return words;
}

std::vector<std::wstring> greedyWrap(const std::vector<std::wstring>& words,
                                     double maxUnits,
                                     double spacingRatio) {
    std::vector<std::wstring> lines;
    std::wstring current;
    double currentW = 0.0;

    for (const auto& w : words) {
        double ww = measureUnits(w, spacingRatio);
        if (current.empty()) {
            current = w;
            currentW = ww;
            continue;
        }
        double addedW = spacingRatio + kSpaceWidthRatio + ww;
        if (currentW + addedW <= maxUnits + 1e-6) {
            current.push_back(L' ');
            current += w;
            currentW += addedW;
        } else {
            lines.push_back(current);
            current = w;
            currentW = ww;
        }
    }
    if (!current.empty()) {
        lines.push_back(current);
    }
    return lines;
}

// Re-breaks words into at most `maxLines` lines while minimizing raggedness
// (squared unused width) so multi-line messages look balanced without changing glyph size.
std::vector<std::wstring> balanceLines(const std::vector<std::wstring>& words,
                                       size_t maxLines,
                                       double maxUnits,
                                       double spacingRatio) {
    const size_t n = words.size();
    if (n <= 1 || maxLines <= 1) {
        return greedyWrap(words, maxUnits, spacingRatio);
    }

    std::vector<double> wordW(n);
    for (size_t i = 0; i < n; ++i) {
        wordW[i] = measureUnits(words[i], spacingRatio);
    }

    const double gapW = spacingRatio + kSpaceWidthRatio;
    auto lineUnits = [&](size_t i, size_t j) -> double {
        double sum = 0.0;
        for (size_t k = i; k <= j; ++k) {
            if (k > i) {
                sum += gapW;
            }
            sum += wordW[k];
        }
        return sum;
    };

    constexpr double kInf = 1e30;
    std::vector<std::vector<double>> dp(maxLines + 1, std::vector<double>(n + 1, kInf));
    std::vector<std::vector<size_t>> split(maxLines + 1, std::vector<size_t>(n + 1, n));
    dp[0][n] = 0.0;

    for (size_t linesLeft = 1; linesLeft <= maxLines; ++linesLeft) {
        for (size_t i = 0; i < n; ++i) {
            for (size_t j = i; j < n; ++j) {
                double w = lineUnits(i, j);
                if (w > maxUnits + 1e-6) {
                    if (j == i) {
                        // Single oversized word forced onto its own line
                        double cost = dp[linesLeft - 1][j + 1];
                        if (cost < dp[linesLeft][i]) {
                            dp[linesLeft][i] = cost;
                            split[linesLeft][i] = j + 1;
                        }
                    }
                    break;
                }
                if (dp[linesLeft - 1][j + 1] >= kInf * 0.5) {
                    continue;
                }
                double slack = maxUnits - w;
                double cost = slack * slack + dp[linesLeft - 1][j + 1];
                if (cost < dp[linesLeft][i]) {
                    dp[linesLeft][i] = cost;
                    split[linesLeft][i] = j + 1;
                }
            }
        }
    }

    size_t bestLines = maxLines;
    double bestCost = dp[maxLines][0];
    for (size_t k = 1; k < maxLines; ++k) {
        if (dp[k][0] < bestCost) {
            bestCost = dp[k][0];
            bestLines = k;
        }
    }
    if (bestCost >= kInf * 0.5) {
        return greedyWrap(words, maxUnits, spacingRatio);
    }

    std::vector<std::wstring> out;
    size_t pos = 0;
    size_t rem = bestLines;
    while (pos < n && rem > 0) {
        size_t nextPos = split[rem][pos];
        if (nextPos <= pos || nextPos > n) {
            return greedyWrap(words, maxUnits, spacingRatio);
        }
        std::wstring line;
        for (size_t k = pos; k < nextPos; ++k) {
            if (k > pos) {
                line.push_back(L' ');
            }
            line += words[k];
        }
        out.push_back(line);
        pos = nextPos;
        --rem;
    }
    return out;
}

double dist2(const Vec2& a, const Vec2& b) {
    double dx = b.x - a.x;
    double dy = b.y - a.y;
    return dx * dx + dy * dy;
}

double dist(const Vec2& a, const Vec2& b) {
    return std::hypot(b.x - a.x, b.y - a.y);
}

double pointSegDistSq(const Vec2& p, const Vec2& a, const Vec2& b) {
    double dx = b.x - a.x;
    double dy = b.y - a.y;
    double lenSq = dx * dx + dy * dy;
    double t = 0.0;
    if (lenSq > 1e-12) {
        t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / lenSq;
        t = std::max(0.0, std::min(1.0, t));
    }
    double cx = a.x + t * dx;
    double cy = a.y + t * dy;
    double px = p.x - cx;
    double py = p.y - cy;
    return px * px + py * py;
}

// Douglas-Peucker simplification (adapted from vpype / vpype-js) preserving corners & endpoints.
Stroke simplifyStrokeDP(const Stroke& pts, double tolerance) {
    const size_t n = pts.size();
    if (n <= 2 || tolerance <= 0.0) {
        return pts;
    }

    const double tolSq = tolerance * tolerance;
    std::vector<uint8_t> keep(n, 0);
    keep[0] = 1;
    keep[n - 1] = 1;

    std::vector<std::pair<size_t, size_t>> stack;
    stack.emplace_back(0, n - 1);
    while (!stack.empty()) {
        auto [a, b] = stack.back();
        stack.pop_back();
        double maxDistSq = -1.0;
        size_t maxIdx = a;
        for (size_t i = a + 1; i < b; ++i) {
            double d = pointSegDistSq(pts[i], pts[a], pts[b]);
            if (d > maxDistSq) {
                maxDistSq = d;
                maxIdx = i;
            }
        }
        if (maxDistSq > tolSq && maxIdx > a && maxIdx < b) {
            keep[maxIdx] = 1;
            stack.emplace_back(a, maxIdx);
            stack.emplace_back(maxIdx, b);
        }
    }

    Stroke out;
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        if (keep[i]) {
            if (out.empty() || dist2(out.back(), pts[i]) > 0.04) {
                out.push_back(pts[i]);
            }
        }
    }
    if (out.size() == 1 && pts.size() >= 2) {
        out.push_back(pts.back());
    }
    return out;
}

void reverseStroke(Stroke& s) {
    std::reverse(s.begin(), s.end());
}

// Merges strokes whose endpoints match within `tol` (adapted from vpype's linemerge),
// cutting mouse press/release transitions without altering any visual segment.
std::vector<Stroke> mergeTouchingStrokes(std::vector<Stroke> strokes, double tol) {
    const double tolSq = tol * tol;
    std::vector<uint8_t> used(strokes.size(), 0);
    std::vector<Stroke> merged;
    merged.reserve(strokes.size());

    for (size_t seed = 0; seed < strokes.size(); ++seed) {
        if (used[seed] || strokes[seed].size() < 2) {
            continue;
        }
        used[seed] = 1;
        Stroke chain = strokes[seed];

        bool extended = true;
        while (extended) {
            extended = false;
            // Try appending to chain.back()
            for (size_t i = 0; i < strokes.size(); ++i) {
                if (used[i] || strokes[i].size() < 2) {
                    continue;
                }
                if (dist2(chain.back(), strokes[i].front()) <= tolSq) {
                    used[i] = 1;
                    chain.insert(chain.end(), strokes[i].begin() + 1, strokes[i].end());
                    extended = true;
                    break;
                }
                if (dist2(chain.back(), strokes[i].back()) <= tolSq) {
                    used[i] = 1;
                    Stroke rev = strokes[i];
                    reverseStroke(rev);
                    chain.insert(chain.end(), rev.begin() + 1, rev.end());
                    extended = true;
                    break;
                }
            }
            if (extended) {
                continue;
            }
            // Try prepending before chain.front()
            for (size_t i = 0; i < strokes.size(); ++i) {
                if (used[i] || strokes[i].size() < 2) {
                    continue;
                }
                if (dist2(strokes[i].back(), chain.front()) <= tolSq) {
                    used[i] = 1;
                    Stroke next = strokes[i];
                    next.insert(next.end(), chain.begin() + 1, chain.end());
                    chain = std::move(next);
                    extended = true;
                    break;
                }
                if (dist2(strokes[i].front(), chain.front()) <= tolSq) {
                    used[i] = 1;
                    Stroke rev = strokes[i];
                    reverseStroke(rev);
                    rev.insert(rev.end(), chain.begin() + 1, chain.end());
                    chain = std::move(rev);
                    extended = true;
                    break;
                }
            }
        }
        merged.push_back(std::move(chain));
    }
    return merged;
}

double penUpTravel(const std::vector<Stroke>& strokes) {
    double total = 0.0;
    for (size_t i = 1; i < strokes.size(); ++i) {
        total += dist(strokes[i - 1].back(), strokes[i].front());
    }
    return total;
}

// Nearest-neighbor + bounded/exhaustive 2-opt ordering (adapted from vpype & Image-Draw-Bot)
// with direction flipping to minimize total pen-up travel distance.
std::vector<Stroke> optimizeStrokeOrder(std::vector<Stroke> strokes) {
    const size_t n = strokes.size();
    if (n < 2) {
        return strokes;
    }

    std::vector<Stroke> bestRoute = strokes;
    double bestTravel = penUpTravel(bestRoute);

    // Try multiple starting strokes/orientations + nearest-neighbor greedy + 2-opt refinement.
    const size_t totalEnds = n * 2;
    const size_t maxStarts = (n <= 32) ? totalEnds : 24;
    for (size_t sIdx = 0; sIdx < maxStarts; ++sIdx) {
        const size_t cand = (maxStarts == totalEnds) ? sIdx : (sIdx * totalEnds) / maxStarts;
        const size_t startStroke = cand / 2;
        const bool startRev = (cand % 2) != 0;

        std::vector<uint8_t> used(n, 0);
        std::vector<Stroke> route;
        route.reserve(n);

        Stroke first = strokes[startStroke];
        if (startRev) {
            reverseStroke(first);
        }
        used[startStroke] = 1;
        route.push_back(std::move(first));

        while (route.size() < n) {
            const Vec2& cur = route.back().back();
            size_t bestIdx = 0;
            bool bestFlip = false;
            double bestD = std::numeric_limits<double>::infinity();
            for (size_t i = 0; i < n; ++i) {
                if (used[i]) {
                    continue;
                }
                double d0 = dist(cur, strokes[i].front());
                double d1 = dist(cur, strokes[i].back());
                if (d0 < bestD) {
                    bestD = d0;
                    bestIdx = i;
                    bestFlip = false;
                }
                if (d1 < bestD) {
                    bestD = d1;
                    bestIdx = i;
                    bestFlip = true;
                }
            }
            used[bestIdx] = 1;
            Stroke chosen = strokes[bestIdx];
            if (bestFlip) {
                reverseStroke(chosen);
            }
            route.push_back(std::move(chosen));
        }

        // Exact 2-opt refinement (for N strokes in text, N is typically < 200 -> sub-ms)
        bool improved = true;
        for (int pass = 0; pass < 200 && improved; ++pass) {
            improved = false;

            // Try moving path start: flip [0..j]
            {
                const Vec2 firstPt = route[0].front();
                double minDelta = -1e-6;
                int bestJ = -1;
                for (size_t j = 0; j + 1 < n; ++j) {
                    double d = dist(firstPt, route[j + 1].front()) -
                               dist(route[j].back(), route[j + 1].front());
                    if (d < minDelta) {
                        minDelta = d;
                        bestJ = static_cast<int>(j);
                    }
                }
                if (bestJ >= 0) {
                    std::reverse(route.begin(), route.begin() + bestJ + 1);
                    for (int k = 0; k <= bestJ; ++k) {
                        reverseStroke(route[k]);
                    }
                    improved = true;
                }
            }

            // Middle reversals [i..j]
            for (size_t i = 1; i + 1 < n; ++i) {
                const Vec2& prevPt = route[i - 1].back();
                const Vec2& oldFirst = route[i].front();
                double base = dist(prevPt, oldFirst);
                double minDelta = -1e-6;
                int bestJ = -1;
                for (size_t j = i; j + 1 < n; ++j) {
                    double d = dist(prevPt, route[j].back()) +
                               dist(oldFirst, route[j + 1].front()) -
                               dist(route[j].back(), route[j + 1].front()) -
                               base;
                    if (d < minDelta) {
                        minDelta = d;
                        bestJ = static_cast<int>(j);
                    }
                }
                if (bestJ >= 0) {
                    std::reverse(route.begin() + i, route.begin() + bestJ + 1);
                    for (size_t k = i; k <= static_cast<size_t>(bestJ); ++k) {
                        reverseStroke(route[k]);
                    }
                    improved = true;
                }
            }

            // Try moving path end: flip [j+1..n-1]
            {
                const Vec2 lastPt = route[n - 1].back();
                double minDelta = -1e-6;
                int bestJ = -1;
                for (size_t j = 0; j + 1 < n; ++j) {
                    double d = dist(route[j].back(), lastPt) -
                               dist(route[j].back(), route[j + 1].front());
                    if (d < minDelta) {
                        minDelta = d;
                        bestJ = static_cast<int>(j);
                    }
                }
                if (bestJ >= 0) {
                    std::reverse(route.begin() + bestJ + 1, route.end());
                    for (size_t k = static_cast<size_t>(bestJ) + 1; k < n; ++k) {
                        reverseStroke(route[k]);
                    }
                    improved = true;
                }
            }
        }

        double t = penUpTravel(route);
        if (t < bestTravel) {
            bestTravel = t;
            bestRoute = std::move(route);
        }
    }

    return bestRoute;
}

} // namespace

DrawingPlan planDrawing(const std::wstring& rawText, const ScreenRect& targetRect) {
    DrawingPlan plan;
    plan.targetRect = targetRect;

    if (!targetRect.isValid(16)) {
        return plan;
    }

    const std::wstring text = normalizeInputText(rawText);
    if (text.empty()) {
        return plan;
    }

    const std::vector<std::wstring> words = splitWords(text);
    if (words.empty()) {
        return plan;
    }

    const double mapW = static_cast<double>(targetRect.width());
    const double mapH = static_cast<double>(targetRect.height());
    const double padX = std::max(5.0, mapW * 0.065);
    const double padY = std::max(5.0, mapH * 0.065);
    const double usableW = std::max(8.0, mapW - 2.0 * padX);
    const double usableH = std::max(8.0, mapH - 2.0 * padY);

    // Upper bound on glyph height: single longest word must fit horizontally without splitting,
    // and single-line text shouldn't exceed ~46% of map height so glyphs stay crisp.
    double maxWordWidthUnits = 0.25;
    for (const auto& w : words) {
        maxWordWidthUnits = std::max(maxWordWidthUnits, measureUnits(w, 0.22));
    }

    const double hCapFromWords = usableW / maxWordWidthUnits;
    const double hCapFromBox = std::min(usableH * 0.46, 88.0);
    double hHi = std::floor(std::min(hCapFromWords, hCapFromBox) * 2.0) * 0.5;
    if (hHi < 4.0) {
        hHi = std::max(4.0, std::min(hCapFromWords, usableH * 0.85));
    }

    double chosenH = 0.0;
    std::vector<std::wstring> chosenLines;

    for (double h = hHi; h >= 4.0; h -= 0.5) {
        const double sp = charSpacingRatio(h);
        const double maxUnits = usableW / h;

        // Check longest word fits at this spacing too
        bool wordFits = true;
        for (const auto& w : words) {
            if (measureUnits(w, sp) > maxUnits + 1e-6) {
                wordFits = false;
                break;
            }
        }
        if (!wordFits) {
            continue;
        }

        std::vector<std::wstring> wrapped = greedyWrap(words, maxUnits, sp);
        if (wrapped.empty()) {
            continue;
        }
        const double totalH = static_cast<double>(wrapped.size()) * h +
                              static_cast<double>(wrapped.size() - 1) * (kLineGapRatio * h);
        if (totalH <= usableH + 1e-6) {
            chosenH = h;
            chosenLines = balanceLines(words, wrapped.size(), maxUnits, sp);
            break;
        }
    }

    // Extreme fallback for huge text: fit as small as needed
    if (chosenLines.empty()) {
        chosenH = 4.0;
        const double sp = charSpacingRatio(chosenH);
        chosenLines = greedyWrap(words, usableW / chosenH, sp);
    }

    plan.lines = chosenLines;
    plan.glyphHeightPx = chosenH;

    const double sp = charSpacingRatio(chosenH);
    const double linePitch = (1.0 + kLineGapRatio) * chosenH;
    const double totalBlockH =
        chosenLines.empty() ? 0.0 : (static_cast<double>(chosenLines.size() - 1) * linePitch + chosenH);

    // Emit raw pixel-space strokes centered horizontally per line and vertically overall
    const double centerX = targetRect.left + mapW * 0.5;
    const double startY = targetRect.top + (mapH - totalBlockH) * 0.5;
    const double dpEps = (chosenH < 28.0) ? 0.65 : 0.35;

    std::vector<Stroke> allStrokes;
    for (size_t li = 0; li < chosenLines.size(); ++li) {
        const std::wstring& line = chosenLines[li];
        const double lineW = measureUnits(line, sp) * chosenH;
        double cursorX = centerX - lineW * 0.5;
        const double lineY = startY + static_cast<double>(li) * linePitch;
        bool prevGlyph = false;

        std::vector<Stroke> glyphMerged;
        for (wchar_t ch : line) {
            if (ch == L' ') {
                if (prevGlyph) {
                    cursorX += sp * chosenH;
                }
                cursorX += kSpaceWidthRatio * chosenH;
                prevGlyph = false;
                continue;
            }
            const GlyphDef* g = getGlyph(ch);
            if (!g) {
                continue;
            }
            if (prevGlyph) {
                cursorX += sp * chosenH;
            }
            std::vector<Stroke> perGlyph;
            perGlyph.reserve(g->strokes.size());
            for (const auto& s : g->strokes) {
                Stroke ps;
                ps.reserve(s.size());
                for (const auto& pt : s) {
                    ps.push_back({cursorX + pt.x * chosenH, lineY + pt.y * chosenH});
                }
                ps = simplifyStrokeDP(ps, dpEps);
                if (ps.size() >= 2) {
                    perGlyph.push_back(std::move(ps));
                }
            }
            // Merge shared-endpoint strokes within each glyph first
            perGlyph = mergeTouchingStrokes(std::move(perGlyph), 0.75);
            for (auto& s : perGlyph) {
                allStrokes.push_back(std::move(s));
            }
            cursorX += g->width * chosenH;
            prevGlyph = true;
        }
    }

    // Optimize stroke ordering & direction across the layout without merging across separate letters
    allStrokes = optimizeStrokeOrder(std::move(allStrokes));

    // Strictly clamp all stroke coordinates inside the calibrated region
    const double minX = static_cast<double>(targetRect.left + 1);
    const double maxX = static_cast<double>(std::max(targetRect.left + 1, targetRect.right - 2));
    const double minY = static_cast<double>(targetRect.top + 1);
    const double maxY = static_cast<double>(std::max(targetRect.top + 1, targetRect.bottom - 2));

    for (auto& s : allStrokes) {
        for (auto& p : s) {
            p.x = std::max(minX, std::min(maxX, p.x));
            p.y = std::max(minY, std::min(maxY, p.y));
        }
        for (size_t i = 1; i < s.size(); ++i) {
            plan.totalInkPx += dist(s[i - 1], s[i]);
        }
    }
    plan.totalTravelPx = penUpTravel(allStrokes);
    plan.strokes = std::move(allStrokes);
    return plan;
}

} // namespace md
