#pragma once
// Two-channel DJ mixer (spec MIX-10..13, MIX-16..18): trim, 3-band isolator EQ, one-knob
// filter, beat-synced FX, headphone cue, channel faders with meters, crossfader with curve
// selection, master and headphone controls. Sends commands; reads engine snapshots.

#include "Widgets.h"

#include "aidj/audio/AudioEngine.h"
#include "aidj/control/DeckController.h"

#include <array>

namespace aidj::app
{

class MixerPanel final : public juce::Component
{
public:
    MixerPanel (audio::AudioEngine& engine, control::DeckController& deckA, control::DeckController& deckB);

    void update (const audio::DeckSnapshot& a, const audio::DeckSnapshot& b, const audio::MasterSnapshot& master);

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    struct Channel
    {
        Channel (int index);
        int index;
        Knob trim { "TRIM", 0.0, 2.0, 1.0 };
        Knob high { "HI", 0.0, 1.0, 0.5, true };
        Knob mid { "MID", 0.0, 1.0, 0.5, true };
        Knob low { "LOW", 0.0, 1.0, 0.5, true };
        Knob filter { "FILTER", -1.0, 1.0, 0.0, true };
        Knob fxAmount { "FX", 0.0, 1.0, 0.0 };
        juce::ComboBox fxType, fxBeats;
        juce::TextButton cue { "CUE" };
        juce::Slider fader;
        LevelMeter meter;
    };

    void setupChannel (Channel& c, control::DeckController& deck);
    void layoutChannel (Channel& c, juce::Rectangle<int> area);

    audio::AudioEngine& engine;
    std::array<control::DeckController*, 2> decks;
    std::array<std::unique_ptr<Channel>, 2> channels;

    Knob masterGain { "MASTER", 0.0, 2.0, 1.0 };
    Knob headphoneMix { "CUE/MST", 0.0, 1.0, 0.5 };
    LevelMeter masterLeft, masterRight;
    juce::ComboBox curveBox;
    juce::Slider crossfader;
    juce::Label curveCaption;
};

} // namespace aidj::app
