#pragma once
// Automation scripts: the validated, structured instructions the AI DJ layer hands to the
// audio engine (spec Part 5 "The AI must produce validated, structured instructions. The
// audio engine must execute them independently").
//
// Timing is anchored to a deck's playback position (seconds of the original audio), not to
// wall-clock time, so a script stays musically aligned when the tempo changes, and it
// keeps executing even if the AI thread stalls or crashes. A script is immutable once
// submitted; the engine only tracks which steps it has executed.

#include "aidj/core/EngineCommand.h"

#include <cstdint>
#include <string>
#include <vector>

namespace aidj::core
{

enum class RampTarget : std::uint8_t
{
    volume,      // channel fader 0..1
    eqLow,       // linear band gain 0..2
    eqMid,
    eqHigh,
    filter,      // -1..1
    crossfader,  // -1..1 (global; `deck` ignored)
    trim,        // 0..2
    fxAmount,    // 0..1
    tempo        // playback ratio
};

enum class RampShape : std::uint8_t
{
    linear,
    easeIn,      // slow start, fast end (quadratic)
    easeOut,     // fast start, slow end
    sCurve       // smoothstep
};

/** A parameter moving from `from` to `to` while the anchor deck plays from startPos to endPos. */
struct Ramp
{
    int anchorDeck = 0;
    double startPos = 0.0;   // seconds on the anchor deck
    double endPos = 0.0;
    int deck = 0;            // deck whose parameter moves
    RampTarget target = RampTarget::volume;
    double from = 0.0;
    double to = 0.0;
    RampShape shape = RampShape::linear;
};

/** A command executed when the anchor deck reaches `anchorPos`. */
struct TimedCommand
{
    int anchorDeck = 0;
    double anchorPos = 0.0;
    EngineCommand command;
};

struct AutomationScript
{
    std::uint64_t id = 0;
    std::string label;                  // e.g. "Bass swap: Track A -> Track B"
    std::vector<TimedCommand> commands; // need not be sorted
    std::vector<Ramp> ramps;
};

/** Value of a ramp at anchor position `pos` (clamped to its end points). */
[[nodiscard]] double evaluateRamp (const Ramp& ramp, double pos) noexcept;

/** Range check for a ramp target value. */
[[nodiscard]] bool isValidRampValue (RampTarget target, double value) noexcept;

/** True if `command` changes the parameter a ramp controls (used for manual takeover). */
[[nodiscard]] bool commandOverridesRamp (const EngineCommand& command, const Ramp& ramp) noexcept;

/** Validates a script against engine limits. Returns an empty string if valid, else a reason. */
[[nodiscard]] std::string validateScript (const AutomationScript& script, const EngineLimits& limits);

} // namespace aidj::core
