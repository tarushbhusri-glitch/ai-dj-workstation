#pragma once
// Musical keys, Camelot notation and harmonic-mixing compatibility (spec 7.3, 8.1).

#include <optional>
#include <string>
#include <string_view>

namespace aidj::core
{

/** A key as pitch class (0 = C .. 11 = B) and mode. */
struct MusicalKey
{
    int tonic = 0;        // 0..11
    bool minor = false;

    friend bool operator== (const MusicalKey&, const MusicalKey&) = default;

    /** 0..23: majors 0..11, minors 12..23. */
    [[nodiscard]] int index() const noexcept { return tonic + (minor ? 12 : 0); }
    static MusicalKey fromIndex (int index) noexcept { return { ((index % 12) + 12) % 12, index >= 12 }; }

    /** Camelot wheel number 1..12 and letter ('A' minor, 'B' major). */
    [[nodiscard]] int camelotNumber() const noexcept;
    [[nodiscard]] char camelotLetter() const noexcept { return minor ? 'A' : 'B'; }
    [[nodiscard]] std::string camelot() const;          // e.g. "8A"
    [[nodiscard]] std::string name() const;             // e.g. "A minor", "F# major"
    [[nodiscard]] std::string shortName() const;        // e.g. "Am", "F#"

    /** Key after transposing by `semitones`. */
    [[nodiscard]] MusicalKey transposed (int semitones) const noexcept;

    static MusicalKey fromCamelot (int number, bool minor) noexcept;
};

/** Parses "8A", "Am", "A minor", "F#m", "Gbmaj", "C" ... Returns nullopt if unrecognised. */
[[nodiscard]] std::optional<MusicalKey> parseKey (std::string_view text);

/** Harmonic compatibility 0..1 on the Camelot wheel: same key 1.0, ±1 or relative 0.9,
    energy boost (+2) 0.6, diagonal moves 0.5, others fall off with wheel distance. */
[[nodiscard]] double harmonicCompatibility (const MusicalKey& a, const MusicalKey& b) noexcept;

/** Key of a track played at `tempoRatio` without key lock (pitch shifts with speed). */
[[nodiscard]] MusicalKey keyAtTempo (const MusicalKey& key, double tempoRatio) noexcept;

} // namespace aidj::core
