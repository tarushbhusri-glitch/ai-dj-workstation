#pragma once
// One professional deck (spec 12.3, MIX-01..20): track info, overview waveform, transport
// (CDJ-style cue / play), 8 hot cues, beat loops, beat jump, tempo fader with range,
// key lock, key shift, nudge and sync. Presentation only: every action goes through the
// DeckController (DJ control layer).

#include "Widgets.h"
#include "WaveformView.h"

#include "aidj/control/DeckController.h"

namespace aidj::app
{

class DeckPanel final : public juce::Component,
                        public juce::FileDragAndDropTarget,
                        public juce::DragAndDropTarget
{
public:
    DeckPanel (control::DeckController& controller, audio::AudioEngine& engine);
    ~DeckPanel() override;

    /** Refresh from the engine snapshot (called by the page timer, ~30 Hz). */
    void update (const audio::DeckSnapshot& snapshot);

    /** Called when a track finishes loading or the analysis changed. */
    void trackChanged();

    /** Requests a library track to load onto this deck (shows errors in the panel). */
    void load (std::int64_t trackId);

    /** Beginner interface (spec 12.2): hides hot cues, loops, beat jump, grid editing, key shift,
        nudge and tempo range, leaving play / cue / sync / tempo / key lock. */
    void setSimpleMode (bool simple);
    [[nodiscard]] bool isSimpleMode() const noexcept { return simpleMode; }

    std::function<void (const juce::File&, int deck)> onFileDropped;
    std::function<void (const juce::String&)> onMessage;
    /** A library row was dragged onto the deck. */
    std::function<void (std::int64_t trackId, int deck)> onTrackDropped;
    std::function<void (std::int64_t trackId)> onAnalyseRequest;

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    bool isInterestedInDragSource (const SourceDetails& details) override;
    void itemDragEnter (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails& details) override;

    [[nodiscard]] WaveformMarkers markers (const audio::DeckSnapshot& s) const;

private:
    class HotCueButton;
    class NudgeButton;

    control::DeckController& deck;
    audio::AudioEngine& engine;
    juce::Colour colour;

    juce::Label titleLabel, artistLabel, bpmLabel, tempoLabel, keyLabel, timeLabel, remainLabel, statusLabel;
    bool simpleMode = false;
    juce::TextButton gridButton { "GRID" };
    void showGridMenu();
    OverviewWaveform overview;

    juce::TextButton cueButton { "CUE" }, playButton { "PLAY" };
    juce::OwnedArray<HotCueButton> hotCues;
    juce::OwnedArray<juce::TextButton> loopButtons;   // 1, 2, 4, 8, 16 beats
    juce::TextButton loopIn { "IN" }, loopOut { "OUT" }, loopExit { "EXIT" }, loopHalf { "/2" }, loopDouble { "x2" };
    juce::TextButton jumpBack { "<< 4" }, jumpForward { "4 >>" };
    juce::TextButton syncButton { "SYNC" }, keyLockButton { "KEY LOCK" }, keyDown { "-" }, keyUp { "+" }, keyReset { "KEY" };
    std::unique_ptr<NudgeButton> nudgeDown, nudgeUp;
    juce::ComboBox rangeBox;
    juce::Slider tempoFader;
    juce::Label tempoCaption;

    audio::DeckSnapshot last;
    std::int64_t shownTrack = -1;
    std::shared_ptr<const core::TrackAnalysis> shownAnalysis;
    bool loading = false;
    juce::String loadError;
    bool dropHover = false;
};

} // namespace aidj::app
