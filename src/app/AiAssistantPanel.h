#pragma once
// AI assistant strip on the Professional Decks page (spec 12.3 "AI recommendations ... the AI
// assistant panel should be collapsible"): mode switch (Manual / Co-pilot / Autopilot), what the
// AI plans next and why, the transition countdown, and the steering buttons.

#include "AppServices.h"
#include "Widgets.h"

namespace aidj::app
{

/** Segmented Manual / Co-pilot / Autopilot switch. Switching never interrupts the audio. */
class ModeSwitch final : public juce::Component
{
public:
    explicit ModeSwitch (AppServices& services);
    void refresh();
    void resized() override;
    std::function<void (const juce::String&)> onMessage;

private:
    AppServices& services;
    juce::TextButton buttons[3] { juce::TextButton ("MANUAL"), juce::TextButton ("CO-PILOT"), juce::TextButton ("AUTOPILOT") };
};

class AiAssistantPanel final : public juce::Component
{
public:
    explicit AiAssistantPanel (AppServices& services);

    void refresh();
    [[nodiscard]] bool isCollapsed() const noexcept { return collapsed; }
    [[nodiscard]] int preferredHeight() const noexcept { return collapsed ? 34 : 70; }
    std::function<void()> onLayoutChange;
    std::function<void (const juce::String&)> onMessage;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    AppServices& services;
    ModeSwitch modeSwitch;
    juce::TextButton approveButton { "Approve" }, swapButton { "Pick another" }, mixNowButton { "Mix now" },
        emergencyButton { "Emergency stop" }, collapseButton { "AI" };
    juce::Rectangle<int> infoArea;
    bool collapsed = false;
};

} // namespace aidj::app
