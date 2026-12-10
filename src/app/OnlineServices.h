#pragma once
// Online music for the app (see aidj/control/OnlineMusic.h): Audius and SoundCloud streaming,
// the stream cache, the AI DJ's "online crate" and Spotify playlist import. All network work
// runs on background threads; results come back on the message thread.

#include "aidj/brain/SessionRequest.h"
#include "aidj/control/OnlineMusic.h"
#include "aidj/control/PlaylistImport.h"
#include "aidj/control/Spotify.h"
#include "aidj/control/StreamCache.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

namespace aidj::app
{

class AppServices;

class OnlineServices final : public juce::ChangeBroadcaster
{
public:
    explicit OnlineServices (AppServices& services);
    ~OnlineServices() override;

    [[nodiscard]] control::StreamCache& cache() noexcept { return *streamCache; }
    [[nodiscard]] std::shared_ptr<control::OnlineProvider> provider (const juce::String& id) const;

    //== Sources ===============================================================
    [[nodiscard]] bool audiusEnabled() const;
    void setAudiusEnabled (bool enabled);
    [[nodiscard]] bool soundCloudReady() const { return soundCloud->ready(); }
    [[nodiscard]] juce::String soundCloudClientId() const;
    /** Saves the keys (Windows Credential Manager) and checks them with SoundCloud. */
    void setSoundCloudKeys (const juce::String& clientId, const juce::String& secret, std::function<void (juce::String)> done);
    void forgetSoundCloud();

    using TracksCallback = std::function<void (std::vector<control::OnlineTrack>, juce::String error)>;
    void search (const juce::String& providerId, const juce::String& query, TracksCallback done);
    void popular (const juce::String& providerId, const juce::String& genre, TracksCallback done);

    /** Streams a track into the cache and adds it to the library; `done(trackId, error)`. */
    void add (const control::OnlineTrack& track, std::function<void (std::int64_t, juce::String)> done = {});
    [[nodiscard]] std::int64_t libraryTrackFor (const control::OnlineTrack& track);

    //== AI DJ online crate ======================================================
    [[nodiscard]] bool aiCrateEnabled() const;
    void setAiCrateEnabled (bool enabled);
    /** Finds up to `count` streamable Audius tracks that fit `request` and adds them (background). */
    void fillCrate (const brain::SessionRequest& request, int count = 12);
    [[nodiscard]] bool crateBusy() const noexcept { return crateRunning.load(); }

    //== Spotify import ===========================================================
    [[nodiscard]] juce::String spotifyClientId() const;
    void setSpotifyClientId (const juce::String& id);
    [[nodiscard]] bool spotifyConnected() const;
    /** Opens the browser for the Spotify sign-in and waits for the redirect (up to 3 minutes). */
    void connectSpotify (std::function<void (juce::String error)> done);
    void cancelSpotifySignIn() { cancelSignIn.store (true); }
    void disconnectSpotify();
    void spotifyPlaylists (std::function<void (std::vector<control::SpotifyPlaylist>, juce::String error)> done);
    /** `playlistId` "liked" = Liked Songs. */
    void importSpotify (const juce::String& playlistId, const juce::String& name,
                        std::function<void (control::ImportSummary, juce::String error)> done);
    [[nodiscard]] bool importRunning() const noexcept { return importing.load(); }
    void cancelImport() { cancelImporting.store (true); }

    //== Status and cache ==========================================================
    /** What is happening now ("Streaming 'Title'... 40%"), empty when idle. */
    [[nodiscard]] juce::String activity() const;
    [[nodiscard]] double cacheLimitGb() const;
    void setCacheLimitGb (double gb);
    [[nodiscard]] std::int64_t cacheBytes() const { return streamCache->sizeBytes(); }
    void clearCache();
    void trimCache();

    /** Message thread: an online track joined the library (AppServices queues analysis). */
    std::function<void (std::int64_t trackId)> onTrackAdded;

private:
    void setActivity (const juce::String& text);
    void addJob (std::function<void()> job);
    template <typename Fn>
    void onMessageThread (Fn&& fn);

    AppServices& services;
    control::JuceHttpClient http;
    std::unique_ptr<control::StreamCache> streamCache;
    std::shared_ptr<control::AudiusProvider> audius;
    std::shared_ptr<control::SoundCloudProvider> soundCloud;
    std::mutex spotifyLock;
    control::SpotifyClient spotify { http };

    juce::ThreadPool pool { 3 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::atomic<bool> crateRunning { false }, importing { false }, cancelImporting { false }, cancelSignIn { false };
    mutable std::mutex activityLock;
    juce::String activityText;
};

} // namespace aidj::app
