#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lab {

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

struct ReplayCandidateInfo {
    std::string path;
    uint64_t sizeBytes = 0;
    int64_t mtimeEpochSec = 0;
    bool matchesSessionTime = false;
    std::string statusNote;
};

struct ReplayDiscoveryReport {
    std::vector<std::string> searchedDirs;
    std::vector<ReplayCandidateInfo> candidates;
    std::string selectedReplayPath;
    bool usableReplayFound = false;
};

// Parses a Dota 2 Source 2 (.dem, PBDEMS2) replay file completely natively (no external tools).
ReplayExtractResult extractMapLinesFromDem(const std::wstring& demPath);
ReplayExtractResult extractMapLinesFromDemBytes(const std::vector<uint8_t>& data, const std::string& labelPath);

// Discovers local Dota 2 replay folders via Steam registry/libraryfolders.vdf and selects a replay
// only if its file mtime matches `[sessionStartEpochSec - 10, sessionEndEpochSec + 180]`.
ReplayDiscoveryReport discoverSessionReplays(int64_t sessionStartEpochSec, int64_t sessionEndEpochSec);

// Renders extracted MapLine data as CSV & JSON strings for archive packaging.
std::string replayEventsToCsv(const ReplayExtractResult& res);
std::string replayResultToJson(const ReplayExtractResult& res);
std::string replayDiscoveryToJson(const ReplayDiscoveryReport& rep);

} // namespace lab
