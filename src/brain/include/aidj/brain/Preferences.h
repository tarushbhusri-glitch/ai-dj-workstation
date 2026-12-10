#pragma once
// Feedback learning (spec Part 9 / Milestone 6): a small, transparent preference model built
// from what the user did, not a black box. Every signal is stored in the library database
// (data::FeedbackRecord) and folded in here:
//
//   like / dislike                     +1 / -1 for the track (and a little for its artist and genre)
//   skip, reject_suggestion            the AI's pick was not wanted (-0.5 / -0.3)
//   choose_alternative, manual_choice  the user preferred this track (+0.4 / +0.3)
//   transition_good / transition_bad   thumbs on a finished transition -> its technique
//
// Older signals count less (each event weighs 0.97^age-rank), so tastes can change. Biases
// are squashed to -1..1 and only ever nudge the AI's scores; they never filter a track out.

#include "aidj/brain/Candidate.h"
#include "aidj/brain/TransitionPlanner.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace aidj::brain
{

struct FeedbackEvent
{
    std::string kind;          // see above
    std::string targetType;    // "track" or "transition"
    std::int64_t targetId = 0;
    std::string technique;     // for transition feedback: toString (TransitionTechnique)
};

/** Learned taste in -1..1 for one track, with the reason to show the user (may be empty). */
struct Affinity
{
    double value = 0.0;
    std::string reason;
};

class PreferenceModel
{
public:
    /** Builds the model. `events` are newest first (as the database returns them);
        `library` gives each track's artist and genre. */
    void learn (const std::vector<FeedbackEvent>& events, const std::vector<Candidate>& library);

    [[nodiscard]] Affinity affinity (const Candidate& track) const;
    [[nodiscard]] double techniqueBias (TransitionTechnique t) const noexcept
    {
        return technique[static_cast<std::size_t> (t)];
    }
    [[nodiscard]] std::array<double, 9> techniqueBiases() const noexcept { return technique; }
    [[nodiscard]] bool empty() const noexcept { return eventsUsed == 0; }
    [[nodiscard]] int signals() const noexcept { return eventsUsed; }
    /** Short plain-English summary, e.g. "learned from 12 reactions: likes house, prefers bass-swap blends". */
    [[nodiscard]] std::string describe() const;

    /** Raw scores before squashing, exposed for tests and the settings page. */
    [[nodiscard]] const std::map<std::int64_t, double>& trackScores() const noexcept { return tracks; }
    [[nodiscard]] const std::map<std::string, double>& artistScores() const noexcept { return artists; }
    [[nodiscard]] const std::map<std::string, double>& genreScores() const noexcept { return genres; }

private:
    std::map<std::int64_t, double> tracks;
    std::map<std::string, double> artists, genres;
    std::array<double, 9> technique {};
    int eventsUsed = 0;
};

/** Weight of a feedback kind for the track it names (0 = not a track signal). */
[[nodiscard]] double feedbackWeight (const std::string& kind) noexcept;

} // namespace aidj::brain
