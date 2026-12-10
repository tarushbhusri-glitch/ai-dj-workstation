#pragma once
// Application shell (spec 12.2): left navigation, the active page and a status bar.
// Navigation: Home, Music Library, Online Music, Playlists and Sets, AI DJ Studio, Professional Decks,
// Session History, Settings.

#include "AppServices.h"
#include "DecksPage.h"
#include "HistoryPage.h"
#include "HomePage.h"
#include "LibraryPage.h"
#include "OnlinePage.h"
#include "SetPlannerPage.h"
#include "SettingsPage.h"
#include "StudioPage.h"

namespace aidj::app
{

class MainComponent final : public juce::Component,
                            public juce::DragAndDropContainer,
                            public juce::FileDragAndDropTarget,
                            private juce::Timer,
                            private juce::ChangeListener
{
public:
    enum class Page { home, library, online, playlists, studio, decks, history, settings };

    MainComponent (control::AppPaths paths, bool openAudio = true);
    ~MainComponent() override;

    AppServices& appServices() noexcept { return *services; }
    StudioPage& studioPage() noexcept { return *studio; }
    SetPlannerPage& plannerPage() noexcept { return *planner; }
    OnlinePage& onlinePage() noexcept { return *onlineMusic; }
    SettingsPage& settingsPage() noexcept { return *settings; }
    void showPage (Page page);
    [[nodiscard]] Page currentPage() const noexcept { return page; }

    /** Imports `file` (if needed) and loads it onto `deck` (-1 = a free deck). Synchronous import, async decode. */
    bool importAndLoad (const juce::File& file, int deck = -1);
    /** Loads a library track onto a deck; refuses a deck that is playing. */
    bool loadToDeck (std::int64_t trackId, int deck);

    void setStatus (const juce::String& text, juce::Colour colour = Colours::textMuted);
    [[nodiscard]] juce::String describeState();

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void applyInterfaceLevel();
    bool beginnerApplied = false, levelKnown = false;

    Theme theme;
    std::unique_ptr<AppServices> services;
    juce::TooltipWindow tooltips { this, 600 };

    struct NavItem
    {
        Page page;
        juce::String label;
        std::unique_ptr<juce::TextButton> button;
    };
    std::vector<NavItem> nav;
    Page page = Page::home;

    std::unique_ptr<HomePage> home;
    std::unique_ptr<LibraryPage> library;
    std::unique_ptr<DecksPage> decksPage;
    std::unique_ptr<SettingsPage> settings;
    std::unique_ptr<StudioPage> studio;
    std::unique_ptr<HistoryPage> history;
    std::unique_ptr<SetPlannerPage> planner;
    std::unique_ptr<OnlinePage> onlineMusic;

    juce::Label statusLabel, analysisLabel, modeLabel, deviceLabel, cpuLabel;
    juce::uint32 statusTime = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace aidj::app
