#pragma once
// Application look-and-feel: one place for colours, spacing and typography so the UI
// stays consistent as it grows (spec Part 12.4).

#include <juce_gui_basics/juce_gui_basics.h>

namespace aidj::app
{

namespace Colours
{
inline const juce::Colour background   { 0xff15171c };
inline const juce::Colour panel        { 0xff1e2128 };
inline const juce::Colour panelBorder  { 0xff2b2f38 };
inline const juce::Colour textPrimary  { 0xffe8eaee };
inline const juce::Colour textMuted    { 0xff8b919c };
inline const juce::Colour accent       { 0xff3fb6a8 };   // teal: primary actions, playhead
inline const juce::Colour warning      { 0xffe0a03a };
inline const juce::Colour error        { 0xffe0605a };
} // namespace Colours

namespace Spacing
{
inline constexpr int unit = 8;
inline constexpr int outer = 2 * unit;
inline constexpr int controlHeight = 4 * unit;
} // namespace Spacing

class Theme final : public juce::LookAndFeel_V4
{
public:
    Theme();
};

} // namespace aidj::app
