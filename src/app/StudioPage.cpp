#include "StudioPage.h"

#include "aidj/core/TimeFormat.h"

#include <map>

namespace aidj::app
{

using Phase = control::AutoDjStatus::Phase;

namespace
{
const char* kPresets[][2] = {
    { "Warm-up", "1 hour warm-up, house around 122 bpm, long blends" },
    { "Peak time", "2 hours peak time, 126-130 bpm, high energy" },
    { "Journey", "90 minutes, build to a peak then ease off" },
    { "Chill", "45 minutes of chilled, relaxed music, fewer vocals" },
};

juce::String clock (double seconds)
{
    const auto s = juce::jmax (0, static_cast<int> (seconds));
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
const juce::String dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
} // namespace

StudioPage::StudioPage (AppServices& s) : services (s)
{
    styleValue (heading, Fonts::heading());
    heading.setText ("AI DJ Studio", juce::dontSendNotification);
    styleValue (subheading, Fonts::body(), Colours::textMuted);
    subheading.setText ("Describe the set you want. The AI picks the tracks, plans every mix and explains why.",
                        juce::dontSendNotification);
    styleCaption (requestCaption);
    requestCaption.setText ("YOUR SET", juce::dontSendNotification);
    styleCaption (modeCaption);
    modeCaption.setText ("MODE", juce::dontSendNotification);
    styleValue (parsedLabel, Fonts::small(), Colours::ai, juce::Justification::topLeft);
    styleValue (messageLabel, Fonts::small(), Colours::textMuted, juce::Justification::centredLeft);
    styleValue (emptyHint, Fonts::small(), Colours::warning, juce::Justification::topLeft);

    requestBox.setMultiLine (true);
    requestBox.setReturnKeyStartsNewLine (false);
    requestBox.setFont (juce::Font (Fonts::body()));
    requestBox.setTextToShowWhenEmpty ("e.g. 90 minutes of deep house around 122 BPM, start chill and build up, no vocals",
                                       Colours::textFaint);
    requestBox.onTextChange = [this] { updateParsed(); };
    requestBox.onReturnKey = [this] { startButton.triggerClick(); };

    for (const auto& p : kPresets)
    {
        auto* b = presets.add (new juce::TextButton (p[0]));
        const juce::String text (p[1]);
        b->onClick = [this, text] { requestBox.setText (text, true); };
        b->setTooltip (text);
        addAndMakeVisible (b);
    }

    auto setupPicker = [this] (Picker& p, const char* caption, std::initializer_list<const char*> items) {
        styleCaption (p.caption);
        p.caption.setText (caption, juce::dontSendNotification);
        int id = 1;
        for (const auto* i : items)
            p.box.addItem (i, id++);
        p.box.setSelectedId (1, juce::dontSendNotification);
        p.box.onChange = [this] { composeFromPickers(); };
        addAndMakeVisible (p.caption);
        addAndMakeVisible (p.box);
    };
    setupPicker (genrePick, "GENRE", { "Any genre" });
    setupPicker (moodPick, "MOOD", { "Any mood", "uplifting", "happy", "groovy", "dark", "chill", "aggressive" });
    setupPicker (energyPick, "ENERGY", { "Build to a peak, then ease off", "Warm-up", "Build up all the way", "Peak time",
                                         "Steady", "Wind down", "Chilled" });
    setupPicker (lengthPick, "LENGTH", { "1 hour", "30 minutes", "45 minutes", "90 minutes", "2 hours", "3 hours" });
    setupPicker (stylePick, "MIXING STYLE", { "Smooth long blends", "Quick mixes", "Mid-song mixing (shorter plays)" });
    setupPicker (sourcePick, "MUSIC", { "Whole library" });
    sourcePick.box.onChange = [] {};   // the source does not change the text

    modeBox.addItem ("Autopilot: the AI plays the set", 1);
    modeBox.addItem ("Co-pilot: the AI suggests, you approve", 2);
    modeBox.setSelectedId (1, juce::dontSendNotification);
    modeBox.onChange = [this] {
        // Switching mode during a session is seamless (spec 10); otherwise it picks how to start.
        if (services.autoDj().active())
            services.autoDj().setMode (modeBox.getSelectedId() == 1 ? control::DjMode::autopilot : control::DjMode::copilot);
        refresh();
    };

    startButton.setColour (juce::TextButton::buttonColourId, Colours::ai.withAlpha (0.45f));
    startButton.onClick = [this] {
        if (services.autoDj().active())
        {
            updateParsed();
            services.autoDj().updateRequest (parsed);
            if (onStatus)
                onStatus ("Plan updated: " + utf8 (parsed.describe()), Colours::ai);
            refresh();
        }
        else
            startSession();
    };
    stopButton.onClick = [this] { services.autoDj().stop (false); refresh(); };
    stopButton.setTooltip ("Stop the AI; the music keeps playing and you take over the decks");
    swapButton.onClick = [this] { services.autoDj().skipNext(); refresh(); };
    swapButton.setTooltip ("Reject the AI's next track and let it choose another");
    approveButton.setColour (juce::TextButton::buttonColourId, Colours::ai.withAlpha (0.45f));
    approveButton.onClick = [this] { services.autoDj().approveNext(); refresh(); };
    mixNowButton.onClick = [this] { services.autoDj().mixNow(); refresh(); };
    mixNowButton.setTooltip ("Start the transition at the next bar");
    extendButton.onClick = [this] { services.autoDj().extend(); refresh(); };
    extendButton.setTooltip ("Keep the current track playing for longer (about 32 bars)");
    emergencyButton.setColour (juce::TextButton::buttonColourId, Colours::error.withAlpha (0.6f));
    emergencyButton.onClick = [this] { services.autoDj().emergencyStop(); refresh(); };
    emergencyButton.setTooltip ("Cancel the mix and fade everything out within a second");
    likeButton.onClick = [this] { services.autoDj().rateCurrent (true); refresh(); };
    likeButton.setTooltip ("More like this: the AI learns from your likes");
    dislikeButton.onClick = [this] { services.autoDj().rateCurrent (false); refresh(); };
    dislikeButton.setTooltip ("Less like this: the AI will pick tracks like it less often");
    skipNowButton.onClick = [this] { services.autoDj().skipCurrent(); refresh(); };
    skipNowButton.setTooltip ("Skip the playing track: the AI remembers it and mixes into the next one now");
    goodMixButton.onClick = [this] {
        services.autoDj().rateLastTransition (true);
        ratedTransitions = services.autoDj().status().transitionsDone;
        refresh();
    };
    goodMixButton.setTooltip ("The last transition sounded good: the AI will use this technique more");
    badMixButton.onClick = [this] {
        services.autoDj().rateLastTransition (false);
        ratedTransitions = services.autoDj().status().transitionsDone;
        refresh();
    };
    badMixButton.setTooltip ("The last transition did not work: the AI will use this technique less");
    learningLabel.setFont (Fonts::small());
    learningLabel.setColour (juce::Label::textColourId, Colours::textMuted);
    for (auto* c : { (juce::Component*) &likeButton, (juce::Component*) &dislikeButton, (juce::Component*) &skipNowButton,
                     (juce::Component*) &goodMixButton, (juce::Component*) &badMixButton, (juce::Component*) &learningLabel })
        addAndMakeVisible (c);
    demoButton.onClick = [this] {
        const auto n = services.createDemoTracks (4, false);
        if (onStatus)
            onStatus ("Added " + juce::String (n) + " demo tracks; they are being analysed now", Colours::ai);
        refresh();
    };
    demoButton.setTooltip ("Creates four synthetic dance tracks (no copyrighted music) so you can try the AI DJ");

    for (juce::Component* c : { (juce::Component*) &heading, (juce::Component*) &subheading, (juce::Component*) &requestCaption,
                                (juce::Component*) &parsedLabel, (juce::Component*) &modeCaption, (juce::Component*) &messageLabel,
                                (juce::Component*) &emptyHint, (juce::Component*) &requestBox, (juce::Component*) &modeBox,
                                (juce::Component*) &startButton, (juce::Component*) &stopButton, (juce::Component*) &swapButton,
                                (juce::Component*) &approveButton, (juce::Component*) &mixNowButton, (juce::Component*) &extendButton,
                                (juce::Component*) &emergencyButton, (juce::Component*) &demoButton })
        addAndMakeVisible (c);
    for (int i = 0; i < 3; ++i)
    {
        auto* b = alternativeButtons.add (new juce::TextButton());
        b->onClick = [this, i] {
            const auto& alts = services.autoDj().status().alternatives;
            if (i < static_cast<int> (alts.size()))
                services.autoDj().approveNext (alts[static_cast<std::size_t> (i)].trackId);
            refresh();
        };
        addChildComponent (b);
    }
    updateParsed();
    refresh();
}

StudioPage::~StudioPage() { stopTimer(); }

void StudioPage::refreshPickers()
{
    // Genres present in the library, most common first; playlists as music sources.
    const auto keepGenre = genrePick.box.getText();
    genrePick.box.clear (juce::dontSendNotification);
    genrePick.box.addItem ("Any genre", 1);
    try
    {
        std::map<std::string, int> counts;
        for (const auto& t : services.db().tracks())
            if (const auto g = t.effectiveGenre(); ! g.empty())
                ++counts[g];
        std::vector<std::pair<int, std::string>> sorted;
        for (const auto& [g, n] : counts)
            sorted.emplace_back (-n, g);
        std::sort (sorted.begin(), sorted.end());
        int id = 2;
        for (const auto& [n, g] : sorted)
            if (id < 40)
                genrePick.box.addItem (juce::String::fromUTF8 (g.c_str()), id++);
        const auto keepSource = sourcePick.box.getSelectedId();
        sourcePick.box.clear (juce::dontSendNotification);
        sourcePick.box.addItem ("Whole library", 1);
        playlistIds.clear();
        for (const auto& p : services.db().playlists())
        {
            playlistIds.push_back (p.id);
            sourcePick.box.addItem ("Playlist: " + juce::String::fromUTF8 (p.name.c_str()) + " (" + juce::String (p.trackCount) + ")",
                                    static_cast<int> (playlistIds.size()) + 1);
        }
        sourcePick.box.setSelectedId (keepSource > 0 && keepSource <= sourcePick.box.getNumItems() ? keepSource : 1,
                                      juce::dontSendNotification);
    }
    catch (const std::exception&)
    {
    }
    genrePick.box.setText (keepGenre.isNotEmpty() ? keepGenre : juce::String ("Any genre"), juce::dontSendNotification);
}

void StudioPage::composeFromPickers()
{
    juce::StringArray parts;
    parts.add (lengthPick.box.getText());
    if (genrePick.box.getSelectedId() > 1)
        parts.add (genrePick.box.getText());
    const char* arcs[] = { "build to a peak and then ease off", "warm up", "start chill and build up", "peak time",
                           "keep it steady", "wind down", "chilled and relaxed" };
    parts.add (arcs[juce::jlimit (0, 6, energyPick.box.getSelectedId() - 1)]);
    if (moodPick.box.getSelectedId() > 1)
        parts.add (moodPick.box.getText());
    const char* styles[] = { "long blends", "quick mixes", "mid-song mixing" };
    parts.add (styles[juce::jlimit (0, 2, stylePick.box.getSelectedId() - 1)]);
    requestBox.setText (parts.joinIntoString (", "), true);
}

void StudioPage::visibilityChanged()
{
    if (isVisible())
    {
        refreshPickers();
        if (requestBox.isEmpty())
            requestBox.setText (services.lastRequest(), true);
        refresh();
        startTimerHz (10);
    }
    else
        stopTimer();
}

void StudioPage::timerCallback() { refresh(); }

void StudioPage::updateParsed()
{
    parsed = brain::parseSessionRequest (requestBox.getText().toStdString());
    parsedLabel.setText ("Understood: " + utf8 (parsed.describe()), juce::dontSendNotification);
    repaint (energyArea);
}

juce::String StudioPage::startSession()
{
    updateParsed();
    const auto mode = modeBox.getSelectedId() == 2 ? control::DjMode::copilot : control::DjMode::autopilot;
    const auto source = sourcePick.box.getSelectedId();
    const auto playlist = source > 1 && source - 2 < static_cast<int> (playlistIds.size()) ? playlistIds[static_cast<std::size_t> (source - 2)] : 0;
    auto text = requestBox.getText();
    if (text.trim().isEmpty())
        text = "1 hour, build to a peak and then ease off";
    const auto error = services.startAi (mode, text, playlist);
    if (onStatus)
        onStatus (error.isEmpty() ? juce::String (mode == control::DjMode::autopilot ? "Autopilot started" : "Co-pilot started") : error,
                  error.isEmpty() ? Colours::ai : Colours::warning);
    refresh();
    return error;
}

void StudioPage::refresh()
{
    const auto& st = services.autoDj().status();
    const bool active = services.autoDj().active();
    try
    {
        data::TrackQuery q;
        q.analysisStatus = core::AnalysisStatus::done;
        analysedTracks = static_cast<int> (services.db().tracks (q).size());
    }
    catch (const std::exception&)
    {
        analysedTracks = 0;
    }
    emptyHint.setVisible (! active && analysedTracks < 2);
    demoButton.setVisible (! active && analysedTracks < 2);
    emptyHint.setText (analysedTracks == 0 ? "No analysed tracks yet. Import music (or add the demo tracks) and wait for the analysis."
                                           : "The AI needs at least two analysed tracks to mix.",
                       juce::dontSendNotification);

    startButton.setButtonText (active ? juce::String ("Update plan")
                                      : modeBox.getSelectedId() == 1 ? juce::String ("Start Autopilot") : juce::String ("Start Co-pilot"));
    startButton.setTooltip (active ? "Apply the edited request: the AI re-plans the next track and transition" : juce::String());
    modeBox.setSelectedId (active ? (st.mode == control::DjMode::autopilot ? 1 : 2) : modeBox.getSelectedId(), juce::dontSendNotification);
    sourcePick.box.setEnabled (! active);
    stopButton.setEnabled (active);
    const bool canSteer = active && st.nextId != 0 && st.phase != Phase::mixing;
    swapButton.setEnabled (canSteer);
    mixNowButton.setEnabled (canSteer);
    extendButton.setEnabled (active && st.phase == Phase::armed);
    approveButton.setVisible (st.phase == Phase::awaitingApproval);
    const bool playingTrack = active && st.currentId != 0;
    likeButton.setEnabled (playingTrack);
    dislikeButton.setEnabled (playingTrack);
    skipNowButton.setEnabled (playingTrack && st.nextId != 0 && st.phase != Phase::mixing);
    const bool canRateMix = st.transitionsDone > 0 && ratedTransitions != st.transitionsDone && st.phase != Phase::mixing;
    goodMixButton.setEnabled (canRateMix);
    badMixButton.setEnabled (canRateMix);
    learningLabel.setText (st.learning.empty() ? juce::String ("The AI learns from your likes, skips and mix ratings")
                                               : "Learning: " + utf8 (st.learning),
                           juce::dontSendNotification);
    emergencyButton.setEnabled (active || services.engine().snapshot (0).playing || services.engine().snapshot (1).playing);

    const bool showAlts = active && st.mode == control::DjMode::copilot && st.phase != Phase::mixing;
    bool layoutChanged = false;
    for (int i = 0; i < alternativeButtons.size(); ++i)
    {
        auto* b = alternativeButtons[i];
        const bool has = showAlts && i < static_cast<int> (st.alternatives.size());
        layoutChanged = layoutChanged || b->isVisible() != has;
        b->setVisible (has);
        if (has)
        {
            const auto& alt = st.alternatives[static_cast<std::size_t> (i)];
            juce::String title;
            if (const auto r = services.db().track (alt.trackId))
                title = utf8 (r->artist.empty() ? r->displayTitle() : r->artist + " - " + r->displayTitle());
            b->setButtonText (title + "  (" + juce::String (juce::roundToInt (alt.score)) + ")");
            b->setTooltip (utf8 (alt.explanation()));
        }
    }
    if (layoutChanged || demoButton.isVisible() != (! active && analysedTracks < 2))
        resized();
    juce::String msg = utf8 (st.message);
    if (active)
        msg = juce::String (toString (st.phase)).toUpperCase() + dot + msg;
    messageLabel.setText (msg, juce::dontSendNotification);
    repaint();
}

void StudioPage::drawEnergyPlan (juce::Graphics& g, juce::Rectangle<float> area)
{
    drawPanel (g, area);
    auto inner = area.reduced (14.0f, 10.0f);
    g.setColour (Colours::textMuted);
    g.setFont (Fonts::label());
    g.drawText ("ENERGY PLAN", inner.removeFromTop (16.0f), juce::Justification::centredLeft);
    const auto& st = services.autoDj().status();
    const bool active = services.autoDj().active();
    const auto& req = parsed;
    const auto minutes = active ? st.sessionTargetSeconds / 60.0 : req.durationMinutes;
    auto plot = inner.reduced (0.0f, 4.0f);
    plot.removeFromBottom (14.0f);
    g.setColour (Colours::panelBorder);
    g.drawHorizontalLine (juce::roundToInt (plot.getBottom()), plot.getX(), plot.getRight());
    juce::Path p;
    const brain::SessionRequest* curve = &req;   // what the request box says (applied with Update plan)
    for (int i = 0; i <= 100; ++i)
    {
        const auto t = i / 100.0;
        const auto e = curve->targetEnergy (t);
        const auto x = plot.getX() + static_cast<float> (t) * plot.getWidth();
        const auto y = plot.getBottom() - static_cast<float> (e) * plot.getHeight();
        if (i == 0)
            p.startNewSubPath (x, y);
        else
            p.lineTo (x, y);
    }
    g.setColour (Colours::ai);
    g.strokePath (p, juce::PathStrokeType (2.0f));
    g.setFont (Fonts::small());
    g.setColour (Colours::textFaint);
    g.drawText ("0:00", juce::Rectangle<float> (plot.getX(), plot.getBottom() + 2.0f, 60.0f, 12.0f), juce::Justification::left);
    g.drawText (juce::String (juce::roundToInt (minutes)) + " min", juce::Rectangle<float> (plot.getRight() - 80.0f, plot.getBottom() + 2.0f, 80.0f, 12.0f),
                juce::Justification::right);
    if (active && st.sessionTargetSeconds > 0.0)
    {
        const auto t = juce::jlimit (0.0, 1.0, st.sessionSeconds / st.sessionTargetSeconds);
        const auto x = plot.getX() + static_cast<float> (t) * plot.getWidth();
        g.setColour (Colours::textPrimary.withAlpha (0.5f));
        g.drawVerticalLine (juce::roundToInt (x), plot.getY(), plot.getBottom());
        const auto y = plot.getBottom() - static_cast<float> (curve->targetEnergy (t)) * plot.getHeight();
        g.setColour (Colours::textPrimary);
        g.fillEllipse (x - 4.0f, y - 4.0f, 8.0f, 8.0f);
    }
}

void StudioPage::drawNowNext (juce::Graphics& g)
{
    const auto& st = services.autoDj().status();
    const bool active = services.autoDj().active();

    // Now playing
    drawPanel (g, nowArea.toFloat());
    {
        auto inner = nowArea.reduced (16, 12);
        const auto deckColour = st.currentDeck >= 0 ? Colours::forDeck (st.currentDeck) : Colours::textMuted;
        g.setColour (Colours::textMuted);
        g.setFont (Fonts::label());
        g.drawText (st.currentDeck >= 0 ? "NOW PLAYING" + dot + "DECK " + (st.currentDeck == 0 ? "A" : "B")
                                        : juce::String ("NOW PLAYING"),
                    inner.removeFromTop (16), juce::Justification::centredLeft);
        g.setColour (active ? Colours::textPrimary : Colours::textFaint);
        g.setFont (Fonts::title());
        g.drawText (st.currentTitle.empty() ? juce::String (active ? "Loading..." : "Not started") : utf8 (st.currentTitle),
                    inner.removeFromTop (28), juce::Justification::centredLeft, true);
        if (st.currentDeck >= 0)
        {
            const auto snap = services.engine().snapshot (st.currentDeck);
            auto bar = inner.removeFromTop (8).toFloat();
            g.setColour (Colours::panelBorder);
            g.fillRoundedRectangle (bar, 3.0f);
            if (snap.lengthSeconds > 0.0)
            {
                g.setColour (deckColour);
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * static_cast<float> (snap.positionSeconds / snap.lengthSeconds)), 3.0f);
            }
            inner.removeFromTop (4);
            g.setColour (Colours::textMuted);
            g.setFont (Fonts::small());
            const auto ratio = snap.tempoRatio > 0.0 ? snap.tempoRatio : 1.0;
            juce::String info = clock (snap.positionSeconds / ratio) + " / " + clock (snap.lengthSeconds / ratio);
            if (snap.effectiveBpm > 0.0)
                info << dot << juce::String (snap.effectiveBpm, 1) << " BPM";
            g.drawText (info, inner.removeFromTop (16), juce::Justification::centredLeft);
        }
        g.setColour (Colours::textFaint);
        g.setFont (Fonts::small());
        if (active)
            g.drawText ("Session " + clock (st.sessionSeconds) + " of " + clock (st.sessionTargetSeconds) + dot
                            + juce::String (st.tracksPlayed) + (st.tracksPlayed == 1 ? " track, " : " tracks, ")
                            + juce::String (st.transitionsDone) + (st.transitionsDone == 1 ? " mix" : " mixes"),
                        inner.removeFromBottom (16), juce::Justification::centredLeft);
    }

    // Next track and why
    drawPanel (g, nextArea.toFloat());
    {
        auto inner = nextArea.reduced (16, 12);
        g.setColour (Colours::ai);
        g.setFont (Fonts::label());
        g.drawText (st.phase == Phase::awaitingApproval ? "AI SUGGESTS NEXT" + dot + "WAITING FOR YOUR APPROVAL" : "UP NEXT" + dot + "CHOSEN BY THE AI",
                    inner.removeFromTop (16), juce::Justification::centredLeft);
        g.setColour (st.nextId != 0 ? Colours::textPrimary : Colours::textFaint);
        g.setFont (Fonts::title());
        auto titleRow = inner.removeFromTop (28);
        if (st.nextId != 0)
        {
            g.setFont (Fonts::title());
            g.setColour (Colours::ai);
            g.drawText (juce::String (juce::roundToInt (st.nextScore)) + "/100", titleRow.removeFromRight (70), juce::Justification::centredRight);
        }
        g.setColour (st.nextId != 0 ? Colours::textPrimary : Colours::textFaint);
        g.drawText (st.nextId != 0 ? utf8 (st.nextTitle) : juce::String (st.phase == Phase::finishing ? "Last track of the session" : "-"),
                    titleRow, juce::Justification::centredLeft, true);
        if (st.nextId != 0)
        {
            g.setColour (Colours::textMuted);
            g.setFont (Fonts::small());
            g.drawFittedText ("Why: " + utf8 (st.nextReason), inner.removeFromTop (34), juce::Justification::topLeft, 2);
        }
    }

    // Transition plan
    drawPanel (g, transitionArea.toFloat());
    {
        auto inner = transitionArea.reduced (16, 12);
        g.setColour (Colours::textMuted);
        g.setFont (Fonts::label());
        g.drawText ("TRANSITION", inner.removeFromTop (16), juce::Justification::centredLeft);
        g.setFont (Fonts::title());
        if (st.phase == Phase::mixing)
        {
            g.setColour (Colours::ai);
            g.drawText ("Mixing now", inner.removeFromTop (28), juce::Justification::centredLeft);
        }
        else if (! st.transitionSummary.empty() && st.secondsUntilTransition >= 0.0)
        {
            g.setColour (Colours::textPrimary);
            g.drawText ("Starts in " + clock (st.secondsUntilTransition), inner.removeFromTop (28), juce::Justification::centredLeft);
        }
        else
        {
            g.setColour (Colours::textFaint);
            g.drawText (active ? "Planning..." : "-", inner.removeFromTop (28), juce::Justification::centredLeft);
        }
        g.setColour (Colours::textMuted);
        g.setFont (Fonts::small());
        if (! st.transitionSummary.empty())
            g.drawText (utf8 (st.transitionSummary), inner.removeFromTop (16), juce::Justification::centredLeft, true);
        juce::String reasons;
        for (const auto& r : st.transitionReasons)
            reasons << juce::String::fromUTF8 ("\xe2\x80\xa2 ") << utf8 (r) << "\n";
        g.drawFittedText (reasons, inner.removeFromTop (48), juce::Justification::topLeft, 3);
    }
}

void StudioPage::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    drawEnergyPlan (g, energyArea.toFloat());
    drawNowNext (g);
}

void StudioPage::resized()
{
    auto area = getLocalBounds().reduced (Spacing::outer * 2);
    heading.setBounds (area.removeFromTop (40));
    subheading.setBounds (area.removeFromTop (24));
    area.removeFromTop (Spacing::outer);
    messageLabel.setBounds (area.removeFromBottom (24));
    area.removeFromBottom (Spacing::gap);

    auto left = area.removeFromLeft (juce::jlimit (320, 480, area.getWidth() * 2 / 5));
    area.removeFromLeft (Spacing::outer * 2);
    auto right = area;

    requestCaption.setBounds (left.removeFromTop (18));
    requestBox.setBounds (left.removeFromTop (84));
    left.removeFromTop (Spacing::gap);
    auto presetRow = left.removeFromTop (Spacing::smallControlHeight + 4);
    const int pw = (presetRow.getWidth() - (presets.size() - 1) * Spacing::gap) / juce::jmax (1, presets.size());
    for (auto* p : presets)
    {
        p->setBounds (presetRow.removeFromLeft (pw));
        presetRow.removeFromLeft (Spacing::gap);
    }
    left.removeFromTop (Spacing::gap);
    for (const auto& row : { std::array<Picker*, 3> { &genrePick, &moodPick, &energyPick }, std::array<Picker*, 3> { &lengthPick, &stylePick, &sourcePick } })
    {
        auto r = left.removeFromTop (16 + Spacing::smallControlHeight + 4);
        const int w = (r.getWidth() - 2 * Spacing::gap) / 3;
        for (auto* p : row)
        {
            auto cell = r.removeFromLeft (w);
            r.removeFromLeft (Spacing::gap);
            p->caption.setBounds (cell.removeFromTop (16));
            p->box.setBounds (cell);
        }
        left.removeFromTop (6);
    }
    parsedLabel.setBounds (left.removeFromTop (36));
    left.removeFromTop (Spacing::gap);
    modeCaption.setBounds (left.removeFromTop (18));
    modeBox.setBounds (left.removeFromTop (Spacing::controlHeight));
    left.removeFromTop (Spacing::outer);
    auto startRow = left.removeFromTop (Spacing::controlHeight + 8);
    stopButton.setBounds (startRow.removeFromRight (90));
    startRow.removeFromRight (Spacing::gap);
    startButton.setBounds (startRow);
    left.removeFromTop (Spacing::outer);
    energyArea = left.removeFromTop (juce::jmin (170, left.getHeight()));
    left.removeFromTop (Spacing::outer);
    if (demoButton.isVisible())
    {
        emptyHint.setBounds (left.removeFromTop (34));
        demoButton.setBounds (left.removeFromTop (Spacing::controlHeight).removeFromLeft (180));
    }

    nowArea = right.removeFromTop (120);
    right.removeFromTop (Spacing::gap);
    {
        auto fb = right.removeFromTop (Spacing::smallControlHeight + 2);
        for (auto* b : { &likeButton, &dislikeButton, &skipNowButton })
        {
            b->setBounds (fb.removeFromLeft (b == &skipNowButton ? 120 : 80));
            fb.removeFromLeft (Spacing::gap);
        }
        fb.removeFromLeft (Spacing::outer);
        for (auto* b : { &goodMixButton, &badMixButton })
        {
            b->setBounds (fb.removeFromLeft (96));
            fb.removeFromLeft (Spacing::gap);
        }
        learningLabel.setBounds (right.removeFromTop (18));
    }
    right.removeFromTop (Spacing::gap);
    nextArea = right.removeFromTop (100);
    right.removeFromTop (Spacing::gap);
    auto nextButtons = right.removeFromTop (Spacing::controlHeight);
    swapButton.setBounds (nextButtons.removeFromLeft (130));
    nextButtons.removeFromLeft (Spacing::gap);
    approveButton.setBounds (nextButtons.removeFromLeft (120));
    for (auto* b : alternativeButtons)
        if (b->isVisible())
        {
            right.removeFromTop (4);
            b->setBounds (right.removeFromTop (Spacing::smallControlHeight + 2));
        }
    right.removeFromTop (Spacing::outer);
    transitionArea = right.removeFromTop (130);
    right.removeFromTop (Spacing::gap);
    auto actions = right.removeFromTop (Spacing::controlHeight + 4);
    mixNowButton.setBounds (actions.removeFromLeft (120));
    actions.removeFromLeft (Spacing::gap);
    extendButton.setBounds (actions.removeFromLeft (130));
    emergencyButton.setBounds (actions.removeFromRight (160));
}

} // namespace aidj::app
