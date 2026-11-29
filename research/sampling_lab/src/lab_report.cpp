#include "lab_report.hpp"
#include "lab_replay.hpp"
#include "lab_sampling.hpp"
#include "lab_zip.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>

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
    std::string proportion95Json() const {
        if (!n) return "null";
        const double count = static_cast<double>(n), p = sum / count, z = 1.95996398454;
        const double scale = 1.0 + z * z / count;
        const double center = (p + z * z / (2.0 * count)) / scale;
        const double margin = z * std::sqrt((p * (1.0 - p) + z * z / (4.0 * count)) / count) / scale;
        return "[" + number(std::max(0.0, center - margin)) + ',' + number(std::min(1.0, center + margin)) + ']';
    }
    std::string text() const {
        if (!n) return "—";
        std::ostringstream s;
        s << std::fixed << std::setprecision(2) << sum / static_cast<double>(n) << " [" << low << ", " << high << ']';
        return s.str();
    }
};
constexpr const char* metrics[] = {"visible_fraction", "missing_terminal_px", "vertex_retention_pct", "missing_strokes", "connectors", "first_stroke_fraction", "last_stroke_fraction", "endpoint_visible_within_2px", "peak_amplitude_retention_pct"};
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
std::string validateReplayGeometry(const fs::path& predictionPath,
                                   const ReplayCorrelationResult& correlation, std::string& csv) {
    if (correlation.status != ReplayCorrelationStatus::GeometryMatched || !fs::is_regular_file(predictionPath)) return "null";
    using Point = std::array<double, 2>;
    using Key = std::pair<int, int>;
    std::map<Key, std::vector<Point>> mapped;
    for (const auto& stroke : correlation.strokes) {
        auto& path = mapped[{stroke.trialId, stroke.strokeId}];
        for (const auto& point : stroke.points) path.push_back({point.screenX, point.screenY});
    }
    std::map<std::tuple<std::string, std::string, Key>, std::vector<Point>> predictions;
    std::ifstream input(predictionPath);
    std::string line;
    if (!std::getline(input, line) || line != "split,model,trial_id,stroke_id,point_index,screen_x,screen_y") return "null";
    while (std::getline(input, line)) {
        std::istringstream row(line);
        std::array<std::string, 7> cells;
        bool parsed = true;
        for (auto& cell : cells) if (!std::getline(row, cell, ',')) { parsed = false; break; }
        if (!parsed || (cells[0] != "pattern_holdout" && cells[0] != "trial_holdout") ||
            cells[1].empty() || cells[1].find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-.") != std::string::npos) continue;
        try {
            const Key key{std::stoi(cells[2]), std::stoi(cells[3])};
            if (!mapped.count(key)) continue;
            auto& path = predictions[{cells[0], cells[1], key}];
            const double x = std::stod(cells[5]), y = std::stod(cells[6]);
            if (std::stoi(cells[4]) >= 0 && static_cast<size_t>(std::stoi(cells[4])) == path.size() &&
                path.size() < 10000 && std::isfinite(x) && std::isfinite(y)) path.push_back({x,y});
        } catch (const std::logic_error&) { continue; }
    }
    const auto mse = [](const std::vector<Point>& from, const std::vector<Point>& to) {
        double sum = 0;
        for (const auto& p : from) {
            double nearest = std::numeric_limits<double>::infinity();
            for (size_t i = 0; i < to.size(); ++i) {
                const auto& a = to[i == 0 ? 0 : i - 1];
                const auto& b = to[i];
                const double x = b[0] - a[0], y = b[1] - a[1], d = x*x + y*y;
                const double t = d > 0.0 ? std::clamp(((p[0]-a[0])*x + (p[1]-a[1])*y) / d, 0.0, 1.0) : 0.0;
                const double dx = p[0] - a[0] - t*x, dy = p[1] - a[1] - t*y;
                nearest = std::min(nearest, dx*dx + dy*dy);
            }
            sum += nearest;
        }
        return sum / static_cast<double>(from.size());
    };
    std::ostringstream details, json;
    std::map<std::pair<std::string, std::string>, Metric> groups;
    details << "split,model,trial_id,stroke_id,replay_points,prediction_points,symmetric_rmse_px\n";
    for (const auto& [key, path] : predictions) {
        const auto& [split, model, ids] = key;
        const auto& observed = mapped.at(ids);
        if (observed.size() < 2 || path.size() < 2 || observed.size() * path.size() > 1000000) continue;
        const double error = std::sqrt((mse(observed, path) + mse(path, observed)) * 0.5);
        groups[{split, model}].observe(error);
        details << split << ',' << model << ',' << ids.first << ',' << ids.second << ',' << observed.size() << ',' << path.size() << ',' << number(error) << '\n';
    }
    if (groups.empty()) return "null";
    csv = details.str();
    json << "{\"scope\":\"geometry only; matched strokes with nonempty held-out predictions; not a cadence estimate\",\"models\":[";
    bool first = true;
    for (const auto& [key, errors] : groups) {
        if (!first) json << ',';
        first = false;
        json << "{\"split\":" << quote(key.first) << ",\"model\":" << quote(key.second) << ",\"error_px\":" << errors.json() << '}';
    }
    return json.str() + "]}";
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
    md << "# Sampling research report\n\nSampling Lab 0.3.1; build `" SAMPLING_LAB_BUILD_ID "`.\n\n";
    if (fixture) md << "**Synthetic fixture only.** No game behavior was measured.\n\n";
    md << "SendInput success measures Windows dispatch, not acceptance by Dota. Visual measurements describe visible geometry, not individual accepted events.\n\n";
    j << "{\"tool_version\":\"0.3.1\",\"build_id\":" << quote(SAMPLING_LAB_BUILD_ID) << ",\"fixture\":" << (fixture?"true":"false") << ",\"run_id\":" << quote(log.meta().runId) << ",\"trials\":[";
    std::map<std::pair<std::string,std::string>, std::array<Metric, std::size(metrics)>> groups;
    size_t valid=0, i=0, measured=0;
    for (const auto& t:log.trials()) {
        auto it=std::find_if(visuals.begin(),visuals.end(),[&](const auto& v){return v.trialId==t.spec.trialId && v.experimentId==t.spec.experimentId;});
        const std::string reason=!t.completed?"trial incomplete":(!fixture && t.eventsFailed)?"input dispatch failed":it==visuals.end()?"no capture":!it->captureValid?"invalid capture: "+it->invalidReason:it->contaminationDetected?"contaminated baseline":it->fadeWarning?"fade warning":!std::isfinite(it->strokeCompletenessRatio)||!std::isfinite(it->endpointErrorPx)?"nonfinite measurement":"";
        const bool pilot = t.spec.experimentId == "SAMPLING_CAPTURE_VALIDATION";
        if (!pilot) ++measured;
        if(i++) j << ',';
        j << "{\"id\":" << t.spec.trialId << ",\"experiment\":" << quote(t.spec.experimentId) << ",\"condition\":" << quote(t.spec.conditionLabel) << ",\"dispatch_succeeded\":" << t.eventsSucceeded << ",\"jitter_p95_us\":" << number(t.jitterP95Us) << ",\"move_interval_ms\":" << number(t.actualMoveIntervalMeanMs) << ",\"visual_exclusion\":" << quote(reason);
        if (it != visuals.end()) {
            j << ",\"capture_method\":" << quote(it->captureMethod) << ",\"capture_delay_ms\":" << number(it->captureDelayMs)
              << ",\"baseline_contamination_ratio\":" << number(it->baselineContaminationRatio)
              << ",\"detected_ink_pixels\":" << it->detectedInkPixels
              << ",\"centerline_pixels\":" << it->centerlinePixels
              << ",\"clearing_attempts\":" << it->clearingAttempts
              << ",\"extra_clearing_wait_ms\":" << it->extraClearingWaitMs
              << ",\"residual_subtracted\":" << (it->residualInk.contaminationDetected && it->captureValid ? "true" : "false")
              << ",\"residual_ink_pixels\":" << it->residualInk.residualInkPixels
              << ",\"residual_corridor_coverage\":" << number(it->residualInk.corridorCoverageRatio);
        }
        if(reason.empty()) {
            if (!pilot) ++valid;
            auto& g = groups[{t.spec.experimentId,t.spec.conditionLabel}];
            g[0].observe(it->strokeCompletenessRatio); g[1].observe(it->missingTerminalPx);
            g[2].observe(it->retainedVertexPct); g[3].observe(it->missingStrokes); g[4].observe(it->unintendedConnectors);
            g[7].observe(it->missingStrokes == 0 && it->missingTerminalPx >= 0.0 && it->missingTerminalPx <= 2.0 ? 1.0 : 0.0);
            g[8].observe(it->amplitudeRetentionPct);
            if (it->strokes.size() > 1) {
                g[5].observe(it->strokes.front().strokeCompletenessRatio);
                g[6].observe(it->strokes.back().strokeCompletenessRatio);
            }
            j << ",\"completeness_ratio\":" << number(it->strokeCompletenessRatio)
               << ",\"endpoint_error_px\":" << (it->endpointErrorPx >= 0.0 ? number(it->endpointErrorPx) : "null")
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
    md << "Usable visual trials: **" << valid << " / " << measured << "** (excluding validation strokes; see session status for skipped trials).\n\n";
    if (!valid) md << "No reliable visual evidence; sampling and endpoint behavior are undetermined.\n";
    else md << "Condition values below are means [observed min, max]; `n` counts usable trials. Compare only matched conditions.\n\n"
            << "|Experiment|Condition|n|Visible fraction|Missing terminal px|Retained vertices %|Missing strokes|Connectors|First / last visible fraction|Endpoint within 2 px|Peak amplitude %|\n"
            << "|---|---|---:|---:|---:|---:|---:|---:|---|---:|---:|\n";
    bool first = true;
    for (const auto& kv : groups) {
        const auto& g = kv.second;
        if (!first) j << ',';
        first = false;
        j << "{\"experiment\":" << quote(kv.first.first) << ",\"condition\":" << quote(kv.first.second);
        for (size_t m=0; m < std::size(metrics); ++m) j << ',' << quote(metrics[m]) << ':' << g[m].json();
        j << ",\"endpoint_visible_95_wilson\":" << g[7].proportion95Json() << '}';
        md << '|' << kv.first.first << '|' << kv.first.second << '|' << g[0].n;
        for (size_t m=0; m<5; ++m) md << '|' << g[m].text();
        md << '|' << g[5].text() << " / " << g[6].text() << '|' << g[7].text() << '|' << g[8].text() << "|\n";
    }
    j << "],\"interpretation\":[";
    const bool targeted = log.meta().baseConfig.experiment == ExperimentId::SamplingIdentification ||
                          log.meta().baseConfig.experiment == ExperimentId::SamplingEvidenceCheck;
    if (!targeted) {
        md << "\n## Competing interpretations and uncertainty\n\n";
        for (size_t k=0; k<std::size(interpretations); ++k) {
            if (k) j << ',';
            j << quote(interpretations[k]);
            md << "- " << interpretations[k] << '\n';
        }
    }
    j << "],\"client_sampling_rule\":\"undetermined\"";
    md << "\n## Excluded trials\n" << (rows.str().empty()?"None.\n":rows.str());
    if (fs::is_regular_file(dir / "session_status.txt")) {
        const auto status = load(dir / "session_status.txt");
        md << "\n## Session status\n\n```text\n" << status << "```\n";
        j << ",\"session_status\":" << quote(status);
    }
    if (targeted) {
        SamplingAnalysis analysis;
        try {
            analysis = analyzeSampling(log.trials(), log.rows(), visuals);
            if (!writeSamplingArtifacts(path, analysis, error)) throw std::runtime_error(error);
        } catch (const std::exception& ex) {
            analysis = {};
            analysis.conclusion = "Model analysis failed; raw timing and visual evidence are preserved.";
            publish(dir / "SAMPLING_MODEL_REPORT.md", "# Sampling model analysis unavailable\n\n" + analysis.conclusion + "\n\n" + ex.what() + "\n");
        }
        j << ",\"sampling_models\":" << samplingFindingsJson(analysis);
        md << "\n## Sampling interval identification\n\n" << analysis.conclusion;
        if (fixture) md << " All figures in this section are synthetic and make no claim about Dota.\n";
        md << "\n\n| Fixed-period candidate | Trial holdout RMSE (px) | Pattern holdout RMSE (px) |\n"
              "|---|---:|---:|\n";
        for (const auto& candidate : analysis.periodContrast) {
            md << '|' << candidate.periodMs << " ms|"
               << (candidate.trialHoldoutRmsePx ? number(*candidate.trialHoldoutRmsePx) : "—") << '|'
               << (candidate.patternHoldoutRmsePx ? number(*candidate.patternHoldoutRmsePx) : "—") << "|\n";
        }
        md << "\nCompare 33.33 ms, 38–40 ms, and 49–50 ms using paired trial-holdout errors; if differences include zero, these data do not distinguish the candidates. "
              "A zigzag-only batch cannot independently validate other pattern families or isolate time from distance and event frequency. "
              "No production change is justified without independent confirmation.\n"
              "\nSee [model validation and uncertainty](SAMPLING_MODEL_REPORT.md), "
              "[candidate errors](MODEL_COMPARISON.csv), and [recommended follow-up](RECOMMENDED_FOLLOWUP.md).\n";
        publish(dir / "RECOMMENDED_FOLLOWUP.md",
            "# Recommended follow-up\n\n"
            "- **Unverified:** A fixed client sampling clock. Compare timing, distance, phase and movement-driven candidates on held-out patterns and a separate session. A fitted interval is an effective geometric description, not an internal clock measurement.\n"
            "- **Tentative:** Time-based priority for sharp corners and endpoints. Consider protecting them only if the targeted matched-duration controls show a reproducible benefit across speeds and starting phases.\n"
            "- **Unverified:** Removing redundant input events. Compare identical-coordinate repeats, genuine movement and stationary dwell at equal protection duration before changing event density.\n"
            "- **Unverified:** Cross-environment stability. Repeat independently at another FPS or display mode with the same minimap calibration and research seed. Share the ZIP including rejected attempts and overlays.\n"
            "- **Verified distinction:** Several replay messages may share one tick. Replay geometry can cross-check matched strokes; it cannot establish a client sampling rate from tick spacing.\n\n"
            "No production timing constant is recommended from synthetic data, an ambiguous holdout result, or a single session.\n");
    }
    if (!fixture) {
        const auto trajectories = replayTrajectoriesFromSession(log.trials(), log.rows());
        if (!trajectories.empty()) publish(dir / "replay_trajectories.csv", replayTrajectoriesToCsv(trajectories));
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
    std::ostringstream text;     text << server << " server MapLine messages and " << r.events.size()-server << " client MapLine messages in selected replay. ";
    std::string correspondence = "unverified", correlationJson = "null", validationJson = "null";
    std::string validationCsv;
    if (fs::is_regular_file(dir / "replay_trajectories.csv")) {
        const auto trajectories = replayTrajectoriesFromCsv(load(dir / "replay_trajectories.csv"));
        const auto correlation = correlateReplay(r, trajectories);
        if (correlation.status == ReplayCorrelationStatus::GeometryMatched) {
            correspondence = "geometry_matched";
            validationJson = validateReplayGeometry(dir / "MODEL_PREDICTIONS.csv", correlation, validationCsv);
        }
        correlationJson = replayCorrelationToJson(correlation);
        text << correlation.reason << ' ';
    } else text << "No recorded comparison trajectories were available. ";
    text << "Geometric correspondence does not prove match identity, client acceptance rate, or timing. Replay tick cadence is not a client sampling frequency. ";
    const auto validationPath = dir / "REPLAY_MODEL_VALIDATION.csv";
    if (!validationCsv.empty()) {
        publish(validationPath, validationCsv);
        text << "Matched replay geometry is compared with held-out predictions in [REPLAY_MODEL_VALIDATION.csv](REPLAY_MODEL_VALIDATION.csv).";
    } else {
        fs::remove(validationPath);
        text << "No replay-backed model validation was available.";
    }
    const auto summary = replayResultToJson(r);
    const std::string evidence = "{\"correspondence\":" + quote(correspondence) + ",\"trial_correlation\":" + correlationJson +
        ",\"model_validation\":" + validationJson + ",\"server_mapline_messages\":" + std::to_string(server) + ",\"extraction\":" + summary + '}';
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
