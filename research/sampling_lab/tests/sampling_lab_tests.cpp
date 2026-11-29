#include "lab_config.hpp"
#include "lab_executor.hpp"
#include "lab_experiments.hpp"
#include "lab_logger.hpp"
#include "config.hpp"
#include "hook_input.hpp"

#include <atomic>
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
