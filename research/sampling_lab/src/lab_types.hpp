#pragma once

#include "types.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace lab {

enum class ExperimentId {
    A_ConstantVelocity = 0,
    B_TimeVsDistance = 1,
    C_ZigzagSweep = 2,
    D_EndpointReg = 3,
    E_StrokeTransitions = 4,
    F_SustainedDrawing = 5,
    G_EnvironmentBenchmark = 6,
    QuickStartMatrix = 7,
    FullEmpiricalMatrix = 8,
    AutoResearchSuite = 9,
    SamplingIdentification = 10,
    SamplingEvidenceCheck = 11
};

enum class Orientation {
    Horizontal = 0,
    Vertical = 1,
    DiagDownRight = 2,
    DiagUpRight = 3
};

enum class ScheduleSpacingMode {
    VelocityAndInterval = 0,     // disp = velocity * interval / 1000
    DisplacementAndInterval = 1, // both fixed; velocity derived
    VelocityAndDisplacement = 2  // interval = disp * 1000 / velocity
};

enum class ExpBSubMode {
    ConstantVelocityVaryInterval = 0,
    ConstantDisplacementVaryInterval = 1
};

enum class ZigzagWaveShape {
    Triangular = 0,
    Sawtooth = 1
};

enum class EndpointMode {
    ImmediateRelease = 0,
    StationaryDwell = 1,
    LandingZone = 2,
    Retrace = 3,
    RetraceMatchedDuration = 4,
    RepeatedIdenticalCoords = 5,
    LandingZoneMatchedDuration = 6,
    RepeatedMovement = 7
};

enum class SweepParameter {
    None = 0,
    VelocityPxPerSec = 1,
    EventIntervalMs = 2,
    EventDisplacementPx = 3,
    ZigzagVertexIntervalMs = 4,
    EndpointDwellMs = 5,
    LandingZonePx = 6,
    RetraceDistPx = 7,
    CtrlDownSettleMs = 8,
    LmbDownSettleMs = 9,
    InitialMoveDelayMs = 10,
    FinalMoveToLmbUpMs = 11,
    LmbUpToCtrlUpMs = 12,
    PenUpMoveDelayMs = 13,
    InterStrokeGapMs = 14,
    SustainedStrokeCount = 15
};

enum class LobbyType {
    LocalHost = 0,
    HostedPrivateLobby = 1
};

enum class WindowMode {
    Borderless = 0,
    Fullscreen = 1,
    Windowed = 2
};

enum class InputTransport {
    Local = 0,
    Parsec = 1,
    DeskIn = 2
};

enum class ObserverPerspective {
    Drawer = 0,
    TeammateObserver = 1,
    ReplaySourceTV = 2
};

struct EnvironmentMetadata {
    int targetFps = 60;
    LobbyType lobbyType = LobbyType::LocalHost;
    int networkLatencyMs = 0;
    int minimapWidthPx = 0;
    int minimapHeightPx = 0;
    int displayWidthPx = 0;
    int displayHeightPx = 0;
    WindowMode windowMode = WindowMode::Borderless;
    InputTransport inputTransport = InputTransport::Local;
    ObserverPerspective observerPerspective = ObserverPerspective::Drawer;
    std::string notes;
};

struct ExperimentConfig {
    ExperimentId experiment = ExperimentId::SamplingEvidenceCheck;
    Orientation orientation = Orientation::Horizontal;
    bool reverseDirection = false;
    bool staggerLanesAcrossTrials = true;

    // Raw stroke geometry & deterministic step scheduling (zero hidden production envelopes)
    double strokeLengthPx = 140.0;
    ScheduleSpacingMode spacingMode = ScheduleSpacingMode::VelocityAndInterval;
    double velocityPxPerSec = 450.0;
    double eventIntervalMs = 10.0;
    double eventDisplacementPx = 4.5;
    bool emitDuplicateCoords = true;

    // Experiment B mode
    ExpBSubMode expBMode = ExpBSubMode::ConstantVelocityVaryInterval;

    // Experiment C zigzag parameters
    ZigzagWaveShape zigzagShape = ZigzagWaveShape::Triangular;
    double zigzagSpacingPx = 16.0;
    double zigzagAmplitudePx = 36.0;
    double zigzagVertexIntervalMs = 20.0;
    double vertexDwellMs = 0.0;
    int zigzagCycles = 4;
    int zigzagStepsPerSegment = 0;
    double impulseDurationMs = 0.0;
    bool repeatImpulsePeak = false;
    bool phaseAfterLmbDown = false;

    // Experiment D endpoint registration parameters
    EndpointMode endpointMode = EndpointMode::StationaryDwell;
    double endpointDwellMs = 40.0;
    double landingZonePx = 12.0;
    double landingStepPx = 2.5;
    double landingStepMs = 10.0;
    double retraceDistPx = 4.0;
    double retraceStepPx = 2.0;
    double retraceStepMs = 10.0;

    // Experiment E stroke initialization & termination parameters
    double ctrlDownSettleMs = 35.0;
    double lmbDownSettleMs = 35.0;
    double initialMoveDelayMs = 40.0;
    double finalMoveToLmbUpMs = 40.0;
    double lmbUpToCtrlUpMs = 15.0;
    double penUpMoveDelayMs = 45.0;
    double interStrokeGapMs = 120.0;
    bool holdCtrlThroughout = false;
    int parallelStrokeCount = 3;
    double parallelStrokeSpacingPx = 22.0;

    // Experiment F sustained drawing parameters
    int sustainedStrokeCount = 12;
    double sustainedRestMs = 250.0;

    // Batch / randomization / sweep controls
    int repetitions = 20;
    int interTrialPauseMs = 450;
    bool randomizeOrder = true;
    bool randomizePhaseOffset = true;
    double maxPhaseOffsetMs = 60.0;
    uint64_t seed = 20261129ULL;

    SweepParameter sweepParam = SweepParameter::None;
    std::vector<double> customSweepValues; // empty => built-in scientifically informative defaults

    // Output directory and non-colliding hotkey configuration (VK_F9 = 0x78, MOD_ALT|MOD_CONTROL = 0x0003)
    std::wstring outputDir;
    uint32_t hotkeyVk = 0x78;
    uint32_t hotkeyModifiers = 0x0003;
};

enum class LabEventType {
    CtrlDown = 0,
    CtrlUp = 1,
    LmbDown = 2,
    LmbUp = 3,
    MovePenUp = 4,
    MoveDraw = 5,
    MoveRepeatCoord = 6,
    MoveRetrace = 7,
    MoveLanding = 8,
    DwellNoop = 9,
    RestoreCursor = 10,
    EmergencyCtrlUp = 11,
    EmergencyLmbUp = 12
};

struct ScheduledEvent {
    int strokeId = 0;
    int eventId = 0;
    LabEventType type = LabEventType::MoveDraw;
    double scheduledOffsetUs = 0.0;
    double intendedX = 0.0;
    double intendedY = 0.0;
    int screenX = 0;
    int screenY = 0;
    bool emitOsInput = true; // false for explicit no-op dwell markers if recorded, or duplicate suppression markers
    bool ctrlState = false;
    bool lmbState = false;
    std::string pointRole;
};

struct IntendedVertex {
    int strokeId = 0;
    int vertexIndex = 0;
    double intendedX = 0.0;
    double intendedY = 0.0;
    int screenX = 0;
    int screenY = 0;
    double scheduledOffsetUs = 0.0;
    std::string role;
};

struct TrialSpec {
    std::string experimentId;
    int trialId = 0;
    int batchOrderIndex = 0;
    int conditionIndex = 0;
    int repetitionIndex = 0;
    std::string conditionLabel;
    std::string sweepParamName;
    double sweepValue = 0.0;
    double phaseOffsetMs = 0.0;
    ExperimentConfig params;
    std::vector<md::Stroke> intendedStrokes;
    std::vector<IntendedVertex> intendedVertices;
    std::vector<ScheduledEvent> events;
    double totalScheduledDurationMs = 0.0;
    int clearGroupId = 0; // Trials with identical clearGroupId use spatially disjoint lanes before fade wait
    bool captureScreenshot = true;
};

struct LoggedEventRow {
    std::string experimentId;
    int trialId = 0;
    int strokeId = 0;
    int eventId = 0;
    LabEventType eventType = LabEventType::MoveDraw;
    double scheduledTimestampUs = 0.0;
    double actualTimestampUs = 0.0;
    double postSendTimestampUs = 0.0;
    int screenX = 0;
    int screenY = 0;
    int32_t absoluteX = 0;
    int32_t absoluteY = 0;
    int deltaX = 0;
    int deltaY = 0;
    int ctrlState = 0;
    int lmbState = 0;
    long sendInputResult = 0;
    double schedulingJitterUs = 0.0;
    double actualIntervalUs = 0.0;
    double actualDisplacementPx = 0.0;
    double actualVelocityPxS = 0.0;
    double intendedX = 0.0;
    double intendedY = 0.0;
    double roundingErrorPx = 0.0;
    int duplicateCoord = 0;
    int suppressedDuplicate = 0;
    std::string pointRole;
    double phaseOffsetMs = 0.0;
    int batchOrderIndex = 0;
    int trialAborted = 0;
};

struct TrialResult {
    TrialSpec spec;
    bool completed = false;
    std::string abortReason;
    double startTimestampUs = 0.0;
    double endTimestampUs = 0.0;
    double actualDurationMs = 0.0;
    int eventsAttempted = 0;
    int eventsSucceeded = 0;
    int eventsFailed = 0;
    int duplicateMoveCount = 0;
    int suppressedDuplicateCount = 0;
    double jitterMeanUs = 0.0;
    double jitterP95Us = 0.0;
    double jitterMaxUs = 0.0;
    double actualMoveIntervalMeanMs = 0.0;
    double actualVelocityMeanPxS = 0.0;
};

struct SchedulerValidationReport {
    int64_t qpcFrequencyHz = 0;
    double targetIntervalMs = 10.0;
    int sampleCount = 100;
    double meanErrorUs = 0.0;
    double p50AbsErrorUs = 0.0;
    double p95AbsErrorUs = 0.0;
    double p99AbsErrorUs = 0.0;
    double maxAbsErrorUs = 0.0;
    std::vector<double> errorsUs;
};

const char* experimentShortName(ExperimentId id);
const char* orientationName(Orientation o);
const char* endpointModeName(EndpointMode m);
const char* sweepParamName(SweepParameter p);
const char* eventTypeName(LabEventType t);
const char* lobbyTypeName(LobbyType l);
const char* windowModeName(WindowMode w);
const char* inputTransportName(InputTransport t);
const char* observerPerspectiveName(ObserverPerspective p);

std::vector<double> defaultSweepValues(ExperimentId expId, SweepParameter param);
std::vector<double> parseSweepValueList(const std::wstring& text);

} // namespace lab
