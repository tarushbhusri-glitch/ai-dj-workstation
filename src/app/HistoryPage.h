#pragma once
// Session History (spec 13 / Part 11 "history"): every AI and Co-pilot session with the tracks
// played, who chose each one, and every transition with its technique, score and explanation.
// The user can rate transitions and tracks after the fact (feeding the learning model), save a
// session as a playlist, export it, start a new session from the same request, or delete it.

#include "AppServices.h"
#include "Widgets.h"

namespace aidj::app
{

class HistoryPage final : public juce::Component
{
public:
    explicit HistoryPage (AppServices& services);
    ~HistoryPage() override;

    std::function<void (const juce::String&, juce::Colour)> onStatus;
    std::function<void (const juce::String&)> onReuseRequest;   // open the Studio with this request

    void paint (juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;
    void refresh();

private:
    struct SessionList;
    struct TrackList;
    void selectSession (int row);
    void rateTransition (bool good);
    void rateTrack (bool like);
    void saveAsPlaylist();
    void exportSession();
    void deleteSession();
    void updateButtons();
    void status (const juce::String& text, juce::Colour colour = Colours::textMuted);

    AppServices& services;
    juce::Label heading, subheading, summaryLabel, detailTitle, detailInfo, whyLabel;
    std::unique_ptr<SessionList> sessionModel;
    std::unique_ptr<TrackList> trackModel;
    juce::ListBox sessionList, trackList;
    juce::TextButton goodButton { "Good mix" }, badButton { "Bad mix" }, likeButton { "Like track" },
        dislikeButton { "Dislike track" }, saveButton { "Save as playlist" }, exportButton { "Export" },
        reuseButton { "Play this request again" }, deleteButton { "Delete" };
    std::vector<data::SessionRecord> sessions;
    std::vector<data::SessionTrackRecord> tracks;
    std::vector<data::TransitionRecord> transitions;
    std::int64_t currentSession = 0;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HistoryPage)
};

} // namespace aidj::app
