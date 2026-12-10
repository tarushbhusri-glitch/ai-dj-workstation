#pragma once
// Musical key from the chromagram (spec 7.3), algorithm "chroma-key-1":
// loudness-weighted mean chroma correlated with Temperley (2005) key profiles for all
// 24 keys. Confidence is the correlation margin between the best and the runner-up key.
// Known limitation: a minor key and its relative major share all notes; the detector can
// report either (same Camelot number, so harmonic mixing advice is unaffected).
// Key changes are reported when a 32-second window settles on a different key for at
// least two consecutive windows with a clear margin.

#include "aidj/analysis/Features.h"
#include "aidj/core/MusicProfile.h"

#include <array>
#include <optional>

namespace aidj::analysis
{

struct KeyResult
{
    std::optional<core::MusicalKey> key;
    double confidence = 0.0;
    std::vector<core::KeyChange> changes;
    std::array<double, 24> scores {};   // correlation per key index
};

/** Key of an averaged chroma vector. */
[[nodiscard]] KeyResult keyFromChroma (const std::array<double, 12>& chroma);

[[nodiscard]] KeyResult detectKey (const Features& features);

} // namespace aidj::analysis
