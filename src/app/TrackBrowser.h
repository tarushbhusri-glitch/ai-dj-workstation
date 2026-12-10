#pragma once
// Track table with search (LIB-08/09): used by the Music Library page and under the decks.
// Shows title, artist, BPM, key (Camelot), length, genre, energy and analysis state.
// Rows can be dragged onto a deck, double-clicked (load to the free deck) or right-clicked.

#include "AppServices.h"
#include "Widgets.h"

#include <functional>
#include <set>
#include <optional>

namespace aidj::app
{

struct TrackSource
{
    enum class Kind { all, recent, missing, duplicates, playlist };
    Kind kind = Kind::all;
    std::int64_t playlistId = 0;
    juce::String name = "All tracks";

    friend bool operator== (const TrackSource& a, const TrackSource& b)
    {
        return a.kind == b.kind && a.playlistId == b.playlistId;
    }
};

class TrackBrowser final : public juce::Component,
                           private juce::TableListBoxModel,
                           private juce::ChangeListener,
                           private juce::Timer
{
public:
    explicit TrackBrowser (AppServices& services, bool compact = false);
    ~TrackBrowser() override;

    void setSource (const TrackSource& source);
    [[nodiscard]] const TrackSource& source() const noexcept { return currentSource; }
    void refresh();

    /** Called to load a track onto a deck (deck -1 = the deck that is not playing). */
    std::function<void (std::int64_t trackId, int deck)> onLoad;
    /** Status / error text for the page's status line. */
    std::function<void (const juce::String&)> onMessage;

    [[nodiscard]] std::vector<std::int64_t> selectedTrackIds() const;
    [[nodiscard]] int numRows() const noexcept { return static_cast<int> (rows.size()); }

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    enum Column { colIndex = 1, colTitle, colArtist, colBpm, colKey, colTime, colGenre, colEnergy, colAlbum, colAnalysis, colRating };

    int getNumRows() override { return static_cast<int> (rows.size()); }
    void paintRowBackground (juce::Graphics&, int row, int w, int h, bool selected) override;
    void paintCell (juce::Graphics&, int row, int column, int w, int h, bool selected) override;
    void sortOrderChanged (int columnId, bool forwards) override;
    void cellDoubleClicked (int row, int column, const juce::MouseEvent&) override;
    void cellClicked (int row, int column, const juce::MouseEvent&) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override;
    juce::String getCellTooltip (int row, int column) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void showMenu (int row);
    void editMetadata (const data::TrackRecord& track);
    [[nodiscard]] juce::String cellText (const data::TrackRecord& t, int column, int row) const;

    AppServices& services;
    bool compact;
    TrackSource currentSource;
    juce::TextEditor search;
    juce::Label sourceLabel, countLabel;
    juce::TextButton loadA { "Load A" }, loadB { "Load B" };
    juce::ComboBox sourceBox;                 // compact mode: library / playlists picker
    std::vector<TrackSource> sourceChoices;
    void rebuildSourceChoices();
    juce::TableListBox table;
    std::vector<data::TrackRecord> rows;
    data::SortField sortField = data::SortField::artist;
    bool sortAscending = true;
    int seenGeneration = -1;
    bool dirty = true;
};

} // namespace aidj::app
