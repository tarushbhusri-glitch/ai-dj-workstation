#include "Theme.h"

namespace aidj::app
{

Theme::Theme()
{
    auto scheme = juce::LookAndFeel_V4::getDarkColourScheme();
    using UI = juce::LookAndFeel_V4::ColourScheme::UIColour;
    scheme.setUIColour (UI::windowBackground, Colours::background);
    scheme.setUIColour (UI::widgetBackground, Colours::panel);
    scheme.setUIColour (UI::menuBackground, Colours::panel);
    scheme.setUIColour (UI::outline, Colours::panelBorder);
    scheme.setUIColour (UI::defaultText, Colours::textPrimary);
    scheme.setUIColour (UI::defaultFill, Colours::accent);
    scheme.setUIColour (UI::highlightedText, Colours::textPrimary);
    scheme.setUIColour (UI::highlightedFill, Colours::accent.withAlpha (0.35f));
    scheme.setUIColour (UI::menuText, Colours::textPrimary);
    setColourScheme (scheme);

    setColour (juce::Slider::thumbColourId, Colours::accent);
    setColour (juce::Slider::trackColourId, Colours::accent.withAlpha (0.6f));
    setColour (juce::Slider::backgroundColourId, Colours::panelBorder);
    setColour (juce::TextButton::buttonColourId, Colours::panel);
    setColour (juce::TextButton::buttonOnColourId, Colours::accent);
    setColour (juce::Label::textColourId, Colours::textPrimary);
}

} // namespace aidj::app
