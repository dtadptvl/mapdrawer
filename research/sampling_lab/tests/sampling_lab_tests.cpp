#include "lab_config.hpp"
#include "lab_executor.hpp"
#include "lab_experiments.hpp"
#include "lab_logger.hpp"
#include "config.hpp"
#include "hook_input.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <map>
#include <tuple>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void checkImpl(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define CHECK(x) checkImpl((x), #x, __LINE__)

md::ScreenRect sampleRect() {
    return {24, 820, 264, 1060}; // 240x240 minimap
}

void testExperimentARawSchedule() {
    lab::ExperimentConfig cfg;
    cfg.experiment = lab::ExperimentId::A_ConstantVelocity;
    cfg.orientation = lab::Orientation::Horizontal;
    cfg.spacingMode = lab::ScheduleSpacingMode::VelocityAndInterval;
    cfg.strokeLengthPx = 100.0;
    cfg.velocityPxPerSec = 500.0;
    cfg.eventIntervalMs = 10.0; // 5 px step -> 20 equal steps
    cfg.randomizePhaseOffset = false;

    const auto spec = lab::buildTrialSpec(cfg, sampleRect(), "EXP_A", 0, 0, 0, 0, 1, 0.0, "test", "none", 0.0);
    std::vector<double> moveDtsUs;
    double prevMoveUs = -1.0;
    for (const auto& ev : spec.events) {
        if (ev.type == lab::LabEventType::MoveDraw) {
            if (prevMoveUs >= 0.0) {
                moveDtsUs.push_back(ev.scheduledOffsetUs - prevMoveUs);
            }
            prevMoveUs = ev.scheduledOffsetUs;
            CHECK(ev.ctrlState && ev.lmbState);
        }
    }
    CHECK(moveDtsUs.size() == 19);
    // Verify strictly uniform intervals (ZERO production velocity envelopes or corner dwells!)
    for (double dt : moveDtsUs) {
        CHECK(std::abs(dt - 10000.0) < 1e-6);
    }
    CHECK(spec.intendedStrokes.size() == 1);
    CHECK(spec.intendedStrokes[0].size() == 2);
}

void testExperimentBDuplicateTracking() {
    lab::ExperimentConfig cfg;
    cfg.experiment = lab::ExperimentId::B_TimeVsDistance;
    cfg.expBMode = lab::ExpBSubMode::ConstantVelocityVaryInterval;
    cfg.strokeLengthPx = 20.0;
    cfg.velocityPxPerSec = 40.0; // 0.4 px per 10 ms step -> frequent same-pixel rounding
    cfg.eventIntervalMs = 10.0;
    cfg.randomizePhaseOffset = false;
    cfg.emitDuplicateCoords = true;

    const auto specEmit = lab::buildTrialSpec(cfg, sampleRect(), "EXP_B", 0, 0, 0, 0, 1, 0.0, "emit", "none", 0.0);
    lab::LabSessionLogger logEmit;
    std::atomic<bool> cancel{false};
    lab::SessionExportMeta meta;
    meta.runId = "test_dup_emit";
    fs::path tmpDir = fs::temp_directory_path() / "sampling_lab_test_out";
    fs::remove_all(tmpDir);

    auto sumEmit = lab::executeExperimentBatch({specEmit}, meta, tmpDir.wstring(), cancel, false, true, logEmit);
    CHECK(sumEmit.finishedAll);
    int dupCountEmit = 0;
    int supCountEmit = 0;
    for (const auto& r : logEmit.rows()) {
        dupCountEmit += r.duplicateCoord;
        supCountEmit += r.suppressedDuplicate;
    }
    CHECK(dupCountEmit > 5);
    CHECK(supCountEmit == 0);

    cfg.emitDuplicateCoords = false;
    const auto specSup = lab::buildTrialSpec(cfg, sampleRect(), "EXP_B", 1, 0, 0, 0, 1, 0.0, "sup", "none", 0.0);
    auto sumSup = lab::executeExperimentBatch({specSup}, meta, tmpDir.wstring(), cancel, false, true, logEmit);
    CHECK(sumSup.finishedAll);
    int supCount = 0;
    for (const auto& r : logEmit.rows()) {
        supCount += r.suppressedDuplicate;
    }
    CHECK(supCount > 5);
    fs::remove_all(tmpDir);
}

void testExperimentCZigzagAndReproducibility() {
    lab::ExperimentConfig cfg;
    cfg.experiment = lab::ExperimentId::C_ZigzagSweep;
    cfg.zigzagShape = lab::ZigzagWaveShape::Triangular;
    cfg.zigzagCycles = 3;
    cfg.zigzagSpacingPx = 16.0;
    cfg.zigzagAmplitudePx = 40.0;
    cfg.zigzagVertexIntervalMs = 20.0;
    cfg.eventIntervalMs = 5.0;
    cfg.repetitions = 4;
    cfg.randomizeOrder = true;
    cfg.randomizePhaseOffset = true;
    cfg.maxPhaseOffsetMs = 15.0;
    cfg.seed = 424242ULL;
    cfg.sweepParam = lab::SweepParameter::ZigzagVertexIntervalMs;
    cfg.customSweepValues = {10.0, 30.0};

    const auto b1 = lab::buildExperimentBatch(cfg, sampleRect());
    const auto b2 = lab::buildExperimentBatch(cfg, sampleRect());
    CHECK(b1.size() == 8);
    CHECK(b1.size() == b2.size());

    std::set<double> phases;
    for (size_t i = 0; i < b1.size(); ++i) {
        CHECK(b1[i].trialId == b2[i].trialId);
        CHECK(std::abs(b1[i].phaseOffsetMs - b2[i].phaseOffsetMs) < 1e-9);
        CHECK(b1[i].intendedVertices.size() == 7); // 3 cycles * 2 + 1
        phases.insert(b1[i].phaseOffsetMs);
    }
    CHECK(phases.size() > 1);
}

void testTargetedSamplingSchedule() {
    using lab::LabEventType;
    using lab::EndpointMode;
    const auto closeEnough = [](double a, double b) { return std::abs(a - b) < 1e-6; };
    const auto sameGeometry = [](const lab::TrialSpec& a, const lab::TrialSpec& b) {
        return a.intendedStrokes.size() == 1 && b.intendedStrokes.size() == 1 &&
            std::equal(a.intendedStrokes[0].begin(), a.intendedStrokes[0].end(),
                       b.intendedStrokes[0].begin(), b.intendedStrokes[0].end(),
                       [](const md::Vec2& p, const md::Vec2& q) { return p.x == q.x && p.y == q.y; });
    };
    const auto moves = [](const lab::TrialSpec& t, LabEventType type) {
        std::vector<const lab::ScheduledEvent*> selected;
        for (const auto& ev : t.events) if (ev.type == type) selected.push_back(&ev);
        return selected;
    };
    lab::ExperimentConfig cfg;
    CHECK(cfg.experiment == lab::ExperimentId::SamplingEvidenceCheck);
    const auto compact = lab::buildExperimentBatch(cfg, sampleRect());
    const std::map<double, int> expectedCompact{{30,5},{33.33,5},{38,5},{40,5},{45,5},{50,5},{55,5},{60,5}};
    std::map<double, int> actual;
    CHECK(compact.size() == 40);
    for (const auto& t : compact) {
        CHECK(t.experimentId == "SAMPLING_ZIGZAG" && sameGeometry(t, compact.front()));
        ++actual[t.sweepValue];
    }
    CHECK(actual == expectedCompact);
    cfg.experiment = lab::ExperimentId::SamplingIdentification;
    const auto batch = lab::buildExperimentBatch(cfg, sampleRect());
    const auto again = lab::buildExperimentBatch(cfg, sampleRect());
    auto otherCfg = cfg;
    ++otherCfg.seed;
    const auto other = lab::buildExperimentBatch(otherCfg, sampleRect());
    CHECK(batch.size() == 534 && batch.size() == again.size() && batch.size() == other.size());
    if (batch.size() != 534 || again.size() != batch.size() || other.size() != batch.size()) return;
    std::map<double, int> sweep;
    std::map<std::string, int> familyCounts;
    std::map<std::tuple<int, double, double>, std::vector<const lab::TrialSpec*>> endpoints;
    std::map<std::pair<int, double>, std::vector<const lab::TrialSpec*>> impulses;
    std::map<int, std::vector<const lab::TrialSpec*>> phasePairs;
    std::map<int, double> phases;
    const lab::TrialSpec* zigzag = nullptr;
    const lab::TrialSpec* timing = nullptr;
    const lab::TrialSpec* control = nullptr;
    bool seedChangesOrder = false;
    for (size_t i = 0; i < batch.size(); ++i) {
        const auto& t = batch[i];
        CHECK(t.trialId == static_cast<int>(i) && t.batchOrderIndex == t.trialId && t.clearGroupId == t.trialId);
        CHECK(t.conditionIndex == again[i].conditionIndex && t.repetitionIndex == again[i].repetitionIndex);
        CHECK(t.phaseOffsetMs == again[i].phaseOffsetMs);
        seedChangesOrder |= t.conditionIndex != other[i].conditionIndex;
        CHECK(t.phaseOffsetMs >= 0.0 && t.phaseOffsetMs < 60.0);
        const auto phase = phases.emplace(t.repetitionIndex, t.phaseOffsetMs);
        CHECK(phase.first->second == t.phaseOffsetMs);
        ++familyCounts[t.experimentId];
        if (t.experimentId == "SAMPLING_ZIGZAG") {
            if (!zigzag) zigzag = &t;
            CHECK(sameGeometry(t, *zigzag));
            ++sweep[t.sweepValue];
            CHECK(t.intendedVertices.size() == 9);
            for (size_t v = 1; v < t.intendedVertices.size(); ++v)
                CHECK(closeEnough((t.intendedVertices[v].scheduledOffsetUs - t.intendedVertices[v - 1].scheduledOffsetUs) / 1000.0, t.sweepValue));
            const auto draw = moves(t, LabEventType::MoveDraw);
            CHECK(draw.size() == 64);
            for (size_t m = 1; m < draw.size(); ++m)
                CHECK(closeEnough((draw[m]->scheduledOffsetUs - draw[m - 1]->scheduledOffsetUs) / 1000.0, t.sweepValue / 8.0));
        } else if (t.experimentId == "SAMPLING_TIMING") {
            if (!timing) timing = &t;
            CHECK(sameGeometry(t, *timing));
            const auto draw = moves(t, LabEventType::MoveDraw);
            for (size_t m = 1; m < draw.size(); ++m)
                CHECK(closeEnough((draw[m]->scheduledOffsetUs - draw[m - 1]->scheduledOffsetUs) / 1000.0, t.sweepValue));
        } else if (t.experimentId == "SAMPLING_CONTROL") {
            if (!control) control = &t;
            CHECK(sameGeometry(t, *control));
            const auto draw = moves(t, LabEventType::MoveDraw);
            for (size_t m = 1; m < draw.size(); ++m) {
                CHECK(closeEnough((draw[m]->scheduledOffsetUs - draw[m - 1]->scheduledOffsetUs) / 1000.0, t.params.eventIntervalMs));
                CHECK(closeEnough(draw[m]->intendedX - draw[m - 1]->intendedX, t.params.eventDisplacementPx));
            }
        } else if (t.experimentId == "SAMPLING_IMPULSE") {
            impulses[{t.repetitionIndex, t.sweepValue}].push_back(&t);
            int peaks = 0;
            for (size_t v = 1; v + 1 < t.intendedVertices.size(); ++v) {
                const auto& peak = t.intendedVertices[v];
                if (peak.role != "vertex_peak") continue;
                ++peaks;
                const auto& back = t.intendedVertices[v + 1];
                CHECK(peak.screenX == back.screenX && peak.screenY != back.screenY);
                CHECK(closeEnough((back.scheduledOffsetUs - peak.scheduledOffsetUs) / 1000.0, t.sweepValue));
            }
            CHECK(peaks == 4);
            CHECK(!moves(t, LabEventType::MoveRepeatCoord).empty() == t.params.repeatImpulsePeak);
        } else if (t.experimentId == "SAMPLING_PHASE") {
            phasePairs[t.repetitionIndex].push_back(&t);
        } else if (t.experimentId == "SAMPLING_ENDPOINT") {
            endpoints[{t.repetitionIndex, t.params.velocityPxPerSec, t.sweepValue}].push_back(&t);
        }
    }
    CHECK(seedChangesOrder);
    CHECK(phases.size() == 20);
    CHECK(familyCounts["SAMPLING_ZIGZAG"] == 300 && familyCounts["SAMPLING_TIMING"] == 24);
    CHECK(familyCounts["SAMPLING_SPACING"] == 12 && familyCounts["SAMPLING_CONTROL"] == 24);
    CHECK(familyCounts["SAMPLING_IMPULSE"] == 44 && familyCounts["SAMPLING_PHASE"] == 16);
    CHECK(familyCounts["SAMPLING_ENDPOINT"] == 114);
    const std::array<double, 15> expected{25, 30, 32, 33.33, 35, 36, 37, 38, 39, 40, 41, 42, 45, 50, 60};
    CHECK(sweep.size() == expected.size());
    for (double ms : expected) CHECK(sweep[ms] == 20);
    for (const auto& [rep, pair] : phasePairs) {
        CHECK(pair.size() == 2);
        if (pair.size() != 2) continue;
        const auto* before = pair[pair[0]->params.phaseAfterLmbDown ? 1 : 0];
        const auto* after = pair[pair[0]->params.phaseAfterLmbDown ? 0 : 1];
        CHECK(after->params.phaseAfterLmbDown && !before->params.phaseAfterLmbDown);
        CHECK(sameGeometry(*before, *after));
        const auto td = [](const lab::TrialSpec& t, LabEventType type) {
            const auto it = std::find_if(t.events.begin(), t.events.end(), [type](const auto& ev) { return ev.type == type; });
            return it == t.events.end() ? -1.0 : it->scheduledOffsetUs;
        };
        CHECK(closeEnough(td(*before, LabEventType::LmbDown) - td(*after, LabEventType::LmbDown), phases[rep] * 1000.0));
        CHECK(closeEnough(td(*before, LabEventType::MoveDraw), td(*after, LabEventType::MoveDraw)));
    }
    for (const auto& [key, variants] : impulses) {
        if (variants.size() != 2) continue;
        CHECK(sameGeometry(*variants[0], *variants[1]));
        CHECK(closeEnough(variants[0]->totalScheduledDurationMs, variants[1]->totalScheduledDurationMs));
    }
    for (const auto& [key, group] : endpoints) {
        const auto [rep, velocity, dwell] = key;
        const auto baseline = endpoints.find({rep, velocity, 0});
        CHECK(baseline != endpoints.end() && baseline->second.size() == 1);
        if (baseline == endpoints.end() || baseline->second.size() != 1) continue;
        for (const auto* t : group) {
            CHECK(sameGeometry(*t, *baseline->second.front()));
            CHECK(closeEnough(t->totalScheduledDurationMs - baseline->second.front()->totalScheduledDurationMs, dwell));
        }
        if (group.size() == 5) {
            std::map<EndpointMode, const lab::TrialSpec*> modes;
            for (const auto* t : group) modes.emplace(t->params.endpointMode, t);
            CHECK(modes.size() == 5);
            CHECK(modes.count(EndpointMode::StationaryDwell) == 1 && modes.count(EndpointMode::LandingZoneMatchedDuration) == 1);
            CHECK(modes.count(EndpointMode::RetraceMatchedDuration) == 1);
            if (!modes.count(EndpointMode::RepeatedIdenticalCoords) || !modes.count(EndpointMode::RepeatedMovement)) { CHECK(false); continue; }
            const auto repeated = moves(*modes[EndpointMode::RepeatedIdenticalCoords], LabEventType::MoveRepeatCoord);
            const auto motion = moves(*modes[EndpointMode::RepeatedMovement], LabEventType::MoveRetrace);
            CHECK(repeated.size() == motion.size());
            for (size_t i = 0; i < std::min(repeated.size(), motion.size()); ++i) {
                CHECK(closeEnough(repeated[i]->scheduledOffsetUs, motion[i]->scheduledOffsetUs));
                if (i + 1 < motion.size()) CHECK(repeated[i]->screenX != motion[i]->screenX);
            }
        }
    }
    const auto refine = lab::buildAdaptiveExpCRefinementTrials(cfg, sampleRect(), 37.0, 38.0, 534, 534);
    CHECK(refine.size() == 6);
    for (size_t i = 0; i < refine.size(); ++i) {
        CHECK(refine[i].experimentId == "SAMPLING_ZIGZAG_REFINE" && refine[i].sweepValue > 37.0 && refine[i].sweepValue < 38.0);
        CHECK(refine[i].trialId == 534 + static_cast<int>(i) && refine[i].clearGroupId == refine[i].trialId);
        if (zigzag) CHECK(sameGeometry(refine[i], *zigzag));
    }
    CHECK(lab::buildAdaptiveExpCRefinementTrials(cfg, sampleRect(), 38, 37, 534, 534).empty());
    auto legacy = cfg;
    legacy.experiment = lab::ExperimentId::AutoResearchSuite;
    CHECK(lab::buildExperimentBatch(legacy, sampleRect()).size() == 138);
}

void testExperimentDEndpointVariants() {
    lab::ExperimentConfig base;
    base.experiment = lab::ExperimentId::D_EndpointReg;
    base.strokeLengthPx = 90.0;
    base.velocityPxPerSec = 450.0;
    base.eventIntervalMs = 10.0;
    base.endpointDwellMs = 40.0;
    base.landingZonePx = 12.0;
    base.retraceDistPx = 6.0;
    base.ctrlDownSettleMs = 30.0;
    base.lmbDownSettleMs = 30.0;
    base.initialMoveDelayMs = 0.0;
    base.lmbUpToCtrlUpMs = 15.0;

    base.endpointMode = lab::EndpointMode::ImmediateRelease;
    const auto immSpec = lab::buildTrialSpec(base, sampleRect(), "EXP_D", 0, 0, 0, 0, 1, 0.0, "imm", "mode", 0);

    base.endpointMode = lab::EndpointMode::StationaryDwell;
    const auto dwellSpec = lab::buildTrialSpec(base, sampleRect(), "EXP_D", 1, 0, 0, 0, 1, 0.0, "dwell", "mode", 1);

    base.endpointMode = lab::EndpointMode::RepeatedIdenticalCoords;
    const auto repSpec = lab::buildTrialSpec(base, sampleRect(), "EXP_D", 2, 0, 0, 0, 1, 0.0, "repeat", "mode", 2);

    base.endpointMode = lab::EndpointMode::RetraceMatchedDuration;
    const auto rtMatchSpec = lab::buildTrialSpec(base, sampleRect(), "EXP_D", 3, 0, 0, 0, 1, 0.0, "rtmatch", "mode", 3);

    CHECK(dwellSpec.totalScheduledDurationMs > immSpec.totalScheduledDurationMs + 35.0);
    CHECK(std::abs(rtMatchSpec.totalScheduledDurationMs - dwellSpec.totalScheduledDurationMs) < 5.0);

    int repeatMoves = 0;
    for (const auto& ev : repSpec.events) {
        if (ev.type == lab::LabEventType::MoveRepeatCoord) ++repeatMoves;
    }
    CHECK(repeatMoves == 4); // 40ms / 10ms

    int retraceMoves = 0;
    for (const auto& ev : rtMatchSpec.events) {
        if (ev.type == lab::LabEventType::MoveRetrace) ++retraceMoves;
    }
    CHECK(retraceMoves >= 2);
}

void testExperimentESafeTransitionsAndSustainedF() {
    lab::ExperimentConfig cfg;
    cfg.experiment = lab::ExperimentId::E_StrokeTransitions;
    cfg.parallelStrokeCount = 3;
    cfg.holdCtrlThroughout = false;
    auto sepCtrl = lab::buildTrialSpec(cfg, sampleRect(), "EXP_E", 0, 0, 0, 0, 1, 0.0, "sep", "hold", 0);

    cfg.holdCtrlThroughout = true;
    auto holdCtrl = lab::buildTrialSpec(cfg, sampleRect(), "EXP_E", 1, 0, 0, 0, 1, 0.0, "hold", "hold", 1);

    auto countType = [](const lab::TrialSpec& s, lab::LabEventType t) {
        int c = 0;
        for (const auto& ev : s.events) if (ev.type == t) ++c;
        return c;
    };
    CHECK(countType(sepCtrl, lab::LabEventType::CtrlDown) == 3);
    CHECK(countType(sepCtrl, lab::LabEventType::CtrlUp) == 3);
    CHECK(countType(holdCtrl, lab::LabEventType::CtrlDown) == 1);
    CHECK(countType(holdCtrl, lab::LabEventType::CtrlUp) == 1);
    CHECK(countType(holdCtrl, lab::LabEventType::LmbDown) == 3);
    CHECK(countType(holdCtrl, lab::LabEventType::LmbUp) == 3);

    lab::ExperimentConfig fCfg;
    fCfg.experiment = lab::ExperimentId::F_SustainedDrawing;
    fCfg.sustainedStrokeCount = 10;
    fCfg.sustainedRestMs = 200.0;
    auto fSpec = lab::buildTrialSpec(fCfg, sampleRect(), "EXP_F", 0, 0, 0, 0, 1, 0.0, "sust", "n", 10);
    CHECK(fSpec.intendedStrokes.size() == 10);
}

void testQuickStartBatchAndCsvJsonSchema() {
    lab::ExperimentConfig cfg;
    cfg.experiment = lab::ExperimentId::QuickStartMatrix;
    cfg.repetitions = 2;
    cfg.randomizeOrder = true;
    cfg.seed = 987654ULL;

    const auto batch = lab::buildExperimentBatch(cfg, sampleRect());
    CHECK(batch.size() >= 28); // (3 ExpA + 3 ExpB + 4 ExpC + 4 ExpD + 3 ExpE) * 2 = 34 trials

    lab::SessionExportMeta meta;
    meta.runId = "test_schema_check";
    meta.startedUtc = "2026-11-29T00:00:00Z";
    meta.calibration = md::createCalibrationFromSelection(sampleRect(), {0, 0, 1920, 1080});
    meta.targetRect = sampleRect();
    meta.environment.targetFps = 60;
    meta.environment.inputTransport = lab::InputTransport::Parsec;
    meta.baseConfig = cfg;

    fs::path tmpDir = fs::temp_directory_path() / "sampling_lab_schema_test";
    fs::remove_all(tmpDir);

    lab::LabSessionLogger logger;
    std::atomic<bool> cancel{false};
    const auto sum = lab::executeExperimentBatch(batch, meta, tmpDir.wstring(), cancel, false, true, logger);
    CHECK(sum.finishedAll);
    CHECK(sum.completedTrials == static_cast<int>(batch.size()));
    CHECK(!sum.csvPath.empty() && fs::exists(sum.csvPath));
    CHECK(!sum.jsonPath.empty() && fs::exists(sum.jsonPath));

    // Verify all Section 8 required CSV header columns
    std::ifstream csvIn(sum.csvPath);
    std::string header;
    std::getline(csvIn, header);
    for (const char* col : {
             "experiment_id", "trial_id", "stroke_id", "event_id", "event_type",
             "scheduled_timestamp_us", "actual_timestamp_us", "screen_x", "screen_y",
             "absolute_x", "absolute_y", "delta_x", "delta_y",
             "ctrl_state", "lmb_state", "sendinput_result",
             "scheduling_jitter_us", "actual_interval_us", "actual_displacement_px",
             "actual_velocity_px_s", "intended_x", "intended_y",
             "duplicate_coord", "suppressed_duplicate"}) {
        CHECK(header.find(col) != std::string::npos);
    }

    int dataRows = 0;
    std::string line;
    while (std::getline(csvIn, line)) {
        if (!line.empty()) ++dataRows;
    }
    CHECK(dataRows > 200);
    csvIn.close();

    std::ifstream jsonIn(sum.jsonPath);
    std::stringstream ss;
    ss << jsonIn.rdbuf();
    const std::string jsonTxt = ss.str();
    CHECK(jsonTxt.find("\"environment\"") != std::string::npos);
    CHECK(jsonTxt.find("\"intended_vertices\"") != std::string::npos);
    CHECK(jsonTxt.find("\"parsec\"") != std::string::npos);
    jsonIn.close();

    fs::remove_all(tmpDir);
}

void testQpcPrecisionAndSelfInputTag() {
    const auto rep = lab::validateQpcSchedulerPrecision(5.0, 20);
    CHECK(rep.qpcFrequencyHz > 0);
    CHECK(rep.sampleCount == 20);
    CHECK(rep.p95AbsErrorUs < 5000.0);

    const INPUT m = md::makeTaggedMouseInput(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, 1000, 1000);
    CHECK(m.mi.dwExtraInfo == md::selfInputExtraInfo());
    MSLLHOOKSTRUCT ms{};
    ms.dwExtraInfo = m.mi.dwExtraInfo;
    CHECK(!md::shouldProcessMouseHookEvent(ms));

    MSLLHOOKSTRUCT extMs{};
    extMs.flags = LLMHF_INJECTED;
    extMs.dwExtraInfo = 0x12345; // Remote desktop Parsec/DeskIn external event
    CHECK(md::shouldProcessMouseHookEvent(extMs));
}

} // namespace

int main() {
    testExperimentARawSchedule();
    testExperimentBDuplicateTracking();
    testExperimentCZigzagAndReproducibility();
    testTargetedSamplingSchedule();
    testExperimentDEndpointVariants();
    testExperimentESafeTransitionsAndSustainedF();
    testQuickStartBatchAndCsvJsonSchema();
    testQpcPrecisionAndSelfInputTag();

    if (g_failures > 0) {
        std::cerr << "Sampling Lab tests FAILED: " << g_failures << " assertion(s) failed.\n";
        return 1;
    }
    std::cout << "All Sampling Lab C++ unit tests PASSED cleanly.\n";
    return 0;
}
