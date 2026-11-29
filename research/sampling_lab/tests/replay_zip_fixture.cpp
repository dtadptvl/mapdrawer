#include "lab_replay.hpp"
#include "lab_zip.hpp"
#include "lab_report.hpp"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
void check(bool passed, const char* reason) { if (!passed) throw std::runtime_error(reason); }

void checkReplayCorrelation() {
    using namespace lab;
    using Status = ReplayCorrelationStatus;
    const std::vector<ReplayTrajectory> paths = {
        {7, 0, {{-12, 20}, {-8, 24}, {-8, 24}, {-4, 20}, {0, 25}, {4, 20}}},
        {7, 1, {{-9, 9}, {-1, 9}, {7, 9}}},
        {9, 0, {{5, 36}, {15, 42}, {27, 37}, {38, 47}}},
        {2, 0, {{31, 14}, {38, 11}, {48, 18}, {59, 12}}}
    };
    const auto csv = replayTrajectoriesToCsv(paths);
    const auto restored = replayTrajectoriesFromCsv(csv);
    check(replayTrajectoriesToCsv(restored) == csv, "trajectory persistence lost dispatch order, identity or duplicate coordinates");
    check(replayTrajectoriesFromCsv(csv + "7,0,0,12,20\n").empty(), "reused trajectory identity accepted");
    check(replayTrajectoriesFromCsv(csv + "3,0,0,2147483648,20\n").empty(), "overflowed screen coordinate accepted");
    check(replayTrajectoriesFromCsv(csv + "3,0,2,1,20\n").empty(), "skipped point index accepted");
    check(replayTrajectoriesFromCsv(csv + "3,0,0,1,20,\n").empty(), "extra field accepted");

    std::vector<TrialResult> trials(2);
    trials[0].spec.trialId = 7;
    trials[0].completed = true;
    trials[1].spec.trialId = 8;
    std::vector<LoggedEventRow> rows;
    const auto addRow = [&](LabEventType type, int x, long sent, int trialId = 7) {
        LoggedEventRow row;
        row.trialId = trialId;
        row.eventType = type;
        row.screenX = x;
        row.ctrlState = 1;
        row.lmbState = type != LabEventType::LmbUp;
        row.sendInputResult = sent;
        rows.push_back(row);
    };
    addRow(LabEventType::LmbDown, -3, 1);
    addRow(LabEventType::MoveDraw, 12, 1);
    addRow(LabEventType::MoveRepeatCoord, 12, 1);
    addRow(LabEventType::MoveRepeatCoord, 99, 0);
    addRow(LabEventType::MoveLanding, 98, -1);
    addRow(LabEventType::MoveDraw, 97, 1, 8);
    addRow(LabEventType::MoveRetrace, 8, 1);
    addRow(LabEventType::LmbUp, 8, 1);
    const auto submitted = replayTrajectoriesFromSession(trials, rows);
    check(submitted.size() == 1 && submitted[0].points.size() == 4 && submitted[0].points[0].x == -3 &&
          submitted[0].points[2].x == 12 && submitted[0].points[3].x == 8,
          "trajectory builder included non-dispatched or incomplete inputs");
    trials[0].eventsFailed = 1;
    check(replayTrajectoriesFromSession(trials, rows).empty(), "failed trial became replay evidence");

    ReplayExtractResult r;
    r.parsedOk = true;
    const auto add = [&](int player, int stroke, ReplayPoint point, bool initial,
                         const std::string& source = "CDOTAUserMsg_MapLine") {
        ReplayMapLineEvent e;
        e.playerId = player;
        e.strokeId = stroke;
        e.sequenceIndex = static_cast<int>(r.events.size());
        e.demoTick = 714;
        e.sourceMsg = source;
        e.initial = initial;
        e.x = 11677 + (point.x * 101) / 2;
        e.y = -8354 - (point.y * 103) / 2;
        r.events.push_back(e);
    };
    const auto addBlock = [&](int player, int stroke, const std::vector<ReplayTrajectory>& trajectories, bool interleave) {
        for (size_t i = 0; i < trajectories.size(); ++i) {
            const auto& points = trajectories[i].points;
            for (size_t j = 0; j < points.size(); ++j) {
                if (i == 0 && (j == 2 || j == 3)) continue;
                add(player, stroke + static_cast<int>(i), points[j], j == 0);
                if (interleave && j == 0) add(18, static_cast<int>(i), {91, 91}, true);
            }
        }
    };
    add(4, 21, {100, 101}, true);
    addBlock(4, 22, paths, true);
    add(4, 26, {105, 101}, true);
    addBlock(12, 90, paths, false);
    for (auto& e : r.events) if (e.playerId == 12) e.sourceMsg = "CDOTAClientMsg_MapLine";
    const auto match = correlateReplay(r, restored);
    check(match.status == Status::GeometryMatched && match.playerId == 4 && match.strokes.size() == 4 &&
          match.matchedReplayPointCount == 15 && match.unmatchedPlayerPointCount == 2 && match.maxResidualPx < 0.05,
          "unique quantized same-tick server replay block not correlated");
    check(match.strokes[0].replayStrokeId == 22 && match.strokes[1].strokeId == 1 && match.strokes[3].trialId == 2 &&
          match.strokes[0].points[1].firstCompatiblePointIndex == 1 && match.strokes[0].points[1].lastCompatiblePointIndex == 2 &&
          std::abs(match.strokes[2].points[1].screenY - 42.0) < 0.05,
          "mapped coordinates, stroke identity or duplicate-point uncertainty lost");
    const auto json = replayCorrelationToJson(match);
    check(json.find("\"client_cadence_inferred\":false") != json.npos && json.find("\"timing_offset_known\":false") != json.npos &&
          json.find("\"same_match_verified\":false") != json.npos, "replay report overclaims match or timing");
    check(correlateReplay(r, paths, 12).status == Status::Unverified, "client MapLine records used as identified server evidence");
    auto shuffled = paths;
    std::swap(shuffled[0], shuffled[2]);
    check(correlateReplay(r, shuffled).status == Status::Unrelated, "out-of-order replay strokes were correlated");
    auto unrelated = paths;
    unrelated[2].points[1].y += 11;
    check(correlateReplay(r, unrelated).status == Status::Unrelated, "similar replay with unrelated point geometry was correlated");
    auto wrongOrder = paths;
    std::swap(wrongOrder[2].points[1], wrongOrder[2].points[2]);
    check(correlateReplay(r, wrongOrder).status == Status::Unrelated, "out-of-order MapLine points were correlated");
    const auto base = r;
    r.events[1].initial = false;
    check(correlateReplay(r, paths).status == Status::Unrelated, "inferred rather than explicit stroke start was correlated");
    r = base;
    for (auto& e : r.events) if (e.playerId == 4 && e.strokeId == 24) e.strokeId = 23;
    check(correlateReplay(r, paths).status != Status::GeometryMatched, "merged replay stroke identity was correlated");
    r = base;
    for (auto& e : r.events) if (e.playerId == 4 && e.strokeId == 24) e.playerId = 5;
    check(correlateReplay(r, paths).status == Status::Unrelated, "distinct players were combined into a single correlation");
    r = base;
    addBlock(27, 11, paths, false);
    const auto ambiguousPlayer = correlateReplay(r, paths);
    check(ambiguousPlayer.status == Status::Ambiguous && ambiguousPlayer.strokes.empty(), "ambiguous replay player was selected");
    check(correlateReplay(r, paths, 4).status == Status::GeometryMatched, "explicit player hint failed");
    r = base;
    addBlock(4, 40, paths, false);
    check(correlateReplay(r, paths, 4).status == Status::Ambiguous, "ambiguous repeated replay block was selected");
    check(correlateReplay(r, {paths.front()}).status == Status::Unverified, "insufficient trial geometry was correlated");
    check(correlateReplay({}, paths).status == Status::Unverified, "unparsed replay was correlated");
}

int wmain(int argc, wchar_t** argv) try {
    auto header = std::vector<uint8_t>{'P','B','D','E','M','S','2',0,0,0,0,0,0,0,0,0};
    std::vector<uint8_t> packet;
    size_t bit = 0;
    const auto pushBits = [&](unsigned value, unsigned width) {
        for (unsigned i = 0; i < width; ++i, ++bit) {
            if (bit % 8 == 0) packet.push_back(0);
            packet.back() |= static_cast<uint8_t>(((value >> i) & 1u) << (bit % 8));
        }
    };
    for (unsigned initial : {1u, 0u}) {
        pushBits(0x2e, 6); pushBits(0x1d, 8); pushBits(10, 8);
        for (unsigned value : {8u,4u,18u,6u,8u,70u-initial,16u,2u,24u,initial}) pushBits(value, 8);
    }
    auto valid = header;
    valid.insert(valid.end(), {7,30,static_cast<uint8_t>(packet.size()+2),26,static_cast<uint8_t>(packet.size())});
    valid.insert(valid.end(), packet.begin(), packet.end());
    const auto parsed = lab::extractMapLinesFromDemBytes(valid, "valid");
    check(parsed.parsedOk && parsed.events.size() == 2, "synthetic MapLine packet failed");
    check(parsed.events[0].initial && parsed.events[1].dx == 1 && parsed.events[1].dtTicks == 0 &&
          parsed.players.at(4).sameTickZeroDtCount == 1, "MapLine order or coordinate deltas lost");
    auto overflow = header;
    overflow.insert(overflow.end(), {7,0,255,255,255,255,255,255,255,255,255,1});
    check(!lab::extractMapLinesFromDemBytes(overflow, "overflow").parsedOk, "outer size overflow accepted");
    auto snappy = header;
    snappy.insert(snappy.end(), {71,0,4,1,4,1,2});
    check(!lab::extractMapLinesFromDemBytes(snappy, "snappy").parsedOk, "Snappy length overrun accepted");
    auto protobuf = header;
    protobuf.insert(protobuf.end(), {7,0,11,26,255,255,255,255,255,255,255,255,255,1});
    check(!lab::extractMapLinesFromDemBytes(protobuf, "protobuf").parsedOk, "protobuf size overflow accepted");
    checkReplayCorrelation();
    if (argc > 1) {
        const auto r = lab::extractMapLinesFromDem(argv[1]);
        if (!r.parsedOk) throw std::runtime_error(r.errorMessage);
        check(r.events.size() == 89, "historical fixture must contain 89 MapLine messages");
    }
    const auto path = fs::temp_directory_path() / (L"lab_zip_" + std::to_wstring(GetCurrentProcessId()) + L".zip");
    struct Cleanup { fs::path p; ~Cleanup() { std::error_code ec; fs::remove(p,ec); } } cleanup{path};
    lab::ZipWriter zip;
    check(lab::ZipWriter::computeCrc32(reinterpret_cast<const uint8_t*>("123456789"),9) == 0xcbf43926, "invalid CRC-32");
    bool rejected = false;
    try { zip.addText("a/../outside", "abc"); } catch (const std::invalid_argument&) { rejected = true; }
    check(rejected, "invalid ZIP path accepted");
    zip.addText("evidence/empty.txt", "");
    zip.addText(u8"evidence/đường.txt", "123456789");
    std::string error;
    check(zip.writeArchive(path.wstring(),error), "ZIP write failed");
    std::ifstream f(path,std::ios::binary);
    const std::vector<uint8_t> archive{std::istreambuf_iterator<char>(f),{}};
    const auto le = [&](size_t p,unsigned n) { uint32_t v=0; for(unsigned i=0;i<n;++i) v|=uint32_t(archive.at(p+i))<<(8*i); return v; };
    const auto end=archive.size()-22, central=static_cast<size_t>(le(end+16,4));
    check(le(end,4)==0x06054b50 && le(end+10,2)==2 && central+le(end+12,4)==end, "invalid end record");
    const auto second=central+46+le(central+28,2), local=static_cast<size_t>(le(second+42,4));
    check(le(central,4)==0x02014b50 && le(second,4)==0x02014b50 && le(local,4)==0x04034b50, "bad directory offsets");
    check(le(second+8,2)==0x800 && le(second+16,4)==0xcbf43926 && le(local+14,4)==0xcbf43926, "UTF-8 flag or checksum missing");
    const auto dir = path.wstring() + L".session";
    struct RemoveSession { fs::path p; ~RemoveSession() { std::error_code ec; fs::remove_all(p, ec); } } sessionCleanup{dir};
    lab::LabSessionLogger logger;
    check(lab::writeResearchReport(dir, logger, {}, error), "initial research report failed");
    const auto dem = fs::path(dir)/"fixture.dem";
    std::ofstream replay(dem,std::ios::binary);
    replay.write(reinterpret_cast<const char*>(valid.data()), static_cast<std::streamsize>(valid.size())); replay.close();
    check(replay.good(), "fixture replay could not be saved");
    check(lab::importResearchReplay(dir, dem.wstring(), error), "offline replay import failed");
    std::ifstream findings(fs::path(dir)/"FINDINGS.json", std::ios::binary);
    const std::string report{std::istreambuf_iterator<char>(findings), {}};
    check(report.find("\"server_mapline_messages\":2") != report.npos && report.find("\"correspondence\":\"unverified\"") != report.npos,
          "regenerated report lost replay count or provenance");
    check(!lab::importResearchReplay(dir, (fs::path(dir)/"visual_timing.json").wstring(), error), "non-DEM input accepted");
    const auto resultZip = path.wstring() + L".packaged";
    const Cleanup archiveCleanup{resultZip};
    check(lab::packageResearchSession(dir, resultZip, error), "package regeneration failed");
    std::ifstream packaged(resultZip,std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(packaged), {}};
    check(bytes.find("\x50\x42\x44\x45\x4d\x53\x32") == bytes.npos && bytes.find("maplines.csv") != bytes.npos,
          "archive omitted extracted replay evidence or included raw replay");
    return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
