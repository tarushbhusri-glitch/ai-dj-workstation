#pragma once
// Transition planning (spec Part 8.3 / 10): turns "mix track B into track A" into a validated
// automation script the audio engine executes by itself, anchored to the outgoing deck's
// playback position, plus the commands that prepare the incoming deck now.
//
// The planner considers every sensible (exit point, entry point) pair, including mid-song
// exits and entries, scores each one musically (phrase points, how much of each track is
// heard, vocal overlap, genre habits, energy) and picks a technique for it:
//   bassSwapBlend  beat-matched blend, incoming bass killed, basses swapped on a phrase
//   eqBandSwap     long blend that swaps highs, then mids, then bass ("stem-style" using EQ
//                  bands; true stem separation needs a model that is not bundled)
//   filterFade     shorter blend under filters when the keys clash
//   vocalSwap      short overlap that pulls the outgoing mids (vocals) out first
//   buildToDrop    the incoming build-up plays under the outgoing drop and lands its own drop
//                  exactly when the outgoing drop ends (drop-to-drop)
//   loopOut        the outgoing ending is looped on the beat to make room for a full blend
//   echoOut        outgoing track echoes out, incoming starts clean (tempos too far apart / no grid)
//   reverbOut      like echo out, washed out with reverb (slow / ambient music)
//   quickCut       a swap on the downbeat (quick mixes, hip hop / pop, or very little time left)

#include "aidj/brain/Compatibility.h"
#include "aidj/core/Automation.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace aidj::brain
{

enum class TransitionTechnique { bassSwapBlend, eqBandSwap, filterFade, vocalSwap, buildToDrop, loopOut, echoOut, reverbOut, quickCut };

[[nodiscard]] const char* toString (TransitionTechnique t) noexcept;

struct TransitionRequest
{
    const Candidate* from = nullptr;      // outgoing (playing)
    const Candidate* to = nullptr;        // incoming (loaded, stopped)
    int fromDeck = 0;
    int toDeck = 1;
    double fromRatio = 1.0;               // tempo ratio the outgoing deck plays at
    double fromPosition = 0.0;            // outgoing playhead, seconds of its audio
    bool longBlends = true;               // session style
    bool midSong = false;                 // allow / prefer mixing in and out mid-song (shorter plays)
    bool keyLock = true;                  // keep the incoming pitch when its tempo changes
    bool mixNow = false;                  // user pressed "Mix now": start at the next bar
    bool glideTempoBack = true;           // after the mix, ease the incoming track back to its own tempo
    std::optional<TransitionTechnique> force;   // override the automatic choice
    /** Learned taste per technique (index = TransitionTechnique), -1..1: the user's thumbs up /
        down on past transitions nudge the choice between otherwise similar options. */
    std::array<double, 9> techniqueBias {};
    std::optional<Compatibility> compatibility; // computed if absent
};

struct TransitionPlan
{
    TransitionTechnique technique = TransitionTechnique::bassSwapBlend;
    double startPos = 0.0;        // outgoing position where the incoming track starts
    double endPos = 0.0;          // outgoing position where the outgoing track stops
    double entryPos = 0.0;        // incoming position it starts from
    std::string exitLabel, entryLabel;   // e.g. "outro", "end of the drop"; "intro", "build-up"
    double score = 0.0;           // 0..1 how good this pair of points and technique is
    bool looped = false;          // outgoing deck loops (loopOut)
    double incomingRatio = 1.0;   // tempo ratio for the incoming deck
    bool incomingKeyLock = false;
    bool beatmatched = false;
    int bars = 0;                 // length of the blend in bars
    bool glidesBack = false;      // the script eases the incoming tempo back to 1.0 after the mix
    std::vector<core::EngineCommand> setup;   // send now (incoming deck is stopped)
    core::AutomationScript script;
    std::string summary;          // e.g. "16-bar bass-swap blend at the outro (2:48)"
    std::vector<std::string> reasons;
    std::string error;            // non-empty = no valid plan

    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
    /** Real seconds until the incoming track starts. */
    [[nodiscard]] double secondsUntilStart (double fromPosition, double fromRatio) const noexcept
    {
        return fromRatio > 0.0 ? (startPos - fromPosition) / fromRatio : 0.0;
    }
};

[[nodiscard]] TransitionPlan planTransition (const TransitionRequest& request, const core::EngineLimits& limits = {});

} // namespace aidj::brain

namespace aidj::brain
{
/** Habits of a genre family that shape the transition (spec 8.3 "genre-adaptive techniques"). */
struct GenreStyle
{
    const char* family = "general";
    int blendBars = 16;
    bool longBlends = true;
    bool dropSwaps = false;    // drum and bass / dubstep: build-up into the drop
    bool cuts = false;         // hip hop / pop / r&b: short swaps on the phrase
    bool washes = false;       // ambient / downtempo: long filtered or reverb fades
};

[[nodiscard]] GenreStyle genreStyle (const std::string& outgoingGenre, const std::string& incomingGenre);
} // namespace aidj::brain
