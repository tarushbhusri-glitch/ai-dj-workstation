#include "SettingsPage.h"

#include "SettingsPanels.h"

namespace aidj::app
{

class SettingsPage::Content final : public juce::Component, private juce::ListBoxModel
{
public:
    explicit Content (SettingsPage& p)
        : page (p), services (p.services),
          deviceSelector (services.devices(), 0, 0, 2, 4, false, false, true, false)
    {
        styleValue (interfaceHeading, Fonts::title());
        interfaceHeading.setText ("Interface and AI DJ", juce::dontSendNotification);
        addAndMakeVisible (interfaceHeading);
        levelBox.addItem ("Beginner: simple decks, the essentials only", 1);
        levelBox.addItem ("Professional: hot cues, loops, beat jump, grid editing, key shift", 2);
        levelBox.onChange = [this] {
            services.setBeginnerInterface (levelBox.getSelectedId() == 1);
            if (page.onMessage)
                page.onMessage (levelBox.getSelectedId() == 1 ? "Beginner interface" : "Professional interface");
        };
        addAndMakeVisible (levelBox);
        copilotBox.addItem ("Co-pilot suggests only (you load and mix)", 1);
        copilotBox.addItem ("Co-pilot suggests and prepares the free deck (you mix)", 2);
        copilotBox.addItem ("Co-pilot mixes when you approve", 3);
        copilotBox.onChange = [this] {
            const auto level = static_cast<control::CopilotLevel> (copilotBox.getSelectedId() - 1);
            services.autoDj().setCopilotLevel (level);
            services.db().setSetting ("ai.copilotLevel", std::to_string (copilotBox.getSelectedId() - 1));
        };
        addAndMakeVisible (copilotBox);
        styleCaption (levelCaption);
        levelCaption.setText ("INTERFACE", juce::dontSendNotification);
        styleCaption (copilotCaption);
        copilotCaption.setText ("CO-PILOT AUTOMATION LEVEL", juce::dontSendNotification);
        addAndMakeVisible (levelCaption);
        addAndMakeVisible (copilotCaption);
        weights = std::make_unique<AiWeightsPanel> (services);
        weights->onMessage = [this] (const juce::String& m) { if (page.onMessage) page.onMessage (m); };
        midiPanel = std::make_unique<MidiPanel> (services);
        midiPanel->onMessage = [this] (const juce::String& m) { if (page.onMessage) page.onMessage (m); };
        servicesPanel = std::make_unique<ServicesPanel> (services);
        servicesPanel->onMessage = [this] (const juce::String& m) { if (page.onMessage) page.onMessage (m); };
        updatesPanel = std::make_unique<UpdatesPanel> (services);
        addAndMakeVisible (*updatesPanel);
        styleValue (updatesHeading, Fonts::title());
        updatesHeading.setText ("Updates", juce::dontSendNotification);
        addAndMakeVisible (updatesHeading);
        addAndMakeVisible (*weights);
        addAndMakeVisible (*midiPanel);
        addAndMakeVisible (*servicesPanel);
        for (auto* l : { &weightsHeading, &midiHeading, &servicesHeading })
        {
            styleValue (*l, Fonts::title());
            addAndMakeVisible (l);
        }
        weightsHeading.setText ("AI DJ scoring and learning", juce::dontSendNotification);
        midiHeading.setText ("MIDI controllers", juce::dontSendNotification);
        servicesHeading.setText ("Music sources", juce::dontSendNotification);

        for (auto* l : { &audioHeading, &libraryHeading, &privacyHeading, &aboutHeading })
        {
            styleValue (*l, Fonts::title());
            addAndMakeVisible (l);
        }
        audioHeading.setText ("Audio output", juce::dontSendNotification);
        libraryHeading.setText ("Library", juce::dontSendNotification);
        privacyHeading.setText ("Privacy and data", juce::dontSendNotification);
        aboutHeading.setText ("About", juce::dontSendNotification);

        styleValue (audioHelp, Fonts::small(), Colours::textMuted);
        audioHelp.setText ("Choose Windows Audio (WASAPI) for low latency. Select a 4-output device to use "
                           "outputs 3/4 as the headphone cue. A buffer of 256-512 samples suits most PCs.",
                           juce::dontSendNotification);
        addAndMakeVisible (audioHelp);
        addAndMakeVisible (deviceSelector);
        styleValue (deviceStatus, Fonts::small(), Colours::accent);
        addAndMakeVisible (deviceStatus);

        styleCaption (watchCaption);
        watchCaption.setText ("WATCHED FOLDERS (new files are imported on Rescan and at start-up)", juce::dontSendNotification);
        addAndMakeVisible (watchCaption);
        watchList.setModel (this);
        watchList.setRowHeight (26);
        watchList.setColour (juce::ListBox::backgroundColourId, Colours::background);
        addAndMakeVisible (watchList);
        removeWatch.onClick = [this]
        {
            const auto row = watchList.getSelectedRow();
            if (row >= 0 && row < static_cast<int> (folders.size()))
            {
                services.db().removeWatchFolder (folders[static_cast<std::size_t> (row)].id);
                refresh();
            }
        };
        addAndMakeVisible (removeWatch);

        styleValue (dataInfo, Fonts::small(), Colours::textMuted);
        addAndMakeVisible (dataInfo);
        openData.onClick = [this] { services.paths().dataDir.revealToUser(); };
        addAndMakeVisible (openData);

        styleValue (privacyInfo, Fonts::small(), Colours::textMuted);
        privacyInfo.setText ("Your library, history and AI learning stay on this PC; the app sends no diagnostics. It only goes "
                             "online for the music sources above (searches, streams, Spotify song lists) and when you press "
                             "Check for updates. Your own audio files are only ever read.",
                             juce::dontSendNotification);
        addAndMakeVisible (privacyInfo);
        deleteHistory.setColour (juce::TextButton::buttonColourId, Colours::error.withAlpha (0.3f));
        deleteHistory.onClick = [this]
        {
            auto options = juce::MessageBoxOptions()
                               .withIconType (juce::MessageBoxIconType::WarningIcon)
                               .withTitle ("Delete listening history?")
                               .withMessage ("This removes play history, DJ sessions, transitions and feedback. Your library, "
                                             "playlists, cue points and analysis are kept. This cannot be undone.")
                               .withButton ("Delete", 1)
                               .withButton ("Cancel", 0);
            juce::AlertWindow::showAsync (options, [this] (int result)
            {
                if (result == 1)
                {
                    services.db().deleteHistoryAndFeedback();
                    services.libraryChanged();
                    if (page.onMessage)
                        page.onMessage ("Listening history and feedback deleted.");
                }
            });
        };
        addAndMakeVisible (deleteHistory);

        styleValue (about, Fonts::small(), Colours::textMuted, juce::Justification::topLeft);
        about.setText (juce::String ("AI DJ Workstation ") + JUCE_APPLICATION_VERSION_STRING
                           + "\nOpen-source components: JUCE (AGPLv3), Signalsmith Stretch and Linear (MIT), "
                             "SQLite (public domain), Catch2 (BSL-1.0, tests only). "
                             "See DEPENDENCY_LICENCES.md in the installation folder.",
                       juce::dontSendNotification);
        addAndMakeVisible (about);
        refresh();
    }

    void refresh()
    {
        weights->refresh();
        levelBox.setSelectedId (services.beginnerInterface() ? 1 : 2, juce::dontSendNotification);
        copilotBox.setSelectedId (static_cast<int> (services.autoDj().status().copilotLevel) + 1, juce::dontSendNotification);
        folders = services.db().watchFolders();
        watchList.updateContent();
        watchList.repaint();
        dataInfo.setText ("Library database: " + services.paths().databaseFile().getFullPathName(), juce::dontSendNotification);
        deviceStatus.setText (services.audioError().isNotEmpty() ? services.audioError() : services.deviceSummary(),
                              juce::dontSendNotification);
        deviceStatus.setColour (juce::Label::textColourId, services.audioError().isNotEmpty() ? Colours::error : Colours::accent);
    }

    int getNumRows() override { return static_cast<int> (folders.size()); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= static_cast<int> (folders.size()))
            return;
        if (selected)
            g.fillAll (Colours::accent.withAlpha (0.25f));
        g.setColour (Colours::textPrimary);
        g.setFont (Fonts::body());
        const auto& f = folders[static_cast<std::size_t> (row)];
        g.drawText (juce::String::fromUTF8 (f.path.c_str()), juce::Rectangle<int> (w, h).reduced (8, 0),
                    juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (Spacing::outer);
        interfaceHeading.setBounds (area.removeFromTop (30));
        {
            auto row = area.removeFromTop (18 + Spacing::controlHeight).withWidth (std::min (area.getWidth(), 900));
            auto left = row.removeFromLeft (row.getWidth() / 2 - 8);
            row.removeFromLeft (16);
            levelCaption.setBounds (left.removeFromTop (18));
            levelBox.setBounds (left);
            copilotCaption.setBounds (row.removeFromTop (18));
            copilotBox.setBounds (row);
        }
        area.removeFromTop (24);
        weightsHeading.setBounds (area.removeFromTop (30));
        weights->setBounds (area.removeFromTop (AiWeightsPanel::kHeight).withWidth (std::min (area.getWidth(), 900)));
        area.removeFromTop (24);
        audioHeading.setBounds (area.removeFromTop (30));
        audioHelp.setBounds (area.removeFromTop (36));
        deviceSelector.setBounds (area.removeFromTop (300).withWidth (std::min (area.getWidth(), 620)));
        deviceStatus.setBounds (area.removeFromTop (22));
        area.removeFromTop (24);
        midiHeading.setBounds (area.removeFromTop (30));
        midiPanel->setBounds (area.removeFromTop (MidiPanel::kHeight).withWidth (std::min (area.getWidth(), 900)));
        area.removeFromTop (24);
        libraryHeading.setBounds (area.removeFromTop (30));
        watchCaption.setBounds (area.removeFromTop (20));
        auto watchArea = area.removeFromTop (120).withWidth (std::min (area.getWidth(), 720));
        removeWatch.setBounds (watchArea.removeFromRight (120).removeFromTop (Spacing::controlHeight).withTrimmedLeft (8));
        watchList.setBounds (watchArea);
        area.removeFromTop (8);
        auto dataRow = area.removeFromTop (Spacing::controlHeight);
        openData.setBounds (dataRow.removeFromRight (160).withTrimmedLeft (8));
        dataInfo.setBounds (dataRow);
        area.removeFromTop (24);
        servicesHeading.setBounds (area.removeFromTop (30));
        servicesPanel->setBounds (area.removeFromTop (ServicesPanel::kHeight).withWidth (std::min (area.getWidth(), 900)));
        area.removeFromTop (24);
        privacyHeading.setBounds (area.removeFromTop (30));
        privacyInfo.setBounds (area.removeFromTop (36));
        deleteHistory.setBounds (area.removeFromTop (Spacing::controlHeight).withWidth (300));
        area.removeFromTop (24);
        updatesHeading.setBounds (area.removeFromTop (30));
        updatesPanel->setBounds (area.removeFromTop (UpdatesPanel::kHeight).withWidth (std::min (area.getWidth(), 900)));
        area.removeFromTop (24);
        aboutHeading.setBounds (area.removeFromTop (30));
        about.setBounds (area.removeFromTop (60));
    }

    static constexpr int kHeight = 1080 + 54 + AiWeightsPanel::kHeight + 54 + MidiPanel::kHeight + 54 + ServicesPanel::kHeight + 54 + UpdatesPanel::kHeight;

private:
    SettingsPage& page;
    AppServices& services;
    juce::Label interfaceHeading, levelCaption, copilotCaption;
    juce::ComboBox levelBox, copilotBox;
    juce::Label audioHeading, libraryHeading, privacyHeading, aboutHeading, audioHelp, deviceStatus, watchCaption,
                dataInfo, privacyInfo, about;
    juce::AudioDeviceSelectorComponent deviceSelector;
    juce::ListBox watchList;
    juce::TextButton removeWatch { "Stop watching" }, openData { "Open data folder" },
                     deleteHistory { "Delete listening history and feedback" };
    std::vector<data::WatchFolder> folders;
    juce::Label weightsHeading, midiHeading, servicesHeading;
    std::unique_ptr<AiWeightsPanel> weights;
    std::unique_ptr<MidiPanel> midiPanel;
    std::unique_ptr<ServicesPanel> servicesPanel;
    std::unique_ptr<UpdatesPanel> updatesPanel;
    juce::Label updatesHeading;

public:
    [[nodiscard]] int servicesTop() const { return servicesHeading.getY(); }
};

SettingsPage::SettingsPage (AppServices& s) : services (s)
{
    content = std::make_unique<Content> (*this);
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    services.devices().addChangeListener (this);
}

SettingsPage::~SettingsPage() { services.devices().removeChangeListener (this); }

void SettingsPage::changeListenerCallback (juce::ChangeBroadcaster*)
{
    services.saveDeviceSettings();
    content->refresh();
}

void SettingsPage::visibilityChanged()
{
    if (isVisible())
        content->refresh();
}

void SettingsPage::paint (juce::Graphics& g) { g.fillAll (Colours::background); }

void SettingsPage::showMusicSources()
{
    content->refresh();
    viewport.setViewPosition (0, std::max (0, content->servicesTop() - 8));
}

void SettingsPage::resized()
{
    viewport.setBounds (getLocalBounds());
    content->setSize (std::max (400, getWidth() - viewport.getScrollBarThickness()), Content::kHeight);
}

} // namespace aidj::app
