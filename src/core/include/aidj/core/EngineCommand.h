#pragma once
// Structured commands accepted by the audio engine.
//
// Every request to change playback state (from the UI, the DJ control layer, a MIDI
// controller or the AI DJ decision layer) is expressed as an EngineCommand, validated on
// the sending thread, then queued for the real-time audio thread. Nothing outside the
// engine ever touches audio buffers directly (spec Part 5 / Rule 6).

#include <cstdint>
#include <string_view>

namespace aidj::core
{

enum class CommandType : std::uint8_t
{
    play,              // start / resume playback of a loaded deck
    pause,             // fade out and hold the current position
    stop,              // fade out and return to the start of the track
    seek,              // jump to `value` seconds
    setGain,           // deck trim, linear gain in `value` (0 .. kMaxDeckGain)
    loadTrack,         // install a prepared track (payload handled by the audio layer)
    unloadTrack,       // remove the track from the deck

    setTempo,          // playback-rate ratio in `value` (kMinTempo .. kMaxTempo), 1 = original tempo
    setKeyLock,        // `value` != 0: keep the original pitch when the tempo changes (time-stretching)
    setKeyShift,       // transpose by `value` semitones (-kMaxKeyShift .. +kMaxKeyShift)
    setEqBand,         // band index in `value2` (0 low, 1 mid, 2 high), linear gain in `value` (0 = kill .. kMaxEqGain)
    setFilter,         // combined filter knob in `value`: -1 full low-pass .. 0 off .. +1 full high-pass
    setVolume,         // channel fader, linear 0..1
    setCueMonitor,     // `value` != 0: send this deck to the headphone (cue) bus
    setCrossfaderAssign, // `value`: 0 = side A, 1 = side B, 2 = thru (not affected by the crossfader)
    setLoop,           // loop from `value` to `value2` seconds; jumps to the loop start if the playhead is past it
    clearLoop,         // leave the loop and keep playing
    nudge,             // temporary rate offset in `value` (-kMaxNudge .. +kMaxNudge), 0 releases
    setBeatgrid,       // `value` = BPM of the original audio, `value2` = time of a downbeat (s). BPM 0 clears.
    syncTo,            // match tempo and beat phase to deck `value` (integer); `value2` != 0 keeps them locked
    syncOff,           // release a sync lock (tempo stays where it is)
    setFxType,         // `value`: 0 none, 1 echo, 2 reverb, 3 flanger, 4 gate
    setFxAmount,       // wet / depth 0..1
    setFxBeats,        // effect time in beats (echo delay, flanger / gate period): 1/16 .. 8

    // Global commands (the `deck` field is ignored)
    setCrossfader,     // `value` -1 (full A) .. +1 (full B)
    setCrossfaderCurve,// `value`: 0 smooth (constant power), 1 dipless, 2 sharp
    setMasterGain,     // linear 0 .. kMaxMasterGain
    setHeadphoneMix,   // 0 = cue bus only .. 1 = master only
    emergencyFade,     // fade the master out over `value` seconds then stop all decks; value < 0 restores
};

struct EngineCommand
{
    CommandType type = CommandType::stop;
    int deck = 0;
    double value = 0.0;
    double value2 = 0.0;
};

/** Limits the engine enforces. Kept in core so the AI layer can reason about them. */
struct EngineLimits
{
    int numDecks = 2;
    static constexpr double kMaxDeckGain = 2.0;     // +6 dB trim
    static constexpr double kMaxEqGain = 2.0;       // +6 dB per band
    static constexpr double kMaxMasterGain = 2.0;
    static constexpr double kMinTempo = 0.5;
    static constexpr double kMaxTempo = 2.0;
    static constexpr double kMaxKeyShift = 12.0;
    static constexpr double kMaxNudge = 0.1;
    static constexpr double kMinLoopSeconds = 0.01;
    static constexpr double kMinBpm = 30.0;
    static constexpr double kMaxBpm = 300.0;
    static constexpr int kNumFxTypes = 5;
    static constexpr double kMinFxBeats = 1.0 / 16.0;
    static constexpr double kMaxFxBeats = 8.0;
};

enum class CommandError : std::uint8_t
{
    none,
    invalidDeck,
    invalidSeekPosition,
    invalidGain,
    notLoaded,
    queueFull,
    invalidValue
};

/** Snapshot of what the sender knows about a deck, used for validation. */
struct DeckValidationState
{
    bool loaded = false;
    double lengthSeconds = 0.0;
};

/** True for commands that act on the master section rather than a deck. */
[[nodiscard]] bool isGlobalCommand (CommandType type) noexcept;

/** Validates a command. Pure function: no side effects, safe on any thread. */
[[nodiscard]] CommandError validateCommand (const EngineCommand& command,
                                            const EngineLimits& limits,
                                            const DeckValidationState& deck) noexcept;

[[nodiscard]] std::string_view toString (CommandError error) noexcept;
[[nodiscard]] std::string_view toString (CommandType type) noexcept;

} // namespace aidj::core
