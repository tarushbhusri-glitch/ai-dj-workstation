#pragma once
// Energy, vocals estimate, sections and mixing points (spec 7.2, 7.4, 7.5, Milestone 2).
//
// Algorithm "dsp-structure-1":
//  * Energy curve per second from loudness, onset density and brightness (absolute scale, so
//    values compare across tracks).
//  * Vocal activity from harmonic peakiness in the 250-3500 Hz band. This is a heuristic that
//    cannot tell a sung line from a lead synth; it is reported with low confidence and labelled
//    "estimated" in the UI until a licensed vocal model is integrated.
//  * Sections from bar-synchronous features: a novelty curve compares the 8 bars before and after
//    each 4-bar phrase boundary; peaks become boundaries; labels follow from relative energy,
//    bass weight and position (intro, build-up, drop/chorus, breakdown, verse, outro).
//  * Mixing points on phrase boundaries: entries at the intro / first phrase, exits at the outro or
//    the end of the last high-energy section, scored by energy and nearby vocals.

#include "aidj/analysis/Features.h"
#include "aidj/analysis/RhythmAnalyzer.h"
#include "aidj/core/MusicProfile.h"

namespace aidj::analysis
{

struct StructureResult
{
    std::vector<float> energyCurve;     // per second, 0..1
    double energy = 0.0;
    double loudnessDb = 0.0;
    double dynamics = 0.0;
    std::vector<float> vocalActivity;   // per second, 0..1
    double vocalRatio = 0.0;
    double vocalConfidence = 0.0;
    double brightness = 0.0;            // 0..1
    std::vector<core::Section> sections;
    std::vector<core::MixPoint> mixPoints;
};

[[nodiscard]] StructureResult analyseStructure (const Features& features, const RhythmResult& rhythm);

/** Mixing-point candidates for given sections (exposed for tests and for user-edited sections). */
[[nodiscard]] std::vector<core::MixPoint> findMixPoints (const std::vector<core::Section>& sections,
                                                         const std::vector<float>& vocalActivity, double bpm,
                                                         double durationSeconds);

} // namespace aidj::analysis
