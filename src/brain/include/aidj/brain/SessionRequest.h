#pragma once
// Session requests (spec Part 8.1 / 12): what the user wants from an Autopilot session.
// `parseSessionRequest` turns plain English such as
//     "90 minutes of deep house around 122 bpm, start chill and build up, no vocals"
// into structured parameters with a deterministic rule-based parser (no cloud LLM), and
// `describe()` echoes back what was understood so the user can confirm or edit it.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace aidj::brain
{

enum class EnergyArc
{
    steady,     // hold the current level
    warmUp,     // low -> medium
    buildUp,    // low -> high
    peakTime,   // high throughout
    journey,    // rise to a peak around 70 %, then ease off
    windDown,   // high -> low
    chill       // low throughout
};

[[nodiscard]] const char* toString (EnergyArc arc) noexcept;

enum class VocalPreference { any, fewer, none, more };

struct SessionRequest
{
    double durationMinutes = 60.0;
    std::vector<std::string> genres;            // empty = any
    std::optional<double> bpmMin, bpmMax;
    EnergyArc arc = EnergyArc::journey;
    VocalPreference vocals = VocalPreference::any;
    std::vector<std::string> moods;             // e.g. "uplifting", "dark"
    bool harmonicMixing = true;                 // prefer compatible keys
    bool longBlends = true;                     // smooth 16-32 bar blends vs. quicker 8 bar mixes
    bool midSong = false;                       // play shorter parts of each track, mixing mid-song
    bool familiarFirst = false;                 // "start with familiar songs": played / rated tracks early
    bool preferFavourites = false;              // lean on highly rated tracks throughout
    std::vector<std::string> excludedGenres;    // "no techno"
    std::vector<std::string> excludedArtists;   // set in the planner UI
    std::vector<std::int64_t> excludedTrackIds;
    std::vector<std::int64_t> favouriteTrackIds;   // always welcome (bonus), from the planner UI
    std::string originalText;
    std::vector<std::string> unrecognised;      // words that looked meaningful but were not understood

    /** Target energy 0..1 at `progress` 0..1 through the session. */
    [[nodiscard]] double targetEnergy (double progress) const noexcept;
    /** One-paragraph confirmation, e.g. "90 min · deep house · 120-124 BPM · building energy · fewer vocals". */
    [[nodiscard]] std::string describe() const;
};

[[nodiscard]] SessionRequest parseSessionRequest (const std::string& text);

} // namespace aidj::brain
