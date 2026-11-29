#pragma once

#include "lab_capture.hpp"
#include "lab_types.hpp"

#include <string>
#include <vector>

namespace lab {

struct VisualStrokeMetrics {
    int strokeId = 0;
    double intendedLengthPx = 0.0;
    double strokeCompletenessRatio = 0.0;
    double missingInitialPx = 0.0;
    double missingTerminalPx = 0.0;
    double endpointErrorPx = 0.0;
    double retainedVertexPct = -1.0;
    double cornerDeviationPx = -1.0;
    double amplitudeRetentionPct = -1.0;
    bool unintendedConnectorAfterPrev = false;
    bool missingWholeStroke = false;
};

struct VisualTrialMetrics {
    int trialId = 0;
    std::string experimentId;
    bool captureValid = false;
    std::string captureMethod;
    std::string invalidReason;
    double captureDelayMs = 0.0;
    double baselineContaminationRatio = 0.0;
    bool contaminationDetected = false;
    int detectedInkPixels = 0;

    // Aggregated across strokes in the trial
    double strokeCompletenessRatio = 0.0;
    double missingInitialPx = 0.0;
    double missingTerminalPx = 0.0;
    double endpointErrorPx = 0.0;
    double retainedVertexPct = -1.0;
    double cornerDeviationPx = -1.0;
    double amplitudeRetentionPct = -1.0;
    int unintendedConnectors = 0;
    int missingStrokes = 0;
    bool fadeWarning = false;

    std::vector<VisualStrokeMetrics> strokes;
};

// Evaluates captured post-trial minimap image (plus optional pre-trial clean baseline)
// against `spec` inside `targetRect`, returning quantitative metrics and optionally
// producing an annotated diagnostic overlay PNG image in `outOverlayImg`.
VisualTrialMetrics evaluateVisualTrial(const TrialSpec& spec,
                                       const md::ScreenRect& targetRect,
                                       const CapturedImage& afterImg,
                                       const CapturedImage* preBaselineImg,
                                       const CapturedImage* sessionCleanBaseline,
                                       double captureDelayMs,
                                       CapturedImage* outOverlayImg = nullptr);

// Generates self-contained intended-geometry SVG reference markup for a group of trials.
std::string generateIntendedReferenceSvg(const std::vector<TrialSpec>& trials,
                                         const md::ScreenRect& targetRect,
                                         const std::string& title,
                                         int scale = 3);

// Renders a crisp lossless PNG reference bitmap for the intended geometry of `trials`.
CapturedImage renderIntendedReferencePng(const std::vector<TrialSpec>& trials,
                                         const md::ScreenRect& targetRect,
                                         const std::wstring& title,
                                         int scale = 2);

} // namespace lab
