#include "OnlinePage.h"

#include "aidj/control/UpdateCheck.h"

namespace aidj::app
{

namespace
{
juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

juce::String minutes (double seconds)
{
    const auto s = juce::roundToInt (seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

std::string keyOf (const control::OnlineTrack& t) { return t.provider + "/" + t.id; }
} // namespace

struct OnlinePage::ResultList final : juce::ListBoxModel
{
    explicit ResultList (OnlinePage& p) : page (p) {}
    int getNumRows() override { return static_cast<int> (page.tracks.size()); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= getNumRows())
            return;
        const auto& t = page.tracks[static_cast<std::size_t> (row)];
        g.fillAll (selected ? Colours::accent.withAlpha (0.18f) : (row % 2 == 0 ? Colours::panel : Colours::panelRaised.withAlpha (0.5f)));
        auto r = juce::Rectangle<int> (0, 0, w, h).reduced (10, 5);
        auto right = r.removeFromRight (190);
        g.setFont (juce::Font (Fonts::body()));
        g.setColour (t.streamable ? Colours::textPrimary : Colours::textFaint);
        g.drawText (utf8 (t.title), r.removeFromTop (20), juce::Justification::centredLeft, true);
        g.setFont (juce::Font (Fonts::small()));
        g.setColour (Colours::textMuted);
        juce::String info = utf8 (t.artist);
        if (! t.genre.empty())
            info << "  |  " << utf8 (t.genre);
        if (! t.streamable)
            info << "  |  can't stream: " << utf8 (t.unavailableReason);
        g.drawText (info, r, juce::Justification::centredLeft, true);

        g.setColour (Colours::textMuted);
        juce::String tech;
        if (t.bpm > 0)
            tech << juce::String (t.bpm, 0) << " BPM  ";
        if (! t.key.empty())
            tech << utf8 (t.key) << "  ";
        tech << minutes (t.durationSeconds);
        g.drawText (tech, right.removeFromTop (20), juce::Justification::centredRight, true);
        const bool inLibrary = page.services.db().trackForOnline (t.provider, t.id) != 0;
        const bool busy = page.streaming.count (keyOf (t)) != 0;
        g.setColour (busy ? Colours::ai : inLibrary ? Colours::success : Colours::textFaint);
        g.drawText (busy ? "STREAMING..." : inLibrary ? "IN LIBRARY" : (t.plays > 0 ? juce::String (t.plays) + " plays" : juce::String()),
                    right, juce::Justification::centredRight, true);
        g.setColour (Colours::panelBorder);
        g.fillRect (0, h - 1, w, 1);
    }
    void selectedRowsChanged (int) override { page.updateButtons(); }
    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { page.playOnDeck (-1); }
    OnlinePage& page;
};

struct OnlinePage::PlaylistList final : juce::ListBoxModel
{
    explicit PlaylistList (OnlinePage& p) : page (p) {}
    int getNumRows() override { return page.spotifyLoaded ? static_cast<int> (page.spotifyLists.size()) + 1 : 0; }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        g.fillAll (selected ? Colours::accent.withAlpha (0.18f) : Colours::panel);
        auto r = juce::Rectangle<int> (0, 0, w, h).reduced (10, 2);
        g.setFont (juce::Font (Fonts::body()));
        g.setColour (Colours::textPrimary);
        if (row == 0)
        {
            g.drawText ("Liked Songs", r, juce::Justification::centredLeft, true);
            return;
        }
        if (row - 1 >= static_cast<int> (page.spotifyLists.size()))
            return;
        const auto& p = page.spotifyLists[static_cast<std::size_t> (row - 1)];
        g.drawText (utf8 (p.name), r.removeFromLeft (w * 2 / 3), juce::Justification::centredLeft, true);
        g.setFont (juce::Font (Fonts::small()));
        g.setColour (Colours::textMuted);
        g.drawText (juce::String (p.trackCount) + " songs", r, juce::Justification::centredRight, true);
    }
    void selectedRowsChanged (int) override { page.updateButtons(); }
    OnlinePage& page;
};

struct OnlinePage::UnmatchedList final : juce::ListBoxModel
{
    explicit UnmatchedList (OnlinePage& p) : page (p) {}
    int getNumRows() override { return static_cast<int> (page.missing.size()); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= getNumRows())
            return;
        const auto& it = page.missing[static_cast<std::size_t> (row)];
        g.fillAll (selected ? Colours::warning.withAlpha (0.18f) : Colours::panel);
        g.setFont (juce::Font (Fonts::small()));
        g.setColour (Colours::textPrimary);
        g.drawText (utf8 (it.artist) + " - " + utf8 (it.title), juce::Rectangle<int> (0, 0, w, h).reduced (10, 0),
                    juce::Justification::centredLeft, true);
    }
    void selectedRowsChanged (int) override { page.updateButtons(); }
    OnlinePage& page;
};

OnlinePage::OnlinePage (AppServices& s) : services (s), online (s.online())
{
    resultModel = std::make_unique<ResultList> (*this);
    playlistModel = std::make_unique<PlaylistList> (*this);
    unmatchedModel = std::make_unique<UnmatchedList> (*this);

    styleValue (heading, Fonts::heading());
    heading.setText ("Online Music", juce::dontSendNotification);
    styleValue (subheading, Fonts::body(), Colours::textMuted);
    subheading.setText ("Search Audius or SoundCloud and play a song straight on a deck. It streams into the app, gets analysed "
                        "and the AI DJ can mix it. No downloading by hand.",
                        juce::dontSendNotification);
    styleValue (resultInfo, Fonts::small(), Colours::textMuted);
    styleValue (activity, Fonts::small(), Colours::ai);

    styleToggle (audiusButton, Colours::accent);
    styleToggle (soundCloudButton, Colours::accent);
    audiusButton.onClick = [this] { setSource ("audius"); };
    soundCloudButton.onClick = [this] { setSource ("soundcloud"); };

    searchBox.setFont (juce::Font (Fonts::body()));
    searchBox.setTextToShowWhenEmpty ("Artist, song, genre or mood, e.g. \"deep house sunset\"", Colours::textFaint);
    searchBox.onReturnKey = [this] { runSearch(); };
    searchButton.onClick = [this] { runSearch(); };
    int id = 1;
    genreBox.addItem ("Any genre", id++);
    for (const auto& g : control::AudiusProvider::genres())
        genreBox.addItem (utf8 (g), id++);
    genreBox.setSelectedId (1, juce::dontSendNotification);
    genreBox.setTooltip ("Genre for Popular");
    popularButton.setTooltip ("This month's most played tracks (Audius)");
    popularButton.onClick = [this] { runPopular(); };

    results.setModel (resultModel.get());
    results.setRowHeight (48);
    results.setColour (juce::ListBox::backgroundColourId, Colours::panel);
    results.setMultipleSelectionEnabled (true);

    deckAButton.onClick = [this] { playOnDeck (0); };
    deckBButton.onClick = [this] { playOnDeck (1); };
    addButton.onClick = [this] { addSelected(); };
    addAllButton.setTooltip ("Add every streamable result to the library (the AI DJ can then use them)");
    addAllButton.onClick = [this] { addAll(); };
    openButton.onClick = [this] { openPage(); };

    styleValue (spotifyHeading, Fonts::title());
    spotifyHeading.setText ("Import from Spotify", juce::dontSendNotification);
    styleValue (spotifyInfo, Fonts::small(), Colours::textMuted, juce::Justification::topLeft);
    styleValue (importInfo, Fonts::small(), Colours::textPrimary, juce::Justification::topLeft);
    styleCaption (unmatchedCaption);
    unmatchedCaption.setText ("NOT FOUND: BUY A DRM-FREE COPY", juce::dontSendNotification);
    connectButton.onClick = [this] { connectSpotify(); };
    disconnectButton.onClick = [this] {
        online.disconnectSpotify();
        spotifyLoaded = false;
        spotifyLists.clear();
        playlists.updateContent();
        refreshSpotify();
    };
    refreshButton.onClick = [this] { spotifyLoaded = false; refreshSpotify(); };
    importButton.onClick = [this] { importSelected(); };
    cancelButton.onClick = [this] { online.cancelImport(); online.cancelSpotifySignIn(); };
    setupButton.onClick = [this] { if (onOpenSettings) onOpenSettings(); };
    playlists.setModel (playlistModel.get());
    playlists.setRowHeight (28);
    playlists.setColour (juce::ListBox::backgroundColourId, Colours::panel);
    unmatched.setModel (unmatchedModel.get());
    unmatched.setRowHeight (24);
    unmatched.setColour (juce::ListBox::backgroundColourId, Colours::panel);
    beatportButton.onClick = [this] { openStore (0); };
    bandcampButton.onClick = [this] { openStore (1); };
    junoButton.onClick = [this] { openStore (2); };

    for (auto* c : std::initializer_list<juce::Component*> {
             &heading, &subheading, &resultInfo, &activity, &audiusButton, &soundCloudButton, &searchBox, &searchButton, &genreBox,
             &popularButton, &results, &deckAButton, &deckBButton, &addButton, &addAllButton, &openButton, &spotifyHeading,
             &spotifyInfo, &connectButton, &disconnectButton, &refreshButton, &playlists, &importButton, &cancelButton, &importInfo,
             &unmatchedCaption, &unmatched, &beatportButton, &bandcampButton, &junoButton, &setupButton })
        addAndMakeVisible (c);

    online.addChangeListener (this);
    services.addChangeListener (this);
    setSource ("audius");
    refreshSpotify();
    startTimerHz (4);
}

OnlinePage::~OnlinePage()
{
    online.removeChangeListener (this);
    services.removeChangeListener (this);
}

void OnlinePage::status (const juce::String& text, juce::Colour colour)
{
    if (onStatus)
        onStatus (text, colour);
}

void OnlinePage::changeListenerCallback (juce::ChangeBroadcaster*)
{
    activity.setText (online.activity(), juce::dontSendNotification);
    results.repaint();
    updateButtons();
}

void OnlinePage::timerCallback()
{
    activity.setText (online.activity(), juce::dontSendNotification);
}

void OnlinePage::visibilityChanged()
{
    if (isVisible())
    {
        refreshSpotify();
        updateButtons();
        searchBox.grabKeyboardFocus();
    }
}

void OnlinePage::setSource (const juce::String& id)
{
    source = id;
    audiusButton.setToggleState (id == "audius", juce::dontSendNotification);
    soundCloudButton.setToggleState (id == "soundcloud", juce::dontSendNotification);
    genreBox.setVisible (id == "audius");
    popularButton.setVisible (id == "audius");
    tracks.clear();
    results.updateContent();
    results.repaint();
    const auto p = online.provider (id);
    if (p != nullptr && p->ready())
        resultInfo.setText (id == "audius" ? "Audius: full-length tracks that artists share for free. Try a search or Popular."
                                           : "SoundCloud: tracks its API allows to be played in full.",
                            juce::dontSendNotification);
    else
        resultInfo.setText (id == "audius" ? "Audius is switched off in Settings > Music sources."
                                           : "SoundCloud needs your own free API keys: Settings > Music sources.",
                            juce::dontSendNotification);
    setupButton.setVisible (p == nullptr || ! p->ready());
    resized();
    updateButtons();
}

void OnlinePage::searchFor (const juce::String& text)
{
    searchBox.setText (text, false);
    runSearch();
}

void OnlinePage::runSearch()
{
    const auto q = searchBox.getText().trim();
    if (q.isEmpty())
        return;
    resultInfo.setText ("Searching...", juce::dontSendNotification);
    online.search (source, q, [this, weak = std::weak_ptr<bool> (alive), q] (auto list, auto error) {
        if (! weak.expired())
            showResults (std::move (list), error, "\"" + q + "\"");
    });
}

void OnlinePage::runPopular()
{
    const auto genre = genreBox.getSelectedId() > 1 ? genreBox.getText() : juce::String();
    resultInfo.setText ("Loading...", juce::dontSendNotification);
    online.popular (source, genre, [this, weak = std::weak_ptr<bool> (alive), genre] (auto list, auto error) {
        if (! weak.expired())
            showResults (std::move (list), error, "popular " + (genre.isEmpty() ? juce::String ("tracks") : genre));
    });
}

void OnlinePage::showResults (std::vector<control::OnlineTrack> list, const juce::String& error, const juce::String& what)
{
    tracks = std::move (list);
    results.updateContent();
    results.deselectAllRows();
    results.repaint();
    if (error.isNotEmpty())
        resultInfo.setText ("Could not search: " + error, juce::dontSendNotification);
    else
    {
        int playable = 0;
        for (const auto& t : tracks)
            playable += t.streamable ? 1 : 0;
        resultInfo.setText (juce::String (static_cast<int> (tracks.size())) + " results for " + what + " (" + juce::String (playable)
                                + " can be streamed). Double-click to play on a free deck.",
                            juce::dontSendNotification);
    }
    if (! tracks.empty())
        results.selectRow (0);
    updateButtons();
}

const control::OnlineTrack* OnlinePage::selectedTrack() const
{
    const auto row = results.getSelectedRow();
    return row >= 0 && row < static_cast<int> (tracks.size()) ? &tracks[static_cast<std::size_t> (row)] : nullptr;
}

void OnlinePage::playOnDeck (int deck)
{
    const auto* t = selectedTrack();
    if (t == nullptr)
        return;
    if (! t->streamable)
    {
        status ("Can't stream \"" + utf8 (t->title) + "\": " + utf8 (t->unavailableReason), Colours::warning);
        return;
    }
    if (deck < 0)
        deck = services.engine().snapshot (0).playing ? 1 : 0;
    const auto track = *t;
    if (const auto id = online.libraryTrackFor (track); id != 0)
    {
        if (onLoadRequest)
            onLoadRequest (id, deck);
        return;
    }
    streaming.insert (keyOf (track));
    results.repaint();
    status ("Streaming \"" + utf8 (track.title) + "\": it loads on deck " + juce::String (deck == 0 ? "A" : "B") + " in a moment",
            Colours::ai);
    online.add (track, [this, weak = std::weak_ptr<bool> (alive), track, deck] (std::int64_t id, juce::String error) {
        if (weak.expired())
            return;
        streaming.erase (keyOf (track));
        results.repaint();
        if (id == 0)
        {
            status ("Could not stream \"" + utf8 (track.title) + "\": " + error, Colours::warning);
            return;
        }
        if (onLoadRequest)
            onLoadRequest (id, deck);
    });
}

void OnlinePage::addSelected()
{
    const auto rows = results.getSelectedRows();
    int queued = 0;
    for (int i = 0; i < rows.size(); ++i)
    {
        const auto row = rows[i];
        if (row < 0 || row >= static_cast<int> (tracks.size()))
            continue;
        const auto track = tracks[static_cast<std::size_t> (row)];
        if (! track.streamable || online.libraryTrackFor (track) != 0 || streaming.count (keyOf (track)) != 0)
            continue;
        streaming.insert (keyOf (track));
        ++queued;
        online.add (track, [this, weak = std::weak_ptr<bool> (alive), track] (std::int64_t id, juce::String error) {
            if (weak.expired())
                return;
            streaming.erase (keyOf (track));
            results.repaint();
            if (id == 0)
                status ("Could not add \"" + utf8 (track.title) + "\": " + error, Colours::warning);
        });
    }
    results.repaint();
    status (queued == 0 ? juce::String ("Nothing new to add") : "Adding " + juce::String (queued) + " songs to the library", Colours::ai);
}

void OnlinePage::addAll()
{
    juce::SparseSet<int> all;
    all.addRange ({ 0, static_cast<int> (tracks.size()) });
    results.setSelectedRows (all, juce::dontSendNotification);
    addSelected();
}

void OnlinePage::openPage()
{
    if (const auto* t = selectedTrack(); t != nullptr && control::isSafeHttpsUrl (t->permalink))
        juce::URL::createWithoutParsing (utf8 (t->permalink)).launchInDefaultBrowser();
}

void OnlinePage::updateButtons()
{
    const auto* t = selectedTrack();
    const bool canPlay = t != nullptr && t->streamable;
    deckAButton.setEnabled (canPlay);
    deckBButton.setEnabled (canPlay);
    addButton.setEnabled (results.getNumSelectedRows() > 0);
    addAllButton.setEnabled (! tracks.empty());
    openButton.setEnabled (t != nullptr && ! t->permalink.empty());
    openButton.setButtonText (source == "audius" ? "Open on Audius" : "Open on SoundCloud");

    const bool hasId = online.spotifyClientId().isNotEmpty();
    const bool connected = online.spotifyConnected();
    connectButton.setVisible (! connected);
    connectButton.setEnabled (hasId);
    disconnectButton.setVisible (connected);
    refreshButton.setVisible (connected);
    importButton.setEnabled (connected && playlists.getSelectedRow() >= 0 && ! online.importRunning());
    cancelButton.setVisible (online.importRunning());
    const bool showStores = unmatched.getSelectedRow() >= 0;
    beatportButton.setEnabled (showStores);
    bandcampButton.setEnabled (showStores);
    junoButton.setEnabled (showStores);
    unmatchedCaption.setVisible (! missing.empty());
    unmatched.setVisible (! missing.empty());
    beatportButton.setVisible (! missing.empty());
    bandcampButton.setVisible (! missing.empty());
    junoButton.setVisible (! missing.empty());
}

void OnlinePage::refreshSpotify()
{
    const bool hasId = online.spotifyClientId().isNotEmpty();
    const bool connected = online.spotifyConnected();
    if (! hasId)
        spotifyInfo.setText ("Bring your playlists and Liked Songs over. The app reads the song list only (Spotify audio is "
                             "DRM-protected) and finds each song in your files, on Audius or on SoundCloud. First add your Spotify "
                             "Client ID in Settings > Music sources.",
                             juce::dontSendNotification);
    else if (! connected)
        spotifyInfo.setText ("Press Connect Spotify and allow access in your browser. The app only reads your song lists.",
                             juce::dontSendNotification);
    else
        spotifyInfo.setText ("Pick a list and press Import. Songs found online are streamed in and analysed so the AI DJ can use "
                             "them; the playlist appears in Playlists and Sets.",
                             juce::dontSendNotification);
    updateButtons();
    if (! connected || spotifyLoaded || ! isVisible())
        return;
    spotifyLoaded = true;
    online.spotifyPlaylists ([this, weak = std::weak_ptr<bool> (alive)] (auto lists, auto error) {
        if (weak.expired())
            return;
        spotifyLists = std::move (lists);
        playlists.updateContent();
        playlists.repaint();
        if (error.isNotEmpty())
        {
            importInfo.setText ("Spotify: " + error, juce::dontSendNotification);
            spotifyLoaded = false;
        }
        updateButtons();
    });
}

void OnlinePage::connectSpotify()
{
    importInfo.setText ("Your browser opens Spotify's sign-in. Allow access, then come back here.", juce::dontSendNotification);
    cancelButton.setVisible (true);
    online.connectSpotify ([this, weak = std::weak_ptr<bool> (alive)] (juce::String error) {
        if (weak.expired())
            return;
        cancelButton.setVisible (false);
        if (error.isNotEmpty())
        {
            importInfo.setText ("Spotify did not connect: " + error, juce::dontSendNotification);
            return;
        }
        importInfo.setText ("Spotify is connected.", juce::dontSendNotification);
        spotifyLoaded = false;
        refreshSpotify();
    });
}

void OnlinePage::importSelected()
{
    const auto row = playlists.getSelectedRow();
    if (row < 0)
        return;
    const auto id = row == 0 ? juce::String ("liked") : utf8 (spotifyLists[static_cast<std::size_t> (row - 1)].id);
    const auto name = row == 0 ? juce::String ("Liked Songs") : utf8 (spotifyLists[static_cast<std::size_t> (row - 1)].name);
    importInfo.setText ("Importing \"" + name + "\"... songs that need streaming take a few seconds each.", juce::dontSendNotification);
    online.importSpotify (id, name, [this, weak = std::weak_ptr<bool> (alive), name] (control::ImportSummary s, juce::String error) {
        if (weak.expired())
            return;
        updateButtons();
        if (error.isNotEmpty())
        {
            importInfo.setText ("Import failed: " + error, juce::dontSendNotification);
            return;
        }
        juce::String text;
        text << "\"" << name << "\": " << s.total << " songs. " << s.fromLibrary << " from your files, " << s.fromAudius
             << " from Audius, " << s.fromSoundCloud << " from SoundCloud, " << s.unmatched << " not found.";
        if (s.cancelled)
            text << " (Stopped early.)";
        text << " Saved as the playlist \"Spotify: " << name << "\".";
        importInfo.setText (text, juce::dontSendNotification);
        status (text, Colours::success);
        services.libraryChanged();
        showImport (s.playlistId);
    });
    updateButtons();
}

void OnlinePage::showImport (std::int64_t playlistId)
{
    missing.clear();
    for (auto& it : services.db().importItems (playlistId))
        if (it.matchedTrackId == 0)
            missing.push_back (std::move (it));
    unmatched.updateContent();
    unmatched.repaint();
    updateButtons();
    resized();
}

void OnlinePage::openStore (int index)
{
    const auto row = unmatched.getSelectedRow();
    if (row < 0 || row >= static_cast<int> (missing.size()))
        return;
    const auto& it = missing[static_cast<std::size_t> (row)];
    const auto links = control::buyLinks (it.title, it.artist);
    if (index >= 0 && index < static_cast<int> (links.size()) && control::isSafeHttpsUrl (links[static_cast<std::size_t> (index)].url))
        juce::URL::createWithoutParsing (utf8 (links[static_cast<std::size_t> (index)].url)).launchInDefaultBrowser();
}

void OnlinePage::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    auto right = getLocalBounds().reduced (Spacing::outer).removeFromRight (juce::jlimit (320, 460, getWidth() / 3));
    g.setColour (Colours::panelRaised);
    g.fillRoundedRectangle (right.toFloat(), Spacing::radius);
    if (tracks.empty())
    {
        g.setColour (Colours::textFaint);
        g.setFont (juce::Font (Fonts::body()));
        g.drawText ("Search for a song, or press Popular.", results.getBounds(), juce::Justification::centred);
    }
}

void OnlinePage::resized()
{
    auto area = getLocalBounds().reduced (Spacing::outer);
    auto right = area.removeFromRight (juce::jlimit (320, 460, getWidth() / 3)).reduced (12);
    area.removeFromRight (Spacing::outer);

    heading.setBounds (area.removeFromTop (40));
    subheading.setBounds (area.removeFromTop (40));
    area.removeFromTop (8);
    auto row = area.removeFromTop (Spacing::controlHeight);
    audiusButton.setBounds (row.removeFromLeft (100));
    row.removeFromLeft (4);
    soundCloudButton.setBounds (row.removeFromLeft (110));
    row.removeFromLeft (Spacing::gap * 2);
    if (popularButton.isVisible())
    {
        popularButton.setBounds (row.removeFromRight (90));
        row.removeFromRight (4);
        genreBox.setBounds (row.removeFromRight (150));
        row.removeFromRight (Spacing::gap * 2);
    }
    searchButton.setBounds (row.removeFromRight (90));
    row.removeFromRight (4);
    searchBox.setBounds (row);
    area.removeFromTop (6);
    auto infoRow = area.removeFromTop (22);
    if (setupButton.isVisible())
        setupButton.setBounds (infoRow.removeFromRight (160));
    resultInfo.setBounds (infoRow);
    area.removeFromTop (4);
    activity.setBounds (area.removeFromBottom (22));
    auto buttons = area.removeFromBottom (Spacing::controlHeight);
    area.removeFromBottom (8);
    for (auto* b : { &deckAButton, &deckBButton, &addButton, &addAllButton })
    {
        b->setBounds (buttons.removeFromLeft (130));
        buttons.removeFromLeft (6);
    }
    openButton.setBounds (buttons.removeFromRight (150));
    results.setBounds (area);

    spotifyHeading.setBounds (right.removeFromTop (30));
    spotifyInfo.setBounds (right.removeFromTop (64));
    auto sRow = right.removeFromTop (Spacing::controlHeight);
    connectButton.setBounds (sRow.removeFromLeft (150));
    disconnectButton.setBounds (juce::Rectangle<int> (sRow.getX() - 150, sRow.getY(), 110, sRow.getHeight()));
    refreshButton.setBounds (disconnectButton.getBounds().translated (116, 0).withWidth (90));
    cancelButton.setBounds (sRow.removeFromRight (90));
    right.removeFromTop (8);
    const bool showMissing = ! missing.empty();
    auto importRow = right.removeFromBottom (Spacing::controlHeight);
    importButton.setBounds (importRow.removeFromLeft (160));
    importInfo.setBounds (right.removeFromBottom (showMissing ? 64 : 80));
    right.removeFromBottom (6);
    if (showMissing)
    {
        auto stores = right.removeFromBottom (Spacing::controlHeight);
        const auto w = stores.getWidth() / 3;
        beatportButton.setBounds (stores.removeFromLeft (w).reduced (2, 0));
        bandcampButton.setBounds (stores.removeFromLeft (w).reduced (2, 0));
        junoButton.setBounds (stores.reduced (2, 0));
        right.removeFromBottom (4);
        auto list = right.removeFromBottom (juce::jmin (160, right.getHeight() / 2));
        unmatched.setBounds (list);
        unmatchedCaption.setBounds (right.removeFromBottom (20));
        right.removeFromBottom (6);
    }
    playlists.setBounds (right);
}

} // namespace aidj::app
