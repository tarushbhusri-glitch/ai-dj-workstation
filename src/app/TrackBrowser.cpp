#include "TrackBrowser.h"

#include "aidj/core/TimeFormat.h"

namespace aidj::app
{

namespace
{
juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
} // namespace

TrackBrowser::TrackBrowser (AppServices& s, bool isCompact) : services (s), compact (isCompact)
{
    search.setTextToShowWhenEmpty ("Search title, artist, album, genre, key or BPM...", Colours::textFaint);
    search.setFont (Fonts::body());
    search.onTextChange = [this] { startTimer (200); };   // debounce typing
    search.onEscapeKey = [this] { search.clear(); refresh(); };
    addAndMakeVisible (search);

    styleValue (sourceLabel, Fonts::title());
    styleValue (countLabel, Fonts::small(), Colours::textMuted, juce::Justification::centredRight);
    addAndMakeVisible (sourceLabel);
    addAndMakeVisible (countLabel);

    loadA.setColour (juce::TextButton::buttonColourId, Colours::deckA.withAlpha (0.25f));
    loadB.setColour (juce::TextButton::buttonColourId, Colours::deckB.withAlpha (0.25f));
    loadA.setTooltip ("Load the selected track onto deck A");
    loadB.setTooltip ("Load the selected track onto deck B");
    loadA.onClick = [this] { if (auto ids = selectedTrackIds(); ! ids.empty() && onLoad) onLoad (ids.front(), 0); };
    loadB.onClick = [this] { if (auto ids = selectedTrackIds(); ! ids.empty() && onLoad) onLoad (ids.front(), 1); };
    addAndMakeVisible (loadA);
    addAndMakeVisible (loadB);

    table.setModel (this);
    table.setRowHeight (compact ? 24 : 28);
    table.setMultipleSelectionEnabled (true);
    table.setColour (juce::ListBox::backgroundColourId, Colours::panel);
    table.setColour (juce::ListBox::outlineColourId, Colours::panelBorder);
    table.setOutlineThickness (0);
    auto& h = table.getHeader();
    const int colFlags = juce::TableHeaderComponent::defaultFlags;
    h.addColumn ("#", colIndex, 40, 30, 60, colFlags & ~juce::TableHeaderComponent::sortable);
    h.addColumn ("Title", colTitle, compact ? 260 : 300, 80, -1, colFlags);
    h.addColumn ("Artist", colArtist, compact ? 180 : 200, 60, -1, colFlags);
    h.addColumn ("BPM", colBpm, 64, 50, 90, colFlags);
    h.addColumn ("Key", colKey, 52, 40, 80, colFlags);
    h.addColumn ("Time", colTime, 60, 50, 90, colFlags);
    h.addColumn ("Genre", colGenre, 120, 50, -1, colFlags);
    h.addColumn ("Energy", colEnergy, 70, 50, 100, colFlags);
    if (! compact)
    {
        h.addColumn ("Album", colAlbum, 180, 60, -1, colFlags);
        h.addColumn ("Rating", colRating, 70, 50, 100, colFlags);
    }
    h.addColumn ("Analysis", colAnalysis, 84, 60, 120, colFlags & ~juce::TableHeaderComponent::sortable);
    h.setSortColumnId (colArtist, true);
    h.setStretchToFitActive (! compact);
    addAndMakeVisible (table);

    if (compact)
    {
        sourceBox.setTooltip ("Browse the whole library, recently played tracks or a playlist");
        sourceBox.onChange = [this]
        {
            const auto i = sourceBox.getSelectedItemIndex();
            if (i >= 0 && i < static_cast<int> (sourceChoices.size()))
                setSource (sourceChoices[static_cast<std::size_t> (i)]);
        };
        addAndMakeVisible (sourceBox);
    }

    services.addChangeListener (this);
    refresh();
}

void TrackBrowser::rebuildSourceChoices()
{
    sourceChoices.clear();
    sourceChoices.push_back ({ TrackSource::Kind::all, 0, "All tracks" });
    sourceChoices.push_back ({ TrackSource::Kind::recent, 0, "Recently played" });
    for (const auto& pl : services.db().playlists())
        sourceChoices.push_back ({ TrackSource::Kind::playlist, pl.id, utf8 (pl.name) });
    sourceBox.clear (juce::dontSendNotification);
    int selected = 0;
    for (int i = 0; i < static_cast<int> (sourceChoices.size()); ++i)
    {
        sourceBox.addItem (sourceChoices[static_cast<std::size_t> (i)].name, i + 1);
        if (sourceChoices[static_cast<std::size_t> (i)] == currentSource)
            selected = i;
    }
    sourceBox.setSelectedItemIndex (selected, juce::dontSendNotification);
}

TrackBrowser::~TrackBrowser() { services.removeChangeListener (this); }

void TrackBrowser::setSource (const TrackSource& source)
{
    currentSource = source;
    refresh();
}

void TrackBrowser::refresh()
{
    stopTimer();
    seenGeneration = services.libraryGeneration();
    if (compact && ! sourceBox.isPopupActive())
        rebuildSourceChoices();
    auto& db = services.db();
    rows.clear();
    try
    {
        data::TrackQuery q;
        q.text = search.getText().trim().toStdString();
        q.sortBy = sortField;
        q.ascending = sortAscending;
        switch (currentSource.kind)
        {
            case TrackSource::Kind::all:
                rows = db.tracks (q);
                break;
            case TrackSource::Kind::playlist:
                q.playlistId = currentSource.playlistId;
                rows = db.tracks (q);
                break;
            case TrackSource::Kind::missing:
                q.status = data::TrackStatus::missing;
                rows = db.tracks (q);
                break;
            case TrackSource::Kind::recent:
                rows = db.recentlyPlayed (200);
                break;
            case TrackSource::Kind::duplicates:
            {
                auto groups = db.duplicateGroups();
                auto probable = db.probableDuplicateGroups();
                groups.insert (groups.end(), probable.begin(), probable.end());
                std::set<std::int64_t> seen;
                for (const auto& g : groups)
                    for (auto id : g)
                        if (seen.insert (id).second)
                            if (auto t = db.track (id))
                                rows.push_back (*t);
                break;
            }
        }
    }
    catch (const std::exception& e)
    {
        if (onMessage)
            onMessage ("Library query failed: " + juce::String (e.what()));
    }
    sourceLabel.setText (currentSource.name, juce::dontSendNotification);
    countLabel.setText (juce::String (rows.size()) + (rows.size() == 1 ? " track" : " tracks"), juce::dontSendNotification);
    table.updateContent();
    table.repaint();
    dirty = false;
}

std::vector<std::int64_t> TrackBrowser::selectedTrackIds() const
{
    std::vector<std::int64_t> ids;
    const auto sel = table.getSelectedRows();
    for (int i = 0; i < sel.size(); ++i)
    {
        const auto r = sel[i];
        if (r >= 0 && r < static_cast<int> (rows.size()))
            ids.push_back (rows[static_cast<std::size_t> (r)].id);
    }
    return ids;
}

void TrackBrowser::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop (compact ? 30 : 36);
    if (compact)
    {
        loadB.setBounds (top.removeFromRight (70).reduced (2));
        loadA.setBounds (top.removeFromRight (70).reduced (2));
        countLabel.setBounds (top.removeFromRight (90));
        sourceLabel.setVisible (false);
        sourceBox.setBounds (top.removeFromLeft (190).reduced (2));
        search.setBounds (top.reduced (2));
    }
    else
    {
        sourceLabel.setBounds (top.removeFromLeft (std::min (260, top.getWidth() / 4)));
        loadB.setBounds (top.removeFromRight (80).reduced (2, 3));
        loadA.setBounds (top.removeFromRight (80).reduced (2, 3));
        countLabel.setBounds (top.removeFromRight (100));
        search.setBounds (top.reduced (4, 3));
    }
    area.removeFromTop (4);
    table.setBounds (area);
}

void TrackBrowser::paint (juce::Graphics&) {}

void TrackBrowser::paintRowBackground (juce::Graphics& g, int row, int, int, bool selected)
{
    if (selected)
        g.fillAll (Colours::accent.withAlpha (0.25f));
    else if (row % 2 == 1)
        g.fillAll (Colours::panelRaised.withAlpha (0.35f));
}

juce::String TrackBrowser::cellText (const data::TrackRecord& t, int column, int row) const
{
    switch (column)
    {
        case colIndex: return juce::String (row + 1);
        case colTitle: return utf8 (t.displayTitle());
        case colArtist: return utf8 (t.artist);
        case colBpm:
        {
            const auto bpm = t.bpm > 0.0 ? t.bpm : t.taggedBpm;
            return bpm > 0.0 ? juce::String (bpm, 1) : juce::String();
        }
        case colKey: return t.key ? juce::String (t.key->camelot()) : utf8 (t.taggedKey);
        case colTime: return t.durationSeconds > 0.0 ? juce::String (core::formatPlaybackTime (t.durationSeconds)).upToLastOccurrenceOf (".", false, false) : juce::String();
        case colGenre: return utf8 (t.effectiveGenre());
        case colAlbum: return utf8 (t.album);
        case colRating: return t.rating > 0 ? juce::String::repeatedString (juce::CharPointer_UTF8 ("\xe2\x98\x85"), t.rating) : juce::String();
        case colAnalysis:
            if (t.status == data::TrackStatus::missing) return "Missing";
            if (t.status == data::TrackStatus::unreadable) return "Unreadable";
            switch (t.analysisStatus)
            {
                case core::AnalysisStatus::done: return "Analysed";
                case core::AnalysisStatus::running: return "Analysing";
                case core::AnalysisStatus::pending: return "Queued";
                case core::AnalysisStatus::failed: return "Failed";
                case core::AnalysisStatus::none: return "Not analysed";
            }
            return {};
        default: return {};
    }
}

void TrackBrowser::paintCell (juce::Graphics& g, int row, int column, int w, int h, bool)
{
    if (row < 0 || row >= static_cast<int> (rows.size()))
        return;
    const auto& t = rows[static_cast<std::size_t> (row)];
    auto area = juce::Rectangle<int> (w, h).reduced (8, 0);

    if (column == colEnergy)
    {
        if (t.energy > 0.0)
        {
            auto bar = area.withSizeKeepingCentre (area.getWidth(), 6).toFloat();
            g.setColour (Colours::panelBorder);
            g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (Colours::ai.interpolatedWith (Colours::error, static_cast<float> (t.energy)));
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * static_cast<float> (juce::jlimit (0.0, 1.0, t.energy))), 3.0f);
        }
        return;
    }

    auto colour = t.status == data::TrackStatus::ok ? Colours::textPrimary : Colours::textFaint;
    if (column == colKey && t.key)
        colour = Colours::accent;
    if (column == colIndex || column == colTime || column == colAnalysis || column == colGenre)
        colour = colour == Colours::textPrimary ? Colours::textMuted : colour;
    if (column == colAnalysis && (t.status != data::TrackStatus::ok || t.analysisStatus == core::AnalysisStatus::failed))
        colour = Colours::error;
    g.setColour (colour);
    g.setFont (column == colTitle ? juce::Font (Fonts::body()).boldened() : juce::Font (Fonts::body()));
    const bool numeric = column == colBpm || column == colTime || column == colIndex;
    g.drawText (cellText (t, column, row), area, numeric ? juce::Justification::centredRight : juce::Justification::centredLeft, true);
}

void TrackBrowser::sortOrderChanged (int columnId, bool forwards)
{
    using F = data::SortField;
    switch (columnId)
    {
        case colTitle: sortField = F::title; break;
        case colArtist: sortField = F::artist; break;
        case colBpm: sortField = F::bpm; break;
        case colKey: sortField = F::key; break;
        case colTime: sortField = F::duration; break;
        case colGenre: sortField = F::genre; break;
        case colEnergy: sortField = F::energy; break;
        case colAlbum: sortField = F::album; break;
        case colRating: sortField = F::rating; break;
        default: return;
    }
    sortAscending = forwards;
    refresh();
}

void TrackBrowser::cellDoubleClicked (int row, int, const juce::MouseEvent&)
{
    if (row >= 0 && row < static_cast<int> (rows.size()) && onLoad)
        onLoad (rows[static_cast<std::size_t> (row)].id, -1);
}

void TrackBrowser::cellClicked (int row, int, const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (! table.isRowSelected (row))
            table.selectRow (row);
        showMenu (row);
    }
}

juce::var TrackBrowser::getDragSourceDescription (const juce::SparseSet<int>& selected)
{
    if (selected.isEmpty())
        return {};
    const auto r = selected[0];
    if (r < 0 || r >= static_cast<int> (rows.size()))
        return {};
    return "track:" + juce::String (rows[static_cast<std::size_t> (r)].id);
}

juce::String TrackBrowser::getCellTooltip (int row, int)
{
    if (row < 0 || row >= static_cast<int> (rows.size()))
        return {};
    return utf8 (rows[static_cast<std::size_t> (row)].filePath);
}

void TrackBrowser::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Coalesce bursts of library changes (scanner progress) into one refresh.
    if (services.libraryGeneration() != seenGeneration)
        startTimer (400);
}

void TrackBrowser::timerCallback() { refresh(); }

void TrackBrowser::showMenu (int row)
{
    if (row < 0 || row >= static_cast<int> (rows.size()))
        return;
    const auto track = rows[static_cast<std::size_t> (row)];
    const auto ids = selectedTrackIds();

    juce::PopupMenu menu;
    menu.addItem ("Load to deck A", [this, id = track.id] { if (onLoad) onLoad (id, 0); });
    menu.addItem ("Load to deck B", [this, id = track.id] { if (onLoad) onLoad (id, 1); });
    menu.addSeparator();

    juce::PopupMenu playlistsMenu;
    playlistsMenu.addItem ("New playlist from selection...", [this, ids]
    {
        auto* w = new juce::AlertWindow ("New playlist", "Name:", juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", "New playlist");
        w->addButton ("Create", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, ids] (int result)
        {
            if (result == 1)
            {
                const auto name = w->getTextEditorContents ("name").trim();
                if (name.isNotEmpty())
                {
                    const auto pl = services.db().createPlaylist (name.toStdString());
                    services.db().appendToPlaylist (pl, ids);
                    services.libraryChanged();
                }
            }
        }), true);
    });
    for (const auto& pl : services.db().playlists())
        playlistsMenu.addItem (utf8 (pl.name), [this, ids, id = pl.id]
        {
            services.db().appendToPlaylist (id, ids);
            services.libraryChanged();
        });
    menu.addSubMenu ("Add to playlist", playlistsMenu);

    if (currentSource.kind == TrackSource::Kind::playlist)
        menu.addItem ("Remove from playlist", [this]
        {
            auto sel = table.getSelectedRows();
            for (int i = sel.size(); --i >= 0;)
                services.db().removeFromPlaylist (currentSource.playlistId, sel[i]);
            services.libraryChanged();
        });

    juce::PopupMenu ratingMenu;
    for (int r = 0; r <= 5; ++r)
        ratingMenu.addItem (r == 0 ? juce::String ("No rating") : juce::String (r) + (r == 1 ? " star" : " stars"), [this, ids, r]
        {
            for (auto id : ids)
                services.db().setRating (id, r);
            services.libraryChanged();
        });
    menu.addSubMenu ("Rating", ratingMenu);
    menu.addItem ("Edit track info...", [this, track] { editMetadata (track); });
    menu.addItem ("Analyse again", [this, ids]
    {
        services.analysis().analyseNow (ids, true);
        if (onMessage)
            onMessage ("Queued " + juce::String (ids.size()) + " track(s) for analysis.");
    });
    menu.addItem ("Show in Explorer", [path = track.filePath] { juce::File (utf8 (path)).revealToUser(); });
    menu.addSeparator();
    menu.addItem ("Remove from library", [this, ids]
    {
        for (auto id : ids)
            services.db().removeTrack (id);
        services.libraryChanged();
        if (onMessage)
            onMessage ("Removed " + juce::String (ids.size()) + " track(s) from the library. Files on disk were not touched.");
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void TrackBrowser::editMetadata (const data::TrackRecord& track)
{
    auto* w = new juce::AlertWindow ("Edit track info", utf8 (track.filePath), juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("title", utf8 (track.title), "Title");
    w->addTextEditor ("artist", utf8 (track.artist), "Artist");
    w->addTextEditor ("album", utf8 (track.album), "Album");
    w->addTextEditor ("genre", utf8 (track.genreTag), "Genre");
    w->addTextBlock ("Changes are saved in the library only; the audio file is not modified.");
    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id = track.id] (int result)
    {
        if (result != 1)
            return;
        services.db().updateMetadata (id, w->getTextEditorContents ("title").trim().toStdString(),
                                      w->getTextEditorContents ("artist").trim().toStdString(),
                                      w->getTextEditorContents ("album").trim().toStdString(),
                                      w->getTextEditorContents ("genre").trim().toStdString());
        services.libraryChanged();
    }), true);
}

} // namespace aidj::app
