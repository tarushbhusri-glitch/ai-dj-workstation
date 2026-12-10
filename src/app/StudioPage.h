#pragma once
// AI DJ Studio (spec 12.2 / Part 10): describe a session in plain English, check what the AI
// understood, then let it play (Autopilot) or suggest (Co-pilot). Shows what is playing, what
// comes next and why, the planned transition with a countdown, the session's energy plan,
// and the controls to steer it: swap the pick, mix now, play longer, stop, emergency stop.

#include "AppServices.h"
#include "Widgets.h"

namespace aidj::app
{

class StudioPage final : public juce::Component, private juce::Timer
{
public:
    explicit StudioPage (AppServices& services);
    ~StudioPage() override;

    std::function<void (const juce::String&, juce::Colour)> onStatus;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;

    /** Starts a session with the text in the request box (also used by the smoke test). */
    juce::String startSession();
    /** Puts a request in the box (e.g. "play this request again" from the history). */
    void setRequest (const juce::String& text) { requestBox.setText (text, true); }

private:
    void timerCallback() override;
    void updateParsed();
    void refresh();
    void drawEnergyPlan (juce::Graphics& g, juce::Rectangle<float> area);
    void drawNowNext (juce::Graphics& g);

    AppServices& services;

    juce::Label heading, subheading, requestCaption, parsedLabel, modeCaption, messageLabel, emptyHint;
    juce::TextEditor requestBox;
    juce::OwnedArray<juce::TextButton> presets;
    // Beginner pickers (spec 12.2): they write the request text, which stays editable.
    struct Picker
    {
        juce::Label caption;
        juce::ComboBox box;
    };
    Picker genrePick, moodPick, energyPick, lengthPick, stylePick, sourcePick;
    std::vector<std::int64_t> playlistIds;
    void composeFromPickers();
    void refreshPickers();
    juce::ComboBox modeBox;
    juce::TextButton startButton { "Start Autopilot" }, stopButton { "Stop" };
    juce::TextButton swapButton { "Pick another" }, approveButton { "Approve" }, mixNowButton { "Mix now" },
        extendButton { "Play longer" }, emergencyButton { "Emergency stop" }, demoButton { "Add demo tracks" };
    juce::OwnedArray<juce::TextButton> alternativeButtons;
    // Feedback (spec Part 9): teaches the AI the user's taste.
    juce::TextButton likeButton { "Like" }, dislikeButton { "Dislike" }, skipNowButton { "Not this one" },
        goodMixButton { "Good mix" }, badMixButton { "Bad mix" };
    juce::Label learningLabel;
    int ratedTransitions = -1;   // transitionsDone value when the last mix was rated

    juce::Rectangle<int> nowArea, nextArea, transitionArea, energyArea;
    brain::SessionRequest parsed;
    int analysedTracks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StudioPage)
};

} // namespace aidj::app
