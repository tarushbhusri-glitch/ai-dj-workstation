#pragma once
// Transition planning (spec Part 8.3 / 10): turns "mix track B into track A" into a validated
// automation script the audio engine executes by itself, anchored to the outgoing deck's
// playback position, plus the commands that prepare the incoming deck now.
//
// Techniques (chosen from the compatibility of the pair and the session style):
//   bassSwapBlend  beat-matched blend, incoming bass killed, basses swapped on a phrase
//   filterFade     shorter blend under filters when the keys clash
//   echoOut        outgoing track echoes out, incoming starts clean (tempos too far apart / no grid)
//   quickCut       a one-bar swap on the downbeat (quick mixes, or very little time left)

#include "aidj/brain/Compatibility.h"
#include "aidj/core/Automation.h"

#include <optional>
#include <string>
#include <vector>

namespace aidj::brain
{

enum class TransitionTechnique { bassSwapBlend, filterFade, echoOut, quickCut };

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
    bool keyLock = true;                  // keep the incoming pitch when its tempo changes
    bool mixNow = false;                  // user pressed "Mix now": start at the next bar
    bool glideTempoBack = true;           // after the mix, ease the incoming track back to its own tempo
    std::optional<TransitionTechnique> force;   // override the automatic choice
    std::optional<Compatibility> compatibility; // computed if absent
};

struct TransitionPlan
{
    TransitionTechnique technique = TransitionTechnique::bassSwapBlend;
    double startPos = 0.0;        // outgoing position where the incoming track starts
    double endPos = 0.0;          // outgoing position where the outgoing track stops
    double entryPos = 0.0;        // incoming position it starts from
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
