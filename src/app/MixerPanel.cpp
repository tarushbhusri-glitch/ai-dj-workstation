#include "MixerPanel.h"

#include "aidj/core/MixerMath.h"

namespace aidj::app
{

namespace
{
constexpr double kFxBeatChoices[] = { 0.25, 0.5, 0.75, 1.0, 2.0, 4.0 };
const char* const kFxBeatNames[] = { "1/4", "1/2", "3/4", "1", "2", "4" };

void post (audio::AudioEngine& engine, core::CommandType type, double value, double value2 = 0.0)
{
    core::EngineCommand c;
    c.type = type;
    c.deck = 0;
    c.value = value;
    c.value2 = value2;
    engine.post (c);
}
} // namespace

MixerPanel::Channel::Channel (int i) : index (i) {}

MixerPanel::MixerPanel (audio::AudioEngine& e, control::DeckController& a, control::DeckController& b)
    : engine (e), decks { &a, &b }
{
    for (int i = 0; i < 2; ++i)
    {
        channels[static_cast<std::size_t> (i)] = std::make_unique<Channel> (i);
        setupChannel (*channels[static_cast<std::size_t> (i)], *decks[static_cast<std::size_t> (i)]);
    }

    masterGain.onChange = [this] (double v) { post (engine, core::CommandType::setMasterGain, v); };
    headphoneMix.onChange = [this] (double v) { post (engine, core::CommandType::setHeadphoneMix, v); };
    masterGain.slider.setTooltip ("Master output level (a limiter protects against clipping)");
    headphoneMix.slider.setTooltip ("Headphones: cue (left) to master (right). Needs a 4-output device.");
    addAndMakeVisible (masterGain);
    addAndMakeVisible (headphoneMix);
    addAndMakeVisible (masterLeft);
    addAndMakeVisible (masterRight);

    curveBox.addItem ("Smooth", 1);
    curveBox.addItem ("Dipless", 2);
    curveBox.addItem ("Sharp", 3);
    curveBox.setSelectedId (2, juce::dontSendNotification);
    curveBox.setTooltip ("Crossfader curve");
    curveBox.onChange = [this] { post (engine, core::CommandType::setCrossfaderCurve, curveBox.getSelectedId() - 1); };
    addAndMakeVisible (curveBox);
    styleCaption (curveCaption, juce::Justification::centred);
    curveCaption.setText ("CURVE", juce::dontSendNotification);
    addAndMakeVisible (curveCaption);

    crossfader.setSliderStyle (juce::Slider::LinearHorizontal);
    crossfader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    crossfader.setRange (-1.0, 1.0, 0.0);
    crossfader.setValue (0.0, juce::dontSendNotification);
    crossfader.setDoubleClickReturnValue (true, 0.0);
    crossfader.getProperties().set ("bipolar", true);
    crossfader.setColour (juce::Slider::trackColourId, Colours::textMuted);
    crossfader.onValueChange = [this] { post (engine, core::CommandType::setCrossfader, crossfader.getValue()); };
    crossfader.setTooltip ("Crossfader (double-click to centre)");
    addAndMakeVisible (crossfader);
}

void MixerPanel::setupChannel (Channel& c, control::DeckController& deck)
{
    const auto colour = Colours::forDeck (c.index);
    for (auto* k : { &c.trim, &c.high, &c.mid, &c.low, &c.filter, &c.fxAmount })
    {
        k->setColour (colour);
        addAndMakeVisible (k);
    }
    c.trim.onChange = [&deck] (double v) { deck.setTrim (v); };
    c.high.onChange = [&deck] (double v) { deck.setEq (2, core::eqKnobToGain (v)); };
    c.mid.onChange = [&deck] (double v) { deck.setEq (1, core::eqKnobToGain (v)); };
    c.low.onChange = [&deck] (double v) { deck.setEq (0, core::eqKnobToGain (v)); };
    c.filter.onChange = [&deck] (double v) { deck.setFilter (v); };
    c.fxAmount.onChange = [&deck] (double v) { deck.post (core::CommandType::setFxAmount, v); };
    c.trim.slider.setTooltip ("Input gain (trim). Double-click to reset.");
    c.filter.slider.setTooltip ("Left = low-pass, right = high-pass. Double-click to reset.");

    int id = 1;
    for (const auto* name : { "No FX", "Echo", "Reverb", "Flanger", "Gate" })
        c.fxType.addItem (name, id++);
    c.fxType.setSelectedId (1, juce::dontSendNotification);
    c.fxType.onChange = [&deck, &c] { deck.post (core::CommandType::setFxType, c.fxType.getSelectedId() - 1); };
    c.fxType.setTooltip ("Beat-synced effect");
    for (int i = 0; i < 6; ++i)
        c.fxBeats.addItem (kFxBeatNames[i], i + 1);
    c.fxBeats.setSelectedId (2, juce::dontSendNotification);
    c.fxBeats.onChange = [&deck, &c]
    { deck.post (core::CommandType::setFxBeats, kFxBeatChoices[juce::jlimit (0, 5, c.fxBeats.getSelectedId() - 1)]); };
    c.fxBeats.setTooltip ("Effect time in beats");
    addAndMakeVisible (c.fxType);
    addAndMakeVisible (c.fxBeats);

    styleToggle (c.cue, Colours::warning);
    c.cue.setTooltip ("Send this channel to the headphones");
    c.cue.onClick = [&deck, &c] { deck.setCue (! c.cue.getToggleState()); };
    addAndMakeVisible (c.cue);

    c.fader.setSliderStyle (juce::Slider::LinearVertical);
    c.fader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    c.fader.setRange (0.0, 1.0, 0.0);
    c.fader.setValue (1.0, juce::dontSendNotification);
    c.fader.setColour (juce::Slider::trackColourId, colour);
    c.fader.onValueChange = [&deck, &c] { deck.setVolume (c.fader.getValue()); };
    c.fader.setTooltip ("Channel fader");
    addAndMakeVisible (c.fader);
    addAndMakeVisible (c.meter);
}

void MixerPanel::update (const audio::DeckSnapshot& a, const audio::DeckSnapshot& b, const audio::MasterSnapshot& master)
{
    const audio::DeckSnapshot* snaps[] = { &a, &b };
    for (int i = 0; i < 2; ++i)
    {
        auto& c = *channels[static_cast<std::size_t> (i)];
        const auto& s = *snaps[i];
        // Reflect changes made by automation (Autopilot) or other controls.
        c.trim.setValueSilently (s.trim);
        c.low.setValueSilently (core::eqGainToKnob (s.eq[0]));
        c.mid.setValueSilently (core::eqGainToKnob (s.eq[1]));
        c.high.setValueSilently (core::eqGainToKnob (s.eq[2]));
        c.filter.setValueSilently (s.filter);
        c.fxAmount.setValueSilently (s.fxAmount);
        if (c.fxType.getSelectedId() != s.fxType + 1 && ! c.fxType.isPopupActive())
            c.fxType.setSelectedId (s.fxType + 1, juce::dontSendNotification);
        if (! c.fader.isMouseButtonDown() && std::abs (c.fader.getValue() - s.volume) > 1.0e-4)
            c.fader.setValue (s.volume, juce::dontSendNotification);
        c.cue.setToggleState (s.cue, juce::dontSendNotification);
        c.meter.setLevel (s.peakLevel);
    }
    if (! crossfader.isMouseButtonDown() && std::abs (crossfader.getValue() - master.crossfader) > 1.0e-4)
        crossfader.setValue (master.crossfader, juce::dontSendNotification);
    if (curveBox.getSelectedId() != master.crossfaderCurve + 1 && ! curveBox.isPopupActive())
        curveBox.setSelectedId (master.crossfaderCurve + 1, juce::dontSendNotification);
    masterGain.setValueSilently (master.masterGain);
    masterLeft.setLevel (master.peakLeft);
    masterRight.setLevel (master.peakRight);
}

void MixerPanel::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat(), Colours::panel);
    g.setColour (Colours::textMuted);
    g.setFont (Fonts::label());
    g.drawText ("MIXER", getLocalBounds().removeFromTop (22).reduced (10, 0), juce::Justification::centredLeft);
}

void MixerPanel::layoutChannel (Channel& c, juce::Rectangle<int> area)
{
    // Knobs share what the fader (min 110 px) leaves, between 40 and 58 px each.
    const int fixed = 22 + 4 + 24 + 6 + 10;
    const int knob = juce::jlimit (40, 58, (area.getHeight() - fixed - 110) / 6);
    c.trim.setBounds (area.removeFromTop (knob));
    c.high.setBounds (area.removeFromTop (knob));
    c.mid.setBounds (area.removeFromTop (knob));
    c.low.setBounds (area.removeFromTop (knob));
    c.filter.setBounds (area.removeFromTop (knob));
    area.removeFromTop (4);
    c.fxType.setBounds (area.removeFromTop (22).reduced (2, 0));
    auto fxRow = area.removeFromTop (knob);
    c.fxAmount.setBounds (fxRow.removeFromLeft (fxRow.getWidth() / 2));
    c.fxBeats.setBounds (fxRow.withSizeKeepingCentre (fxRow.getWidth() - 4, 22));
    area.removeFromTop (4);
    c.cue.setBounds (area.removeFromTop (24).reduced (4, 0));
    area.removeFromTop (6);
    auto faderArea = area;
    c.meter.setBounds (faderArea.removeFromRight (8));
    c.fader.setBounds (faderArea.withSizeKeepingCentre (36, faderArea.getHeight()));
}

void MixerPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    area.removeFromTop (16);
    auto xfArea = area.removeFromBottom (34);
    crossfader.setBounds (xfArea.reduced (std::max (8, xfArea.getWidth() / 6), 0));
    area.removeFromBottom (6);

    const int colW = (area.getWidth() - 84) / 2;
    layoutChannel (*channels[0], area.removeFromLeft (colW));
    layoutChannel (*channels[1], area.removeFromRight (colW));

    auto centre = area.reduced (2, 0);
    masterGain.setBounds (centre.removeFromTop (54));
    headphoneMix.setBounds (centre.removeFromTop (54));
    centre.removeFromTop (8);
    curveCaption.setBounds (centre.removeFromTop (14));
    curveBox.setBounds (centre.removeFromTop (22));
    centre.removeFromTop (10);
    auto meters = centre.withSizeKeepingCentre (20, centre.getHeight());
    masterLeft.setBounds (meters.removeFromLeft (9));
    masterRight.setBounds (meters.removeFromRight (9));
}

} // namespace aidj::app
