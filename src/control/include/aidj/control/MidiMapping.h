#pragma once
// External controller support (spec Milestone 6): MIDI mapping with MIDI learn.
//
// Pure logic, no device I/O: the app feeds incoming MIDI messages (as MidiEvent) and gets back
// the action to perform with a normalised value. Mappings are learned ("move the control you
// want to use") or edited, and saved as text in the settings. No vendor presets are bundled:
// every mapping here was made by the user on their own controller.

#include <optional>
#include <string>
#include <vector>

namespace aidj::control
{

enum class MidiAction
{
    playPause, cue, sync, keyLock, hotCue1, hotCue2, hotCue3, hotCue4, autoLoop, loopExit, beatJumpBack, beatJumpForward,
    headphoneCue, volume, tempo, eqLow, eqMid, eqHigh, filter, trim, jog,
    crossfader, masterGain,
    aiMixNow, aiSkip, aiLike, aiDislike, emergencyStop,
    count
};

struct MidiActionInfo
{
    const char* id;          // stable name used in the saved mapping, e.g. "play_pause"
    const char* label;       // shown in Settings
    bool perDeck;            // one binding per deck
    bool continuous;         // fader / knob (CC value) rather than a button
};

[[nodiscard]] const MidiActionInfo& info (MidiAction a) noexcept;
[[nodiscard]] std::optional<MidiAction> actionFromId (const std::string& id) noexcept;

/** One incoming MIDI message, already decoded. Channels are 1..16. */
struct MidiEvent
{
    enum class Kind { noteOn, noteOff, controlChange, pitchBend };
    Kind kind = Kind::noteOn;
    int channel = 1;
    int number = 0;        // note or controller number (0 for pitch bend)
    int value = 0;         // velocity / CC value 0..127 / pitch bend 0..16383
};

struct MidiBinding
{
    MidiAction action = MidiAction::playPause;
    int deck = 0;                      // 0 = A, 1 = B (ignored for global actions)
    MidiEvent::Kind kind = MidiEvent::Kind::controlChange;   // noteOn covers note on/off
    int channel = 1;
    int number = 0;
    bool relative = false;             // jog wheels / endless encoders: 64 = no movement

    [[nodiscard]] bool matches (const MidiEvent& e) const noexcept;
    [[nodiscard]] std::string describe() const;   // e.g. "CC 7 ch 1", "Note C3 ch 2"
};

/** What to do. `value` is 0..1 for faders and knobs (0.5 = centre), -1..1 movement for
    relative controls, and 1 / 0 for button press / release. */
struct MidiCommand
{
    MidiAction action = MidiAction::playPause;
    int deck = 0;
    double value = 0.0;
    bool press = false;      // button pressed now (act on press, ignore release)
};

class MidiMap
{
public:
    /** Translates a message. Unmapped messages, and button releases, give nothing. */
    [[nodiscard]] std::optional<MidiCommand> process (const MidiEvent& e) const;

    /** Starts MIDI learn for an action; the next suitable message is bound to it. */
    void beginLearn (MidiAction action, int deck) noexcept;
    void cancelLearn() noexcept { learning.reset(); }
    [[nodiscard]] bool isLearning() const noexcept { return learning.has_value(); }
    [[nodiscard]] std::optional<std::pair<MidiAction, int>> learningTarget() const noexcept { return learning; }
    /** While learning: binds the message (returns true) and stops learning. A control that was
        bound to something else is moved to the new action (one control, one action). */
    bool learn (const MidiEvent& e);

    void set (MidiBinding b);                       // replaces the binding of (action, deck)
    void clear (MidiAction action, int deck);
    void clearAll() noexcept { bindings.clear(); }
    [[nodiscard]] const MidiBinding* find (MidiAction action, int deck) const noexcept;
    [[nodiscard]] const std::vector<MidiBinding>& all() const noexcept { return bindings; }

    /** One binding per line: "action deck kind channel number relative". */
    [[nodiscard]] std::string save() const;
    /** Replaces the mapping; returns the number of lines that could not be read. */
    int load (const std::string& text);

private:
    std::vector<MidiBinding> bindings;
    std::optional<std::pair<MidiAction, int>> learning;
};

} // namespace aidj::control
