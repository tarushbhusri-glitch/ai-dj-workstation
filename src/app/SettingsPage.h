#pragma once
// Settings (spec 12.2 / Part 15): audio device, watched folders, data location,
// data deletion, about and licences.

#include "AppServices.h"
#include "Widgets.h"

namespace aidj::app
{

class SettingsPage final : public juce::Component, private juce::ChangeListener
{
public:
    explicit SettingsPage (AppServices& services);
    ~SettingsPage() override;

    std::function<void (const juce::String&)> onMessage;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;
    /** Scrolls to the "Music sources" section (Online Music's set-up button). */
    void showMusicSources();

private:
    class Content;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    AppServices& services;
    juce::Viewport viewport;
    std::unique_ptr<Content> content;
};

} // namespace aidj::app
