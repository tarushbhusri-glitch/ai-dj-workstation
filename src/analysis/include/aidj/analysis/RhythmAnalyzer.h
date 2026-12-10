#pragma once
// Tempo, beat grid and downbeats from onset features (spec 7.1).
//
// Method (algorithm "dsp-beat-1"):
//  1. Onset envelope = spectral flux + kick-band flux, local mean removed.
//  2. Tempo candidates from a harmonically-enhanced autocorrelation with a log-normal tempo prior.
//  3. Beat tracking by dynamic programming (Ellis 2007) to measure how steady the tempo is.
//  4. For steady tracks (most DJ music) a constant grid is fitted by maximising the phase-coherent
//     onset energy over the whole track at 0.01 BPM resolution; tracks whose beats drift keep the
//     tracked beats and are flagged `tempoChanges`.
//  5. Downbeat phase chosen from kick strength, bass energy and harmonic change on each beat.

#include "aidj/analysis/Features.h"

#include <vector>

namespace aidj::analysis
{

struct RhythmOptions
{
    double minBpm = 70.0;    // octave-folding range for the reported tempo
    double maxBpm = 180.0;
    double priorBpm = 122.0; // centre of the log-normal tempo prior
    int beatsPerBar = 4;
};

struct RhythmResult
{
    double bpm = 0.0;
    double confidence = 0.0;
    std::vector<double> alternatives;
    std::vector<double> beats;
    std::vector<double> downbeats;
    double firstDownbeat = 0.0;
    double downbeatConfidence = 0.0;
    int beatsPerBar = 4;
    double stability = 0.0;
    bool tempoChanges = false;
    double beatStrength = 0.0;    // mean onset strength on beats vs off beats (0..1)
};

[[nodiscard]] RhythmResult analyseRhythm (const Features& features, const RhythmOptions& options = {});

/** Onset envelope used for beat tracking (exposed for tests and tools). */
[[nodiscard]] std::vector<float> beatOnsetEnvelope (const Features& features);

} // namespace aidj::analysis
