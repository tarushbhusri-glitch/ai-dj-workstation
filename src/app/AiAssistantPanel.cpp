#include "AiAssistantPanel.h"

namespace aidj::app
{

using Phase = control::AutoDjStatus::Phase;

namespace
{
juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
juce::String clock (double seconds)
{
    const auto s = juce::jmax (0, static_cast<int> (seconds));
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}
const juce::String dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
} // namespace

ModeSwitch::ModeSwitch (AppServices& s) : services (s)
{
    const char* tips[] = { "You mix. The AI stays out of the way (the music keeps playing).",
                           "The AI suggests the next track and the mix; you approve or choose.",
                           "The AI picks the tracks and performs every transition." };
    for (int i = 0; i < 3; ++i)
    {
        auto& b = buttons[i];
        b.setClickingTogglesState (false);
        b.setTooltip (tips[i]);
        b.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 2 ? juce::Button::ConnectedOnRight : 0));
        b.onClick = [this, i] {
            const auto error = services.switchMode (i);
            if (onMessage)
                onMessage (error.isNotEmpty() ? error : juce::String (i == 0 ? "Manual: you are in control" : i == 1 ? "Co-pilot on" : "Autopilot on"));
            refresh();
        };
        addAndMakeVisible (b);
    }
    refresh();
}

void ModeSwitch::refresh()
{
    const auto mode = services.currentMode();
    const juce::Colour colours[] = { Colours::textMuted, Colours::ai, Colours::ai };
    for (int i = 0; i < 3; ++i)
    {
        const bool on = mode == i;
        buttons[i].setToggleState (on, juce::dontSendNotification);
        buttons[i].setColour (juce::TextButton::buttonColourId, on ? colours[i].withAlpha (i == 0 ? 0.35f : 0.5f) : Colours::panelRaised);
        buttons[i].setColour (juce::TextButton::textColourOffId, on ? Colours::textPrimary : Colours::textMuted);
    }
}

void ModeSwitch::resized()
{
    auto area = getLocalBounds();
    const auto w = area.getWidth() / 3;
    for (int i = 0; i < 3; ++i)
        buttons[i].setBounds (i == 2 ? area : area.removeFromLeft (w));
}

AiAssistantPanel::AiAssistantPanel (AppServices& s) : services (s), modeSwitch (s)
{
    modeSwitch.onMessage = [this] (const juce::String& m) { if (onMessage) onMessage (m); refresh(); };
    addAndMakeVisible (modeSwitch);
    approveButton.setColour (juce::TextButton::buttonColourId, Colours::ai.withAlpha (0.45f));
    approveButton.onClick = [this] { services.autoDj().approveNext(); refresh(); };
    swapButton.onClick = [this] { services.autoDj().skipNext(); refresh(); };
    mixNowButton.onClick = [this] { services.autoDj().mixNow(); refresh(); };
    emergencyButton.setColour (juce::TextButton::buttonColourId, Colours::error.withAlpha (0.6f));
    emergencyButton.setTooltip ("Cancel any transition and fade the master out within a second (Shift+Esc)");
    emergencyButton.onClick = [this] { services.autoDj().emergencyStop(); refresh(); };
    collapseButton.setTooltip ("Show or hide the AI assistant");
    collapseButton.onClick = [this] {
        collapsed = ! collapsed;
        resized();
        if (onLayoutChange)
            onLayoutChange();
    };
    for (auto* b : { &approveButton, &swapButton, &mixNowButton, &emergencyButton, &collapseButton })
        addAndMakeVisible (b);
}

void AiAssistantPanel::refresh()
{
    modeSwitch.refresh();
    const auto& st = services.autoDj().status();
    const bool active = services.autoDj().active();
    approveButton.setVisible (! collapsed && active && st.phase == Phase::awaitingApproval);
    swapButton.setVisible (! collapsed && active && st.nextId != 0);
    mixNowButton.setVisible (! collapsed && active && st.nextId != 0);
    swapButton.setEnabled (st.phase != Phase::mixing);
    mixNowButton.setEnabled (st.phase != Phase::mixing);
    emergencyButton.setVisible (! collapsed);
    collapseButton.setButtonText (collapsed ? "AI +" : "AI -");
    repaint();
}

void AiAssistantPanel::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat());
    const auto& st = services.autoDj().status();
    const bool active = services.autoDj().active();
    auto area = infoArea;
    g.setFont (Fonts::small());
    if (! active)
    {
        g.setColour (Colours::textMuted);
        g.drawText ("Manual mode. Switch to Co-pilot for suggestions or Autopilot to let the AI mix"
                        + (services.lastRequest().isNotEmpty() ? " (" + services.lastRequest() + ")" : juce::String()),
                    area, juce::Justification::centredLeft, true);
        return;
    }
    const auto top = collapsed ? area : area.removeFromTop (area.getHeight() / 2);
    g.setColour (Colours::ai);
    juce::String line = st.nextId != 0 ? "NEXT: " + utf8 (st.nextTitle) + "  (" + juce::String (juce::roundToInt (st.nextScore)) + "/100)"
                                       : juce::String (st.phase == Phase::finishing ? "Last track of the session" : "Choosing the next track...");
    if (st.phase == Phase::mixing)
        line = "MIXING: " + utf8 (st.transitionSummary);
    else if (st.secondsUntilTransition >= 0.0 && ! st.transitionSummary.empty())
        line << dot << (st.phase == Phase::awaitingApproval ? "suggested mix in " : "mix in ") << clock (st.secondsUntilTransition);
    g.drawText (line, top, juce::Justification::centredLeft, true);
    if (! collapsed)
    {
        g.setColour (Colours::textMuted);
        juce::String why = st.nextReason.empty() ? utf8 (st.message) : "Why: " + utf8 (st.nextReason);
        if (! st.transitionSummary.empty() && st.phase != Phase::mixing)
            why << dot << utf8 (st.transitionSummary);
        g.drawText (why, area, juce::Justification::centredLeft, true);
    }
}

void AiAssistantPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    collapseButton.setBounds (area.removeFromRight (48).withSizeKeepingCentre (48, 22));
    area.removeFromRight (Spacing::gap);
    modeSwitch.setBounds (area.removeFromLeft (300).withSizeKeepingCentre (300, collapsed ? 22 : 28));
    area.removeFromLeft (Spacing::outer);
    if (! collapsed)
    {
        emergencyButton.setBounds (area.removeFromRight (130).withSizeKeepingCentre (130, 28));
        area.removeFromRight (Spacing::gap);
        mixNowButton.setBounds (area.removeFromRight (90).withSizeKeepingCentre (90, 28));
        area.removeFromRight (4);
        swapButton.setBounds (area.removeFromRight (110).withSizeKeepingCentre (110, 28));
        area.removeFromRight (4);
        approveButton.setBounds (area.removeFromRight (90).withSizeKeepingCentre (90, 28));
        area.removeFromRight (Spacing::gap);
    }
    infoArea = area;
    refresh();
}

} // namespace aidj::app
