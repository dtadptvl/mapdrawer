#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "lab_sampling.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <numeric>
#include <random>
#include <sstream>

namespace lab {
namespace {

using Point = VisualPoint;
using Path = std::vector<Point>;
using Maybe = std::optional<double>;
constexpr double inf = std::numeric_limits<double>::infinity();
constexpr std::size_t bootstrapCount = 160;
constexpr int jitterDraws = 5;
constexpr const char* interpretation = "These are geometric proxies for visible ink, not identification of a Dota, OS, network, replay, or rendering mechanism.";

enum class Model { Global, Jitter, Stroke, Time, Displacement, Travel, HybridOr, HybridAnd, Event, Coalesce };
constexpr std::array<const char*, 10> modelNames{
    "global-fixed-period", "global-jittered-period", "stroke-relative-period",
    "elapsed-time-gate", "displacement-gate", "travel-distance-gate", "time-or-distance-gate",
    "time-and-distance-gate", "all-movement-events", "trailing-event-coalescing"
};

struct Parameters {
    Model model;
    double period = 0.0;
    double distance = 0.0;
    double phase = 0.0;
    double jitter = 0.0;
};

struct Move {
    Point point;
    double at;
    double after;
};

struct Stroke {
    int id = 0;
    Move down{};
    Move up{};
    std::vector<Move> moves;
    Path observed;
    Path probes;
};

struct Trial {
    int id;
    std::string pattern;
    bool intervalContrast;
    bool contrast33;
    std::vector<Stroke> strokes;
};

std::string patternFamily(const std::string& experiment) {
    if (experiment == "SAMPLING_ZIGZAG" || experiment == "SAMPLING_TIMING" ||
        experiment == "SAMPLING_SPACING" || experiment == "SAMPLING_PHASE") return "targeted-zigzag";
    if (experiment == "SAMPLING_CONTROL" || experiment == "SAMPLING_ENDPOINT") return "targeted-straight";
    return experiment;
}

struct ScoreOptions {
    double dx = 0.0;
    double dy = 0.0;
    double renderTolerance = 0.0;
    bool trimNoise = false;
    bool postDispatch = false;
};

struct Grid {
    std::vector<Parameters> params;
    std::vector<std::vector<double>> scores;
};

struct Fitted {
    SamplingCandidate result;
    std::vector<Parameters> predictors;
};

Point operator-(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }
Point operator+(Point a, Point b) { return {a.x + b.x, a.y + b.y}; }
Point operator*(Point v, double s) { return {v.x * s, v.y * s}; }
double dot(Point a, Point b) { return a.x * b.x + a.y * b.y; }
double dist2(Point a, Point b) { return dot(a - b, a - b); }

std::uint64_t mix(std::uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

Path spatialSubset(Path points, std::size_t limit) {
    if (points.size() <= limit) return points;
    Path selected{points.front()};
    std::vector<double> nearest(points.size(), inf);
    while (selected.size() < limit) {
        for (std::size_t j = 0; j < points.size(); ++j) {
            nearest[j] = std::min(nearest[j], dist2(points[j], selected.back()));
        }
        const auto farthest = std::max_element(nearest.begin(), nearest.end());
        if (*farthest <= 0.0) break;
        selected.push_back(points[static_cast<std::size_t>(farthest - nearest.begin())]);
    }
    return selected;
}

bool drawingMove(LabEventType type) {
    return type == LabEventType::MoveDraw || type == LabEventType::MoveRepeatCoord ||
           type == LabEventType::MoveRetrace || type == LabEventType::MoveLanding;
}

std::vector<Trial> collect(const std::vector<TrialResult>& trials,
                           const std::vector<LoggedEventRow>& events,
                           const std::vector<VisualTrialMetrics>& visual,
                           SamplingAnalysis& out) {
    std::map<int, const VisualTrialMetrics*> metrics;
    std::map<int, std::vector<const LoggedEventRow*>> rows;
    for (const auto& v : visual) metrics.emplace(v.trialId, &v);
    for (const auto& e : events) rows[e.trialId].push_back(&e);
    std::vector<Trial> collected;
    for (const auto& t : trials) {
        const int id = t.spec.trialId;
        const auto exclude = [&](std::string reason) { out.exclusions.emplace_back(id, std::move(reason)); };
        if (!t.completed || t.eventsFailed != 0) { exclude("incomplete or failed input"); continue; }
        if (t.spec.experimentId == "SAMPLING_CAPTURE_VALIDATION") continue;
        if (t.spec.experimentId == "SAMPLING_ZIGZAG_REFINE") { exclude("adaptive condition selected from earlier evidence"); continue; }
        const auto evidence = metrics.find(id);
        if (evidence == metrics.end()) { exclude("no capture evidence"); continue; }
        const auto& v = *evidence->second;
        if (!v.captureValid || v.contaminationDetected || v.fadeWarning) {
            exclude(v.invalidReason.empty() ? "invalid, contaminated or faded capture" : v.invalidReason);
            continue;
        }
        std::map<int, Stroke> strokes;
        std::map<int, Point> penUp;
        for (const auto* e : rows[id]) {
            if (e->sendInputResult != 1 || e->suppressedDuplicate || e->trialAborted ||
                !std::isfinite(e->actualTimestampUs) || !std::isfinite(e->postSendTimestampUs) ||
                e->actualTimestampUs < 0.0 || e->postSendTimestampUs < e->actualTimestampUs) continue;
            const Point p{static_cast<double>(e->screenX), static_cast<double>(e->screenY)};
            const Move m{p, e->actualTimestampUs / 1000.0, e->postSendTimestampUs / 1000.0};
            if (e->eventType == LabEventType::MovePenUp) {
                penUp[e->strokeId] = p;
            } else if (e->eventType == LabEventType::LmbDown && e->lmbState && e->ctrlState && penUp.find(e->strokeId) != penUp.end()) {
                auto& s = strokes[e->strokeId];
                s.id = e->strokeId;
                s.down = {penUp.at(e->strokeId), m.at, m.after};
                s.moves = {s.down};
            } else if (const auto it = strokes.find(e->strokeId); it != strokes.end() && !it->second.moves.empty()) {
                auto& s = it->second;
                if (s.up.at > s.down.at || m.at < s.moves.back().at || m.after < s.moves.back().after) continue;
                if (drawingMove(e->eventType) && e->lmbState && e->ctrlState) s.moves.push_back(m);
                if (e->eventType == LabEventType::LmbUp) s.up = m;
            }
        }
        const bool contrast33 = std::abs(t.spec.sweepValue - 33.33) < 0.02;
        const bool intervalContrast = t.spec.experimentId == "SAMPLING_ZIGZAG" && t.spec.sweepParamName == "zigzag_vertex_interval_ms" &&
            (contrast33 || (t.spec.sweepValue >= 38.0 && t.spec.sweepValue <= 40.0) ||
             (t.spec.sweepValue >= 49.0 && t.spec.sweepValue <= 50.0));
        Trial trial{id, patternFamily(t.spec.experimentId), intervalContrast, contrast33, {}};
        for (const auto& s : v.strokes) {
            const auto it = strokes.find(s.strokeId);
            if (it == strokes.end() || it->second.moves.size() < 2 || it->second.up.at <= it->second.down.at ||
                it->second.up.at - it->second.down.at > 300000.0) continue;
            auto& matched = it->second;
            for (auto p : s.inkCenterline) {
                if (std::isfinite(p.x) && std::isfinite(p.y)) matched.observed.push_back(p);
            }
            if (matched.observed.empty() && !(s.missingWholeStroke && v.centerlinePixels == 0)) continue;
            matched.observed = spatialSubset(std::move(matched.observed), 72);
            matched.probes = spatialSubset(matched.observed, 26);
            trial.strokes.push_back(std::move(matched));
        }
        if (trial.strokes.empty()) { exclude("no comparable successful movement stroke and reliable ink centerline"); continue; }
        collected.push_back(std::move(trial));
    }
    std::sort(collected.begin(), collected.end(), [](const Trial& a, const Trial& b) { return a.id < b.id; });
    return collected;
}

void append(Path& path, Point p) {
    if (!path.empty() && dist2(path.back(), p) == 0.0) return;
    if (path.size() >= 2) {
        const Point a = path.back() - path[path.size() - 2];
        const Point b = p - path.back();
        if (a.x * b.y == a.y * b.x && dot(a, b) >= 0.0) { path.back() = p; return; }
    }
    path.push_back(p);
}

Path predict(const Stroke& s, const Parameters& k, int draw, bool post = false) {
    Path out;
    const auto time = [post](const Move& m) { return post ? m.after : m.at; };
    const double start = time(s.down), end = time(s.up);
    if (k.model == Model::Global || k.model == Model::Jitter || k.model == Model::Stroke) {
        const double phase = k.model == Model::Stroke ? start : k.phase * k.period;
        auto tick = static_cast<std::int64_t>(std::floor((start - phase) / k.period));
        std::size_t cursor = 0;
        for (;; ++tick) {
            double at = phase + static_cast<double>(tick) * k.period;
            if (k.model == Model::Jitter) {
                const auto bits = mix(static_cast<std::uint64_t>(tick) ^ mix(static_cast<std::uint64_t>(draw)));
                const double noise = static_cast<double>(bits >> 11) * (1.0 / 9007199254740992.0) * 2.0 - 1.0;
                at += noise * k.jitter * k.period;
            }
            if (at >= end) break;
            if (at < start) continue;
            while (cursor + 1 < s.moves.size() && time(s.moves[cursor + 1]) <= at) ++cursor;
            append(out, s.moves[cursor].point);
            if (cursor + 1 == s.moves.size()) break;
        }
        return out;
    }
    append(out, s.down.point);
    if (k.model == Model::Coalesce) {
        for (std::size_t first = 1; first < s.moves.size();) {
            const double flush = time(s.moves[first]) + k.period;
            if (flush >= end) break;
            std::size_t last = first;
            while (last + 1 < s.moves.size() && time(s.moves[last + 1]) < flush) ++last;
            append(out, s.moves[last].point);
            first = last + 1;
        }
        return out;
    }
    double last = start, traveled = 0.0;
    for (std::size_t i = 1; i < s.moves.size(); ++i) {
        const auto& m = s.moves[i];
        if (k.model == Model::Travel) traveled += std::sqrt(dist2(m.point, s.moves[i - 1].point));
        const bool readyTime = time(m) - last >= k.period;
        const bool readyDistance = k.model == Model::Travel ? traveled >= k.distance : dist2(m.point, out.back()) >= k.distance * k.distance;
        if (k.model == Model::Event || (k.model == Model::Time && readyTime) ||
            ((k.model == Model::Displacement || k.model == Model::Travel) && readyDistance) ||
            (k.model == Model::HybridOr && (readyTime || readyDistance)) ||
            (k.model == Model::HybridAnd && readyTime && readyDistance)) {
            append(out, m.point);
            traveled = 0.0;
            last = time(m);
        }
    }
    return out;
}

Path evenlySpaced(const Path& path, std::size_t count) {
    if (path.size() <= 1) return path;
    std::vector<double> lengths(path.size(), 0.0);
    for (std::size_t i = 1; i < path.size(); ++i) lengths[i] = lengths[i - 1] + std::sqrt(dist2(path[i], path[i - 1]));
    if (lengths.back() == 0.0) return {path.front()};
    Path out;
    out.reserve(count);
    for (std::size_t i = 0, j = 1; i < count; ++i) {
        const double d = lengths.back() * static_cast<double>(i) / static_cast<double>(count - 1);
        while (j + 1 < lengths.size() && lengths[j] < d) ++j;
        const double f = lengths[j] != lengths[j - 1] ? (d - lengths[j - 1]) / (lengths[j] - lengths[j - 1]) : 0.0;
        out.push_back(path[j - 1] + (path[j] - path[j - 1]) * f);
    }
    return out;
}

double squaredLoss(double squaredDistance, double tolerance) {
    if (tolerance == 0.0) return squaredDistance;
    const double d = std::max(0.0, std::sqrt(squaredDistance) - tolerance);
    return d * d;
}

double shapeLoss(const Stroke& s, const Path& p, const ScoreOptions& opt) {
    if (s.observed.empty()) {
        if (p.size() < 2) return 0.0;
        double span = 0.0;
        for (const auto q : p) span = std::max(span, dist2(q, p.front()));
        return squaredLoss(span, 1.25 + opt.renderTolerance);
    }
    if (p.empty()) {
        double span = 0.0;
        for (const auto q : s.probes) span = std::max(span, dist2(q, s.probes.front()));
        return std::max(64.0, span);
    }
    struct Segment { Point start, delta; double inverseLength2; };
    std::vector<Segment> segments;
    for (std::size_t i = 1; i < p.size(); ++i) {
        const Point d = p[i] - p[i - 1];
        segments.push_back({p[i - 1], d, 1.0 / dot(d, d)});
    }
    const Point offset{opt.dx, opt.dy};
    double forward = 0.0, largest = 0.0;
    for (const auto probe : s.probes) {
        const Point q = probe - offset;
        double closest = dist2(q, p.front());
        for (const auto& seg : segments) {
            const Point delta = q - seg.start;
            const double f = std::clamp(dot(delta, seg.delta) * seg.inverseLength2, 0.0, 1.0);
            closest = std::min(closest, dist2(delta, seg.delta * f));
        }
        const double loss = squaredLoss(closest, opt.renderTolerance);
        forward += loss;
        largest = std::max(largest, loss);
    }
    const bool trim = opt.trimNoise && s.probes.size() >= 10;
    const auto probes = evenlySpaced(p, 20);
    double reverse = 0.0;
    for (const auto probe : probes) {
        const Point q = probe + offset;
        double closest = inf;
        for (const auto observed : s.observed) closest = std::min(closest, dist2(q, observed));
        reverse += squaredLoss(closest, opt.renderTolerance);
    }
    return 0.5 * ((forward - (trim ? largest : 0.0)) / static_cast<double>(s.probes.size() - (trim ? 1 : 0)) +
                  reverse / static_cast<double>(probes.size()));
}

double score(const Trial& t, const Parameters& k, const ScoreOptions& opt = {}) {
    std::array<double, jitterDraws> loss{};
    const int draws = k.model == Model::Jitter ? jitterDraws : 1;
    for (int i = 0; i < draws; ++i) {
        for (const auto& s : t.strokes) {
            loss[static_cast<std::size_t>(i)] += shapeLoss(s, predict(s, k, i, opt.postDispatch), opt);
        }
        loss[static_cast<std::size_t>(i)] /= static_cast<double>(t.strokes.size());
    }
    if (draws == 1) return std::sqrt(loss[0]);
    const double min = *std::min_element(loss.begin(), loss.end());
    double probability = 0.0;
    for (double e : loss) probability += std::exp((min - e) / 2.0);
    return std::sqrt(std::max(0.0, min - 2.0 * std::log(probability / static_cast<double>(draws))));
}

std::vector<Parameters> parameterGrid(Model model, double lockedPeriod = 0.0) {
    const std::vector<double> periods{2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 14, 16, 16.667, 18, 20, 22, 24, 26, 28, 30,
        31, 32, 33, 100.0 / 3.0, 34, 35, 36, 37, 38, 39, 40, 41, 42, 44, 46, 48, 50, 53, 56, 60, 65, 70, 75, 80, 90, 100, 120, 140, 160};
    const std::vector<double> distances{0.5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 32, 40, 48, 60};
    std::vector<Parameters> result;
    if (model == Model::Event) return {{model}};
    if (model == Model::Displacement || model == Model::Travel) {
        for (const double d : distances) result.push_back({model, 0.0, d});
        return result;
    }
    if (model == Model::HybridOr || model == Model::HybridAnd) {
        for (const double t : {4.0, 8.0, 12.0, 16.667, 24.0, 32.0, 100.0 / 3.0, 38.0, 40.0, 50.0, 65.0, 90.0, 130.0, 160.0}) {
            for (const double d : {1.0, 3.0, 5.0, 8.0, 12.0, 16.0, 24.0, 32.0, 48.0, 60.0}) result.push_back({model, t, d});
        }
        return result;
    }
    for (const double p : lockedPeriod > 0.0 ? std::vector<double>{lockedPeriod} : periods) {
        if (model == Model::Global || model == Model::Jitter) {
            for (int phase = 0; phase < 8; ++phase) {
                const double fraction = static_cast<double>(phase) / 8.0;
                if (model == Model::Global) result.push_back({model, p, 0.0, fraction});
                else for (const double j : {0.10, 0.20, 0.35, 0.45}) result.push_back({model, p, 0.0, fraction, j});
            }
        } else {
            result.push_back({model, p});
        }
    }
    return result;
}

Grid scoreGrid(std::vector<Parameters> params, const std::vector<Trial>& trials) {
    Grid grid{std::move(params), {}};
    grid.scores.reserve(grid.params.size());
    for (const auto& k : grid.params) {
        std::vector<double> values;
        values.reserve(trials.size());
        for (const auto& t : trials) values.push_back(score(t, k));
        grid.scores.push_back(std::move(values));
    }
    return grid;
}

std::size_t select(const Grid& grid, const std::vector<std::size_t>& weight) {
    std::size_t best = 0;
    double bestSum = inf;
    for (std::size_t i = 0; i < grid.params.size(); ++i) {
        double sum = 0.0;
        for (std::size_t j = 0; j < weight.size(); ++j) sum += grid.scores[i][j] * static_cast<double>(weight[j]);
        if (sum < bestSum) { best = i; bestSum = sum; }
    }
    return best;
}

Maybe mean(const std::vector<Maybe>& values) {
    double sum = 0.0;
    std::size_t count = 0;
    for (auto value : values) if (value) { sum += *value; ++count; }
    return count ? Maybe{sum / static_cast<double>(count)} : std::nullopt;
}

SamplingInterval percentile(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    const double last = static_cast<double>(values.size() - 1);
    return {values[static_cast<std::size_t>(std::floor(0.025 * last))], values[static_cast<std::size_t>(std::ceil(0.975 * last))]};
}

std::optional<SamplingInterval> bootstrapMean(const std::vector<Maybe>& values) {
    std::vector<double> eligible;
    for (auto value : values) if (value) eligible.push_back(*value);
    if (eligible.size() < 4) return std::nullopt;
    std::mt19937 rng(931075);
    std::uniform_int_distribution<std::size_t> index(0, eligible.size() - 1);
    std::vector<double> draws;
    for (std::size_t b = 0; b < bootstrapCount; ++b) {
        double total = 0.0;
        for (std::size_t i = 0; i < eligible.size(); ++i) total += eligible[index(rng)];
        draws.push_back(total / static_cast<double>(eligible.size()));
    }
    return percentile(std::move(draws));
}

Fitted fit(const Grid& grid, const std::vector<Trial>& trials, std::string name, bool contrast = false,
           bool lockedPeriod = false, bool sensitivities = true) {
    const std::vector<std::size_t> all(trials.size(), 1);
    const auto paramsFor = [&](const std::vector<std::size_t>& weight) {
        const auto selected = select(grid, weight);
        auto best = grid.params[selected];
        double bestLoss = 0.0;
        for (std::size_t i = 0; i < weight.size(); ++i) bestLoss += grid.scores[selected][i] * static_cast<double>(weight[i]);
        const Parameters anchor = best;
        if (anchor.model == Model::Event || !sensitivities) return best;
        const bool global = anchor.model == Model::Global || anchor.model == Model::Jitter;
        for (const double dp : {0.0, -0.5, -0.25, 0.25, 0.5}) {
            if (dp != 0.0 && (lockedPeriod || anchor.period == 0.0 || anchor.period + dp < 2.0 || anchor.period + dp > 160.0)) continue;
            for (const double phase : {0.0, -0.03125, 0.03125}) {
                if (!global && phase != 0.0) continue;
                if (dp == 0.0 && phase == 0.0) continue;
                auto k = anchor;
                k.period += dp;
                k.phase = std::fmod(k.phase + phase + 1.0, 1.0);
                double loss = 0.0;
                for (std::size_t i = 0; i < weight.size(); ++i) {
                    if (weight[i]) loss += score(trials[i], k) * static_cast<double>(weight[i]);
                    if (loss >= bestLoss) break;
                }
                if (loss < bestLoss) { best = k; bestLoss = loss; }
            }
        }
        return best;
    };
    const auto k = paramsFor(all);
    std::vector<double> fitErrors;
    if (!sensitivities) fitErrors = grid.scores[select(grid, all)];
    else for (const auto& t : trials) fitErrors.push_back(score(t, k));
    Fitted fitted{{}, std::vector<Parameters>(sensitivities && !contrast ? trials.size() : 0, k)};
    auto& out = fitted.result;
    out.model = std::move(name);
    out.periodMs = k.period;
    out.distancePx = k.distance;
    out.phaseMs = k.period * k.phase;
    out.jitterFraction = k.jitter;
    out.fitRmsePx = std::accumulate(fitErrors.begin(), fitErrors.end(), 0.0) / static_cast<double>(trials.size());
    std::map<std::string, std::vector<std::size_t>> patterns;
    std::vector<Maybe> trialErrors(trials.size()), patternErrors(trials.size());
    for (std::size_t i = 0; i < trials.size(); ++i) patterns[trials[i].pattern].push_back(i);
    const auto holdout = [&](const std::vector<std::size_t>& test, std::vector<Maybe>& errors) {
        auto weight = all;
        for (auto i : test) weight[i] = 0;
        if (test.size() == trials.size()) return;
        if (test.empty() || (contrast && std::none_of(test.begin(), test.end(), [&](std::size_t i) { return trials[i].intervalContrast; }))) return;
        if (!sensitivities) {
            const auto& cached = grid.scores[select(grid, weight)];
            for (auto i : test) errors[i] = cached[i];
        } else {
            const auto selected = paramsFor(weight);
            for (auto i : test) if (!contrast || trials[i].intervalContrast) {
                errors[i] = score(trials[i], selected);
                if (!fitted.predictors.empty()) fitted.predictors[i] = selected;
            }
        }
    };
    if (trials.size() >= 4) {
        std::array<std::vector<std::size_t>, 5> groups;
        std::size_t foldIndex = 0;
        for (const auto& [pattern, indices] : patterns) {
            for (auto i : indices) groups[foldIndex++ % groups.size()].push_back(i);
        }
        for (const auto& group : groups) holdout(group, trialErrors);
    }
    if (patterns.size() >= 2) {
        for (const auto& [pattern, indices] : patterns) holdout(indices, patternErrors);
    }
    for (std::size_t i = 0; i < trials.size(); ++i) {
        if (!contrast || trials[i].intervalContrast) out.trials.push_back({trials[i].id, trials[i].pattern, fitErrors[i], trialErrors[i], patternErrors[i]});
    }
    out.trialHoldoutRmsePx = mean(trialErrors);
    out.patternHoldoutRmsePx = mean(patternErrors);
    if (!sensitivities) return fitted;
    out.trialHoldout95Px = bootstrapMean(trialErrors);
    out.patternHoldout95Px = bootstrapMean(patternErrors);
    if (!lockedPeriod && trials.size() >= 4 && (k.period > 0.0 || k.distance > 0.0)) {
        std::mt19937 rng(463924);
        std::uniform_int_distribution<std::size_t> index(0, trials.size() - 1);
        std::vector<double> periods, distances;
        for (std::size_t b = 0; b < bootstrapCount; ++b) {
            std::vector<std::size_t> weights(trials.size());
            for (std::size_t i = 0; i < trials.size(); ++i) ++weights[index(rng)];
            const auto estimate = grid.params[select(grid, weights)];
            periods.push_back(estimate.period);
            distances.push_back(estimate.distance);
        }
        if (k.period > 0.0) out.period95Ms = percentile(std::move(periods));
        if (k.distance > 0.0) out.distance95Px = percentile(std::move(distances));
    }
    if (contrast) {
        double sum = 0.0;
        for (const auto& t : out.trials) sum += t.fitRmsePx;
        out.fitRmsePx = sum / static_cast<double>(out.trials.size());
        return fitted;
    }
    const auto sensitive = [&](const ScoreOptions& options) {
        double sum = 0.0;
        for (const auto& t : trials) sum += score(t, k, options);
        return sum / static_cast<double>(trials.size());
    };
    SamplingInterval alignment{out.fitRmsePx, out.fitRmsePx};
    for (const Point shift : {Point{1, 0}, Point{-1, 0}, Point{0, 1}, Point{0, -1}}) {
        const double e = sensitive({shift.x, shift.y});
        alignment = {std::min(alignment.low, e), std::max(alignment.high, e)};
    }
    out.alignmentSensitivityRmsePx = alignment;
    out.renderSensitivityRmsePx = sensitive({0.0, 0.0, 1.25});
    out.noiseSensitivityRmsePx = sensitive({0.0, 0.0, 0.0, true});
    if (std::any_of(trials.begin(), trials.end(), [](const Trial& t) {
        return std::any_of(t.strokes.begin(), t.strokes.end(), [](const Stroke& s) {
            return std::any_of(s.moves.begin(), s.moves.end(), [](const Move& m) { return m.at != m.after; }) || s.up.at != s.up.after;
        });
    })) out.postDispatchSensitivityRmsePx = sensitive({0.0, 0.0, 0.0, false, true});
    return fitted;
}

void pairedDeltas(std::vector<SamplingCandidate>& fits, bool byPattern) {
    const auto error = [byPattern](const SamplingCandidate& k) { return byPattern ? k.patternHoldoutRmsePx : k.trialHoldoutRmsePx; };
    const auto best = std::min_element(fits.begin(), fits.end(), [&](const auto& a, const auto& b) {
        return error(a).value_or(inf) < error(b).value_or(inf);
    });
    if (best == fits.end() || !error(*best)) return;
    for (auto& k : fits) {
        std::vector<Maybe> deltas;
        for (std::size_t i = 0; i < k.trials.size(); ++i) {
            const auto& a = k.trials[i];
            const auto& b = best->trials[i];
            const auto x = byPattern ? a.patternHoldoutRmsePx : a.trialHoldoutRmsePx;
            const auto y = byPattern ? b.patternHoldoutRmsePx : b.trialHoldoutRmsePx;
            if (x && y) deltas.emplace_back(*x - *y);
        }
        (byPattern ? k.patternHoldoutDeltaToBest95Px : k.trialHoldoutDeltaToBest95Px) = bootstrapMean(deltas);
    }
}

}

SamplingAnalysis analyzeSampling(const std::vector<TrialResult>& trials,
                                 const std::vector<LoggedEventRow>& events,
                                 const std::vector<VisualTrialMetrics>& visual) {
    SamplingAnalysis out;
    const auto observed = collect(trials, events, visual, out);
    out.observedTrialCount = observed.size();
    out.excludedTrialCount = out.exclusions.size();
    std::map<std::string, std::size_t> patterns;
    for (const auto& t : observed) ++patterns[t.pattern];
    out.patternCount = patterns.size();
    if (std::none_of(observed.begin(), observed.end(), [](const Trial& t) {
        return std::any_of(t.strokes.begin(), t.strokes.end(), [](const Stroke& s) { return !s.observed.empty(); });
    })) {
        out.conclusion = "Insufficient visible ink geometry to distinguish models, even if clean no-ink captures were recorded.";
        return out;
    }
    std::vector<std::vector<Parameters>> predictors;
    for (std::size_t i = 0; i < modelNames.size(); ++i) {
        const auto model = static_cast<Model>(i);
        const auto grid = scoreGrid(parameterGrid(model), observed);
        auto fitted = fit(grid, observed, modelNames[i]);
        if (model == Model::Global || model == Model::Jitter || model == Model::Stroke) {
            std::map<double, Grid> slices;
            for (std::size_t n = 0; n < grid.params.size(); ++n) {
                auto& slice = slices[grid.params[n].period];
                slice.params.push_back(grid.params[n]);
                slice.scores.push_back(grid.scores[n]);
            }
            for (const auto& [period, slice] : slices) {
                const auto profile = fit(slice, observed, modelNames[i], false, true, false).result;
                out.intervalCurve.push_back({profile.model, period, profile.fitRmsePx, profile.trialHoldoutRmsePx, profile.patternHoldoutRmsePx});
            }
        }
        predictors.push_back(std::move(fitted.predictors));
        out.candidates.push_back(std::move(fitted.result));
    }
    pairedDeltas(out.candidates, false);
    pairedDeltas(out.candidates, true);
    const auto bestTrial = std::min_element(out.candidates.begin(), out.candidates.end(), [](const auto& a, const auto& b) {
        return a.trialHoldoutRmsePx.value_or(inf) < b.trialHoldoutRmsePx.value_or(inf);
    });
    const auto bestPattern = std::min_element(out.candidates.begin(), out.candidates.end(), [](const auto& a, const auto& b) {
        return a.patternHoldoutRmsePx.value_or(inf) < b.patternHoldoutRmsePx.value_or(inf);
    });
    const bool decisive = bestTrial == bestPattern && bestTrial->trialHoldoutRmsePx && bestPattern->patternHoldoutRmsePx &&
        std::all_of(out.candidates.begin(), out.candidates.end(), [&](const auto& k) {
            return &k == &*bestTrial || (k.patternHoldoutDeltaToBest95Px && k.patternHoldoutDeltaToBest95Px->low > 0.0 &&
                k.trialHoldoutDeltaToBest95Px && k.trialHoldoutDeltaToBest95Px->low > 0.0);
        });
    const auto sensitivityFavor = [&](auto metric) {
        const auto winnerLoss = metric(*bestTrial);
        return winnerLoss && std::all_of(out.candidates.begin(), out.candidates.end(), [&](const auto& k) {
            const auto loss = metric(k);
            return !loss || *winnerLoss <= *loss;
        });
    };
    const bool stable = decisive &&
        sensitivityFavor([](const SamplingCandidate& k) { return k.renderSensitivityRmsePx; }) &&
        sensitivityFavor([](const SamplingCandidate& k) { return k.noiseSensitivityRmsePx; });
    if (decisive && stable) out.conclusion = bestTrial->model + " has the lowest held-out geometric error on both splits; this is conditional on the tested models and capture assumptions.";
    else if (decisive) out.conclusion = bestTrial->model + " leads both holdouts, but the in-sample ordering is sensitive to rendering or segmentation assumptions; treat the geometric preference as tentative.";
    else if (bestTrial->trialHoldoutRmsePx && bestPattern->patternHoldoutRmsePx) {
        out.conclusion = "Inconclusive among tested proxies: best trial holdout " + bestTrial->model +
                         "; best pattern holdout " + bestPattern->model + ". Splits or paired uncertainty do not distinguish a single proxy.";
    } else out.conclusion = "Insufficient distinct trials or pattern families for both holdouts; fitted error is descriptive only.";
    const bool haveContrast = std::any_of(observed.begin(), observed.end(), [](const Trial& t) { return t.intervalContrast && t.contrast33; }) &&
        std::any_of(observed.begin(), observed.end(), [](const Trial& t) { return t.intervalContrast && !t.contrast33; });
    if (haveContrast) {
        const auto test = [&](double p, const char* name) {
            auto fitted = fit(scoreGrid(parameterGrid(Model::Global, p), observed), observed, name, true, true);
            out.periodContrast.push_back(std::move(fitted.result));
        };
        test(100.0 / 3.0, "locked-global-33.33ms");
        test(38.0, "locked-global-38ms");
        test(39.0, "locked-global-39ms");
        test(40.0, "locked-global-40ms");
        test(49.0, "locked-global-49ms");
        test(50.0, "locked-global-50ms");
        pairedDeltas(out.periodContrast, false);
        pairedDeltas(out.periodContrast, true);
    }
    for (std::size_t i = 0; i < observed.size(); ++i) {
        const auto& t = observed[i];
        SamplingPredictionOverlay overlay;
        overlay.trialId = t.id;
        overlay.split = out.patternCount > 1 ? "pattern_holdout" : observed.size() >= 4 ? "trial_holdout" : "full_fit";
        for (const auto& s : t.strokes) {
            SamplingPredictionOverlay::Stroke stroke;
            stroke.strokeId = s.id;
            stroke.observed = s.observed;
            for (const auto& m : s.moves) append(stroke.dispatched, m.point);
            for (const auto& model : predictors) stroke.predicted.push_back(predict(s, model[i], 0));
            overlay.strokes.push_back(std::move(stroke));
        }
        out.overlays.push_back(std::move(overlay));
    }
    return out;
}

namespace {

std::ostringstream textStream() {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(8);
    return out;
}

std::string jsonString(const std::string& src) {
    auto out = textStream();
    out << '"';
    for (const char c : src) {
        if (c == '"' || c == '\\') out << '\\' << c;
        else if (static_cast<unsigned char>(c) < 32) {
            out << "\\u00" << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(static_cast<unsigned char>(c)) << std::dec;
        } else out << c;
    }
    out << '"';
    return out.str();
}

void jsonValue(std::ostream& out, Maybe v) {
    if (v) out << *v;
    else out << "null";
}

void jsonInterval(std::ostream& out, const std::optional<SamplingInterval>& v) {
    if (v) out << '[' << v->low << ',' << v->high << ']';
    else out << "null";
}

void jsonCandidates(std::ostream& out, const std::vector<SamplingCandidate>& models) {
    out << '[';
    bool first = true;
    for (const auto& m : models) {
        if (!first) out << ',';
        first = false;
        out << "\n    {\"model\":" << jsonString(m.model) << ",\"trial_count\":" << m.trials.size()
            << ",\"period_ms\":"; jsonValue(out, m.periodMs > 0 ? Maybe{m.periodMs} : std::nullopt);
        out << ",\"distance_px\":"; jsonValue(out, m.distancePx > 0 ? Maybe{m.distancePx} : std::nullopt);
        out << ",\"phase_ms\":" << m.phaseMs << ",\"jitter_fraction\":" << m.jitterFraction << ",\"fit_rmse_px\":" << m.fitRmsePx;
        out << ",\"trial_holdout_rmse_px\":"; jsonValue(out, m.trialHoldoutRmsePx);
        out << ",\"pattern_holdout_rmse_px\":"; jsonValue(out, m.patternHoldoutRmsePx);
        out << ",\"trial_holdout_95_px\":"; jsonInterval(out, m.trialHoldout95Px);
        out << ",\"pattern_holdout_95_px\":"; jsonInterval(out, m.patternHoldout95Px);
        out << ",\"trial_holdout_delta_to_best_95_px\":"; jsonInterval(out, m.trialHoldoutDeltaToBest95Px);
        out << ",\"pattern_holdout_delta_to_best_95_px\":"; jsonInterval(out, m.patternHoldoutDeltaToBest95Px);
        out << ",\"coarse_period_95_ms\":"; jsonInterval(out, m.period95Ms);
        out << ",\"coarse_distance_95_px\":"; jsonInterval(out, m.distance95Px);
        out << ",\"alignment_sensitivity_rmse_px\":"; jsonInterval(out, m.alignmentSensitivityRmsePx);
        out << ",\"render_sensitivity_rmse_px\":"; jsonValue(out, m.renderSensitivityRmsePx);
        out << ",\"noise_sensitivity_rmse_px\":"; jsonValue(out, m.noiseSensitivityRmsePx);
        out << ",\"post_dispatch_sensitivity_rmse_px\":"; jsonValue(out, m.postDispatchSensitivityRmsePx);
        out << '}';
    }
    out << "\n  ]";
}

void csvNumber(std::ostream& out, Maybe value) {
    if (value) out << *value;
}

void csvInterval(std::ostream& out, const std::optional<SamplingInterval>& value) {
    if (value) out << value->low << ',' << value->high;
    else out << ',';
}

std::string csvText(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out.push_back('"');
        out.push_back(c);
    }
    return out + '"';
}

std::string markdownValue(Maybe x) {
    if (!x) return "—";
    auto out = textStream();
    out << std::fixed << std::setprecision(3) << *x;
    return out.str();
}

std::string markdownRange(const std::optional<SamplingInterval>& x) {
    if (!x) return "—";
    return '[' + markdownValue(x->low) + ", " + markdownValue(x->high) + ']';
}

void modelTable(std::ostream& out, const std::vector<SamplingCandidate>& candidates) {
    out << "| Proxy | n | Period ms | Distance px | Fit px | Trial holdout px (95%) | Pattern holdout px (95%) | Pattern delta to best (95%) |\n"
        << "|---|---:|---:|---:|---:|---:|---:|---:|\n";
    for (const auto& m : candidates) {
        out << "| " << m.model << " | " << m.trials.size() << " | " << markdownValue(m.periodMs > 0 ? Maybe{m.periodMs} : std::nullopt)
            << " | " << markdownValue(m.distancePx > 0 ? Maybe{m.distancePx} : std::nullopt) << " | " << markdownValue(m.fitRmsePx)
            << " | " << markdownValue(m.trialHoldoutRmsePx) << ' ' << markdownRange(m.trialHoldout95Px)
            << " | " << markdownValue(m.patternHoldoutRmsePx) << ' ' << markdownRange(m.patternHoldout95Px)
            << " | " << markdownRange(m.patternHoldoutDeltaToBest95Px) << " |\n";
    }
}

constexpr std::array<const char*, modelNames.size()> modelColors{
    "#65d8ff", "#aab0fc", "#ffcb62", "#ff8f7c", "#51d88a", "#99d851", "#bb8ff8", "#ed92dc", "#ca9368", "#ff6fa1"
};

std::string overlaySvg(const SamplingPredictionOverlay& trial, const std::vector<SamplingCandidate>& models) {
    auto out = textStream();
    out << std::fixed << std::setprecision(2);
    double minX = inf, minY = inf, maxX = -inf, maxY = -inf;
    const auto bounds = [&](const Path& points) {
        for (const auto p : points) {
            minX = std::min(minX, p.x); maxX = std::max(maxX, p.x);
            minY = std::min(minY, p.y); maxY = std::max(maxY, p.y);
        }
    };
    for (const auto& s : trial.strokes) {
        bounds(s.observed); bounds(s.dispatched);
        for (const auto& p : s.predicted) bounds(p);
    }
    const double w = std::max(168.0, maxX - minX + 16.0);
    const double h = maxY - minY + 26.0;
    minX -= 8.0; minY -= 8.0;
    const std::size_t items = models.size() + 1;
    const double height = h * static_cast<double>((items + 1) / 2);
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << w * 4.0 << "\" height=\"" << height * 2.0 << "\" viewBox=\"0 0 " << w * 2.0 << ' ' << height << "\">\n"
        << "<title>Trial " << trial.trialId << " geometry, " << trial.split << " predictions</title>\n"
        << "<rect width=\"100%\" height=\"100%\" fill=\"#141b24\"/>\n";
    for (std::size_t i = 0; i < items; ++i) {
        out << "<g transform=\"translate(" << static_cast<double>(i % 2) * w << ' ' << static_cast<double>(i / 2) * h << ")\">\n"
            << "<rect x=\"0.5\" y=\"0.5\" width=\"" << w - 1.0 << "\" height=\"" << h - 1.0 << "\" fill=\"none\" stroke=\"#405064\"/>\n"
            << "<text x=\"7\" y=\"12\" font-family=\"sans-serif\" font-size=\"7\" fill=\"#f1f2f6\">"
            << (i == 0 ? "Observed ink (white) / dispatched path (grey)" : models[i - 1].model)
            << (i == 2 ? " (representative jitter draw)" : "") << "</text>\n";
        for (const auto& s : trial.strokes) {
            out << "<g><title>Stroke " << s.strokeId << "</title>\n";
            for (const auto p : s.observed) out << "<circle cx=\"" << p.x - minX << "\" cy=\"" << p.y - minY + 12.0 << "\" r=\"0.48\" fill=\"#f1f2f6\"/>\n";
            const auto& path = i == 0 ? s.dispatched : s.predicted[i - 1];
            const char* color = i == 0 ? "#7a8695" : modelColors[i - 1];
            if (path.size() == 1) out << "<circle cx=\"" << path.front().x - minX << "\" cy=\"" << path.front().y - minY + 12.0 << "\" r=\"1.1\" fill=\"" << color << "\"/>\n";
            if (path.size() > 1) {
                out << "<polyline fill=\"none\" stroke=\"" << color << "\" stroke-width=\"0.8\" points=\"";
                for (const auto p : path) out << p.x - minX << ',' << p.y - minY + 12.0 << ' ';
                out << "\"/>\n";
            }
            out << "</g>\n";
        }
        out << "</g>\n";
    }
    out << "</svg>\n";
    return out.str();
}

bool writeText(const std::filesystem::path& path, const std::string& text, std::string& error) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    if (file) return true;
    error = "cannot write sampling artifact " + path.filename().string();
    return false;
}

}

std::string samplingFindingsJson(const SamplingAnalysis& analysis) {
    auto out = textStream();
    out << "{\n  \"observed_trials\":" << analysis.observedTrialCount
        << ",\n  \"excluded_trials\":" << analysis.excludedTrialCount
        << ",\n  \"observed_pattern_families\":" << analysis.patternCount
        << ",\n  \"interpretation\":" << jsonString(interpretation)
        << ",\n  \"conclusion\":" << jsonString(analysis.conclusion)
        << ",\n  \"replay_model_validation\":\"not performed by image geometry analysis\",\n  \"models\":";
    jsonCandidates(out, analysis.candidates);
    out << ",\n  \"targeted_interval_contrast\":";
    jsonCandidates(out, analysis.periodContrast);
    out << ",\n  \"curve_file\":\"SAMPLING_INTERVAL_CURVES.csv\",\n  \"trial_error_file\":\"MODEL_TRIAL_ERRORS.csv\",\n  \"predictions_file\":\"MODEL_PREDICTIONS.csv\",\n  \"exclusions\":[";
    bool first = true;
    for (const auto& [id, reason] : analysis.exclusions) {
        if (!first) out << ',';
        first = false;
        out << "\n    {\"trial_id\":" << id << ",\"reason\":" << jsonString(reason) << '}';
    }
    out << "\n  ]\n}";
    return out.str();
}

bool writeSamplingArtifacts(const std::wstring& sessionDir, const SamplingAnalysis& analysis, std::string& error) {
    const std::filesystem::path dir(sessionDir);
    auto report = textStream();
    report << "# Sampling Model Report\n\n" << analysis.conclusion << "\n\n" << interpretation << "\n\n"
        << "Paired trials: " << analysis.observedTrialCount << "; excluded: " << analysis.excludedTrialCount
        << "; observed pattern families: " << analysis.patternCount << ".\n\n";
    if (!analysis.candidates.empty()) {
        report << "## Out-of-sample comparison\n\n";
        modelTable(report, analysis.candidates);
        report << "\nGlobal models use a session-wide phase on the scheduler's time origin and the most recent successful position, held until the next movement. "
            << "Stroke-relative periodic resets at button-down. Elapsed gates test only movement events after the previous accepted movement; "
            << "the spatial models gate Euclidean displacement or cumulative travel. Hybrid OR/AND use displacement. Trailing coalescing holds a window from its first movement, "
            << "emits its latest position at expiry, and does not flush after button-up. Event gates start at the successful pen-up position, as a modeled button-down anchor. "
            << "No candidate receives an automatic final-point flush. The jittered model mixes " << jitterDraws << " simulated paths with bounded independent perturbations "
            << "at each clock tick and a 1 px soft-loss scale; its RMSE-equivalent is not evidence for a particular jitter distribution.\n\n"
            << "Training and validation are separate: up to five trial folds and leave-one-pattern-family-out, with phase and other parameters selected on training only. "
            << "Candidate objective is mean trial geometric RMSE; strokes have equal weight within a trial. Bidirectional distances compare the observed point cloud "
            << "to predicted segments and uniformly spaced predicted probes to observed points. One early-clock miss penalty can apply if a path is empty. "
            << "Reliable captures with comparable centerlines only; a completely clean no-ink capture is treated as censored geometry (multi-point spans above 1.25 px are penalized). "
            << "Ambiguous or contaminated geometry and adaptively chosen conditions are excluded. Related zigzag and straight variants are grouped before pattern holdout. "
            << "Geometry does not preserve point order, point counts or cadence.\n\n"
            << "Broad time grid: 2–160 ms; fine local checks around each training optimum. `SAMPLING_INTERVAL_CURVES.csv` profiles the coarse fixed-period grid "
            << "(parameters reselected per split). Coarse parameter intervals refit " << bootstrapCount << " trial bootstrap samples on the broad grid; predictive intervals "
            << "resample the already held-out trial errors. Paired intervals compare the same held-out trials against that split's lowest observed model. "
            << "These are exploratory, conditional intervals, not simultaneous tests or precision limits; ties and grid boundaries limit identification.\n\n"
            << "Sensitivity columns in `MODEL_COMPARISON.csv` re-score full fits under ±1 px axial shifts, 1.25 px rendering tolerance, one trimmed remote ink probe "
            << "per eligible stroke, and post-dispatch scheduler timestamps when distinct. These probes do not account for all paint, occlusion, scaling or segmentation effects. "
            << "The image fit itself does not use replay. Prediction CSV and overlays use pattern-holdout fits where possible, otherwise trial holdout, otherwise labelled full fits.\n\n";
    }
    report << "## 33.33 ms, 38–40 ms, and 49–50 ms checks\n\n";
    if (analysis.periodContrast.empty()) report << "Insufficient comparable zigzag captures around 33.33 ms and the longer candidates.\n";
    else {
        report << "Below, locked periods differ only in phase learned on each split. Scores use observed targeted zigzag trials from the 33.33/38/39/40 ms vertex-interval conditions "
            << "that were available. A vertex interval is an input condition, not a measured sampling period; compare held-out errors and paired intervals before ranking.\n\n";
        modelTable(report, analysis.periodContrast);
    }
    auto comparison = textStream();
    auto trials = textStream();
    auto curves = textStream();
    auto predictions = textStream();
    predictions << "split,model,trial_id,stroke_id,point_index,screen_x,screen_y\n";
    comparison << "scope,model,trials,period_ms,distance_px,phase_ms,jitter_fraction,fit_rmse_px,trial_holdout_rmse_px,pattern_holdout_rmse_px,trial_holdout_95_lo_px,trial_holdout_95_hi_px,pattern_holdout_95_lo_px,pattern_holdout_95_hi_px,trial_delta_to_best_95_lo_px,trial_delta_to_best_95_hi_px,pattern_delta_to_best_95_lo_px,pattern_delta_to_best_95_hi_px,coarse_period_95_lo_ms,coarse_period_95_hi_ms,coarse_distance_95_lo_px,coarse_distance_95_hi_px,alignment_sensitivity_lo_px,alignment_sensitivity_hi_px,render_sensitivity_rmse_px,noise_sensitivity_rmse_px,post_dispatch_sensitivity_rmse_px\n";
    trials << "scope,model,trial_id,pattern,fit_rmse_px,trial_holdout_rmse_px,pattern_holdout_rmse_px,exclusion_reason\n";
    curves << "model,period_ms,fit_rmse_px,trial_holdout_rmse_px,pattern_holdout_rmse_px\n";
    const auto models = [&](const char* scope, const std::vector<SamplingCandidate>& candidates) {
        for (const auto& m : candidates) {
            comparison << scope << ',' << m.model << ',' << m.trials.size() << ',';
            csvNumber(comparison, m.periodMs > 0 ? Maybe{m.periodMs} : std::nullopt); comparison << ',';
            csvNumber(comparison, m.distancePx > 0 ? Maybe{m.distancePx} : std::nullopt);
            comparison << ',' << m.phaseMs << ',' << m.jitterFraction << ',' << m.fitRmsePx;
            for (auto v : {m.trialHoldoutRmsePx, m.patternHoldoutRmsePx}) { comparison << ','; csvNumber(comparison, v); }
            for (const auto& range : {m.trialHoldout95Px, m.patternHoldout95Px, m.trialHoldoutDeltaToBest95Px, m.patternHoldoutDeltaToBest95Px,
                                     m.period95Ms, m.distance95Px, m.alignmentSensitivityRmsePx}) {
                comparison << ','; csvInterval(comparison, range);
            }
            for (auto v : {m.renderSensitivityRmsePx, m.noiseSensitivityRmsePx, m.postDispatchSensitivityRmsePx}) {
                comparison << ','; csvNumber(comparison, v);
            }
            comparison << '\n';
            for (const auto& t : m.trials) {
                trials << scope << ',' << m.model << ',' << t.trialId << ',' << csvText(t.pattern) << ',' << t.fitRmsePx << ',';
                csvNumber(trials, t.trialHoldoutRmsePx); trials << ','; csvNumber(trials, t.patternHoldoutRmsePx); trials << ",\n";
            }
        }
    };
    models("all-comparable", analysis.candidates);
    models("targeted-zigzag-contrast", analysis.periodContrast);
    for (const auto& [id, reason] : analysis.exclusions) trials << "excluded,," << id << ",,,,," << csvText(reason) << '\n';
    for (const auto& p : analysis.intervalCurve) {
        curves << p.model << ',' << p.periodMs << ',' << p.fitRmsePx << ',';
        csvNumber(curves, p.trialHoldoutRmsePx); curves << ','; csvNumber(curves, p.patternHoldoutRmsePx); curves << '\n';
    }
    for (const auto& t : analysis.overlays) {
        for (const auto& s : t.strokes) {
            for (std::size_t model = 0; model < s.predicted.size(); ++model) {
                const auto& path = s.predicted[model];
                for (std::size_t i = 0; i < path.size(); ++i) {
                    predictions << t.split << ',' << analysis.candidates[model].model << ',' << t.trialId << ',' << s.strokeId
                                << ',' << i << ',' << path[i].x << ',' << path[i].y << '\n';
                }
            }
        }
    }
    if (!writeText(dir / "SAMPLING_MODEL_REPORT.md", report.str(), error) ||
        !writeText(dir / "MODEL_COMPARISON.csv", comparison.str(), error) ||
        !writeText(dir / "MODEL_TRIAL_ERRORS.csv", trials.str(), error) ||
        !writeText(dir / "SAMPLING_INTERVAL_CURVES.csv", curves.str(), error) ||
        !writeText(dir / "MODEL_PREDICTIONS.csv", predictions.str(), error)) return false;
    if (!analysis.overlays.empty()) {
        const auto overlayDir = dir / "prediction_overlays";
        std::error_code ec;
        std::filesystem::create_directory(overlayDir, ec);
        if (ec) { error = "cannot create sampling prediction overlay directory"; return false; }
        for (const auto& t : analysis.overlays) {
            if (!writeText(overlayDir / ("trial_" + std::to_string(t.trialId) + ".svg"), overlaySvg(t, analysis.candidates), error)) return false;
        }
    }
    error.clear();
    return true;
}

}
