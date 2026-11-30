#include "layout.hpp"
#include "config.hpp"
#include "font.hpp"
#include "input_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <vector>

namespace md {
namespace {

constexpr double kSpaceWidthRatio = 0.44;
constexpr double kLineGapRatio = 0.24;
constexpr double kSpacingBreakpointPx = 26.0;
constexpr double kMaxVerticalStretch = 1.45;
constexpr double kMaxSingleLineFrac = 0.44;
constexpr double kMaxScalePx = 84.0;

double charSpacingRatio(double scaleX) {
    return (scaleX < kSpacingBreakpointPx) ? 0.24 : 0.20;
}

double dist2(const Vec2& a, const Vec2& b) {
    double dx = b.x - a.x;
    double dy = b.y - a.y;
    return dx * dx + dy * dy;
}

double dist(const Vec2& a, const Vec2& b) {
    return std::hypot(b.x - a.x, b.y - a.y);
}

double measureUnits(const std::wstring& s, double spacingRatio, GlyphSet glyphSet) {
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
        const GlyphDef* g = getGlyph(ch, glyphSet);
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

double lineMaxYRatio(const std::wstring& s, GlyphSet glyphSet) {
    double maxYRatio = 1.0;
    for (wchar_t ch : s) {
        if (ch == L' ') {
            continue;
        }
        const GlyphDef* g = getGlyph(ch, glyphSet);
        if (!g) {
            continue;
        }
        for (const auto& stroke : g->strokes) {
            for (const auto& pt : stroke) {
                maxYRatio = std::max(maxYRatio, pt.y);
            }
        }
    }
    return maxYRatio;
}

double lineMaxRightOverhangUnits(const std::wstring& s, double spacingRatio, GlyphSet glyphSet) {
    double cursor = 0.0;
    double maxRight = 0.0;
    bool prevGlyph = false;
    for (wchar_t ch : s) {
        if (ch == L' ') {
            if (prevGlyph) {
                cursor += spacingRatio;
            }
            cursor += kSpaceWidthRatio;
            prevGlyph = false;
            continue;
        }
        const GlyphDef* g = getGlyph(ch, glyphSet);
        if (!g) {
            continue;
        }
        if (prevGlyph) {
            cursor += spacingRatio;
        }
        for (const auto& stroke : g->strokes) {
            for (const auto& pt : stroke) {
                maxRight = std::max(maxRight, cursor + pt.x);
            }
        }
        cursor += g->width;
        maxRight = std::max(maxRight, cursor);
        prevGlyph = true;
    }
    return std::max(0.0, maxRight - cursor);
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
                                     double spacingRatio,
                                     GlyphSet glyphSet) {
    std::vector<std::wstring> lines;
    std::wstring current;
    double currentW = 0.0;

    for (const auto& w : words) {
        double ww = measureUnits(w, spacingRatio, glyphSet);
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
// without ever splitting a word across lines.
std::vector<std::wstring> balanceLines(const std::vector<std::wstring>& words,
                                       size_t maxLines,
                                       double maxUnits,
                                       double spacingRatio,
                                       GlyphSet glyphSet) {
    const size_t n = words.size();
    if (n <= 1 || maxLines <= 1) {
        return greedyWrap(words, maxUnits, spacingRatio, glyphSet);
    }
    if (maxLines >= n) {
        return words;
    }

    std::vector<double> wordW(n);
    for (size_t i = 0; i < n; ++i) {
        wordW[i] = measureUnits(words[i], spacingRatio, glyphSet);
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
        return greedyWrap(words, maxUnits, spacingRatio, glyphSet);
    }

    std::vector<std::wstring> out;
    size_t pos = 0;
    size_t rem = bestLines;
    while (pos < n && rem > 0) {
        size_t nextPos = split[rem][pos];
        if (nextPos <= pos || nextPos > n) {
            return greedyWrap(words, maxUnits, spacingRatio, glyphSet);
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

double totalVerticalUnits(size_t lineCount) {
    if (lineCount == 0) return 0.0;
    return static_cast<double>(lineCount) + static_cast<double>(lineCount - 1) * kLineGapRatio;
}

double computeBoundedScaleY(double scaleX, size_t lineCount, double usableH) {
    const double vUnits = std::max(1.0, totalVerticalUnits(lineCount));
    double maxByBox = usableH / vUnits;
    if (lineCount == 1) {
        maxByBox = std::min(maxByBox, usableH * kMaxSingleLineFrac);
    }
    const double stretched = std::min({maxByBox, scaleX * kMaxVerticalStretch, kMaxScalePx});
    // Prefer never squishing vertically below horizontal scale unless box forces it
    return std::max(4.0, std::min(maxByBox, std::max(scaleX, stretched)));
}

// Binary search within a constant-spacing interval [loStep, hiStep] (in 0.5 px units)
// where spacingRatio is fixed, preserving exact monotonicity despite the 26 px breakpoint.
bool searchIntervalHalfPx(const std::vector<std::wstring>& words,
                          double maxWordWidthUnits,
                          double spacingRatio,
                          GlyphSet glyphSet,
                          double usableW,
                          double usableH,
                          int loStep,
                          int hiStep,
                          double& outScaleX,
                          size_t& outLineCount) {
    const double wordCapX = usableW / maxWordWidthUnits;
    const int cappedHi = std::min(hiStep, static_cast<int>(std::floor(wordCapX * 2.0)));
    if (cappedHi < loStep) {
        return false;
    }

    auto fitsAt = [&](double h, size_t& linesOut) -> bool {
        const double maxUnits = usableW / h;
        for (const auto& w : words) {
            if (measureUnits(w, spacingRatio, glyphSet) > maxUnits + 1e-6) {
                return false;
            }
        }
        auto wrapped = greedyWrap(words, maxUnits, spacingRatio, glyphSet);
        if (wrapped.empty()) {
            return false;
        }
        linesOut = wrapped.size();
        const double minScaleY = h; // avoid compressed squat proportions during wrapping
        return totalVerticalUnits(linesOut) * minScaleY <= usableH + 1e-6;
    };

    int l = loStep;
    int r = cappedHi;
    int bestStep = -1;
    size_t bestLines = 0;

    while (l <= r) {
        int mid = l + (r - l) / 2;
        double h = static_cast<double>(mid) * 0.5;
        size_t lines = 0;
        if (fitsAt(h, lines)) {
            bestStep = mid;
            bestLines = lines;
            l = mid + 1;
        } else {
            r = mid - 1;
        }
    }

    if (bestStep < 0) {
        return false;
    }
    outScaleX = static_cast<double>(bestStep) * 0.5;
    outLineCount = bestLines;
    return true;
}

// Deduplicates nearly identical consecutive points and truly collinear interior points
// (< 0.3 px deviation) without discarding deliberate geometric corners or bevels.
Stroke cleanSparseVertices(const Stroke& pts) {
    if (pts.size() <= 2) {
        return pts;
    }
    Stroke dedup;
    dedup.reserve(pts.size());
    dedup.push_back(pts.front());
    for (size_t i = 1; i + 1 < pts.size(); ++i) {
        if (dist2(dedup.back(), pts[i]) > 0.25) {
            dedup.push_back(pts[i]);
        }
    }
    if (dist2(dedup.back(), pts.back()) > 0.04 || dedup.size() == 1) {
        dedup.push_back(pts.back());
    }
    if (dedup.size() <= 2) {
        return dedup;
    }

    Stroke out;
    out.reserve(dedup.size());
    out.push_back(dedup.front());
    for (size_t i = 1; i + 1 < dedup.size(); ++i) {
        const Vec2& a = out.back();
        const Vec2& b = dedup[i];
        const Vec2& c = dedup[i + 1];
        const double dx = c.x - a.x;
        const double dy = c.y - a.y;
        const double lenSq = dx * dx + dy * dy;
        if (lenSq > 1e-9) {
            const double t = ((b.x - a.x) * dx + (b.y - a.y) * dy) / lenSq;
            if (t > 0.0 && t < 1.0) {
                const double px = a.x + t * dx - b.x;
                const double py = a.y + t * dy - b.y;
                if (px * px + py * py <= 0.09) {
                    continue; // truly collinear within 0.3 px
                }
            }
        }
        out.push_back(b);
    }
    out.push_back(dedup.back());
    return out;
}

bool matchesSuffixAt(const std::wstring& w, size_t pos, const wchar_t* sfx) {
    const size_t len = wcslen(sfx);
    if (pos + len > w.size()) return false;
    return w.compare(pos, len, sfx) == 0;
}

bool matchesPrefixEndingAt(const std::wstring& w, size_t pos, const wchar_t* pfx) {
    const size_t len = wcslen(pfx);
    if (pos < len) return false;
    return w.compare(pos - len, len, pfx) == 0;
}

bool isVowel(wchar_t c) {
    return c == L'A' || c == L'E' || c == L'I' || c == L'O' || c == L'U' || c == L'Y';
}

bool splitsDigraph(wchar_t left, wchar_t right) {
    return (right == L'H' && (left == L'S' || left == L'C' || left == L'T' || left == L'P' || left == L'W')) ||
           (left == L'Q' && right == L'U');
}

// Splits a single overly wide word into two balanced halves at a meaningful compound,
// affix, or syllable boundary so glyphs stay large without hardcoded char-count cutoffs.
std::pair<std::wstring, std::wstring> splitWordSmart(const std::wstring& word, GlyphSet glyphSet) {
    const size_t n = word.size();
    if (n < 6) {
        return {word, L""};
    }

    const size_t minLeft = 3;
    const size_t maxLeft = n - 3;
    double bestMaxW = 1e9;
    std::vector<double> leftW(n + 1, 0.0);
    std::vector<double> rightW(n + 1, 0.0);

    for (size_t k = minLeft; k <= maxLeft; ++k) {
        leftW[k] = measureUnits(word.substr(0, k), 0.20, glyphSet);
        rightW[k] = measureUnits(word.substr(k), 0.20, glyphSet);
        bestMaxW = std::min(bestMaxW, std::max(leftW[k], rightW[k]));
    }

    static constexpr const wchar_t* kPrefixes[] = {
        L"UNDER", L"SUPER", L"INTER", L"COUNTER", L"AFTER", L"OVER", L"TRANS", L"FORE", L"BACK", L"TEAM", L"DOWN", L"OUT", L"DIS", L"MIS", L"UN"
    };
    static constexpr const wchar_t* kSuffixes[] = {
        L"STAND", L"FIGHT", L"ABLE", L"IBLE", L"TION", L"MENT", L"NESS", L"LESS", L"WARD", L"TIME", L"PLAY", L"GAME", L"PUSH", L"FEED", L"BACK", L"ING"
    };

    size_t bestK = n / 2;
    double bestScore = -1e18;
    for (size_t k = minLeft; k <= maxLeft; ++k) {
        const double maxW = std::max(leftW[k], rightW[k]);
        if (maxW > bestMaxW * 1.15) {
            continue;
        }

        double score = -std::abs(leftW[k] - rightW[k]) * 12.0 - (maxW - bestMaxW) * 20.0;

        for (const wchar_t* pfx : kPrefixes) {
            if (matchesPrefixEndingAt(word, k, pfx)) {
                score += 40.0;
                break;
            }
        }
        for (const wchar_t* sfx : kSuffixes) {
            if (matchesSuffixAt(word, k, sfx)) {
                score += 40.0;
                break;
            }
        }

        const wchar_t cL = word[k - 1];
        const wchar_t cR = word[k];
        if (!isVowel(cL) && !isVowel(cR)) {
            score += 12.0; // break between two consonants (e.g., R|S)
        } else if (isVowel(cL) && cR != L' ') {
            score += 6.0;  // open syllable break before onset
        }
        if (splitsDigraph(cL, cR)) {
            score -= 20.0;
        }

        if (score > bestScore) {
            bestScore = score;
            bestK = k;
        }
    }

    return {word.substr(0, bestK), word.substr(bestK)};
}

// Automatically splits overly long words only when keeping them unbroken forces glyphs
// below a readable scale relative to the calibrated minimap width.
std::vector<std::wstring> expandWordsForReadability(const std::vector<std::wstring>& rawWords,
                                                      double usableW,
                                                      double usableH,
                                                      GlyphSet glyphSet) {
    const double minReadableScaleX = std::clamp(usableW * 0.145, 22.0, 29.0);
    std::vector<std::wstring> current = rawWords;

    for (int pass = 0; pass < 2; ++pass) {
        bool anySplit = false;
        std::vector<std::wstring> next;
        next.reserve(current.size() + 2);

        for (const auto& w : current) {
            const double reqUnits = measureUnits(w, 0.24, glyphSet);
            const double unsplitScaleX = (reqUnits > 0.1) ? (usableW / reqUnits) : 84.0;
            const size_t projectedLines = current.size() + 1;
            const double threshold = (pass == 0) ? minReadableScaleX : (minReadableScaleX * 0.72);
            if (w.size() >= 6 && unsplitScaleX < threshold &&
                projectedLines <= 5 && usableH / totalVerticalUnits(projectedLines) >= 24.0) {
                auto parts = splitWordSmart(w, glyphSet);
                if (!parts.second.empty()) {
                    next.push_back(std::move(parts.first));
                    next.push_back(std::move(parts.second));
                    anySplit = true;
                    continue;
                }
            }
            next.push_back(w);
        }
        current = std::move(next);
        if (!anySplit) {
            break;
        }
    }
    return current;
}

double computeTimeAwareMaxScaleY(size_t lineCount, double usableH) {
    if (lineCount <= 1) {
        return std::min(68.0, std::max(38.0, usableH * 0.36));
    }
    if (lineCount == 2) {
        return std::min(60.0, std::max(34.0, usableH * 0.32));
    }
    return std::min(54.0, std::max(26.0, usableH * 0.285));
}

struct LayoutMetrics {
    double mapW = 0.0;
    double mapH = 0.0;
    double usableW = 0.0;
    double usableH = 0.0;
    double minX = 0.0;
    double maxX = 0.0;
    double minY = 0.0;
    double maxY = 0.0;
    double centerX = 0.0;
};

struct LayoutCandidate {
    std::vector<std::wstring> lines;
    double scaleX = 0.0;
    double scaleY = 0.0;
    bool oneWordStacked = false;
    bool eliminatesWordSplit = false;
};

LayoutMetrics makeLayoutMetrics(const ScreenRect& targetRect) {
    LayoutMetrics m;
    m.mapW = static_cast<double>(targetRect.width());
    m.mapH = static_cast<double>(targetRect.height());
    const double padX = std::max(5.0, m.mapW * 0.065);
    const double padY = std::max(5.0, m.mapH * 0.065);
    m.usableW = std::max(8.0, m.mapW - 2.0 * padX);
    m.usableH = std::max(8.0, m.mapH - 2.0 * padY);
    m.minX = static_cast<double>(targetRect.left + 1);
    m.maxX = static_cast<double>(std::max(targetRect.left + 1, targetRect.right - 2));
    m.minY = static_cast<double>(targetRect.top + 1);
    m.maxY = static_cast<double>(std::max(targetRect.top + 1, targetRect.bottom - 2));
    m.centerX = targetRect.left + m.mapW * 0.5;
    return m;
}

bool sameLayoutCandidate(const LayoutCandidate& a, const LayoutCandidate& b) {
    return a.lines == b.lines &&
           std::abs(a.scaleX - b.scaleX) < 1e-6 &&
           std::abs(a.scaleY - b.scaleY) < 1e-6;
}

bool hasDenseLayoutGlyphs(const std::vector<std::wstring>& words) {
    for (const auto& w : words) {
        for (wchar_t ch : w) {
            if (ch == L'B' || ch == L'D' || ch == L'S' || ch == L'5' || ch == L'9') {
                return true;
            }
        }
    }
    return false;
}

LayoutCandidate solveLayoutCandidate(const std::vector<std::wstring>& words,
                                     const LayoutMetrics& m,
                                     GlyphSet glyphSet,
                                     bool allowOneWordPerLine) {
    double maxWordLow = 0.24;
    double maxWordHigh = 0.24;
    for (const auto& w : words) {
        maxWordLow = std::max(maxWordLow, measureUnits(w, 0.24, glyphSet));
        maxWordHigh = std::max(maxWordHigh, measureUnits(w, 0.20, glyphSet));
    }

    const double hCapFromBox = std::min(m.usableH * kMaxSingleLineFrac, kMaxScalePx);
    const int breakStep = static_cast<int>(std::floor(kSpacingBreakpointPx * 2.0)); // 52
    const int maxBoxStep = std::max(8, static_cast<int>(std::floor(hCapFromBox * 2.0)));

    double chosenScaleX = 0.0;
    size_t packedLineCount = 0;

    // Search high-scale regime (>= 26 px, spacing 0.20) first; if none fits, search low-scale (< 26 px, spacing 0.24).
    if (!searchIntervalHalfPx(words, maxWordHigh, 0.20, glyphSet, m.usableW, m.usableH,
                              breakStep, maxBoxStep, chosenScaleX, packedLineCount)) {
        if (!searchIntervalHalfPx(words, maxWordLow, 0.24, glyphSet, m.usableW, m.usableH,
                                  8, breakStep - 1, chosenScaleX, packedLineCount)) {
            chosenScaleX = std::max(4.0, std::min(m.usableW / maxWordLow, hCapFromBox));
            packedLineCount =
                greedyWrap(words, m.usableW / chosenScaleX, charSpacingRatio(chosenScaleX), glyphSet).size();
        }
    }

    double sp = charSpacingRatio(chosenScaleX);
    std::vector<std::wstring> chosenLines =
        balanceLines(words, std::max<size_t>(1, packedLineCount), m.usableW / chosenScaleX, sp, glyphSet);
    double chosenScaleY = computeBoundedScaleY(chosenScaleX, chosenLines.size(), m.usableH);
    bool oneWordStacked = false;

    // Prefer one word per line when practical without sacrificing substantial readable size.
    if (allowOneWordPerLine && words.size() >= 2 && words.size() <= 4 && chosenLines.size() < words.size()) {
        double oneMaxX = std::min(m.usableW / maxWordHigh, kMaxScalePx);
        double oneSp = (oneMaxX >= kSpacingBreakpointPx) ? 0.20 : 0.24;
        if (oneSp > 0.20) {
            oneMaxX = std::min(m.usableW / maxWordLow, kMaxScalePx);
        }
        const double oneVertUnits = totalVerticalUnits(words.size());
        const double maxOneByHeight = m.usableH / oneVertUnits;
        const double oneScaleX = std::floor(std::min(oneMaxX, maxOneByHeight) * 2.0) * 0.5;
        if (oneScaleX >= 4.0) {
            const double oneScaleY = computeBoundedScaleY(oneScaleX, words.size(), m.usableH);
            if (oneScaleY >= 28.0 && (oneScaleY >= 0.80 * chosenScaleY || (words.size() <= 3 && oneScaleY >= 36.0))) {
                chosenLines = words;
                chosenScaleX = oneScaleX;
                chosenScaleY = oneScaleY;
                oneWordStacked = true;
            }
        }
    }

    // Apply time-aware readable height ceilings so short phrases don't bloat ink length to 84 px.
    const double timeCapY = computeTimeAwareMaxScaleY(chosenLines.size(), m.usableH);
    if (chosenScaleY > timeCapY) {
        chosenScaleY = timeCapY;
        chosenScaleX = std::min(chosenScaleX, chosenScaleY);
    }

    return LayoutCandidate{std::move(chosenLines), chosenScaleX, chosenScaleY, oneWordStacked, false};
}

DrawingPlan assembleDrawingPlan(const LayoutCandidate& candidate,
                                const ScreenRect& targetRect,
                                const LayoutMetrics& m,
                                GlyphSet glyphSet,
                                GlyphLod glyphLod,
                                bool optimizeStrokeDirection) {
    DrawingPlan plan;
    plan.targetRect = targetRect;

    const std::vector<std::wstring>& chosenLines = candidate.lines;
    double chosenScaleX = candidate.scaleX;
    double chosenScaleY = candidate.scaleY;
    const double sp = charSpacingRatio(chosenScaleX);

    double linePitch = (1.0 + kLineGapRatio) * chosenScaleY;
    double totalBlockH =
        chosenLines.empty() ? 0.0 : (static_cast<double>(chosenLines.size() - 1) * linePitch + chosenScaleY);

    // Emit strokes strictly in natural reading order: top-to-bottom, left-to-right,
    // completing each glyph and word sequentially for consistent appearance and immediate readability.
    double startY = targetRect.top + (m.mapH - totalBlockH) * 0.5;

    // Account for descender/tail extents (e.g. refined 'Q' extending to 1.08 y) so tails remain unclipped.
    if (!chosenLines.empty()) {
        const double extraBottomUnits = std::max(0.0, lineMaxYRatio(chosenLines.back(), glyphSet) - 1.0);
        if (extraBottomUnits > 0.0) {
            const double actualBottom = startY + totalBlockH + extraBottomUnits * chosenScaleY;
            if (actualBottom > m.maxY) {
                const double shiftUp = std::min(std::max(0.0, startY - m.minY), actualBottom - m.maxY);
                startY -= shiftUp;
                if (actualBottom - shiftUp > m.maxY) {
                    const double denom = totalVerticalUnits(chosenLines.size()) + extraBottomUnits;
                    if (denom > 0.0) {
                        chosenScaleY = std::max(4.0, std::min(chosenScaleY, (m.maxY - startY) / denom));
                        linePitch = (1.0 + kLineGapRatio) * chosenScaleY;
                        totalBlockH = static_cast<double>(chosenLines.size() - 1) * linePitch + chosenScaleY;
                    }
                }
            }
        }
        startY = std::max(m.minY, startY);
    }

    plan.lines = chosenLines;
    plan.glyphWidthScalePx = chosenScaleX;
    plan.glyphHeightPx = chosenScaleY;

    std::vector<Stroke> allStrokes;
    for (size_t li = 0; li < chosenLines.size(); ++li) {
        const std::wstring& line = chosenLines[li];
        const double lineW = measureUnits(line, sp, glyphSet) * chosenScaleX;
        const double rightOverhang = lineMaxRightOverhangUnits(line, sp, glyphSet) * chosenScaleX;
        double cursorX = m.centerX - lineW * 0.5;
        if (cursorX + lineW + rightOverhang > m.maxX) {
            cursorX = std::max(m.minX, m.maxX - lineW - rightOverhang);
        }
        const double lineY = startY + static_cast<double>(li) * linePitch;
        bool prevGlyph = false;

        for (wchar_t ch : line) {
            if (ch == L' ') {
                if (prevGlyph) {
                    cursorX += sp * chosenScaleX;
                }
                cursorX += kSpaceWidthRatio * chosenScaleX;
                prevGlyph = false;
                continue;
            }
            const GlyphDef* g = getGlyph(ch, glyphSet);
            if (!g) {
                continue;
            }
            if (prevGlyph) {
                cursorX += sp * chosenScaleX;
            }

            if (glyphLod != GlyphLod::Original && (g->ch == 'B' || g->ch == 'D')) {
                const double renderedWidth = std::clamp(cursorX + g->width * chosenScaleX, m.minX, m.maxX) -
                                             std::clamp(cursorX, m.minX, m.maxX);
                const double renderedHeight = std::clamp(lineY + chosenScaleY, m.minY, m.maxY) -
                                              std::clamp(lineY, m.minY, m.maxY);
                g = &getAdaptiveGlyph(*g, renderedWidth, renderedHeight, glyphLod == GlyphLod::Forced);
            }

            for (const auto& s : g->strokes) {
                Stroke ps;
                ps.reserve(s.size());
                for (const auto& pt : s) {
                    const double px = std::clamp(cursorX + pt.x * chosenScaleX, m.minX, m.maxX);
                    const double py = std::clamp(lineY + pt.y * chosenScaleY, m.minY, m.maxY);
                    ps.push_back({px, py});
                }
                ps = cleanSparseVertices(ps);
                if (ps.size() >= 2) {
                    if (optimizeStrokeDirection && g->ch == '9' && g->strokes.size() == 1) {
                        // Reverse '9' so its bottom-to-top stem closes cleanly onto the right spine at (0.64, 0.48).
                        std::reverse(ps.begin(), ps.end());
                    }
                    allStrokes.push_back(std::move(ps));
                    plan.strokeGlyphs.push_back(g->ch);
                }
            }
            cursorX += g->width * chosenScaleX;
            prevGlyph = true;
        }
    }

    for (size_t i = 0; i < allStrokes.size(); ++i) {
        const Stroke& s = allStrokes[i];
        for (size_t j = 1; j < s.size(); ++j) {
            plan.totalInkPx += dist(s[j - 1], s[j]);
        }
        if (i > 0) {
            plan.totalTravelPx += dist(allStrokes[i - 1].back(), s.front());
        }
    }
    plan.strokes = std::move(allStrokes);
    return plan;
}

std::vector<LayoutCandidate> buildCostAwareCandidates(const LayoutCandidate& base,
                                                      const std::vector<std::wstring>& rawWords,
                                                      const std::vector<std::wstring>& words,
                                                      const LayoutMetrics& m,
                                                      GlyphSet glyphSet) {
    constexpr size_t kMaxCandidates = 5;
    std::vector<LayoutCandidate> candidates;
    candidates.reserve(kMaxCandidates);
    candidates.push_back(base);

    auto tryAdd = [&](LayoutCandidate cand) {
        if (candidates.size() >= kMaxCandidates) {
            return;
        }
        for (const auto& existing : candidates) {
            if (sameLayoutCandidate(existing, cand)) {
                return;
            }
        }
        candidates.push_back(std::move(cand));
    };

    const bool dense = hasDenseLayoutGlyphs(words);

    if (base.oneWordStacked && words.size() >= 2 && words.size() <= 4) {
        LayoutCandidate packed = solveLayoutCandidate(words, m, glyphSet, false);
        const bool readable = packed.scaleX >= 22.0 && packed.scaleY >= 30.0;
        const bool widthOk = !dense || packed.scaleX >= base.scaleX * 0.65;
        if (readable && widthOk) {
            tryAdd(std::move(packed));
        }
    }

    if (words.size() > rawWords.size()) {
        LayoutCandidate unsplit = solveLayoutCandidate(rawWords, m, glyphSet, true);
        unsplit.eliminatesWordSplit = true;
        if (unsplit.scaleX >= 24.0 && unsplit.scaleY >= 32.0) {
            tryAdd(std::move(unsplit));
        }
    }

    if (base.scaleY >= 52.0 && base.scaleX >= 34.0) {
        const double minTrimY = std::max(dense ? 46.0 : 42.0, base.scaleY * 0.72);
        const double trimTargets[] = {50.0, 46.0};
        for (double targetY : trimTargets) {
            if (targetY <= base.scaleY - 2.0 && targetY >= minTrimY) {
                LayoutCandidate trimmed = base;
                trimmed.scaleY = targetY;
                trimmed.scaleX = std::min(base.scaleX, targetY);
                if (trimmed.scaleX >= 34.0) {
                    tryAdd(std::move(trimmed));
                }
            }
        }
    }

    return candidates;
}

DrawingPlan planDrawingImpl(const std::wstring& rawText,
                        const ScreenRect& targetRect,
                        GlyphSet glyphSet,
                        GlyphLod glyphLod,
                        bool optimizeStrokeDirection,
                        const TimingConfig* costModelTiming) {
    if (!targetRect.isValid(16)) {
        DrawingPlan empty;
        empty.targetRect = targetRect;
        return empty;
    }

    const std::wstring text = normalizeInputText(rawText);
    if (text.empty()) {
        DrawingPlan empty;
        empty.targetRect = targetRect;
        return empty;
    }

    const std::vector<std::wstring> rawWords = splitWords(text);
    if (rawWords.empty()) {
        DrawingPlan empty;
        empty.targetRect = targetRect;
        return empty;
    }

    const LayoutMetrics metrics = makeLayoutMetrics(targetRect);
    const std::vector<std::wstring> words = expandWordsForReadability(rawWords, metrics.usableW, metrics.usableH, glyphSet);
    const LayoutCandidate base = solveLayoutCandidate(words, metrics, glyphSet, true);

    if (!costModelTiming) {
        return assembleDrawingPlan(base, targetRect, metrics, glyphSet, glyphLod, optimizeStrokeDirection);
    }

    const std::vector<LayoutCandidate> candidates =
        buildCostAwareCandidates(base, rawWords, words, metrics, glyphSet);

    DrawingPlan bestPlan = assembleDrawingPlan(base, targetRect, metrics, glyphSet, glyphLod, optimizeStrokeDirection);
    if (candidates.size() <= 1 || bestPlan.strokes.empty()) {
        return bestPlan;
    }

    const double baseMs = estimateExecution(bestPlan, *costModelTiming).durationMs;
    double bestMs = baseMs;
    bool bestEliminatesSplit = false;

    for (size_t i = 1; i < candidates.size(); ++i) {
        const LayoutCandidate& cand = candidates[i];
        DrawingPlan candPlan = assembleDrawingPlan(cand, targetRect, metrics, glyphSet, glyphLod, optimizeStrokeDirection);
        if (candPlan.strokes.empty()) {
            continue;
        }
        const double candMs = estimateExecution(candPlan, *costModelTiming).durationMs;
        const double savedMs = baseMs - candMs;
        const double minGainMs = cand.eliminatesWordSplit ? 45.0 : 90.0;
        if (savedMs < minGainMs) {
            continue;
        }
        const bool betterSplitPriority = cand.eliminatesWordSplit && !bestEliminatesSplit;
        const bool sameSplitPriority = cand.eliminatesWordSplit == bestEliminatesSplit;
        if (betterSplitPriority || (sameSplitPriority && candMs < bestMs)) {
            bestPlan = std::move(candPlan);
            bestMs = candMs;
            bestEliminatesSplit = cand.eliminatesWordSplit;
        }
    }

    return bestPlan;
}

} // namespace

DrawingPlan planDrawing(const std::wstring& rawText, const ScreenRect& targetRect,
                        GlyphSet glyphSet, GlyphLod glyphLod, bool optimizeStrokeDirection) {
    return planDrawingImpl(rawText, targetRect, glyphSet, glyphLod, optimizeStrokeDirection, nullptr);
}

DrawingPlan planDrawing(const std::wstring& rawText, const ScreenRect& targetRect, const TimingConfig& timing) {
    return planDrawingImpl(rawText, targetRect, timing.glyphSet, timing.glyphLod,
                           timing.strokeDirectionOptimization, timing.costAwareLayout ? &timing : nullptr);
}

} // namespace md
