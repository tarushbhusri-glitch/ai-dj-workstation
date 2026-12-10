#pragma once
// Advanced playlist / set planner (spec Part 11): plans a whole set ahead of time from a
// session request, so the user can review it, edit it (move, remove, lock, replace), save it as
// a playlist, export it, and play it with Autopilot (which follows the plan as a queue and
// fills any gap dynamically).
//
// The plan is built with the same TrackSelector the live AI DJ uses: each step simulates the
// set clock (tracks overlap during the blends) so the energy arc, familiar-first opening and
// exclusions apply exactly as they would live.

#include "aidj/brain/TrackSelector.h"

#include <functional>
#include <string>
#include <vector>

namespace aidj::brain
{

struct SetEntry
{
    std::int64_t trackId = 0;
    double startMinutes = 0.0;    // when it starts in the set
    double playMinutes = 0.0;     // how long it is heard on its own and in the blends
    double targetEnergy = 0.0;    // where the arc wants the set to be
    double energy = 0.0;          // the track's energy
    double bpm = 0.0;
    std::string key;              // Camelot, e.g. "8A"; empty if unknown
    double score = 0.0;           // 0..100 fit at that point of the set
    std::string reason;           // why the planner put it here
    bool locked = false;          // re-planning keeps this entry where it is
    bool relaxed = false;
};

struct SetPlan
{
    std::vector<SetEntry> entries;
    double totalMinutes = 0.0;
    double targetMinutes = 0.0;
    std::vector<std::string> notes;   // e.g. "only 6 tracks fit the request; the set is 38 minutes"

    [[nodiscard]] std::vector<std::int64_t> trackIds() const;
};

class SetPlanner
{
public:
    SetPlanner (SessionRequest request, std::uint64_t seed = 1, CompatibilityWeights weights = {});
    void setPreferences (PreferenceModel model) { prefs = std::move (model); }

    /** Plans a full set from the library. */
    [[nodiscard]] SetPlan plan (const std::vector<Candidate>& library) const;

    /** Re-plans everything after `keepFirst` entries, keeping locked entries in their place
        and never using `avoid` (e.g. a track the user removed). */
    [[nodiscard]] SetPlan replan (const SetPlan& current, std::size_t keepFirst, const std::vector<Candidate>& library,
                                  const std::vector<std::int64_t>& avoid = {}) const;

    /** Recomputes start times, energies and notes after a manual edit (move / remove / add). */
    void retime (SetPlan& plan, const std::vector<Candidate>& library) const;

    [[nodiscard]] const SessionRequest& request() const noexcept { return req; }

private:
    [[nodiscard]] double playMinutes (const Candidate& c) const;
    void fill (SetPlan& plan, const std::vector<Candidate>& library, std::vector<std::int64_t> avoid, std::size_t fixedCount) const;

    SessionRequest req;
    std::uint64_t seed;
    CompatibilityWeights weights;
    PreferenceModel prefs;
};

/** Editing helpers (no-ops when an index is out of range). */
void moveEntry (SetPlan& plan, std::size_t from, std::size_t to);
void removeEntry (SetPlan& plan, std::size_t index);

/** Extended M3U playlist. `pathOf` returns the file path for a track id ("" = skip);
    `labelOf` the "Artist - Title" text. */
[[nodiscard]] std::string toM3u (const SetPlan& plan, const std::function<std::string (std::int64_t)>& pathOf,
                                 const std::function<std::string (std::int64_t)>& labelOf);

/** Tab-separated text (time, artist - title, BPM, key, energy, reason) for sharing / printing. */
[[nodiscard]] std::string toText (const SetPlan& plan, const std::function<std::string (std::int64_t)>& labelOf);

} // namespace aidj::brain
