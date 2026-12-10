#include "HistoryPage.h"

#include "aidj/control/SessionReport.h"

namespace aidj::app
{

namespace
{
juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

/** "2026-12-10T21:04:05Z" -> local "10 Dec 2026, 21:04". */
juce::String when (const std::string& iso)
{
    const auto t = juce::Time::fromISO8601 (utf8 (iso));
    return t.toMilliseconds() > 0 ? t.formatted ("%d %b %Y, %H:%M") : utf8 (iso);
}

juce::String duration (const std::string& from, const std::string& to)
{
    const auto a = juce::Time::fromISO8601 (utf8 (from)), b = juce::Time::fromISO8601 (utf8 (to));
    if (a.toMilliseconds() <= 0 || b.toMilliseconds() <= 0 || b < a)
        return {};
    const auto minutes = static_cast<int> ((b - a).inMinutes());
    return minutes >= 60 ? juce::String (minutes / 60) + " h " + juce::String (minutes % 60) + " min" : juce::String (minutes) + " min";
}

const data::TransitionRecord* into (const std::vector<data::TransitionRecord>& ts, std::int64_t trackId)
{
    const data::TransitionRecord* best = nullptr;
    for (const auto& t : ts)
        if (t.incomingTrackId == trackId && (t.status == "done" || best == nullptr))
            best = &t;
    return best;
}
} // namespace

struct HistoryPage::SessionList final : juce::ListBoxModel
{
    explicit SessionList (HistoryPage& p) : page (p) {}
    int getNumRows() override { return static_cast<int> (page.sessions.size()); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= getNumRows())
            return;
        const auto& s = page.sessions[static_cast<std::size_t> (row)];
        g.fillAll (selected ? Colours::accent.withAlpha (0.18f) : Colours::panel);
        auto r = juce::Rectangle<int> (0, 0, w, h).reduced (10, 6);
        g.setColour (Colours::textPrimary);
        g.setFont (juce::Font (Fonts::body()));
        auto title = utf8 (control::sessionTitle (s));
        g.drawText (title.isEmpty() ? juce::String ("Session ") + juce::String (s.id) : title, r.removeFromTop (20),
                    juce::Justification::centredLeft, true);
        g.setFont (juce::Font (Fonts::small()));
        g.setColour (Colours::textMuted);
        juce::String info = when (s.startedAt) + "  |  " + utf8 (s.mode) + "  |  " + juce::String (s.trackCount) + " tracks";
        if (const auto d = duration (s.startedAt, s.endedAt); d.isNotEmpty())
            info << "  |  " << d;
        g.drawText (info, r, juce::Justification::centredLeft, true);
        g.setColour (Colours::panelBorder);
        g.fillRect (0, h - 1, w, 1);
    }
    void selectedRowsChanged (int last) override { page.selectSession (last); }
    HistoryPage& page;
};

struct HistoryPage::TrackList final : juce::ListBoxModel
{
    explicit TrackList (HistoryPage& p) : page (p) {}
    int getNumRows() override { return static_cast<int> (page.tracks.size()); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= getNumRows())
            return;
        const auto& t = page.tracks[static_cast<std::size_t> (row)];
        g.fillAll (selected ? Colours::accent.withAlpha (0.18f) : (row % 2 == 0 ? Colours::panel : Colours::panelRaised.withAlpha (0.5f)));
        auto r = juce::Rectangle<int> (0, 0, w, h).reduced (10, 4);
        auto top = r.removeFromTop (20);
        g.setFont (juce::Font (Fonts::small()));
        g.setColour (Colours::textFaint);
        g.drawText (juce::String (t.position), top.removeFromLeft (26), juce::Justification::centredLeft);
        const auto time = juce::Time::fromISO8601 (utf8 (t.startedAt));
        g.setColour (Colours::textMuted);
        g.drawText (time.toMilliseconds() > 0 ? time.formatted ("%H:%M") : juce::String(), top.removeFromLeft (46),
                    juce::Justification::centredLeft);
        auto tags = top.removeFromRight (150);
        g.setColour (t.chosenBy == "user" ? Colours::deckB : Colours::ai);
        g.drawText (t.chosenBy == "user" ? "your choice" : "AI choice", tags.removeFromLeft (80), juce::Justification::centredLeft);
        if (t.skipped)
        {
            g.setColour (Colours::warning);
            g.drawText ("skipped", tags, juce::Justification::centredLeft);
        }
        g.setColour (Colours::textPrimary);
        g.setFont (juce::Font (Fonts::body()));
        g.drawText (utf8 (t.artist.empty() ? t.title : t.artist + " - " + t.title), top, juce::Justification::centredLeft, true);
        g.setFont (juce::Font (Fonts::small()));
        r.removeFromLeft (72);
        if (const auto* tr = into (page.transitions, t.trackId))
        {
            juce::String line = "mixed in: " + utf8 (tr->technique);
            if (tr->score > 0.0)
                line << "  |  score " << juce::roundToInt (tr->score);
            if (tr->status != "done")
                line << "  |  " << utf8 (tr->status);
            if (tr->rating)
                line << (*tr->rating > 0 ? "  |  rated good" : "  |  rated bad");
            g.setColour (tr->rating ? (*tr->rating > 0 ? Colours::accent : Colours::warning) : Colours::textMuted);
            g.drawText (line, r, juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour (Colours::textFaint);
            g.drawText (row == 0 ? "opening track" : "", r, juce::Justification::centredLeft, true);
        }
    }
    void selectedRowsChanged (int) override { page.updateButtons(); }
    HistoryPage& page;
};

HistoryPage::HistoryPage (AppServices& s) : services (s)
{
    styleValue (heading, Fonts::heading());
    heading.setText ("Session History", juce::dontSendNotification);
    styleValue (subheading, Fonts::body(), Colours::textMuted);
    subheading.setText ("Every set the AI played or helped with. Rate the mixes afterwards: the AI learns from it.",
                        juce::dontSendNotification);
    styleValue (summaryLabel, Fonts::small(), Colours::textMuted);
    styleValue (detailTitle, Fonts::title());
    styleValue (detailInfo, Fonts::small(), Colours::textMuted, juce::Justification::topLeft);
    styleValue (whyLabel, Fonts::small(), Colours::ai, juce::Justification::topLeft);

    sessionModel = std::make_unique<SessionList> (*this);
    trackModel = std::make_unique<TrackList> (*this);
    sessionList.setModel (sessionModel.get());
    sessionList.setRowHeight (52);
    trackList.setModel (trackModel.get());
    trackList.setRowHeight (46);
    for (auto* l : { &sessionList, &trackList })
    {
        l->setColour (juce::ListBox::backgroundColourId, Colours::panel);
        l->setOutlineThickness (0);
    }

    goodButton.onClick = [this] { rateTransition (true); };
    goodButton.setTooltip ("The transition into the selected track sounded good");
    badButton.onClick = [this] { rateTransition (false); };
    badButton.setTooltip ("The transition into the selected track did not work");
    likeButton.onClick = [this] { rateTrack (true); };
    dislikeButton.onClick = [this] { rateTrack (false); };
    saveButton.onClick = [this] { saveAsPlaylist(); };
    exportButton.onClick = [this] { exportSession(); };
    exportButton.setTooltip ("Save the track list with every transition as text or CSV");
    reuseButton.onClick = [this] {
        for (const auto& se : sessions)
            if (se.id == currentSession && onReuseRequest)
                onReuseRequest (utf8 (control::sessionTitle (se)));
    };
    deleteButton.setColour (juce::TextButton::buttonColourId, Colours::error.withAlpha (0.35f));
    deleteButton.onClick = [this] { deleteSession(); };
    deleteButton.setTooltip ("Delete this session from the history (your ratings and feedback are kept)");

    for (auto* c : { (juce::Component*) &heading, (juce::Component*) &subheading, (juce::Component*) &summaryLabel,
                     (juce::Component*) &sessionList, (juce::Component*) &detailTitle, (juce::Component*) &detailInfo,
                     (juce::Component*) &trackList, (juce::Component*) &whyLabel, (juce::Component*) &goodButton,
                     (juce::Component*) &badButton, (juce::Component*) &likeButton, (juce::Component*) &dislikeButton,
                     (juce::Component*) &saveButton, (juce::Component*) &exportButton, (juce::Component*) &reuseButton,
                     (juce::Component*) &deleteButton })
        addAndMakeVisible (c);
    updateButtons();
}

HistoryPage::~HistoryPage()
{
    sessionList.setModel (nullptr);
    trackList.setModel (nullptr);
}

void HistoryPage::visibilityChanged()
{
    if (isVisible())
        refresh();
}

void HistoryPage::refresh()
{
    try
    {
        sessions = services.db().sessions (500);
    }
    catch (const std::exception&)
    {
        sessions.clear();
    }
    int tracksTotal = 0, overrides = 0;
    for (const auto& s : sessions)
    {
        tracksTotal += s.trackCount;
        overrides += s.userOverrides;
    }
    summaryLabel.setText (sessions.empty() ? juce::String ("No sessions yet. Start one in the AI DJ Studio.")
                                           : juce::String (sessions.size()) + " sessions, " + juce::String (tracksTotal)
                                                 + " tracks played, " + juce::String (overrides) + " times you stepped in",
                          juce::dontSendNotification);
    sessionList.updateContent();
    int row = 0;
    for (std::size_t i = 0; i < sessions.size(); ++i)
        if (sessions[i].id == currentSession)
            row = static_cast<int> (i);
    if (! sessions.empty())
        sessionList.selectRow (row);
    else
        selectSession (-1);
    sessionList.repaint();
}

void HistoryPage::selectSession (int row)
{
    tracks.clear();
    transitions.clear();
    currentSession = 0;
    if (row >= 0 && row < static_cast<int> (sessions.size()))
    {
        const auto& s = sessions[static_cast<std::size_t> (row)];
        currentSession = s.id;
        tracks = services.db().sessionTracks (s.id);
        transitions = services.db().transitions (s.id);
        const auto title = utf8 (control::sessionTitle (s));
        detailTitle.setText (title.isEmpty() ? "Session " + juce::String (s.id) : title, juce::dontSendNotification);
        const auto nl = s.config.find ('\n');
        juce::String info = when (s.startedAt) + "  |  " + utf8 (s.mode);
        if (const auto d = duration (s.startedAt, s.endedAt); d.isNotEmpty())
            info << "  |  " << d;
        int done = 0;
        for (const auto& t : transitions)
            done += t.status == "done" ? 1 : 0;
        info << "  |  " << juce::String (tracks.size()) << " tracks, " << done << " transitions, " << s.userOverrides << " overrides";
        if (nl != std::string::npos)
            info << "\nUnderstood: " << utf8 (s.config.substr (nl + 1));
        detailInfo.setText (info, juce::dontSendNotification);
    }
    else
    {
        detailTitle.setText ({}, juce::dontSendNotification);
        detailInfo.setText ({}, juce::dontSendNotification);
    }
    trackList.updateContent();
    trackList.deselectAllRows();
    trackList.repaint();
    updateButtons();
}

void HistoryPage::updateButtons()
{
    const auto r = trackList.getSelectedRow();
    const bool sel = r >= 0 && r < static_cast<int> (tracks.size());
    const data::TransitionRecord* tr = sel ? into (transitions, tracks[static_cast<std::size_t> (r)].trackId) : nullptr;
    const bool hasSession = currentSession != 0;
    goodButton.setEnabled (tr != nullptr && tr->status == "done");
    badButton.setEnabled (tr != nullptr && tr->status == "done");
    likeButton.setEnabled (sel);
    dislikeButton.setEnabled (sel);
    saveButton.setEnabled (hasSession && ! tracks.empty());
    exportButton.setEnabled (hasSession);
    reuseButton.setEnabled (hasSession);
    deleteButton.setEnabled (hasSession);
    whyLabel.setText (tr != nullptr && ! tr->explanation.empty() ? "Why the AI chose it: " + utf8 (tr->explanation)
                      : sel ? juce::String()
                            : juce::String ("Select a track to see why it was chosen and to rate the mix into it."),
                      juce::dontSendNotification);
}

void HistoryPage::rateTransition (bool good)
{
    const auto r = trackList.getSelectedRow();
    if (r < 0 || r >= static_cast<int> (tracks.size()))
        return;
    if (const auto* tr = into (transitions, tracks[static_cast<std::size_t> (r)].trackId))
    {
        services.db().rateTransition (tr->id, good ? 1 : -1);
        services.autoDj().relearn();
        transitions = services.db().transitions (currentSession);
        trackList.repaintRow (r);
        updateButtons();
        status (good ? "Noted: the AI will use this kind of transition more" : "Noted: the AI will use this kind of transition less",
                Colours::ai);
    }
}

void HistoryPage::rateTrack (bool like)
{
    const auto r = trackList.getSelectedRow();
    if (r < 0 || r >= static_cast<int> (tracks.size()))
        return;
    services.db().addFeedback (like ? "like" : "dislike", "track", tracks[static_cast<std::size_t> (r)].trackId);
    services.autoDj().relearn();
    status (like ? "Noted: more like this" : "Noted: less like this", Colours::ai);
}

void HistoryPage::saveAsPlaylist()
{
    std::vector<std::int64_t> ids;
    for (const auto& t : tracks)
        if (t.trackId != 0 && ! t.title.empty())
            ids.push_back (t.trackId);
    if (ids.empty())
        return;
    const auto name = "Session: " + detailTitle.getText().substring (0, 48);
    const auto id = services.db().createPlaylist (name.toStdString());
    services.db().setPlaylistTracks (id, ids);
    status ("Saved as playlist \"" + name + "\"", Colours::accent);
}

void HistoryPage::exportSession()
{
    if (currentSession == 0)
        return;
    const auto sid = currentSession;
    chooser = std::make_unique<juce::FileChooser> ("Export the session",
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                       .getChildFile ("AI DJ session " + juce::String (sid) + ".txt"),
                                                   "*.txt;*.csv");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, sid] (const juce::FileChooser& fc) {
                              const auto file = fc.getResult();
                              if (file == juce::File())
                                  return;
                              const auto text = file.hasFileExtension ("csv") ? control::sessionCsv (services.db(), sid)
                                                                              : control::sessionReport (services.db(), sid);
                              if (file.replaceWithText (utf8 (text), false, false, "\r\n"))
                                  status ("Exported to " + file.getFullPathName(), Colours::accent);
                              else
                                  status ("Could not write " + file.getFullPathName(), Colours::error);
                          });
}

void HistoryPage::deleteSession()
{
    if (currentSession == 0)
        return;
    if (services.autoDj().active() && services.autoDj().status().sessionId == currentSession)
    {
        status ("This session is still running; stop it first", Colours::warning);
        return;
    }
    services.db().deleteSession (currentSession);
    currentSession = 0;
    refresh();
    status ("Session deleted");
}

void HistoryPage::status (const juce::String& text, juce::Colour colour)
{
    if (onStatus)
        onStatus (text, colour);
}

void HistoryPage::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    if (sessions.empty())
    {
        g.setColour (Colours::textFaint);
        g.setFont (juce::Font (Fonts::body()));
        g.drawText ("Your AI DJ sessions will be listed here.", trackList.getBounds(), juce::Justification::centred);
    }
}

void HistoryPage::resized()
{
    auto area = getLocalBounds().reduced (Spacing::outer * 2);
    heading.setBounds (area.removeFromTop (40));
    subheading.setBounds (area.removeFromTop (24));
    summaryLabel.setBounds (area.removeFromTop (22));
    area.removeFromTop (Spacing::gap);
    sessionList.setBounds (area.removeFromLeft (juce::jlimit (300, 420, area.getWidth() / 3)));
    area.removeFromLeft (Spacing::outer * 2);
    detailTitle.setBounds (area.removeFromTop (28));
    detailInfo.setBounds (area.removeFromTop (40));
    auto bottom = area.removeFromBottom (Spacing::controlHeight + 4);
    area.removeFromBottom (Spacing::gap);
    auto rateRow = area.removeFromBottom (Spacing::controlHeight);
    area.removeFromBottom (Spacing::gap);
    whyLabel.setBounds (area.removeFromBottom (36));
    area.removeFromBottom (Spacing::gap);
    trackList.setBounds (area);
    for (auto* b : { &goodButton, &badButton, &likeButton, &dislikeButton })
    {
        b->setBounds (rateRow.removeFromLeft (120));
        rateRow.removeFromLeft (Spacing::gap);
    }
    deleteButton.setBounds (bottom.removeFromRight (100));
    for (auto* b : { &saveButton, &exportButton, &reuseButton })
    {
        b->setBounds (bottom.removeFromLeft (b == &reuseButton ? 200 : 140));
        bottom.removeFromLeft (Spacing::gap);
    }
}

} // namespace aidj::app
