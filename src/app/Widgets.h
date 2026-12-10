#pragma once
// Small reusable controls: labelled knob, vertical/horizontal level meter, caption label.

#include "Theme.h"

#include <functional>

namespace aidj::app
{

/** Rotary knob with a caption underneath. Double-click resets to the default value. */
class Knob final : public juce::Component
{
public:
    Knob (const juce::String& caption, double min, double max, double defaultValue, bool bipolar = false);

    juce::Slider slider;
    std::function<void (double)> onChange;

    void setValueSilently (double v);
    void setColour (juce::Colour c) { slider.setColour (juce::Slider::rotarySliderFillColourId, c); }
    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    juce::String caption;
};

class LevelMeter final : public juce::Component
{
public:
    explicit LevelMeter (bool vertical = true) : isVertical (vertical) {}
    /** Linear peak; the display decays smoothly. */
    void setLevel (float linearPeak);
    void paint (juce::Graphics& g) override;

private:
    bool isVertical;
    float displayed = 0.0f;
    float held = 0.0f;
    int holdFrames = 0;
};

/** Configures a label as a small upper-case caption or a value display. */
void styleCaption (juce::Label& label, juce::Justification j = juce::Justification::centredLeft);
void styleValue (juce::Label& label, juce::FontOptions font, juce::Colour colour = Colours::textPrimary,
                 juce::Justification j = juce::Justification::centredLeft);

/** Makes a toggle-style text button with a given "on" colour. */
void styleToggle (juce::TextButton& b, juce::Colour on);

} // namespace aidj::app
