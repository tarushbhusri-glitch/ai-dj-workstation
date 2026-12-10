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

/** Music services (spec Part 11 / Rule 8): listed honestly as not available until there is a
    permitted, official integration; nothing here pretends to connect. */
class ServicesPanel final : public juce::Component
{
public:
    explicit ServicesPanel (AppServices& services);
    void resized() override;
    void paint (juce::Graphics& g) override;
    static constexpr int kHeight = 250;

private:
    AppServices& services;
    juce::Label help;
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
