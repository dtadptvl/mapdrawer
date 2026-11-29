#pragma once

#include "lab_visual.hpp"

#include <optional>
#include <utility>

namespace lab {

struct SamplingInterval {
    double low = 0.0;
    double high = 0.0;
};

struct SamplingTrialError {
    int trialId = 0;
    std::string pattern;
    double fitRmsePx = 0.0;
    std::optional<double> trialHoldoutRmsePx;
    std::optional<double> patternHoldoutRmsePx;
};

struct SamplingCandidate {
    std::string model;
    double periodMs = 0.0;
    double distancePx = 0.0;
    double phaseMs = 0.0;
    double jitterFraction = 0.0;
    double fitRmsePx = 0.0;
    std::optional<double> trialHoldoutRmsePx;
    std::optional<double> patternHoldoutRmsePx;
    std::optional<SamplingInterval> trialHoldout95Px;
    std::optional<SamplingInterval> patternHoldout95Px;
    std::optional<SamplingInterval> trialHoldoutDeltaToBest95Px;
    std::optional<SamplingInterval> patternHoldoutDeltaToBest95Px;
    std::optional<SamplingInterval> period95Ms;
    std::optional<SamplingInterval> distance95Px;
    std::optional<SamplingInterval> alignmentSensitivityRmsePx;
    std::optional<double> renderSensitivityRmsePx;
    std::optional<double> noiseSensitivityRmsePx;
    std::optional<double> postDispatchSensitivityRmsePx;
    std::vector<SamplingTrialError> trials;
};

struct SamplingPredictionOverlay {
    struct Stroke {
        int strokeId = 0;
        std::vector<VisualPoint> observed;
        std::vector<VisualPoint> dispatched;
        std::vector<std::vector<VisualPoint>> predicted;
    };
    int trialId = 0;
    std::string split;
    std::vector<Stroke> strokes;
};

struct SamplingCurvePoint {
    std::string model;
    double periodMs = 0.0;
    double fitRmsePx = 0.0;
    std::optional<double> trialHoldoutRmsePx;
    std::optional<double> patternHoldoutRmsePx;
};

struct SamplingAnalysis {
    std::size_t observedTrialCount = 0;
    std::size_t excludedTrialCount = 0;
    std::size_t patternCount = 0;
    std::string conclusion;
    std::vector<SamplingCandidate> candidates;
    std::vector<SamplingCandidate> periodContrast;
    std::vector<SamplingCurvePoint> intervalCurve;
    std::vector<SamplingPredictionOverlay> overlays;
    std::vector<std::pair<int, std::string>> exclusions;
};

SamplingAnalysis analyzeSampling(const std::vector<TrialResult>& trials,
                                 const std::vector<LoggedEventRow>& events,
                                 const std::vector<VisualTrialMetrics>& visual);
std::string samplingFindingsJson(const SamplingAnalysis& analysis);
bool writeSamplingArtifacts(const std::wstring& sessionDir,
                            const SamplingAnalysis& analysis,
                            std::string& error);

}
