#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace lab {

struct LoggedEventRow;
struct TrialResult;

struct ReplayMapLineEvent {
    int sequenceIndex = 0;
    std::string sourceMsg;
    uint32_t demoTick = 0;
    uint32_t netTick = 0;
    bool hasNetTick = false;
    int withinTickOrder = 0;
    double tickIntervalS = 1.0 / 30.0;
    double replayTimestampS = 0.0;
    int playerId = -1;
    int strokeId = 0;
    bool initial = false;
    int32_t x = 0;
    int32_t y = 0;
    bool hasPrevInStroke = false;
    int64_t dx = 0;
    int64_t dy = 0;
    double distMapUnits = 0.0;
    int dtTicks = 0;
    double dtMs = 0.0;
    double estPixelDx = 0.0;
    double estPixelDy = 0.0;
};

struct ReplayPlayerSummary {
    int playerId = -1;
    int pointCount = 0;
    int strokeCount = 0;
    double minStepQuantumUnits = 0.0;
    int sameTickZeroDtCount = 0;
};

struct ReplayExtractResult {
    bool parsedOk = false;
    std::string errorMessage;
    std::string replayPath;
    std::string serverName;
    std::string clientName;
    std::string mapName;
    int buildNum = 0;
    double playbackTimeS = 0.0;
    uint64_t playbackTicks = 0;
    uint64_t playbackFrames = 0;
    double tickIntervalS = 1.0 / 30.0;
    double tickRateHz = 30.0;
    std::vector<ReplayMapLineEvent> events;
    std::map<int, ReplayPlayerSummary> players;
};

struct ReplayPoint {
    int x = 0;
    int y = 0;
};

struct ReplayTrajectory {
    int trialId = 0;
    int strokeId = 0;
    std::vector<ReplayPoint> points;
};

enum class ReplayCorrelationStatus { Unverified, Unrelated, Ambiguous, GeometryMatched };

struct ReplayPointMatch {
    int sequenceIndex = 0;
    size_t firstCompatiblePointIndex = 0;
    size_t lastCompatiblePointIndex = 0;
    double screenX = 0.0;
    double screenY = 0.0;
    double residualPx = 0.0;
};

struct ReplayStrokeMatch {
    int trialId = 0;
    int strokeId = 0;
    int replayStrokeId = 0;
    std::vector<ReplayPointMatch> points;
};

struct ReplayCorrelationResult {
    ReplayCorrelationStatus status = ReplayCorrelationStatus::Unverified;
    std::string reason;
    int playerId = -1;
    double mapUnitsPerPixelX = 0.0;
    double mapUnitsPerPixelY = 0.0;
    double mapOffsetX = 0.0;
    double mapOffsetY = 0.0;
    size_t matchedReplayPointCount = 0;
    size_t unmatchedPlayerPointCount = 0;
    double maxResidualPx = 0.0;
    std::vector<ReplayStrokeMatch> strokes;
};

// Parses a Dota 2 Source 2 (.dem, PBDEMS2) replay file completely natively (no external tools).
ReplayExtractResult extractMapLinesFromDem(const std::wstring& demPath);
ReplayExtractResult extractMapLinesFromDemBytes(const std::vector<uint8_t>& data, const std::string& labelPath);

std::vector<ReplayTrajectory> replayTrajectoriesFromSession(const std::vector<TrialResult>& trials,
                                                            const std::vector<LoggedEventRow>& rows);
std::string replayTrajectoriesToCsv(const std::vector<ReplayTrajectory>& trajectories);
std::vector<ReplayTrajectory> replayTrajectoriesFromCsv(std::string_view csv);
ReplayCorrelationResult correlateReplay(const ReplayExtractResult& replay,
                                        const std::vector<ReplayTrajectory>& trajectories,
                                        int playerId = -1);
std::string replayCorrelationToJson(const ReplayCorrelationResult& result);

// Renders extracted MapLine data as CSV & JSON strings for archive packaging.
std::string replayEventsToCsv(const ReplayExtractResult& res);
std::string replayResultToJson(const ReplayExtractResult& res);

} // namespace lab
