#pragma once
// Sections of the Settings page added in Milestone 6: the AI DJ's scoring weights and what it
// has learned, MIDI controllers with MIDI learn, and music services.

#include "AppServices.h"
#include "Widgets.h"

#include "aidj/control/MidiMapping.h"

namespace aidj::app
{

/** Scoring weights (spec Part 8 "configurable weights") and the learning model. */
class AiWeightsPanel final : public juce::Component
{
public:
    explicit AiWeightsPanel (AppServices& services);
    void refresh();
    void resized() override;
    static constexpr int kHeight = 190;
    std::function<void (const juce::String&)> onMessage;

private:
    void apply();
    AppServices& services;
    juce::Label caption, learning;
    juce::OwnedArray<juce::Slider> sliders;
    juce::OwnedArray<juce::Label> labels;
    juce::TextButton resetWeights { "Default weights" }, forget { "Forget what the AI learned" };
};

/** MIDI inputs, the mapping table and MIDI learn. */
class MidiPanel final : public juce::Component, private juce::ListBoxModel
{
public:
    explicit MidiPanel (AppServices& services);
    ~MidiPanel() override;
    void refresh();
    void resized() override;
    static constexpr int kHeight = 430;
    std::function<void (const juce::String&)> onMessage;

private:
    struct Row
    {
        control::MidiAction action;
        int deck;
    };
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override;
    void selectedRowsChanged (int) override { updateButtons(); }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void updateButtons();

    AppServices& services;
    juce::Label help, inputsCaption, noInputs;
    juce::OwnedArray<juce::ToggleButton> inputToggles;
    juce::StringArray inputIds;
    juce::ListBox table;
    std::vector<Row> rows;
    juce::TextButton learnButton { "Learn" }, clearButton { "Clear" }, clearAllButton { "Clear all" },
        rescanButton { "Rescan devices" };
};

/** Music sources (spec Part 11 / Rule 8): Audius, SoundCloud keys, Spotify Client ID, the
    stream cache and the AI DJ's online songs. Only real, working integrations. */
class ServicesPanel final : public juce::Component, private juce::ChangeListener
{
public:
    explicit ServicesPanel (AppServices& services);
    ~ServicesPanel() override;
    void resized() override;
    void paint (juce::Graphics& g) override;
    void refresh();
    static constexpr int kHeight = 560;
    std::function<void (const juce::String&)> onMessage;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void message (const juce::String& m) { if (onMessage) onMessage (m); }

    AppServices& services;
    juce::Label help, audiusTitle, audiusInfo, scTitle, scInfo, scStatus, spTitle, spInfo, spStatus, cacheTitle, cacheInfo,
        unavailable;
    juce::ToggleButton audiusToggle { "Use Audius" }, crateToggle { "Let the AI DJ add songs from Audius that fit the request" };
    juce::TextEditor scId, scSecret, spId;
    juce::TextButton scSave { "Save and test" }, scForget { "Remove keys" }, scOpen { "Get keys" }, spSave { "Save" },
        spOpen { "Open Spotify dashboard" }, clearCache { "Clear cache" };
    juce::ComboBox cacheLimit;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

/** Updates (spec Milestone 7): a manual, opt-in check against an HTTPS manifest. */
class UpdatesPanel final : public juce::Component
{
public:
    explicit UpdatesPanel (AppServices& services);
    ~UpdatesPanel() override;
    void resized() override;
    static constexpr int kHeight = 110;

private:
    void check();
    AppServices& services;
    juce::Label info, result;
    juce::TextButton checkButton { "Check for updates" }, openButton { "Open download page" };
    juce::String feedUrl, downloadUrl;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

} // namespace aidj::app
