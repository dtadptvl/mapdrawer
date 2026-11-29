#pragma once

#include "lab_types.hpp"
#include <vector>

namespace lab {

// Computes normalized sweep parameter values when sweeping one variable in `cfg`.
std::vector<double> resolveSweepValues(const ExperimentConfig& cfg);

// Applies a single sweep value to a copy of `cfg` (isolating one variable only).
ExperimentConfig applySweepValue(const ExperimentConfig& cfg,
                                 SweepParameter param,
                                 double value);

// Generates the deterministic event schedule for a single trial within `targetRect`.
// Guarantees NO production velocity envelopes or hidden delays are injected.
TrialSpec buildTrialSpec(const ExperimentConfig& cfg,
                         const md::ScreenRect& targetRect,
                         const std::string& experimentId,
                         int trialId,
                         int conditionIndex,
                         int repetitionIndex,
                         int laneIndex,
                         int totalLanes,
                         double phaseOffsetMs,
                         const std::string& conditionLabel,
                         const std::string& sweepName,
                         double sweepValue);

// Builds an ordered batch of trials (single config, one-variable sweep,
// QuickStartMatrix, FullEmpiricalMatrix, or AutoResearchSuite) with deterministic RNG seeding.
std::vector<TrialSpec> buildExperimentBatch(const ExperimentConfig& cfg,
                                            const md::ScreenRect& targetRect);

// Builds adaptive refinement Exp C trials tightly bracketing observed vertex drop-off intervals.
std::vector<TrialSpec> buildAdaptiveExpCRefinementTrials(const ExperimentConfig& baseCfg,
                                                         const md::ScreenRect& targetRect,
                                                         double lowerMs,
                                                         double upperMs,
                                                         int startTrialId,
                                                         int clearGroupId,
                                                         int reps = 2);

} // namespace lab
