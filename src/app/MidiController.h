#pragma once
// External MIDI controllers (spec Milestone 6): listens to the enabled MIDI inputs, runs MIDI
// learn, and performs mapped actions on the decks, the mixer and the AI DJ. The mapping logic
// itself (control::MidiMap) is device-independent and unit tested.

#include "aidj/control/MidiMapping.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <functional>
#include <memory>

namespace aidj::app
{

class AppServices;

class MidiController final : private juce::MidiInputCallback
{
public:
    explicit MidiController (AppServices& services);
    ~MidiController() override;

    /** MIDI inputs present on the system and whether each is enabled. */
    struct Input
    {
        juce::String name, identifier;
        bool enabled = false;
    };
    [[nodiscard]] std::vector<Input> inputs() const;
    void setInputEnabled (const juce::String& identifier, bool enabled);

    [[nodiscard]] control::MidiMap& map() noexcept { return mapping; }
    void beginLearn (control::MidiAction action, int deck);
    void cancelLearn();
    void clear (control::MidiAction action, int deck);
    void clearAll();
    void save();

    /** Feeds a message as if it came from a device (message thread). Used by tests / smoke. */
    void handle (const control::MidiEvent& e);

    std::function<void()> onMappingChanged;               // learned / cleared (message thread)
    std::function<void (const juce::String&)> onActivity; // "Deck A: play / pause" etc.

private:
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override;
    void perform (const control::MidiCommand& c);

    AppServices& services;
    control::MidiMap mapping;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

} // namespace aidj::app
