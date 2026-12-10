#pragma once
// Online Music page: search Audius / SoundCloud and play a song straight on a deck (it streams
// into the app's cache, joins the library and is analysed), and import Spotify playlists or
// Liked Songs (matched to playable copies; the rest listed with stores selling DRM-free files).

#include "AppServices.h"
#include "OnlineServices.h"
#include "Widgets.h"

namespace aidj::app
{

class OnlinePage final : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
    explicit OnlinePage (AppServices& services);
    ~OnlinePage() override;

    std::function<void (std::int64_t trackId, int deck)> onLoadRequest;
    std::function<void (const juce::String&, juce::Colour)> onStatus;
    std::function<void()> onOpenSettings;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;

    /** Runs a search as if typed (smoke test / shortcuts). */
    void searchFor (const juce::String& text);

private:
    struct ResultList;
    struct PlaylistList;
    struct UnmatchedList;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void setSource (const juce::String& id);
    void runSearch();
    void runPopular();
    void showResults (std::vector<control::OnlineTrack> tracks, const juce::String& error, const juce::String& what);
    void playOnDeck (int deck);
    void addSelected();
    void addAll();
    void openPage();
    void updateButtons();
    void refreshSpotify();
    void connectSpotify();
    void importSelected();
    void showImport (std::int64_t playlistId);
    void openStore (int index);
    [[nodiscard]] const control::OnlineTrack* selectedTrack() const;
    void status (const juce::String& text, juce::Colour colour = Colours::textMuted);

    AppServices& services;
    OnlineServices& online;
    juce::String source = "audius";

    juce::Label heading, subheading, resultInfo, spotifyHeading, spotifyInfo, importInfo, unmatchedCaption, activity;
    juce::TextButton audiusButton { "Audius" }, soundCloudButton { "SoundCloud" }, searchButton { "Search" },
        popularButton { "Popular" }, deckAButton { "Play on deck A" }, deckBButton { "Play on deck B" },
        addButton { "Add to library" }, addAllButton { "Add all" }, openButton { "Open page" },
        connectButton { "Connect Spotify" }, disconnectButton { "Disconnect" }, refreshButton { "Refresh" },
        importButton { "Import selected" }, cancelButton { "Cancel" }, setupButton { "Set up in Settings" },
        beatportButton { "Beatport" }, bandcampButton { "Bandcamp" }, junoButton { "Juno" };
    juce::TextEditor searchBox;
    juce::ComboBox genreBox;

    std::unique_ptr<ResultList> resultModel;
    std::unique_ptr<PlaylistList> playlistModel;
    std::unique_ptr<UnmatchedList> unmatchedModel;
    juce::ListBox results, playlists, unmatched;

    std::vector<control::OnlineTrack> tracks;
    std::vector<control::SpotifyPlaylist> spotifyLists;
    std::vector<data::ImportItem> missing;
    std::set<std::string> streaming;   // provider/id being added right now
    bool spotifyLoaded = false;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OnlinePage)
};

} // namespace aidj::app
