#pragma once
// Application look-and-feel: one place for colours, spacing and typography so the UI stays
// consistent as it grows (spec Part 12.4). Flat, dark, high-contrast; no gradients or
// decorative effects. Deck A is teal, deck B is amber everywhere (waveforms, buttons, meters).

#include <juce_gui_basics/juce_gui_basics.h>

namespace aidj::app
{

namespace Colours
{
inline const juce::Colour background   { 0xff121419 };
inline const juce::Colour panel        { 0xff1b1e25 };
inline const juce::Colour panelRaised  { 0xff232731 };
inline const juce::Colour panelBorder  { 0xff2e333e };
inline const juce::Colour textPrimary  { 0xffe9ebef };
inline const juce::Colour textMuted    { 0xff8d93a0 };
inline const juce::Colour textFaint    { 0xff5d6370 };
inline const juce::Colour accent       { 0xff3fb6a8 };   // primary actions, deck A
inline const juce::Colour deckA        { 0xff3fb6a8 };
inline const juce::Colour deckB        { 0xffe3a03f };
inline const juce::Colour ai           { 0xff8f7cf0 };   // AI suggestions / Autopilot
inline const juce::Colour warning      { 0xffe0a03a };
inline const juce::Colour error        { 0xffe0605a };
inline const juce::Colour success      { 0xff5cc27a };
inline const juce::Colour waveLow      { 0xff3d7be0 };
inline const juce::Colour waveMid      { 0xff4fd18b };
inline const juce::Colour waveHigh     { 0xfff2f2f2 };

inline juce::Colour forDeck (int deck) { return deck == 0 ? deckA : deckB; }
} // namespace Colours

namespace Spacing
{
inline constexpr int unit = 8;
inline constexpr int outer = 2 * unit;
inline constexpr int gap = unit;
inline constexpr int controlHeight = 4 * unit;
inline constexpr int smallControlHeight = 3 * unit;
inline constexpr float radius = 4.0f;
} // namespace Spacing

namespace Fonts
{
juce::FontOptions body();       // 14 px
juce::FontOptions small();      // 12 px
juce::FontOptions label();      // 11 px caps labels
juce::FontOptions title();      // 18 px semibold
juce::FontOptions heading();    // 24 px
juce::FontOptions display();    // 32 px numeric (BPM / time)
juce::FontOptions mono (float size);
} // namespace Fonts

class Theme final : public juce::LookAndFeel_V4
{
public:
    Theme();

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end,
                           juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& background, bool highlighted,
                               bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawTableHeaderBackground (juce::Graphics&, juce::TableHeaderComponent&) override;
    void drawTableHeaderColumn (juce::Graphics&, juce::TableHeaderComponent&, const juce::String& name, int columnId,
                                int width, int height, bool isMouseOver, bool isMouseDown, int columnFlags) override;
    void fillTextEditorBackground (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getLabelFont (juce::Label&) override;
    void drawTickBox (juce::Graphics&, juce::Component&, float x, float y, float w, float h, bool ticked, bool enabled,
                      bool highlighted, bool down) override;
};

/** Draws a panel background with a 1 px border. */
void drawPanel (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fill = Colours::panel);

} // namespace aidj::app
