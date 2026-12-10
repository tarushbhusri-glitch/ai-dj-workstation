#pragma once
// The musical profile of a track (spec Part 7): rhythm, structure, harmony, energy,
// vocals, with confidence and algorithm versions for every important prediction (7.7).
// Pure data; produced by aidj::analysis, stored by aidj::data, consumed by aidj::brain.

#include "aidj/core/MusicalKey.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace aidj::core
{

enum class SectionLabel : std::uint8_t
{
    intro,
    verse,
    preChorus,
    chorus,
    bridge,
    breakdown,
    buildup,
    drop,
    outro,
    instrumental,
    other
};

[[nodiscard]] const char* toString (SectionLabel label) noexcept;
[[nodiscard]] SectionLabel sectionLabelFromString (std::string_view text) noexcept;
/** Beginner-friendly name, e.g. "Build-up". */
[[nodiscard]] const char* displayName (SectionLabel label) noexcept;

struct Section
{
    double start = 0.0;          // seconds
    double end = 0.0;
    SectionLabel label = SectionLabel::other;
    double confidence = 0.0;     // 0..1
    double energy = 0.0;         // 0..1 relative to the track
    double vocalRatio = 0.0;     // 0..1 share of time with vocals
    int bars = 0;
    bool userEdited = false;

    [[nodiscard]] double length() const noexcept { return end - start; }
    [[nodiscard]] bool hasVocals() const noexcept { return vocalRatio >= 0.35; }
};

enum class MixPointKind : std::uint8_t
{
    entry,   // good place for this track to come IN
    exit     // good place for this track to go OUT
};

/** A candidate mixing point (spec Milestone 2 "candidate mixing-point identification"). */
struct MixPoint
{
    double time = 0.0;           // seconds, on a downbeat
    MixPointKind kind = MixPointKind::entry;
    SectionLabel section = SectionLabel::other;   // section that starts (entry) or ends (exit) here
    double score = 0.0;          // 0..1 quality of the point
    double energy = 0.0;         // local energy 0..1
    bool vocalsNearby = false;   // vocals within the next (entry) / previous (exit) 8 bars
    int phraseBars = 0;          // length of the phrase that starts / ends here
    std::string reason;          // human-readable explanation
};

struct KeyChange
{
    double time = 0.0;
    MusicalKey key;
    double confidence = 0.0;
};

enum class AnalysisStatus : std::uint8_t
{
    none,
    pending,
    running,
    done,
    failed
};

[[nodiscard]] const char* toString (AnalysisStatus status) noexcept;
[[nodiscard]] AnalysisStatus analysisStatusFromString (std::string_view text) noexcept;

struct TrackAnalysis
{
    AnalysisStatus status = AnalysisStatus::none;
    std::string error;

    // Rhythm (7.1)
    double bpm = 0.0;
    double bpmConfidence = 0.0;
    std::vector<double> bpmAlternatives;   // plausible other interpretations (half / double / 3:2)
    std::vector<double> beats;             // seconds
    std::vector<double> downbeats;         // seconds
    double firstDownbeat = 0.0;
    int beatsPerBar = 4;
    double tempoStability = 0.0;           // 0..1 (1 = perfectly steady)
    bool tempoChanges = false;

    // Harmony (7.3)
    std::optional<MusicalKey> key;
    double keyConfidence = 0.0;
    std::vector<KeyChange> keyChanges;

    // Energy (7.4)
    double energy = 0.0;                   // overall 0..1 (comparable across tracks)
    std::vector<float> energyCurve;        // per second, 0..1 relative to the loudest moment of the library scale
    double loudnessDb = 0.0;               // integrated loudness estimate (dBFS RMS, K-weighted approx.)
    double dynamics = 0.0;                 // 0..1 spread between quiet and loud parts
    double danceability = 0.0;             // 0..1 beat strength x stability

    // Vocals (7.5)
    double vocalRatio = 0.0;               // share of the track with vocals
    std::vector<float> vocalActivity;      // per second 0..1
    double vocalConfidence = 0.0;

    // Genre / mood (7.4, 8.1)
    std::string genre;                     // predicted (empty if not predicted)
    double genreConfidence = 0.0;
    std::string mood;                      // e.g. "uplifting", "dark", "chill", "aggressive", "happy"
    double moodConfidence = 0.0;
    double valence = 0.5;                  // 0 dark/sad .. 1 bright/happy (estimate)

    // Structure (7.2)
    std::vector<Section> sections;
    std::vector<MixPoint> mixPoints;

    std::string modelVersions;             // e.g. "beats=dsp-beat-1.0;key=chroma-key-1.0;..."
    std::string analysedAt;                // ISO-8601 UTC

    [[nodiscard]] bool hasBeatgrid() const noexcept { return bpm > 0.0 && ! beats.empty(); }
    /** Section containing `time`, or nullptr. */
    [[nodiscard]] const Section* sectionAt (double time) const noexcept;
    /** Energy (0..1) at `time` from the curve; falls back to overall energy. */
    [[nodiscard]] double energyAt (double time) const noexcept;
    /** Vocal activity (0..1) averaged over [from, to). */
    [[nodiscard]] double vocalsBetween (double from, double to) const noexcept;
    /** Nearest beat time to `t`, or t when there is no grid. */
    [[nodiscard]] double nearestBeat (double t) const noexcept;
    /** Nearest downbeat at or after `t` (or the last one). */
    [[nodiscard]] double nextDownbeat (double t) const noexcept;
    /** Time `bars` bars after downbeat `t` following the beat grid (extrapolates at the end). */
    [[nodiscard]] double barsAfter (double t, double bars) const noexcept;
};

/** User corrections (spec 7.7 "Allow users to correct ... Save these corrections"). Kept separately so
    they survive re-analysis and are applied on top of fresh results. */
struct AnalysisCorrection
{
    std::optional<double> bpm;
    std::optional<double> firstDownbeat;    // shifts / re-anchors the grid
    std::optional<MusicalKey> key;
    std::optional<std::vector<Section>> sections;
    std::optional<std::string> genre;
    std::optional<std::string> mood;

    [[nodiscard]] bool empty() const noexcept
    {
        return ! bpm && ! firstDownbeat && ! key && ! sections && ! genre && ! mood;
    }
};

/** Applies corrections to an analysis (re-generating the beat grid if BPM / downbeat changed). */
void applyCorrection (TrackAnalysis& analysis, const AnalysisCorrection& correction, double trackLengthSeconds);

/** Builds a constant-tempo beat grid. */
[[nodiscard]] std::vector<double> makeBeatGrid (double bpm, double anchor, double lengthSeconds);

} // namespace aidj::core
