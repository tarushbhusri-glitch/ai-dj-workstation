#pragma once
// Structured commands accepted by the audio engine.
//
// Every request to change playback state (from the UI today, from the AI DJ decision
// layer in later milestones) is expressed as an EngineCommand, validated on the
// sending thread, then queued for the real-time audio thread. Nothing outside the
// engine ever touches audio buffers directly (spec Part 5 / Rule 6).

#include <cstdint>
#include <string_view>

namespace aidj::core
{

enum class CommandType : std::uint8_t
{
    play,       // start / resume playback of a loaded deck
    pause,      // fade out and hold the current position
    stop,       // fade out and return to the start of the track
    seek,       // jump to `value` seconds
    setGain,    // linear deck gain in `value` (0 .. kMaxDeckGain)
    loadTrack,  // install a prepared track (payload handled by the audio layer)
    unloadTrack // remove the track from the deck
};

struct EngineCommand
{
    CommandType type = CommandType::stop;
    int deck = 0;
    double value = 0.0;
};

/** Limits the engine enforces. Kept in core so the AI layer can reason about them. */
struct EngineLimits
{
    int numDecks = 2;
    static constexpr double kMaxDeckGain = 2.0;   // +6 dB
};

enum class CommandError : std::uint8_t
{
    none,
    invalidDeck,
    invalidSeekPosition,
    invalidGain,
    notLoaded,
    queueFull
};

/** Snapshot of what the sender knows about a deck, used for validation. */
struct DeckValidationState
{
    bool loaded = false;
    double lengthSeconds = 0.0;
};

/** Validates a command. Pure function: no side effects, safe on any thread. */
[[nodiscard]] CommandError validateCommand (const EngineCommand& command,
                                            const EngineLimits& limits,
                                            const DeckValidationState& deck) noexcept;

[[nodiscard]] std::string_view toString (CommandError error) noexcept;
[[nodiscard]] std::string_view toString (CommandType type) noexcept;

} // namespace aidj::core
