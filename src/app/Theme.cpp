#include "Theme.h"

namespace aidj::app
{

namespace Fonts
{
namespace
{
juce::FontOptions base (float size, int style = juce::Font::plain)
{
#if JUCE_WINDOWS
    return juce::FontOptions ("Segoe UI", size, style);
#else
    return juce::FontOptions (size, style);
#endif
}
} // namespace
juce::FontOptions body() { return base (14.0f); }
juce::FontOptions small() { return base (12.0f); }
juce::FontOptions label() { return base (11.0f, juce::Font::bold); }
juce::FontOptions title() { return base (18.0f, juce::Font::bold); }
juce::FontOptions heading() { return base (24.0f, juce::Font::bold); }
juce::FontOptions display() { return base (30.0f, juce::Font::bold); }
juce::FontOptions mono (float size)
{
#if JUCE_WINDOWS
    return juce::FontOptions ("Consolas", size, juce::Font::plain);
#else
    return juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), size, juce::Font::plain);
#endif
}
} // namespace Fonts

void drawPanel (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fill)
{
    g.setColour (fill);
    g.fillRoundedRectangle (area, Spacing::radius);
    g.setColour (Colours::panelBorder);
    g.drawRoundedRectangle (area.reduced (0.5f), Spacing::radius, 1.0f);
}

Theme::Theme()
{
    auto scheme = juce::LookAndFeel_V4::getDarkColourScheme();
    using UI = juce::LookAndFeel_V4::ColourScheme::UIColour;
    scheme.setUIColour (UI::windowBackground, Colours::background);
    scheme.setUIColour (UI::widgetBackground, Colours::panelRaised);
    scheme.setUIColour (UI::menuBackground, Colours::panelRaised);
    scheme.setUIColour (UI::outline, Colours::panelBorder);
    scheme.setUIColour (UI::defaultText, Colours::textPrimary);
    scheme.setUIColour (UI::defaultFill, Colours::accent);
    scheme.setUIColour (UI::highlightedText, Colours::textPrimary);
    scheme.setUIColour (UI::highlightedFill, Colours::accent.withAlpha (0.35f));
    scheme.setUIColour (UI::menuText, Colours::textPrimary);
    setColourScheme (scheme);

#if JUCE_WINDOWS
    setDefaultSansSerifTypefaceName ("Segoe UI");
#endif

    setColour (juce::Slider::thumbColourId, Colours::textPrimary);
    setColour (juce::Slider::trackColourId, Colours::accent);
    setColour (juce::Slider::backgroundColourId, Colours::panelBorder);
    setColour (juce::Slider::rotarySliderFillColourId, Colours::accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, Colours::panelBorder);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextButton::buttonColourId, Colours::panelRaised);
    setColour (juce::TextButton::buttonOnColourId, Colours::accent);
    setColour (juce::TextButton::textColourOffId, Colours::textPrimary);
    setColour (juce::TextButton::textColourOnId, Colours::background);
    setColour (juce::Label::textColourId, Colours::textPrimary);
    setColour (juce::TextEditor::backgroundColourId, Colours::background);
    setColour (juce::TextEditor::outlineColourId, Colours::panelBorder);
    setColour (juce::TextEditor::focusedOutlineColourId, Colours::accent);
    setColour (juce::TextEditor::textColourId, Colours::textPrimary);
    setColour (juce::ComboBox::backgroundColourId, Colours::panelRaised);
    setColour (juce::ComboBox::outlineColourId, Colours::panelBorder);
    setColour (juce::ListBox::backgroundColourId, Colours::panel);
    setColour (juce::TableHeaderComponent::backgroundColourId, Colours::panelRaised);
    setColour (juce::TableHeaderComponent::textColourId, Colours::textMuted);
    setColour (juce::ScrollBar::thumbColourId, Colours::panelBorder.brighter (0.2f));
    setColour (juce::PopupMenu::backgroundColourId, Colours::panelRaised);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Colours::accent.withAlpha (0.3f));
    setColour (juce::ProgressBar::foregroundColourId, Colours::accent);
    setColour (juce::ProgressBar::backgroundColourId, Colours::panelBorder);
    setColour (juce::ToggleButton::tickColourId, Colours::accent);
    setColour (juce::ToggleButton::textColourId, Colours::textPrimary);
    setColour (juce::AlertWindow::backgroundColourId, Colours::panelRaised);
    setColour (juce::ResizableWindow::backgroundColourId, Colours::background);
}

void Theme::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
                              juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (2.0f);
    const auto radius = std::min (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const auto fill = slider.findColour (juce::Slider::rotarySliderFillColourId);
    const auto angle = start + pos * (end - start);

    // Track
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f, start, end, true);
    g.setColour (Colours::panelBorder);
    g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Value arc from the centre detent for bipolar knobs (filter, EQ), from the start otherwise.
    const bool bipolar = slider.getProperties().getWithDefault ("bipolar", false);
    const auto from = bipolar ? (start + end) * 0.5f : start;
    juce::Path value;
    value.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f, std::min (from, angle),
                         std::max (from, angle), true);
    g.setColour (slider.isEnabled() ? fill : fill.withAlpha (0.3f));
    g.strokePath (value, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Cap and pointer
    const auto capRadius = radius - 6.0f;
    g.setColour (Colours::panelRaised);
    g.fillEllipse (juce::Rectangle<float> (capRadius * 2.0f, capRadius * 2.0f).withCentre (centre));
    g.setColour (Colours::panelBorder);
    g.drawEllipse (juce::Rectangle<float> (capRadius * 2.0f, capRadius * 2.0f).withCentre (centre), 1.0f);
    juce::Path pointer;
    pointer.addRoundedRectangle (-1.5f, -capRadius, 3.0f, capRadius * 0.6f, 1.5f);
    g.setColour (Colours::textPrimary);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre));
}

void Theme::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                              juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearVertical && style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minPos, maxPos, style, slider);
        return;
    }
    const bool vertical = style == juce::Slider::LinearVertical;
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
    const auto trackThickness = 4.0f;
    const auto track = vertical ? area.withSizeKeepingCentre (trackThickness, area.getHeight())
                                : area.withSizeKeepingCentre (area.getWidth(), trackThickness);
    g.setColour (Colours::background);
    g.fillRoundedRectangle (track, 2.0f);

    const auto fill = slider.findColour (juce::Slider::trackColourId);
    const bool bipolar = slider.getProperties().getWithDefault ("bipolar", false);
    juce::Rectangle<float> filled;
    if (vertical)
    {
        const auto zero = bipolar ? area.getCentreY() : area.getBottom();
        filled = juce::Rectangle<float>::leftTopRightBottom (track.getX(), std::min (zero, pos), track.getRight(),
                                                             std::max (zero, pos));
    }
    else
    {
        const auto zero = bipolar ? area.getCentreX() : area.getX();
        filled = juce::Rectangle<float>::leftTopRightBottom (std::min (zero, pos), track.getY(), std::max (zero, pos),
                                                             track.getBottom());
    }
    g.setColour (fill.withAlpha (slider.isEnabled() ? 0.9f : 0.3f));
    g.fillRoundedRectangle (filled, 2.0f);

    // Fader cap
    const auto cap = vertical ? juce::Rectangle<float> (std::min (area.getWidth(), 34.0f), 14.0f).withCentre ({ area.getCentreX(), pos })
                              : juce::Rectangle<float> (14.0f, std::min (area.getHeight(), 34.0f)).withCentre ({ pos, area.getCentreY() });
    g.setColour (Colours::panelRaised.brighter (0.15f));
    g.fillRoundedRectangle (cap, 3.0f);
    g.setColour (Colours::textPrimary);
    if (vertical)
        g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 8.0f, 2.0f));
    else
        g.fillRect (cap.withSizeKeepingCentre (2.0f, cap.getHeight() - 8.0f));
}

void Theme::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& background, bool highlighted,
                                  bool down)
{
    auto area = b.getLocalBounds().toFloat().reduced (0.5f);
    auto colour = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : background;
    if (! b.isEnabled())
        colour = colour.withMultipliedAlpha (0.4f);
    else if (down)
        colour = colour.brighter (0.15f);
    else if (highlighted)
        colour = colour.brighter (0.07f);
    g.setColour (colour);
    g.fillRoundedRectangle (area, Spacing::radius);
    if (! b.getToggleState())
    {
        g.setColour (Colours::panelBorder);
        g.drawRoundedRectangle (area, Spacing::radius, 1.0f);
    }
}

juce::Font Theme::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return juce::Font (buttonHeight < 24 ? Fonts::small() : buttonHeight >= 56 ? Fonts::title() : Fonts::body()).boldened();
}

void Theme::drawTableHeaderBackground (juce::Graphics& g, juce::TableHeaderComponent& header)
{
    g.fillAll (Colours::panelRaised);
    g.setColour (Colours::panelBorder);
    g.fillRect (0, header.getHeight() - 1, header.getWidth(), 1);
}

void Theme::drawTableHeaderColumn (juce::Graphics& g, juce::TableHeaderComponent&, const juce::String& name, int,
                                   int width, int height, bool isMouseOver, bool, int columnFlags)
{
    if (isMouseOver)
        g.fillAll (Colours::panelBorder.withAlpha (0.4f));
    auto area = juce::Rectangle<int> (width, height).reduced (8, 0);
    g.setColour (Colours::textMuted);
    g.setFont (Fonts::label());
    g.drawFittedText (name.toUpperCase(), area, juce::Justification::centredLeft, 1);
    if ((columnFlags & (juce::TableHeaderComponent::sortedForwards | juce::TableHeaderComponent::sortedBackwards)) != 0)
    {
        juce::Path arrow;
        const bool forwards = (columnFlags & juce::TableHeaderComponent::sortedForwards) != 0;
        arrow.addTriangle (0.0f, forwards ? 0.0f : 5.0f, 8.0f, forwards ? 0.0f : 5.0f, 4.0f, forwards ? 5.0f : 0.0f);
        g.setColour (Colours::accent);
        g.fillPath (arrow, juce::AffineTransform::translation (static_cast<float> (width - 16), static_cast<float> (height) * 0.5f - 2.5f));
    }
}

void Theme::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    g.setColour (e.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (juce::Rectangle<int> (w, h).toFloat(), Spacing::radius);
}

void Theme::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    g.setColour (e.hasKeyboardFocus (true) ? Colours::accent : Colours::panelBorder);
    g.drawRoundedRectangle (juce::Rectangle<int> (w, h).toFloat().reduced (0.5f), Spacing::radius, 1.0f);
}

void Theme::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto area = juce::Rectangle<int> (w, h).toFloat().reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (area, Spacing::radius);
    g.setColour (Colours::panelBorder);
    g.drawRoundedRectangle (area, Spacing::radius, 1.0f);
    juce::Path arrow;
    arrow.addTriangle (0.0f, 0.0f, 8.0f, 0.0f, 4.0f, 5.0f);
    g.setColour (Colours::textMuted);
    g.fillPath (arrow, juce::AffineTransform::translation (static_cast<float> (w - 16), static_cast<float> (h) * 0.5f - 2.0f));
}

juce::Font Theme::getComboBoxFont (juce::ComboBox& box)
{
    return box.getHeight() < 24 ? juce::Font (Fonts::small()) : juce::Font (Fonts::body());
}

void Theme::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (4, 1, std::max (0, box.getWidth() - 22), box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}
juce::Font Theme::getLabelFont (juce::Label& l)
{
    return l.getFont().getHeight() > 0.0f ? l.getFont() : juce::Font (Fonts::body());
}

void Theme::drawTickBox (juce::Graphics& g, juce::Component&, float x, float y, float w, float h, bool ticked,
                         bool enabled, bool, bool)
{
    const auto box = juce::Rectangle<float> (x, y, w, h).reduced (1.0f);
    g.setColour (ticked ? Colours::accent : Colours::background);
    g.fillRoundedRectangle (box, 3.0f);
    g.setColour (ticked ? Colours::accent : Colours::panelBorder.brighter (0.3f));
    g.drawRoundedRectangle (box, 3.0f, 1.0f);
    if (ticked)
    {
        juce::Path tick;
        tick.startNewSubPath (box.getX() + box.getWidth() * 0.22f, box.getCentreY());
        tick.lineTo (box.getX() + box.getWidth() * 0.42f, box.getBottom() - box.getHeight() * 0.25f);
        tick.lineTo (box.getRight() - box.getWidth() * 0.2f, box.getY() + box.getHeight() * 0.25f);
        g.setColour (Colours::background.withAlpha (enabled ? 1.0f : 0.5f));
        g.strokePath (tick, juce::PathStrokeType (2.0f));
    }
}

} // namespace aidj::app
