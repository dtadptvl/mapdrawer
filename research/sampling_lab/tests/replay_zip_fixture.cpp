#include "lab_replay.hpp"
#include "lab_zip.hpp"
#include "lab_report.hpp"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
void check(bool passed, const char* reason) { if (!passed) throw std::runtime_error(reason); }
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
