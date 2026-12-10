#include "DeckPanel.h"

#include "aidj/core/MusicalKey.h"
#include "aidj/core/TimeFormat.h"

#include <algorithm>
#include <cmath>

namespace aidj::app
{

/** Hot cue pad: click = set / jump; right-click or shift-click = delete. */
class DeckPanel::HotCueButton final : public juce::TextButton
{
public:
    HotCueButton (DeckPanel& p, int s) : juce::TextButton (juce::String (s)), panel (p), slot (s)
    {
        setTooltip ("Hot cue " + juce::String (s) + ": click to set or jump, right-click to delete");
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isShiftDown())
            panel.deck.deleteHotCue (slot);
        else
            panel.deck.triggerHotCue (slot);
        juce::TextButton::mouseDown (e);
    }
    DeckPanel& panel;
    int slot;
};

/** Pitch-bend button: temporary speed change while held. */
class DeckPanel::NudgeButton final : public juce::TextButton
{
public:
    NudgeButton (DeckPanel& p, double amount) : juce::TextButton (amount < 0 ? "<" : ">"), panel (p), nudge (amount)
    {
        setTooltip (amount < 0 ? "Hold to slow down briefly (pitch bend)" : "Hold to speed up briefly (pitch bend)");
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        panel.deck.post (core::CommandType::nudge, e.mods.isShiftDown() ? nudge * 2.5 : nudge);
        juce::TextButton::mouseDown (e);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        panel.deck.post (core::CommandType::nudge, 0.0);
        juce::TextButton::mouseUp (e);
    }
    DeckPanel& panel;
    double nudge;
};

DeckPanel::DeckPanel (control::DeckController& controller, audio::AudioEngine& audioEngine)
    : deck (controller), engine (audioEngine), colour (Colours::forDeck (controller.index()))
{
    styleValue (titleLabel, Fonts::title());
    styleValue (artistLabel, Fonts::small(), Colours::textMuted);
    styleValue (bpmLabel, Fonts::display(), Colours::textPrimary, juce::Justification::centredRight);
    styleValue (tempoLabel, Fonts::small(), Colours::textMuted, juce::Justification::centredRight);
    styleValue (keyLabel, Fonts::title(), colour, juce::Justification::centredRight);
    styleValue (timeLabel, Fonts::mono (15.0f));
    styleValue (remainLabel, Fonts::mono (15.0f), Colours::textPrimary, juce::Justification::centredRight);
    styleValue (statusLabel, Fonts::small(), Colours::textMuted, juce::Justification::centred);
    styleCaption (tempoCaption, juce::Justification::centred);
    tempoCaption.setText ("TEMPO", juce::dontSendNotification);
    titleLabel.setText ("Empty deck", juce::dontSendNotification);
    artistLabel.setText ("Drag a track here or use Load in the library", juce::dontSendNotification);

    for (auto* c : std::initializer_list<juce::Component*> { &titleLabel, &artistLabel, &bpmLabel, &tempoLabel, &keyLabel,
                                                              &timeLabel, &remainLabel, &statusLabel, &overview,
                                                              &cueButton, &playButton, &loopIn, &loopOut, &loopExit,
                                                              &loopHalf, &loopDouble, &jumpBack, &jumpForward,
                                                              &syncButton, &keyLockButton, &keyDown, &keyUp, &keyReset,
                                                              &rangeBox, &tempoFader, &tempoCaption })
        addAndMakeVisible (c);

    gridButton.setTooltip ("Beat grid: fix the BPM (half / double), set the first beat, or analyse again");
    gridButton.onClick = [this] { showGridMenu(); };
    addAndMakeVisible (gridButton);
    overview.setDeckColour (colour);
    overview.onSeek = [this] (double t) { deck.seek (t); };

    styleToggle (playButton, colour);
    styleToggle (cueButton, Colours::warning);
    playButton.onClick = [this] { deck.playPause(); };
    cueButton.onClick = [this] { deck.cue(); };
    playButton.setTooltip ("Play / pause (deck " + juce::String (deck.index() == 0 ? "A: Space" : "B: Enter") + ")");
    cueButton.setTooltip ("Playing: return to cue and pause. Paused: set cue here.");

    for (int i = 1; i <= control::DeckController::kNumHotCues; ++i)
    {
        auto* b = hotCues.add (new HotCueButton (*this, i));
        styleToggle (*b, colour);
        addAndMakeVisible (b);
    }

    for (const auto beats : { 1, 2, 4, 8, 16 })
    {
        auto* b = loopButtons.add (new juce::TextButton (juce::String (beats)));
        b->setTooltip (juce::String (beats) + "-beat loop");
        styleToggle (*b, Colours::success);
        b->onClick = [this, beats] { deck.beatLoop (beats); };
        addAndMakeVisible (b);
    }
    loopIn.onClick = [this] { deck.loopIn(); };
    loopOut.onClick = [this] { deck.loopOut(); };
    loopExit.onClick = [this] { deck.exitLoop(); };
    loopHalf.onClick = [this] { deck.halveLoop(); };
    loopDouble.onClick = [this] { deck.doubleLoop(); };
    jumpBack.onClick = [this] { deck.beatJump (juce::ModifierKeys::currentModifiers.isShiftDown() ? -16.0 : -4.0); };
    jumpForward.onClick = [this] { deck.beatJump (juce::ModifierKeys::currentModifiers.isShiftDown() ? 16.0 : 4.0); };
    jumpBack.setTooltip ("Jump back 4 beats (Shift: 16)");
    jumpForward.setTooltip ("Jump forward 4 beats (Shift: 16)");

    styleToggle (syncButton, Colours::accent);
    styleToggle (keyLockButton, Colours::accent);
    syncButton.setTooltip ("Match tempo and phase to the other deck; click again to release");
    syncButton.onClick = [this]
    {
        if (last.syncLockedTo >= 0)
            deck.syncOff();
        else
            deck.sync (1 - deck.index(), true);
    };
    keyLockButton.setTooltip ("Keep the musical key when the tempo changes (master tempo)");
    keyLockButton.onClick = [this] { deck.setKeyLock (! last.keyLock); };
    keyDown.onClick = [this] { deck.post (core::CommandType::setKeyShift, std::max (-12.0, last.keyShift - 1.0)); };
    keyUp.onClick = [this] { deck.post (core::CommandType::setKeyShift, std::min (12.0, last.keyShift + 1.0)); };
    keyReset.onClick = [this] { deck.post (core::CommandType::setKeyShift, 0.0); };
    keyReset.setTooltip ("Key shift in semitones; click to reset");

    nudgeDown = std::make_unique<NudgeButton> (*this, -0.04);
    nudgeUp = std::make_unique<NudgeButton> (*this, 0.04);
    addAndMakeVisible (*nudgeDown);
    addAndMakeVisible (*nudgeUp);

    int id = 1;
    for (const auto range : { 6.0, 8.0, 10.0, 16.0, 50.0 })
        rangeBox.addItem (juce::String (juce::CharPointer_UTF8 ("\xc2\xb1")) + juce::String (range, 0) + "%", id++);
    rangeBox.setSelectedId (2, juce::dontSendNotification);
    rangeBox.setTooltip ("Tempo fader range");
    rangeBox.onChange = [this]
    {
        static constexpr double ranges[] = { 6.0, 8.0, 10.0, 16.0, 50.0 };
        const auto r = ranges[juce::jlimit (0, 4, rangeBox.getSelectedId() - 1)];
        deck.setTempoRange (r);
        const auto pct = juce::jlimit (-r, r, deck.tempoPercent());
        tempoFader.setRange (-r, r, 0.01);
        tempoFader.setValue (pct, juce::dontSendNotification);
        deck.setTempoPercent (pct);
    };

    tempoFader.setSliderStyle (juce::Slider::LinearVertical);
    tempoFader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    tempoFader.setRange (-8.0, 8.0, 0.01);
    tempoFader.setValue (0.0, juce::dontSendNotification);
    tempoFader.setDoubleClickReturnValue (true, 0.0);
    tempoFader.getProperties().set ("bipolar", true);
    tempoFader.setColour (juce::Slider::trackColourId, colour);
    // Up = faster (most DJ software default for on-screen faders).
    tempoFader.onValueChange = [this] { deck.setTempoPercent (tempoFader.getValue()); };
    tempoFader.setTooltip ("Tempo. Double-click to reset. Moving it releases sync.");
}

DeckPanel::~DeckPanel() = default;

void DeckPanel::load (std::int64_t trackId)
{
    loading = true;
    loadError.clear();
    statusLabel.setText ("Loading...", juce::dontSendNotification);
    juce::Component::SafePointer<DeckPanel> safe (this);
    deck.loadTrack (trackId, [safe] (const juce::String& error)
    {
        if (safe == nullptr)
            return;
        safe->loading = false;
        safe->loadError = error;
        safe->statusLabel.setText (error, juce::dontSendNotification);
        if (error.isNotEmpty() && safe->onMessage)
            safe->onMessage (error);
        safe->trackChanged();
    });
}

void DeckPanel::showGridMenu()
{
    juce::PopupMenu m;
    const bool hasGrid = deck.analysis() != nullptr && deck.analysis()->bpm > 0.0;
    m.addSectionHeader (hasGrid ? "Beat grid: " + juce::String (deck.analysis()->bpm, 2) + " BPM" : "No beat grid yet");
    m.addItem ("Halve BPM", hasGrid, false, [this] { deck.scaleBpm (0.5); });
    m.addItem ("Double BPM", hasGrid, false, [this] { deck.scaleBpm (2.0); });
    m.addItem ("Set bar start at the playhead", hasGrid, false, [this] { deck.setDownbeatAt (last.positionSeconds); });
    m.addItem ("Move grid 10 ms earlier", hasGrid, false, [this] { deck.shiftGrid (-0.01); });
    m.addItem ("Move grid 10 ms later", hasGrid, false, [this] { deck.shiftGrid (0.01); });
    m.addItem ("Reset to the analysed grid", hasGrid, false, [this] { deck.resetGrid(); });
    m.addSeparator();
    m.addItem ("Analyse this track again", deck.trackId() != 0, false, [this]
    {
        if (onAnalyseRequest)
            onAnalyseRequest (deck.trackId());
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (gridButton));
}

void DeckPanel::trackChanged()
{
    shownTrack = deck.trackId();
    shownAnalysis = deck.analysis();
    const auto& rec = deck.track();
    if (rec.has_value())
    {
        titleLabel.setText (juce::String::fromUTF8 (rec->displayTitle().c_str()), juce::dontSendNotification);
        juce::String artist = juce::String::fromUTF8 (rec->artist.c_str());
        if (artist.isEmpty())
            artist = "Unknown artist";
        artistLabel.setText (artist, juce::dontSendNotification);
    }
    else
    {
        titleLabel.setText ("Empty deck", juce::dontSendNotification);
        artistLabel.setText ("Drag a track here or use Load in the library", juce::dontSendNotification);
    }
    auto analysis = deck.analysis();
    std::optional<core::MusicalKey> key;
    if (analysis != nullptr && analysis->key.has_value())
        key = analysis->key;
    else if (rec.has_value() && rec->key.has_value())
        key = rec->key;
    keyLabel.setText (key ? juce::String (key->camelot()) : juce::String(), juce::dontSendNotification);
    overview.setTrack (deck.decoded(), analysis);
    tempoFader.setValue (deck.tempoPercent(), juce::dontSendNotification);
    repaint();
}

WaveformMarkers DeckPanel::markers (const audio::DeckSnapshot& s) const
{
    WaveformMarkers m;
    m.mainCue = deck.cuePoint();
    for (int i = 1; i <= control::DeckController::kNumHotCues; ++i)
        if (auto t = deck.hotCue (i))
            m.hotCues.emplace_back (i, *t);
    m.looping = s.looping;
    m.loopStart = s.loopStart;
    m.loopEnd = s.loopEnd;
    return m;
}

void DeckPanel::update (const audio::DeckSnapshot& s)
{
    if ((deck.trackId() != shownTrack || deck.analysis() != shownAnalysis) && ! deck.isLoading())
        trackChanged();
    last = s;

    playButton.setToggleState (s.playing, juce::dontSendNotification);
    playButton.setButtonText (s.playing ? "PAUSE" : "PLAY");
    playButton.setEnabled (s.loaded);
    cueButton.setEnabled (s.loaded);
    cueButton.setToggleState (s.loaded && ! s.playing && std::abs (s.positionSeconds - deck.cuePoint()) < 0.01,
                              juce::dontSendNotification);
    syncButton.setToggleState (s.syncLockedTo >= 0, juce::dontSendNotification);
    keyLockButton.setToggleState (s.keyLock, juce::dontSendNotification);
    keyReset.setButtonText (s.keyShift == 0.0 ? juce::String ("KEY")
                                               : juce::String (s.keyShift > 0 ? "+" : "") + juce::String (s.keyShift, 0) + " st");
    for (auto* b : hotCues)
        b->setToggleState (deck.hotCue (b->slot).has_value(), juce::dontSendNotification);

    const auto beatLen = deck.beatSeconds();
    for (int i = 0; i < loopButtons.size(); ++i)
    {
        const double beats = std::pow (2.0, i);
        const auto len = s.loopEnd - s.loopStart;
        loopButtons[i]->setToggleState (s.looping && std::abs (len - beats * beatLen) < 0.02, juce::dontSendNotification);
    }
    loopExit.setEnabled (s.looping);

    if (s.loaded)
    {
        // The engine reports the live BPM; before it has processed the grid (or with no audio
        // device running) fall back to the analysed BPM x the tempo fader.
        const auto bpm = s.effectiveBpm > 0.0 ? s.effectiveBpm : deck.bpm() * s.effectiveRate;
        const auto gridBpm = s.gridBpm > 0.0 ? s.gridBpm : deck.bpm();
        bpmLabel.setText (bpm > 0.0 ? juce::String (bpm, 1) : juce::String ("--.-"), juce::dontSendNotification);
        const auto pct = (s.effectiveRate - 1.0) * 100.0;
        tempoLabel.setText ((pct >= 0 ? "+" : "") + juce::String (pct, 2) + "%  " + (gridBpm > 0 ? juce::String (gridBpm, 1) + " BPM" : juce::String ("BPM unknown")),
                            juce::dontSendNotification);
        timeLabel.setText (core::formatPlaybackTime (s.positionSeconds), juce::dontSendNotification);
        remainLabel.setText ("-" + core::formatPlaybackTime (std::max (0.0, s.lengthSeconds - s.positionSeconds)), juce::dontSendNotification);
        // Warn in the last 30 seconds (track ending).
        const bool ending = s.playing && s.lengthSeconds - s.positionSeconds < 30.0;
        remainLabel.setColour (juce::Label::textColourId, ending ? Colours::error : Colours::textPrimary);
    }
    else
    {
        bpmLabel.setText ("--.-", juce::dontSendNotification);
        tempoLabel.setText ({}, juce::dontSendNotification);
        timeLabel.setText ({}, juce::dontSendNotification);
        remainLabel.setText ({}, juce::dontSendNotification);
    }
    if (! loading)
    {
        // Where we are in the song structure, e.g. "Drop · Breakdown in 8 bars".
        juce::String where;
        if (auto a = deck.analysis(); a != nullptr && s.loaded && ! a->sections.empty())
        {
            if (const auto* sec = a->sectionAt (s.positionSeconds))
            {
                where = core::displayName (sec->label);
                const auto idx = static_cast<std::size_t> (sec - a->sections.data());
                if (idx + 1 < a->sections.size() && a->bpm > 0.0)
                {
                    const auto barLen = 60.0 / a->bpm * a->beatsPerBar;
                    const auto bars = static_cast<int> (std::ceil ((sec->end - s.positionSeconds) / barLen - 1.0e-3));
                    where << juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  ")) << core::displayName (a->sections[idx + 1].label)
                          << " in " << bars << (bars == 1 ? " bar" : " bars");
                }
            }
        }
        else if (s.loaded && deck.analysis() == nullptr)
        {
            where = "Analysing...";
        }
        if (loadError.isNotEmpty())
            where = loadError;
        if (statusLabel.getText() != where)
            statusLabel.setText (where, juce::dontSendNotification);
    }

    if (! tempoFader.isMouseButtonDown())
    {
        const auto pct = (s.tempoRatio - 1.0) * 100.0;
        if (std::abs (pct - tempoFader.getValue()) > 0.005 && std::abs (pct) <= tempoFader.getMaximum())
            tempoFader.setValue (pct, juce::dontSendNotification);
    }
    overview.setState (s.positionSeconds, markers (s));
}

void DeckPanel::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat(), Colours::panel);
    // Deck letter badge
    auto badge = juce::Rectangle<float> (12.0f, 12.0f, 28.0f, 28.0f);
    g.setColour (colour);
    g.fillRoundedRectangle (badge, 4.0f);
    g.setColour (Colours::background);
    g.setFont (Fonts::title());
    g.drawText (deck.index() == 0 ? "A" : "B", badge, juce::Justification::centred);

    // Beat phase indicator: four squares, the current beat lit.
    if (last.loaded && last.gridBpm > 0.0 && deck.analysis() != nullptr)
    {
        auto area = juce::Rectangle<float> (static_cast<float> (overview.getX()), static_cast<float> (overview.getBottom() + 4), 80.0f, 6.0f);
        const auto beatsPerBar = deck.analysis()->beatsPerBar > 0 ? deck.analysis()->beatsPerBar : 4;
        const auto& a = *deck.analysis();
        int beatInBar = 0;
        if (! a.downbeats.empty() && ! a.beats.empty())
        {
            const auto pos = last.positionSeconds;
            auto d = std::upper_bound (a.downbeats.begin(), a.downbeats.end(), pos + 0.01);
            const auto barStart = d == a.downbeats.begin() ? a.downbeats.front() : *std::prev (d);
            const auto b0 = std::lower_bound (a.beats.begin(), a.beats.end(), barStart - 0.01);
            const auto b1 = std::upper_bound (a.beats.begin(), a.beats.end(), pos + 0.01);
            beatInBar = static_cast<int> (std::max<std::ptrdiff_t> (0, b1 - b0 - 1)) % beatsPerBar;
        }
        const auto w = area.getWidth() / static_cast<float> (beatsPerBar);
        for (int i = 0; i < beatsPerBar; ++i)
        {
            g.setColour (i == beatInBar ? colour : Colours::panelBorder);
            g.fillRect (area.getX() + static_cast<float> (i) * w + 1.0f, area.getY(), w - 2.0f, area.getHeight());
        }
    }

    if (dropHover)
    {
        g.setColour (colour.withAlpha (0.15f));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), Spacing::radius);
        g.setColour (colour);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), Spacing::radius, 2.0f);
    }
}

void DeckPanel::setSimpleMode (bool simple)
{
    if (simpleMode == simple)
        return;
    simpleMode = simple;
    std::vector<juce::Component*> advanced { &gridButton, &rangeBox, &keyDown, &keyUp, &keyReset, nudgeDown.get(), nudgeUp.get(),
                                             &loopIn, &loopOut, &loopExit, &loopHalf, &loopDouble, &jumpBack, &jumpForward };
    for (auto* h : hotCues)
        advanced.push_back (h);
    for (auto* b : loopButtons)
        advanced.push_back (b);
    for (auto* c : advanced)
        if (c != nullptr)
            c->setVisible (! simple);
    resized();
    repaint();
}

void DeckPanel::resized()
{
    auto area = getLocalBounds().reduced (12);
    auto header = area.removeFromTop (44);
    header.removeFromLeft (36);
    auto right = header.removeFromRight (150);
    auto keyArea = header.removeFromRight (48);
    keyLabel.setBounds (keyArea);
    bpmLabel.setBounds (right.removeFromTop (30));
    tempoLabel.setBounds (right);
    titleLabel.setBounds (header.removeFromTop (24));
    artistLabel.setBounds (header);

    area.removeFromTop (4);
    auto times = area.removeFromTop (20);
    timeLabel.setBounds (times.removeFromLeft (120));
    remainLabel.setBounds (times.removeFromRight (120));
    gridButton.setBounds (times.removeFromRight (48).reduced (2, 0));
    statusLabel.setBounds (times);
    area.removeFromTop (4);
    overview.setBounds (area.removeFromTop (std::max (36, area.getHeight() / 6)));
    area.removeFromTop (14);

    // Right column: tempo
    auto tempo = area.removeFromRight (92);
    area.removeFromRight (8);
    syncButton.setBounds (tempo.removeFromTop (26));
    tempo.removeFromTop (4);
    keyLockButton.setBounds (tempo.removeFromTop (26));
    tempo.removeFromTop (4);
    rangeBox.setBounds (tempo.removeFromTop (24));
    tempo.removeFromTop (4);
    auto keyRow = tempo.removeFromBottom (24);
    keyDown.setBounds (keyRow.removeFromLeft (20));
    keyUp.setBounds (keyRow.removeFromRight (20));
    keyReset.setBounds (keyRow.reduced (2, 0));
    tempo.removeFromBottom (4);
    auto nudgeRow = tempo.removeFromBottom (24);
    nudgeDown->setBounds (nudgeRow.removeFromLeft (nudgeRow.getWidth() / 2).reduced (1, 0));
    nudgeUp->setBounds (nudgeRow.reduced (1, 0));
    tempo.removeFromBottom (2);
    tempoCaption.setBounds (tempo.removeFromBottom (14));
    tempoFader.setBounds (tempo.withSizeKeepingCentre (40, tempo.getHeight()));

    // Transport at the bottom (bigger in the beginner interface, which has nothing else here)
    auto transport = simpleMode ? area.removeFromBottom (std::min (64, std::max (40, area.getHeight() / 2)))
                                : area.removeFromBottom (std::min (44, std::max (32, area.getHeight() / 4)));
    cueButton.setBounds (transport.removeFromLeft (transport.getWidth() / 2).reduced (0, 0).withTrimmedRight (4));
    playButton.setBounds (transport.withTrimmedLeft (4));
    area.removeFromBottom (8);
    if (simpleMode)
        return;

    // Hot cues: 2 rows of 4
    const int rowH = std::max (22, std::min (40, (area.getHeight() - 20) / 4));
    for (int row = 0; row < 2; ++row)
    {
        auto r = area.removeFromTop (rowH);
        const auto w = r.getWidth() / 4;
        for (int i = 0; i < 4; ++i)
            hotCues[row * 4 + i]->setBounds (r.removeFromLeft (w).reduced (2, 1));
        area.removeFromTop (2);
    }
    area.removeFromTop (4);
    auto loops = area.removeFromTop (rowH);
    const auto lw = loops.getWidth() / 5;
    for (auto* b : loopButtons)
        b->setBounds (loops.removeFromLeft (lw).reduced (2, 1));
    area.removeFromTop (2);
    auto loopRow2 = area.removeFromTop (rowH);
    const auto w7 = loopRow2.getWidth() / 7;
    for (auto* b : { &loopIn, &loopOut, &loopExit, &loopHalf, &loopDouble })
        b->setBounds (loopRow2.removeFromLeft (w7).reduced (2, 1));
    jumpBack.setBounds (loopRow2.removeFromLeft (w7).reduced (2, 1));
    jumpForward.setBounds (loopRow2.reduced (2, 1));
}

bool DeckPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    dropHover = files.size() == 1;
    repaint();
    return files.size() == 1;
}

void DeckPanel::filesDropped (const juce::StringArray& files, int, int)
{
    dropHover = false;
    repaint();
    if (! files.isEmpty() && onFileDropped)
        onFileDropped (juce::File (files[0]), deck.index());
}

void DeckPanel::fileDragExit (const juce::StringArray&)
{
    dropHover = false;
    repaint();
}

bool DeckPanel::isInterestedInDragSource (const SourceDetails& details)
{
    return details.description.toString().startsWith ("track:");
}

void DeckPanel::itemDragEnter (const SourceDetails&)
{
    dropHover = true;
    repaint();
}

void DeckPanel::itemDragExit (const SourceDetails&)
{
    dropHover = false;
    repaint();
}

void DeckPanel::itemDropped (const SourceDetails& details)
{
    dropHover = false;
    repaint();
    const auto id = details.description.toString().fromFirstOccurrenceOf ("track:", false, false).getLargeIntValue();
    if (id > 0 && onTrackDropped)
        onTrackDropped (id, deck.index());
}

} // namespace aidj::app
