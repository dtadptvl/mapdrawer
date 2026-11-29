#pragma once

#include "lab_types.hpp"
#include <string>
#include <vector>

namespace lab {

struct SessionExportMeta {
    std::string runId;
    std::string startedUtc;
    int64_t qpcFrequencyHz = 0;
    md::CalibrationData calibration;
    md::ScreenRect targetRect;
    EnvironmentMetadata environment;
    ExperimentConfig baseConfig;
    SchedulerValidationReport schedulerCheck;
};

// In-memory trace collector for high-resolution zero-disk-I/O logging during trials.
class LabSessionLogger {
public:
    void reset(const SessionExportMeta& meta);

    void reserveEvents(size_t n);
    void appendEvent(LoggedEventRow row);
    void appendTrialResult(TrialResult res);

    // Computes per-trial derived stats (jitter mean/p95/max, actual intervals/deltas/velocity).
    static TrialResult finalizeTrialStats(const TrialSpec& spec,
                                          std::vector<LoggedEventRow>& sessionRows,
                                          size_t startIndex,
                                          size_t endIndex,
                                          bool completed,
                                          const std::string& abortReason,
                                          double startUs,
                                          double endUs);

    bool exportFiles(const std::wstring& outputDir,
                     std::wstring& outCsvPath,
                     std::wstring& outJsonPath,
                     std::string& outError) const;

    const std::vector<LoggedEventRow>& rows() const { return m_rows; }
    std::vector<LoggedEventRow>& mutableRows() { return m_rows; }
    const std::vector<TrialResult>& trials() const { return m_trials; }
    const SessionExportMeta& meta() const { return m_meta; }

private:
    SessionExportMeta m_meta;
    std::vector<LoggedEventRow> m_rows;
    std::vector<TrialResult> m_trials;
};

} // namespace lab
