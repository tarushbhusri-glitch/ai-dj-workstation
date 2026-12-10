#pragma once
// Track-to-track compatibility (spec Part 8.2): six factors, each 0..1, combined with
// configurable weights (default rhythm 20, structure 20, energy 20, harmonic 15, vocal 15,
// genre/mood 10) into a 0..100 score with human-readable reasons.

#include "aidj/brain/Candidate.h"

#include <string>
#include <vector>

namespace aidj::brain
{

struct CompatibilityWeights
{
    double rhythm = 20.0;
    double structure = 20.0;
    double energy = 20.0;
    double harmonic = 15.0;
    double vocal = 15.0;
    double genreMood = 10.0;

    [[nodiscard]] double total() const noexcept { return rhythm + structure + energy + harmonic + vocal + genreMood; }
};

struct CompatibilityOptions
{
    CompatibilityWeights weights;
    double maxTempoChangePct = 8.0;   // beyond this, beat-matching is not attempted
    double desiredEnergyDelta = 0.0;  // where the set should go next (+ = up)
    bool keyLock = true;              // incoming plays with key lock (key stays as analysed)
    double fromPlaybackRatio = 1.0;   // tempo ratio the outgoing track is currently playing at
};

struct Compatibility
{
    double rhythm = 0.0, structure = 0.0, energy = 0.0, harmonic = 0.0, vocal = 0.0, genreMood = 0.0;
    double score = 0.0;          // 0..100
    double tempoRatio = 1.0;     // playback ratio the incoming track needs to match the outgoing (as playing)
    bool beatmatchable = false;
    std::vector<std::string> reasons;   // short explanations, best first

    [[nodiscard]] std::string summary() const;
};

/** Ratio to play `toBpm` at to match `fromBpm` (allowing half / double time). 0 if unknown. */
[[nodiscard]] double matchingTempoRatio (double fromBpm, double toBpm) noexcept;

[[nodiscard]] Compatibility scoreCompatibility (const Candidate& from, const Candidate& to,
                                                const CompatibilityOptions& options = {});

/** Genre similarity 0..1 (same 1, related families ~0.6, unknown 0.5, unrelated 0.2). */
[[nodiscard]] double genreSimilarity (const std::string& a, const std::string& b);

} // namespace aidj::brain
