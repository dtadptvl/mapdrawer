#include "lab_logger.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace fs = std::filesystem;

namespace lab {

namespace {

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8]{};
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

std::string csvEscape(const std::string& s) {
    if (s.find_first_of(",\"\r\n") == std::string::npos) {
        return s;
    }
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\"\"";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

double clamp_val(double v, double lo, double hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

double percentileSorted(const std::vector<double>& sorted, double p) {
    if (sorted.empty()) return 0.0;
    const double idx = clamp_val(p, 0.0, 1.0) * static_cast<double>(sorted.size() - 1);
    const size_t lo = static_cast<size_t>(std::floor(idx));
    const size_t hi = std::min(sorted.size() - 1, lo + 1);
    const double frac = idx - static_cast<double>(lo);
    return sorted[lo] * (1.0 - frac) + sorted[hi] * frac;
}

} // namespace

void LabSessionLogger::reset(const SessionExportMeta& meta) {
    m_meta = meta;
    m_rows.clear();
    m_trials.clear();
}

void LabSessionLogger::reserveEvents(size_t n) {
    m_rows.reserve(n);
}

void LabSessionLogger::appendEvent(LoggedEventRow row) {
    m_rows.push_back(std::move(row));
}

void LabSessionLogger::appendTrialResult(TrialResult res) {
    m_trials.push_back(std::move(res));
}

TrialResult LabSessionLogger::finalizeTrialStats(const TrialSpec& spec,
                                                 std::vector<LoggedEventRow>& sessionRows,
                                                 size_t startIndex,
                                                 size_t endIndex,
                                                 bool completed,
                                                 const std::string& abortReason,
                                                 double startUs,
                                                 double endUs) {
    TrialResult res;
    res.spec = spec;
    res.completed = completed;
    res.abortReason = abortReason;
    res.startTimestampUs = startUs;
    res.endTimestampUs = endUs;
    res.actualDurationMs = std::max(0.0, (endUs - startUs) / 1000.0);

    std::vector<double> absJitters;
    double jitterSum = 0.0;
    double moveIvSumUs = 0.0;
    int moveIvCount = 0;
    double velSum = 0.0;
    int velCount = 0;

    for (size_t i = startIndex; i < endIndex && i < sessionRows.size(); ++i) {
        LoggedEventRow& row = sessionRows[i];
        row.trialAborted = completed ? 0 : 1;

        if (row.eventType != LabEventType::DwellNoop && row.suppressedDuplicate == 0 && row.sendInputResult >= 0) {
            ++res.eventsAttempted;
            if (row.sendInputResult > 0) ++res.eventsSucceeded;
            else ++res.eventsFailed;
        }
        if (row.duplicateCoord != 0) ++res.duplicateMoveCount;
        if (row.suppressedDuplicate != 0) ++res.suppressedDuplicateCount;

        if (row.eventType != LabEventType::DwellNoop && row.suppressedDuplicate == 0) {
            jitterSum += row.schedulingJitterUs;
            const double aj = std::abs(row.schedulingJitterUs);
            absJitters.push_back(aj);
            res.jitterMaxUs = std::max(res.jitterMaxUs, aj);
        }

        const bool isDrawMove = (row.eventType == LabEventType::MoveDraw ||
                                 row.eventType == LabEventType::MoveLanding ||
                                 row.eventType == LabEventType::MoveRetrace);
        if (isDrawMove && row.suppressedDuplicate == 0 && row.sendInputResult > 0 && row.actualIntervalUs > 0.0) {
            moveIvSumUs += row.actualIntervalUs;
            ++moveIvCount;
            if (row.actualDisplacementPx > 0.0) {
                velSum += row.actualVelocityPxS;
                ++velCount;
            }
        }
    }

    if (!absJitters.empty()) {
        std::sort(absJitters.begin(), absJitters.end());
        res.jitterMeanUs = jitterSum / static_cast<double>(absJitters.size());
        res.jitterP95Us = percentileSorted(absJitters, 0.95);
    }
    if (moveIvCount > 0) {
        res.actualMoveIntervalMeanMs = (moveIvSumUs / static_cast<double>(moveIvCount)) / 1000.0;
    }
    if (velCount > 0) {
        res.actualVelocityMeanPxS = velSum / static_cast<double>(velCount);
    }
    return res;
}

bool LabSessionLogger::exportFiles(const std::wstring& outputDir,
                                   std::wstring& outCsvPath,
                                   std::wstring& outJsonPath,
                                   std::string& outError) const {
    std::error_code ec;
    fs::path dirPath(outputDir);
    fs::create_directories(dirPath, ec);
    if (ec) {
        outError = "Failed to create output directory: " + ec.message();
        return false;
    }

    const std::wstring stem = std::wstring(m_meta.runId.begin(), m_meta.runId.end());
    fs::path csvFile = dirPath / (stem + L"_events.csv");
    fs::path jsonFile = dirPath / (stem + L"_session.json");

    {
        std::ofstream f(csvFile, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) {
            outError = "Failed to open CSV output file.";
            return false;
        }
        f << "experiment_id,trial_id,stroke_id,event_id,event_type,"
             "scheduled_timestamp_us,actual_timestamp_us,post_send_timestamp_us,"
             "screen_x,screen_y,absolute_x,absolute_y,delta_x,delta_y,"
             "ctrl_state,lmb_state,sendinput_result,"
             "scheduling_jitter_us,actual_interval_us,actual_displacement_px,actual_velocity_px_s,"
             "intended_x,intended_y,rounding_error_px,duplicate_coord,suppressed_duplicate,"
             "point_role,phase_offset_ms,batch_order_index,trial_aborted\n";

        f << std::fixed;
        for (const auto& r : m_rows) {
            f << csvEscape(r.experimentId) << ','
              << r.trialId << ','
              << r.strokeId << ','
              << r.eventId << ','
              << eventTypeName(r.eventType) << ','
              << std::setprecision(2) << r.scheduledTimestampUs << ','
              << std::setprecision(2) << r.actualTimestampUs << ','
              << std::setprecision(2) << r.postSendTimestampUs << ','
              << r.screenX << ','
              << r.screenY << ','
              << r.absoluteX << ','
              << r.absoluteY << ','
              << r.deltaX << ','
              << r.deltaY << ','
              << r.ctrlState << ','
              << r.lmbState << ','
              << r.sendInputResult << ','
              << std::setprecision(2) << r.schedulingJitterUs << ','
              << std::setprecision(2) << r.actualIntervalUs << ','
              << std::setprecision(4) << r.actualDisplacementPx << ','
              << std::setprecision(2) << r.actualVelocityPxS << ','
              << std::setprecision(3) << r.intendedX << ','
              << std::setprecision(3) << r.intendedY << ','
              << std::setprecision(4) << r.roundingErrorPx << ','
              << r.duplicateCoord << ','
              << r.suppressedDuplicate << ','
              << csvEscape(r.pointRole) << ','
              << std::setprecision(3) << r.phaseOffsetMs << ','
              << r.batchOrderIndex << ','
              << r.trialAborted << '\n';
        }
        f.close();
        if (!f.good()) {
            outError = "Failed while writing CSV output file.";
            return false;
        }
    }

    {
        std::ofstream f(jsonFile, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) {
            outError = "Failed to open JSON output file.";
            return false;
        }
        f << std::fixed;
        f << "{\n";
        f << "  \"schema_version\": \"sampling_lab_1\",\n";
        f << "  \"run_id\": \"" << jsonEscape(m_meta.runId) << "\",\n";
        f << "  \"started_utc\": \"" << jsonEscape(m_meta.startedUtc) << "\",\n";
        f << "  \"qpc_frequency_hz\": " << m_meta.qpcFrequencyHz << ",\n";

        // Calibration
        f << "  \"calibration\": {\n";
        f << "    \"valid\": " << (m_meta.calibration.valid ? "true" : "false") << ",\n";
        f << "    \"side\": \"" << (m_meta.calibration.side == md::MinimapSide::Left ? "left" : "right") << "\",\n";
        f << "    \"ref_client_width\": " << m_meta.calibration.refClientWidth << ",\n";
        f << "    \"ref_client_height\": " << m_meta.calibration.refClientHeight << ",\n";
        f << "    \"target_rect\": {\"left\": " << m_meta.targetRect.left
          << ", \"top\": " << m_meta.targetRect.top
          << ", \"right\": " << m_meta.targetRect.right
          << ", \"bottom\": " << m_meta.targetRect.bottom
          << ", \"width\": " << m_meta.targetRect.width()
          << ", \"height\": " << m_meta.targetRect.height() << "}\n";
        f << "  },\n";

        // Environment metadata
        f << "  \"environment\": {\n";
        f << "    \"settings_provenance\": \"User settings or defaults; FPS, latency, lobby type, display mode and transport not independently verified.\",\n";
        f << "    \"target_fps\": " << m_meta.environment.targetFps << ",\n";
        f << "    \"lobby_type\": \"" << lobbyTypeName(m_meta.environment.lobbyType) << "\",\n";
        f << "    \"network_latency_ms\": " << m_meta.environment.networkLatencyMs << ",\n";
        f << "    \"minimap_width_px\": " << m_meta.environment.minimapWidthPx << ",\n";
        f << "    \"minimap_height_px\": " << m_meta.environment.minimapHeightPx << ",\n";
        f << "    \"display_width_px\": " << m_meta.environment.displayWidthPx << ",\n";
        f << "    \"display_height_px\": " << m_meta.environment.displayHeightPx << ",\n";
        f << "    \"window_mode\": \"" << windowModeName(m_meta.environment.windowMode) << "\",\n";
        f << "    \"input_transport\": \"" << inputTransportName(m_meta.environment.inputTransport) << "\",\n";
        f << "    \"observer_perspective\": \"" << observerPerspectiveName(m_meta.environment.observerPerspective) << "\",\n";
        f << "    \"notes\": \"" << jsonEscape(m_meta.environment.notes) << "\"\n";
        f << "  },\n";

        // Scheduler self-check
        f << "  \"scheduler_validation\": {\n";
        f << "    \"qpc_frequency_hz\": " << m_meta.schedulerCheck.qpcFrequencyHz << ",\n";
        f << "    \"target_interval_ms\": " << std::setprecision(3) << m_meta.schedulerCheck.targetIntervalMs << ",\n";
        f << "    \"sample_count\": " << m_meta.schedulerCheck.sampleCount << ",\n";
        f << "    \"mean_error_us\": " << std::setprecision(2) << m_meta.schedulerCheck.meanErrorUs << ",\n";
        f << "    \"p50_abs_error_us\": " << std::setprecision(2) << m_meta.schedulerCheck.p50AbsErrorUs << ",\n";
        f << "    \"p95_abs_error_us\": " << std::setprecision(2) << m_meta.schedulerCheck.p95AbsErrorUs << ",\n";
        f << "    \"p99_abs_error_us\": " << std::setprecision(2) << m_meta.schedulerCheck.p99AbsErrorUs << ",\n";
        f << "    \"max_abs_error_us\": " << std::setprecision(2) << m_meta.schedulerCheck.maxAbsErrorUs << "\n";
        f << "  },\n";

        // Base configuration snapshot
        f << "  \"config\": {\n";
        f << "    \"experiment\": \"" << experimentShortName(m_meta.baseConfig.experiment) << "\",\n";
        f << "    \"orientation\": \"" << orientationName(m_meta.baseConfig.orientation) << "\",\n";
        f << "    \"reverse_direction\": " << (m_meta.baseConfig.reverseDirection ? "true" : "false") << ",\n";
        f << "    \"emit_duplicate_coords\": " << (m_meta.baseConfig.emitDuplicateCoords ? "true" : "false") << ",\n";
        f << "    \"repetitions\": " << m_meta.baseConfig.repetitions << ",\n";
        f << "    \"inter_trial_pause_ms\": " << m_meta.baseConfig.interTrialPauseMs << ",\n";
        f << "    \"randomize_order\": " << (m_meta.baseConfig.randomizeOrder ? "true" : "false") << ",\n";
        f << "    \"randomize_phase_offset\": " << (m_meta.baseConfig.randomizePhaseOffset ? "true" : "false") << ",\n";
        f << "    \"max_phase_offset_ms\": " << std::setprecision(3) << m_meta.baseConfig.maxPhaseOffsetMs << ",\n";
        f << "    \"seed\": " << m_meta.baseConfig.seed << ",\n";
        f << "    \"sweep_param\": \"" << sweepParamName(m_meta.baseConfig.sweepParam) << "\"\n";
        f << "  },\n";

        // Trials + intended geometry & vertices
        f << "  \"trials\": [\n";
        for (size_t ti = 0; ti < m_trials.size(); ++ti) {
            const auto& t = m_trials[ti];
            f << "    {\n";
            f << "      \"experiment_id\": \"" << jsonEscape(t.spec.experimentId) << "\",\n";
            f << "      \"trial_id\": " << t.spec.trialId << ",\n";
            f << "      \"batch_order_index\": " << t.spec.batchOrderIndex << ",\n";
            f << "      \"condition_index\": " << t.spec.conditionIndex << ",\n";
            f << "      \"repetition_index\": " << t.spec.repetitionIndex << ",\n";
            f << "      \"condition_label\": \"" << jsonEscape(t.spec.conditionLabel) << "\",\n";
            f << "      \"sweep_param\": \"" << jsonEscape(t.spec.sweepParamName) << "\",\n";
            f << "      \"sweep_value\": " << std::setprecision(4) << t.spec.sweepValue << ",\n";
            f << "      \"phase_offset_ms\": " << std::setprecision(3) << t.spec.phaseOffsetMs << ",\n";
            f << "      \"velocity_px_s\": " << std::setprecision(2) << t.spec.params.velocityPxPerSec << ",\n";
            f << "      \"event_interval_ms\": " << std::setprecision(3) << t.spec.params.eventIntervalMs << ",\n";
            f << "      \"event_displacement_px\": " << std::setprecision(3) << t.spec.params.eventDisplacementPx << ",\n";
            f << "      \"zigzag_vertex_interval_ms\": " << std::setprecision(3) << t.spec.params.zigzagVertexIntervalMs << ",\n";
            f << "      \"zigzag_spacing_px\": " << t.spec.params.zigzagSpacingPx << ",\n";
            f << "      \"zigzag_amplitude_px\": " << t.spec.params.zigzagAmplitudePx << ",\n";
            f << "      \"zigzag_cycles\": " << t.spec.params.zigzagCycles << ",\n";
            f << "      \"vertex_dwell_ms\": " << t.spec.params.vertexDwellMs << ",\n";
            f << "      \"zigzag_steps_per_segment\": " << t.spec.params.zigzagStepsPerSegment << ",\n";
            f << "      \"impulse_duration_ms\": " << t.spec.params.impulseDurationMs << ",\n";
            f << "      \"repeat_impulse_peak\": " << (t.spec.params.repeatImpulsePeak ? "true" : "false") << ",\n";
            f << "      \"phase_after_lmb_down\": " << (t.spec.params.phaseAfterLmbDown ? "true" : "false") << ",\n";
            f << "      \"emit_duplicate_coords\": " << (t.spec.params.emitDuplicateCoords ? "true" : "false") << ",\n";
            f << "      \"endpoint_mode\": \"" << endpointModeName(t.spec.params.endpointMode) << "\",\n";
            f << "      \"endpoint_dwell_ms\": " << std::setprecision(2) << t.spec.params.endpointDwellMs << ",\n";
            f << "      \"landing_zone_px\": " << std::setprecision(2) << t.spec.params.landingZonePx << ",\n";
            f << "      \"retrace_dist_px\": " << std::setprecision(2) << t.spec.params.retraceDistPx << ",\n";
            f << "      \"ctrl_down_settle_ms\": " << std::setprecision(2) << t.spec.params.ctrlDownSettleMs << ",\n";
            f << "      \"lmb_down_settle_ms\": " << std::setprecision(2) << t.spec.params.lmbDownSettleMs << ",\n";
            f << "      \"pen_up_move_delay_ms\": " << std::setprecision(2) << t.spec.params.penUpMoveDelayMs << ",\n";
            f << "      \"hold_ctrl_throughout\": " << (t.spec.params.holdCtrlThroughout ? "true" : "false") << ",\n";
            f << "      \"completed\": " << (t.completed ? "true" : "false") << ",\n";
            f << "      \"abort_reason\": \"" << jsonEscape(t.abortReason) << "\",\n";
            f << "      \"start_timestamp_us\": " << std::setprecision(2) << t.startTimestampUs << ",\n";
            f << "      \"end_timestamp_us\": " << std::setprecision(2) << t.endTimestampUs << ",\n";
            f << "      \"scheduled_duration_ms\": " << std::setprecision(3) << t.spec.totalScheduledDurationMs << ",\n";
            f << "      \"actual_duration_ms\": " << std::setprecision(3) << t.actualDurationMs << ",\n";
            f << "      \"events_attempted\": " << t.eventsAttempted << ",\n";
            f << "      \"events_succeeded\": " << t.eventsSucceeded << ",\n";
            f << "      \"events_failed\": " << t.eventsFailed << ",\n";
            f << "      \"duplicate_move_count\": " << t.duplicateMoveCount << ",\n";
            f << "      \"suppressed_duplicate_count\": " << t.suppressedDuplicateCount << ",\n";
            f << "      \"jitter_mean_us\": " << std::setprecision(2) << t.jitterMeanUs << ",\n";
            f << "      \"jitter_p95_us\": " << std::setprecision(2) << t.jitterP95Us << ",\n";
            f << "      \"jitter_max_us\": " << std::setprecision(2) << t.jitterMaxUs << ",\n";
            f << "      \"actual_move_interval_mean_ms\": " << std::setprecision(3) << t.actualMoveIntervalMeanMs << ",\n";
            f << "      \"actual_velocity_mean_px_s\": " << std::setprecision(2) << t.actualVelocityMeanPxS << ",\n";

            f << "      \"intended_vertices\": [";
            for (size_t vi = 0; vi < t.spec.intendedVertices.size(); ++vi) {
                const auto& v = t.spec.intendedVertices[vi];
                if (vi > 0) f << ", ";
                f << "{\"stroke_id\": " << v.strokeId
                  << ", \"vertex_index\": " << v.vertexIndex
                  << ", \"intended_x\": " << std::setprecision(3) << v.intendedX
                  << ", \"intended_y\": " << std::setprecision(3) << v.intendedY
                  << ", \"screen_x\": " << v.screenX
                  << ", \"screen_y\": " << v.screenY
                  << ", \"scheduled_offset_us\": " << std::setprecision(2) << v.scheduledOffsetUs
                  << ", \"role\": \"" << jsonEscape(v.role) << "\"}";
            }
            f << "]\n";
            f << "    }" << (ti + 1 < m_trials.size() ? "," : "") << "\n";
        }
        f << "  ]\n";
        f << "}\n";

        f.close();
        if (!f.good()) {
            outError = "Failed while writing JSON output file.";
            return false;
        }
    }

    outCsvPath = csvFile.wstring();
    outJsonPath = jsonFile.wstring();
    return true;
}

} // namespace lab
