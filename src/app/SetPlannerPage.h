#pragma once
// Playlists and Sets (spec Part 11): plan a whole set from a plain-English request, review it
// track by track (start time, BPM, key, energy against the planned curve, and why each track is
// there), edit it (move, remove, lock, re-plan the rest), save it as a playlist, export it as
// M3U or text, and play it with Autopilot, which follows the plan and fills gaps by itself.

#include "AppServices.h"
#include "Widgets.h"

#include "aidj/brain/SetPlanner.h"

namespace aidj::app
{

class SetPlannerPage final : public juce::Component, private juce::ListBoxModel
{
public:
    explicit SetPlannerPage (AppServices& services);
    ~SetPlannerPage() override;

    std::function<void (const juce::String&, juce::Colour)> onStatus;
    std::function<void()> onPlayed;   // a set was started (the shell shows the Studio)

    void paint (juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;

    /** Plans a set for `request` (also used by the smoke test). Returns the number of tracks. */
    int planFor (const juce::String& request);
    [[nodiscard]] const brain::SetPlan& currentPlan() const noexcept { return plan; }

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    juce::String getTooltipForRow (int row) override;

    void refreshPlaylists();
    void planNow();
    void replanRest();
    void loadPlaylist();
    void savePlaylist();
    void exportPlan();
    void playSet();
    void updateButtons();
    void status (const juce::String& text, juce::Colour colour = Colours::textMuted);
    void drawCurve (juce::Graphics& g, juce::Rectangle<float> area) const;
    [[nodiscard]] juce::String label (std::int64_t id) const;
    [[nodiscard]] brain::SetPlanner makePlanner() const;

    AppServices& services;
    juce::Label heading, subheading, requestCaption, notesLabel, playlistCaption;
    juce::TextEditor requestBox;
    juce::ComboBox sourceBox, playlistBox;
    std::vector<std::int64_t> sourceIds, playlistIds;
    juce::TextButton planButton { "Plan set" }, replanButton { "Re-plan after this" }, upButton { "Move up" },
        downButton { "Move down" }, removeButton { "Remove" }, lockButton { "Lock" }, saveButton { "Save as playlist" },
        exportButton { "Export" }, playButton { "Play this set" }, openPlaylistButton { "Open as set" };
    juce::ListBox list;
    juce::Rectangle<int> curveArea;

    brain::SetPlan plan;
    std::vector<brain::Candidate> library;
    std::vector<std::int64_t> removed;
    juce::String planRequest;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SetPlannerPage)
};

} // namespace aidj::app
