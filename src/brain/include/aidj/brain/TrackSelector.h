#pragma once
// Next-track selection (spec Part 8.1 / 8.2): filters the library by the session request and
// what has been played, then ranks candidates by compatibility with the current track, how
// well they fit the energy the session should be at next, the user's ratings and the
// request, with a small seeded variation so sessions do not repeat. Every choice carries
// plain-English reasons (spec "explain its choices").

#include "aidj/brain/Compatibility.h"
#include "aidj/brain/Preferences.h"
#include "aidj/brain/SessionRequest.h"

#include <cstdint>
#include <string>
#include <vector>

namespace aidj::brain
{

struct SelectionContext
{
    const Candidate* current = nullptr;       // nullptr = choosing the opening track
    double currentPlaybackRatio = 1.0;        // tempo ratio the current track is playing at
    double sessionProgress = 0.0;             // 0..1 through the requested duration
    std::vector<std::int64_t> played;         // never repeat these
    std::vector<std::string> recentArtists;   // most recent last; the last 3 are avoided
    std::vector<std::int64_t> skipped;        // tracks the user skipped this session (avoided)
};

struct Choice
{
    std::int64_t trackId = 0;
    double score = 0.0;                       // 0..100
    Compatibility compatibility;              // vs. the current track (empty for the opener)
    double targetEnergy = 0.0;
    bool relaxed = false;                     // request filters had to be loosened to find it
    std::vector<std::string> reasons;         // best first

    [[nodiscard]] std::string explanation() const;
};

class TrackSelector
{
public:
    explicit TrackSelector (SessionRequest request, std::uint64_t seed = 1, CompatibilityWeights weights = {});

    /** Ranked choices, best first (at most `maxResults`). Empty if nothing is playable. */
    [[nodiscard]] std::vector<Choice> rank (const std::vector<Candidate>& library, const SelectionContext& context,
                                            std::size_t maxResults = 5) const;

    /** Scores one specific track in this context (e.g. the next track of a planned set). */
    [[nodiscard]] Choice evaluateTrack (const Candidate& track, const SelectionContext& context) const
    {
        return evaluate (track, context);
    }

    /** True if the track satisfies the hard filters of the request (genre, tempo, vocals). */
    [[nodiscard]] bool matchesRequest (const Candidate& track) const;

    /** True if the request (or the planner) excludes this track outright: excluded genre,
        artist or track. Excluded tracks are never chosen, not even when relaxing. */
    [[nodiscard]] bool excluded (const Candidate& track) const;

    /** Learned taste from feedback; nudges scores (spec Part 9 "learn from feedback"). */
    void setPreferences (PreferenceModel model) { prefs_ = std::move (model); }
    [[nodiscard]] const PreferenceModel& preferences() const noexcept { return prefs_; }

    [[nodiscard]] const SessionRequest& request() const noexcept { return request_; }

private:
    [[nodiscard]] bool eligible (const Candidate& c, const SelectionContext& ctx, bool strict) const;
    [[nodiscard]] Choice evaluate (const Candidate& c, const SelectionContext& ctx) const;

    SessionRequest request_;
    std::uint64_t seed_;
    CompatibilityWeights weights_;
    PreferenceModel prefs_;
};

} // namespace aidj::brain
