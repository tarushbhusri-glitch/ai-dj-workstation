#pragma once
// Track analysis entry point (spec Part 7, Milestone 2). Runs on a background thread, never on
// the audio thread. Deterministic: the same audio always gives the same result.

#include "aidj/analysis/Features.h"
#include "aidj/analysis/RhythmAnalyzer.h"
#include "aidj/core/MusicProfile.h"

#include <atomic>
#include <functional>
#include <string>

namespace aidj::analysis
{

/** Algorithm versions stored with every result (spec 7.7). Bump when output changes. */
inline constexpr const char* kModelVersions =
    "features=dsp-features-1;beats=dsp-beat-1;key=chroma-key-1;structure=dsp-structure-1;vocals=heuristic-1;mood=heuristic-1";

struct AnalysisOptions
{
    RhythmOptions rhythm;
    double maxSeconds = 30.0 * 60.0;   // analyse at most this much audio
};

struct AnalysisProgress
{
    std::function<void (double)> onProgress;   // 0..1
    const std::atomic<bool>* cancel = nullptr;
};

/** Analyses stereo (or mono when right == nullptr) audio. Status is `done`, or `failed` with an
    error message (too short, silent, cancelled). */
[[nodiscard]] core::TrackAnalysis analyseAudio (const float* left, const float* right, std::size_t frames, double sampleRate,
                                                const AnalysisOptions& options = {}, const AnalysisProgress& progress = {});

/** Mood estimate from key mode, energy and brightness (heuristic; low confidence). */
void estimateMood (core::TrackAnalysis& analysis, double brightness);

} // namespace aidj::analysis
