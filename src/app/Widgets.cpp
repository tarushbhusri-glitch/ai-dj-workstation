#include "Widgets.h"

#include "aidj/core/TimeFormat.h"

namespace aidj::app
{

Knob::Knob (const juce::String& captionText, double min, double max, double defaultValue, bool bipolar)
    : caption (captionText)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRange (min, max, 0.0);
    slider.setValue (defaultValue, juce::dontSendNotification);
    slider.setDoubleClickReturnValue (true, defaultValue);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    slider.getProperties().set ("bipolar", bipolar);
    slider.setMouseDragSensitivity (180);
    slider.onValueChange = [this]
    {
        if (onChange)
            onChange (slider.getValue());
    };
    addAndMakeVisible (slider);
}

void Knob::setValueSilently (double v)
{
    if (! slider.isMouseButtonDown() && std::abs (slider.getValue() - v) > 1.0e-6)
        slider.setValue (v, juce::dontSendNotification);
}

void Knob::resized()
{
    auto area = getLocalBounds();
    area.removeFromBottom (14);
    slider.setBounds (area);
}

void Knob::paint (juce::Graphics& g)
{
    g.setColour (Colours::textMuted);
    g.setFont (Fonts::label());
    g.drawText (caption, getLocalBounds().removeFromBottom (14), juce::Justification::centred);
}

//==============================================================================
void LevelMeter::setLevel (float linearPeak)
{
    const auto next = std::max (linearPeak, displayed * 0.82f);
    if (next >= held)
    {
        held = next;
        holdFrames = 30;
    }
    else if (--holdFrames <= 0)
    {
        held = std::max (next, held * 0.9f);
    }
    if (std::abs (next - displayed) > 1.0e-4f || holdFrames > 0)
    {
        displayed = next;
        repaint();
    }
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (Colours::background);
    g.fillRoundedRectangle (bounds, 2.0f);
    auto toProportion = [] (float v)
    { return juce::jlimit (0.0f, 1.0f, static_cast<float> ((core::gainToDecibels (v, -48.0) + 48.0) / 48.0)); };
    const auto p = toProportion (displayed);
    const auto h = toProportion (held);

    // Segmented: green to -6 dB, amber to -1 dB, red above.
    const int segments = 24;
    for (int i = 0; i < segments; ++i)
    {
        const auto s0 = static_cast<float> (i) / segments;
        if (s0 >= p)
            break;
        const auto colour = s0 > 0.97f ? Colours::error : s0 > 0.86f ? Colours::warning : Colours::success;
        g.setColour (colour);
        if (isVertical)
        {
            const auto segH = bounds.getHeight() / segments;
            g.fillRect (bounds.getX() + 1.0f, bounds.getBottom() - static_cast<float> (i + 1) * segH + 1.0f, bounds.getWidth() - 2.0f, segH - 1.5f);
        }
        else
        {
            const auto segW = bounds.getWidth() / segments;
            g.fillRect (bounds.getX() + static_cast<float> (i) * segW + 1.0f, bounds.getY() + 1.0f, segW - 1.5f, bounds.getHeight() - 2.0f);
        }
    }
    if (h > 0.01f)
    {
        g.setColour (Colours::textPrimary.withAlpha (0.7f));
        if (isVertical)
            g.fillRect (bounds.getX() + 1.0f, bounds.getBottom() - h * bounds.getHeight(), bounds.getWidth() - 2.0f, 1.5f);
        else
            g.fillRect (bounds.getX() + h * bounds.getWidth() - 1.5f, bounds.getY() + 1.0f, 1.5f, bounds.getHeight() - 2.0f);
    }
}

//==============================================================================
void styleCaption (juce::Label& label, juce::Justification j)
{
    label.setFont (Fonts::label());
    label.setColour (juce::Label::textColourId, Colours::textMuted);
    label.setJustificationType (j);
    label.setInterceptsMouseClicks (false, false);
}

void styleValue (juce::Label& label, juce::FontOptions font, juce::Colour colour, juce::Justification j)
{
    label.setFont (font);
    label.setColour (juce::Label::textColourId, colour);
    label.setJustificationType (j);
    label.setMinimumHorizontalScale (0.6f);
    label.setInterceptsMouseClicks (false, false);
}

void styleToggle (juce::TextButton& b, juce::Colour on)
{
    b.setClickingTogglesState (false);
    b.setColour (juce::TextButton::buttonOnColourId, on);
    b.setColour (juce::TextButton::textColourOnId, Colours::background);
}

} // namespace aidj::app
