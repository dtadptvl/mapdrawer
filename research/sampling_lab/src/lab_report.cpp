#include "lab_report.hpp"
#include "lab_replay.hpp"
#include "lab_zip.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

#ifndef SAMPLING_LAB_BUILD_ID
#define SAMPLING_LAB_BUILD_ID __DATE__ " " __TIME__
#endif

namespace lab {
namespace fs = std::filesystem;
namespace {
std::string quote(const std::string& s) {
    std::ostringstream o; o << '"';
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') o << '\\' << c;
        else if (c < 32) o << "\\u00" << std::hex << std::setw(2) << std::setfill('0') << unsigned(c);
        else o << c;
    }
    return o.str() + '"';
}
std::string number(double x) { return std::isfinite(x) ? std::to_string(x) : "null"; }
struct Metric {
    size_t n = 0;
    double sum = 0, low = 0, high = 0;
    void observe(double x) {
        if (!std::isfinite(x) || x < 0) return;
        low = n ? std::min(low, x) : x;
        high = n ? std::max(high, x) : x;
        sum += x; ++n;
    }
    std::string json() const {
        if (!n) return "null";
        return "{\"n\":" + std::to_string(n) + ",\"mean\":" + number(sum / static_cast<double>(n)) +
               ",\"min\":" + number(low) + ",\"max\":" + number(high) + '}';
    }
    std::string text() const {
        if (!n) return "—";
        std::ostringstream s;
        s << std::fixed << std::setprecision(2) << sum / static_cast<double>(n) << " [" << low << ", " << high << ']';
        return s.str();
    }
};
constexpr const char* metrics[] = {"visible_fraction", "missing_terminal_px", "vertex_retention_pct", "missing_strokes", "connectors", "first_stroke_fraction", "last_stroke_fraction"};
constexpr const char* interpretations[] = {
    "A — Compare visible fraction across velocities at fixed interval. High coverage of a straight line does not distinguish event-by-event retention from sparse sampling and interpolation.",
    "B — Time-only predicts interval sensitivity even at fixed displacement; distance-only predicts displacement sensitivity at matched time. Both axes responding can also reflect a hybrid filter or a rendering threshold. Treat zigzag probe results separately; geometry cannot establish accepted event counts.",
    "C — Compare vertex retention by vertex interval at matched spacing and amplitude. Range across repetitions is observed variation, not a confidence interval or proof of a sampling period.",
    "D — Compare missing terminal distance for matched-duration dwell, retrace, landing and repeated coordinates. An improvement does not imply that duplicate moves are registered unless other variables match.",
    "E — Compare missing strokes and extra connectors by transition condition. Observed differences bound this configuration only; capture effects can mimic missing strokes.",
    "F — Compare first and last visible fractions and missing strokes within sustained trials. A decline can reflect fade or throttling; a single post-trial image cannot separate them.",
    "G — Environment settings are metadata, not measured frame times or latency. Compare separate, matched sessions rather than attributing differences to environment within one session."
};
void publish(const fs::path& p, const std::string& text) {
    const fs::path tmp = p.wstring() + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot create report staging file");
    DWORD written = 0;
    const bool ok = text.size() <= MAXDWORD && WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size();
    CloseHandle(file);
    if (!ok || !MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        throw std::runtime_error("Could not publish " + p.filename().string());
    }
}
std::string load(const fs::path& p) {
    const auto attrs = GetFileAttributesW(p.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
        throw std::runtime_error("Session evidence unavailable");
    if (fs::file_size(p) > (32u << 20)) throw std::runtime_error("Oversized session metadata");
    std::ifstream f(p,std::ios::binary); if (!f) throw std::runtime_error("Session evidence unavailable");
    return {std::istreambuf_iterator<char>(f), {}};
}
void render(const fs::path& dir, const std::string& md, const std::string& json,
            const std::string& replayText, const std::string& replayJson) {
    publish(dir/"FINDINGS.json", "{\"visual_and_timing\":" + json + ",\"replay\":" + replayJson + "}\n");
    publish(dir/"SUMMARY.md", md + "\n## Replay evidence\n\n" + replayText + "\n");
}
}
bool writeResearchReport(const std::wstring& path,const LabSessionLogger& log,const std::vector<VisualTrialMetrics>& visuals,std::string& error) try {
    fs::path dir(path); fs::create_directories(dir); std::ostringstream md,j,rows;
    const bool fixture = log.meta().environment.notes.rfind("SYNTHETIC OFFLINE FIXTURE", 0) == 0;
    md << "# Sampling research report\n\nSampling Lab 0.2.0; build `" SAMPLING_LAB_BUILD_ID "`.\n\n";
    if (fixture) md << "**Synthetic fixture only.** No game behavior was measured.\n\n";
    md << "SendInput success measures Windows dispatch, not acceptance by Dota. Visual measurements describe visible geometry, not individual accepted events.\n\n";
    j << "{\"tool_version\":\"0.2.0\",\"build_id\":" << quote(SAMPLING_LAB_BUILD_ID) << ",\"fixture\":" << (fixture?"true":"false") << ",\"run_id\":" << quote(log.meta().runId) << ",\"trials\":[";
    std::map<std::pair<std::string,std::string>, std::array<Metric, std::size(metrics)>> groups;
    size_t valid=0, i=0;
    for (const auto& t:log.trials()) {
        auto it=std::find_if(visuals.begin(),visuals.end(),[&](const auto& v){return v.trialId==t.spec.trialId && v.experimentId==t.spec.experimentId;});
        const std::string reason=!t.completed?"trial incomplete":(!fixture && t.eventsFailed)?"input dispatch failed":it==visuals.end()?"no capture":!it->captureValid?"invalid capture: "+it->invalidReason:it->contaminationDetected?"contaminated baseline":it->fadeWarning?"fade warning":!std::isfinite(it->strokeCompletenessRatio)||!std::isfinite(it->endpointErrorPx)?"nonfinite measurement":"";
        if(i++) j << ',';
        j << "{\"id\":" << t.spec.trialId << ",\"experiment\":" << quote(t.spec.experimentId) << ",\"condition\":" << quote(t.spec.conditionLabel) << ",\"dispatch_succeeded\":" << t.eventsSucceeded << ",\"jitter_p95_us\":" << number(t.jitterP95Us) << ",\"move_interval_ms\":" << number(t.actualMoveIntervalMeanMs) << ",\"visual_exclusion\":" << quote(reason);
        if (it != visuals.end()) {
            j << ",\"capture_method\":" << quote(it->captureMethod) << ",\"capture_delay_ms\":" << number(it->captureDelayMs)
              << ",\"baseline_contamination_ratio\":" << number(it->baselineContaminationRatio)
              << ",\"detected_ink_pixels\":" << it->detectedInkPixels;
        }
        if(reason.empty()) {
            ++valid;
            auto& g = groups[{t.spec.experimentId,t.spec.conditionLabel}];
            g[0].observe(it->strokeCompletenessRatio); g[1].observe(it->missingTerminalPx);
            g[2].observe(it->retainedVertexPct); g[3].observe(it->missingStrokes); g[4].observe(it->unintendedConnectors);
            if (it->strokes.size() > 1) {
                g[5].observe(it->strokes.front().strokeCompletenessRatio);
                g[6].observe(it->strokes.back().strokeCompletenessRatio);
            }
            j << ",\"completeness_ratio\":" << number(it->strokeCompletenessRatio)
              << ",\"endpoint_error_px\":" << number(it->endpointErrorPx)
              << ",\"missing_initial_px\":" << number(it->missingInitialPx)
              << ",\"missing_terminal_px\":" << number(it->missingTerminalPx)
              << ",\"retained_vertex_pct\":" << (it->retainedVertexPct<0?"null":number(it->retainedVertexPct))
              << ",\"corner_deviation_px\":" << (it->cornerDeviationPx<0?"null":number(it->cornerDeviationPx))
              << ",\"amplitude_retention_pct\":" << (it->amplitudeRetentionPct<0?"null":number(it->amplitudeRetentionPct))
              << ",\"missing_strokes\":" << it->missingStrokes << ",\"connectors\":" << it->unintendedConnectors;
        } else rows << "- Trial " << t.spec.trialId << ": " << reason << '\n';
        j << '}';
    }
    j << "],\"usable_visual_trials\":" << valid << ",\"conditions\":[";
    md << "Usable visual trials: **" << valid << " / " << i << "**.\n\n";
    if (!valid) md << "No reliable visual evidence; sampling and endpoint behavior are undetermined.\n";
    else md << "Condition values below are means [observed min, max]; `n` counts usable trials. Compare only matched conditions.\n\n"
            << "|Experiment|Condition|n|Visible fraction|Missing terminal px|Retained vertices %|Missing strokes|Connectors|First / last visible fraction|\n"
            << "|---|---|---:|---:|---:|---:|---:|---:|---|\n";
    bool first = true;
    for (const auto& kv : groups) {
        const auto& g = kv.second;
        if (!first) j << ',';
        first = false;
        j << "{\"experiment\":" << quote(kv.first.first) << ",\"condition\":" << quote(kv.first.second);
        for (size_t m=0; m < std::size(metrics); ++m) j << ',' << quote(metrics[m]) << ':' << g[m].json();
        j << '}';
        md << '|' << kv.first.first << '|' << kv.first.second << '|' << g[0].n;
        for (size_t m=0; m<5; ++m) md << '|' << g[m].text();
        md << '|' << g[5].text() << " / " << g[6].text() << "|\n";
    }
    j << "],\"interpretation\":[";
    md << "\n## Competing interpretations and uncertainty\n\n";
    for (size_t k=0; k<std::size(interpretations); ++k) {
        if (k) j << ',';
        j << quote(interpretations[k]);
        md << "- " << interpretations[k] << '\n';
    }
    j << "],\"client_sampling_rule\":\"undetermined\"";
    md << "\n## Excluded trials\n" << (rows.str().empty()?"None.\n":rows.str());
    if (fs::is_regular_file(dir / "session_status.txt")) {
        const auto status = load(dir / "session_status.txt");
        md << "\n## Session status\n\n```text\n" << status << "```\n";
        j << ",\"session_status\":" << quote(status);
    }
    j << '}';
    publish(dir/"visual_timing.md",md.str()); publish(dir/"visual_timing.json",j.str());
    render(dir,md.str(),j.str(),"No associated replay evidence.","null"); return true;
} catch(const std::exception& ex){error=ex.what();return false;}

bool importResearchReplay(const std::wstring& path,const std::wstring& dem,std::string& error) try {
    fs::path dir(path), file(dem); auto md=load(dir/"visual_timing.md"), j=load(dir/"visual_timing.json");
    if (_wcsicmp(file.extension().c_str(),L".dem") || !fs::is_regular_file(file)) throw std::runtime_error("Select a regular .dem replay file");
    auto r=extractMapLinesFromDem(dem); if(!r.parsedOk) throw std::runtime_error(r.errorMessage);
    r.replayPath = file.filename().u8string();
    r.serverName.clear(); r.clientName.clear(); r.mapName.clear();
    const auto server=std::count_if(r.events.begin(),r.events.end(),[](const auto& e){return e.sourceMsg=="CDOTAUserMsg_MapLine";});
    std::ostringstream text; text << server << " server MapLine messages and " << r.events.size()-server << " client MapLine messages in selected replay. No player/trial alignment was established; these counts do not measure this session's acceptance rate.";
    const auto summary = replayResultToJson(r);
    const std::string evidence = "{\"correspondence\":\"unverified\",\"trial_correlation\":null,\"server_mapline_messages\":" +
        std::to_string(server) + ",\"extraction\":" + summary + '}';
    publish(dir/"maplines.csv", replayEventsToCsv(r));
    publish(dir/"replay.json", evidence);
    render(dir, md, j, text.str(), evidence);
    return true;
} catch(const std::exception& ex){error=ex.what();return false;}

bool packageResearchSession(const std::wstring& path,const std::wstring& zip,std::string& error) try {
    fs::path root=fs::canonical(path), requested = fs::absolute(zip);
    const auto dest = fs::weakly_canonical(requested.parent_path()) / requested.filename();
    auto relative=dest.lexically_relative(root);
    if(relative.empty() || *relative.begin() != "..") throw std::runtime_error("ZIP must be outside the session folder");
    if(!fs::is_regular_file(root/"SUMMARY.md") || !fs::is_regular_file(root/"FINDINGS.json")) throw std::runtime_error("Required report missing");
    ZipWriter z; const std::set<std::string> allowed={".csv",".json",".png",".svg",".md",".txt"};
    for(auto it=fs::recursive_directory_iterator(root);it!=fs::recursive_directory_iterator();++it){
        auto p=it->path(); auto attrs=GetFileAttributesW(p.c_str()); if(attrs==INVALID_FILE_ATTRIBUTES) throw std::runtime_error("Cannot inspect archive entry");
        if(attrs&FILE_ATTRIBUTE_REPARSE_POINT){it.disable_recursion_pending();continue;}
        if(it->is_regular_file() && allowed.count(p.extension().string()) && !z.addFileFromDisk(p.lexically_relative(root).generic_u8string(),p.wstring())) throw std::runtime_error("Could not read session artifact");
    }
    auto tmp = dest.wstring() + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    fs::create_directories(dest.parent_path());
    HANDLE stage = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (stage == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot create archive staging file");
    CloseHandle(stage);
    const bool ok = z.writeArchive(tmp,error) &&
        MoveFileExW(tmp.c_str(),dest.c_str(),MOVEFILE_WRITE_THROUGH|MOVEFILE_REPLACE_EXISTING);
    if (!ok) { DeleteFileW(tmp.c_str()); if (error.empty()) error = "Cannot replace result archive"; }
    return ok;
} catch(const std::exception& ex){error=ex.what();return false;}
}
