#pragma once
// Home: library summary and quick actions (spec 12.2 beginner entry point).

#include "AppServices.h"
#include "Widgets.h"

namespace aidj::app
{

class HomePage final : public juce::Component, private juce::ChangeListener
{
public:
    explicit HomePage (AppServices& services);
    ~HomePage() override;

    std::function<void()> onImport, onOpenDecks, onOpenLibrary, onOpenStudio;
    /** START MIXING / Continue a Mix: start the AI with this request text. */
    std::function<void (const juce::String& request)> onStartMixing;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override { if (isVisible()) refresh(); }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { if (isVisible()) refresh(); }
    void refresh();

    AppServices& services;
    juce::Label heading, subheading, status, continueInfo;
    juce::TextButton startButton { "START MIXING" }, createButton { "Create a Mix" }, continueButton { "Continue a Mix" },
        exploreButton { "Explore Music" };
    juce::TextButton importButton { "Import music" }, decksButton { "Open the decks" }, libraryButton { "Browse library" };
    juce::String continueRequest;
    struct Stat { juce::String label, value; };
    std::vector<Stat> stats;
};

/** Honest placeholder for a page whose milestone has not been built yet (spec Rule 8). */
class PlaceholderPage final : public juce::Component
{
public:
    PlaceholderPage (juce::String title, juce::String body) : titleText (std::move (title)), bodyText (std::move (body)) {}
    void paint (juce::Graphics& g) override;

private:
    juce::String titleText, bodyText;
};

} // namespace aidj::app
