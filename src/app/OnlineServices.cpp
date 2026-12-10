#include "OnlineServices.h"

#include "AppServices.h"

#include "aidj/control/LibraryScanner.h"
#include "aidj/control/MusicServices.h"

#include <algorithm>
#include <random>
#include <set>

namespace aidj::app
{

namespace
{
juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

constexpr const char* kSoundCloudVault = "soundcloud";
constexpr const char* kSpotifyVault = "spotify";
} // namespace

template <typename Fn>
void OnlineServices::onMessageThread (Fn&& fn)
{
    juce::MessageManager::callAsync ([a = alive, f = std::forward<Fn> (fn)]() mutable {
        if (a->load())
            f();
    });
}

OnlineServices::OnlineServices (AppServices& s) : services (s)
{
    streamCache = std::make_unique<control::StreamCache> (services.paths().streamCacheDir());
    audius = std::make_shared<control::AudiusProvider> (http);
    audius->setEnabled (services.db().setting ("online.audius", "1") == "1");
    soundCloud = std::make_shared<control::SoundCloudProvider> (http);
    soundCloud->setCredentials ({ control::CredentialStore::load (kSoundCloudVault, "client_id"),
                                  control::CredentialStore::load (kSoundCloudVault, "client_secret") });
    streamCache->addProvider (audius);
    streamCache->addProvider (soundCloud);

    spotify.setClientId (services.db().setting ("spotify.clientId", ""));
    if (auto refresh = control::CredentialStore::load (kSpotifyVault, "refresh_token"); ! refresh.empty())
        spotify.setTokens ({ {}, refresh, 0.0 });

    control::setRemoteFileResolver (streamCache->root(),
                                    [cache = streamCache.get()] (const juce::File& f) { return cache->ensureLocal (f); });
}

OnlineServices::~OnlineServices()
{
    alive->store (false);
    cancelImporting.store (true);
    cancelSignIn.store (true);
    pool.removeAllJobs (true, 20000);
    control::setRemoteFileResolver ({}, {});
}

void OnlineServices::addJob (std::function<void()> job)
{
    pool.addJob ([a = alive, j = std::move (job)] {
        if (a->load())
            j();
    });
}

std::shared_ptr<control::OnlineProvider> OnlineServices::provider (const juce::String& id) const
{
    return streamCache->provider (id.toStdString());
}

void OnlineServices::setActivity (const juce::String& text)
{
    {
        std::lock_guard<std::mutex> g (activityLock);
        if (activityText == text)
            return;
        activityText = text;
    }
    onMessageThread ([this] { sendChangeMessage(); });
}

juce::String OnlineServices::activity() const
{
    std::lock_guard<std::mutex> g (activityLock);
    return activityText;
}

//==============================================================================
bool OnlineServices::audiusEnabled() const { return audius->ready(); }

void OnlineServices::setAudiusEnabled (bool enabled)
{
    audius->setEnabled (enabled);
    services.db().setSetting ("online.audius", enabled ? "1" : "0");
    sendChangeMessage();
}

juce::String OnlineServices::soundCloudClientId() const
{
    return utf8 (control::CredentialStore::load (kSoundCloudVault, "client_id"));
}

void OnlineServices::setSoundCloudKeys (const juce::String& clientId, const juce::String& secret, std::function<void (juce::String)> done)
{
    const auto id = clientId.trim().toStdString(), sec = secret.trim().toStdString();
    if (id.empty() || sec.empty())
    {
        if (done)
            done ("Enter both the Client ID and the Client Secret");
        return;
    }
    soundCloud->setCredentials ({ id, sec });
    addJob ([this, id, sec, done] {
        setActivity ("Checking your SoundCloud keys...");
        auto error = soundCloud->verify();
        if (error.empty())
        {
            if (auto e = control::CredentialStore::store (kSoundCloudVault, "client_id", id); ! e.empty())
                error = e;
            else if (auto e2 = control::CredentialStore::store (kSoundCloudVault, "client_secret", sec); ! e2.empty())
                error = e2;
        }
        else
            soundCloud->setCredentials ({});
        setActivity ({});
        onMessageThread ([this, error, done] {
            sendChangeMessage();
            if (done)
                done (utf8 (error));
        });
    });
}

void OnlineServices::forgetSoundCloud()
{
    control::CredentialStore::remove (kSoundCloudVault, "client_id");
    control::CredentialStore::remove (kSoundCloudVault, "client_secret");
    soundCloud->setCredentials ({});
    sendChangeMessage();
}

void OnlineServices::search (const juce::String& providerId, const juce::String& query, TracksCallback done)
{
    auto src = provider (providerId);
    if (src == nullptr || ! src->ready())
    {
        done ({}, src == nullptr ? juce::String ("Unknown source") : utf8 (src->name()) + " is not set up yet (Settings > Music sources)");
        return;
    }
    const auto q = query.trim().toStdString();
    addJob ([this, src, q, done] {
        setActivity ("Searching " + utf8 (src->name()) + "...");
        std::string error;
        auto tracks = src->search (q, 50, error);
        setActivity ({});
        onMessageThread ([tracks = std::move (tracks), error, done] { done (tracks, utf8 (error)); });
    });
}

void OnlineServices::popular (const juce::String& providerId, const juce::String& genre, TracksCallback done)
{
    auto src = provider (providerId);
    if (src == nullptr || ! src->ready())
    {
        done ({}, src == nullptr ? juce::String ("Unknown source") : utf8 (src->name()) + " is not set up yet (Settings > Music sources)");
        return;
    }
    const auto g = genre.toStdString();
    addJob ([this, src, g, done] {
        setActivity ("Loading popular tracks from " + utf8 (src->name()) + "...");
        std::string error;
        auto tracks = src->popular (g, 50, error);
        setActivity ({});
        onMessageThread ([tracks = std::move (tracks), error, done] { done (tracks, utf8 (error)); });
    });
}

std::int64_t OnlineServices::libraryTrackFor (const control::OnlineTrack& t)
{
    return services.db().trackForOnline (t.provider, t.id);
}

void OnlineServices::add (const control::OnlineTrack& track, std::function<void (std::int64_t, juce::String)> done)
{
    const auto paths = services.paths();
    addJob ([this, track, paths, done] {
        const auto label = "\"" + utf8 (track.title) + "\"";
        setActivity ("Streaming " + label + "...");
        control::OnlineAddResult result;
        try
        {
            data::LibraryDatabase db (control::toStdPath (paths.databaseFile()));
            control::LibraryScanner scanner (paths);
            result = control::addOnlineTrack (db, scanner, *streamCache, track, [this, label] (std::int64_t got, std::int64_t total) {
                if (total > 0)
                    setActivity ("Streaming " + label + "... " + juce::String (juce::roundToInt (100.0 * static_cast<double> (got) / static_cast<double> (total))) + "%");
                return alive->load();
            });
        }
        catch (const std::exception& e)
        {
            result.error = e.what();
        }
        setActivity ({});
        onMessageThread ([this, result, done] {
            if (result.trackId != 0 && onTrackAdded)
                onTrackAdded (result.trackId);
            trimCache();
            if (done)
                done (result.trackId, utf8 (result.error));
        });
    });
}

//==============================================================================
bool OnlineServices::aiCrateEnabled() const
{
    return services.db().setting ("ai.onlineCrate", "1") == "1";
}

void OnlineServices::setAiCrateEnabled (bool enabled)
{
    services.db().setSetting ("ai.onlineCrate", enabled ? "1" : "0");
    sendChangeMessage();
}

void OnlineServices::fillCrate (const brain::SessionRequest& request, int count)
{
    if (! audius->ready() || crateRunning.exchange (true))
        return;
    const auto paths = services.paths();
    addJob ([this, request, count, paths] {
        setActivity ("AI DJ: finding songs on Audius that fit your request...");
        std::vector<std::string> genres;
        for (const auto& g : request.genres)
            if (auto mapped = control::AudiusProvider::closestGenre (g); ! mapped.empty()
                && std::find (genres.begin(), genres.end(), mapped) == genres.end())
                genres.push_back (mapped);
        if (genres.empty())
            genres = { "Electronic", "House" };
        if (genres.size() > 3)
            genres.resize (3);

        std::vector<control::OnlineTrack> found;
        std::set<std::string> seen;
        std::string error;
        for (const auto& g : genres)
        {
            for (auto& t : audius->popular (g, 60, error))
                if (seen.insert (t.id).second)
                    found.push_back (std::move (t));
            if (! request.moods.empty())
                for (auto& t : audius->search (request.moods.front() + " " + g, 30, error))
                    if (seen.insert (t.id).second)
                        found.push_back (std::move (t));
        }

        auto lower = [] (std::string s) { for (auto& c : s) c = static_cast<char> (std::tolower (static_cast<unsigned char> (c))); return s; };
        auto excluded = [&] (const control::OnlineTrack& t)
        {
            const auto genre = lower (t.genre), artist = lower (t.artist);
            for (const auto& g : request.excludedGenres)
                if (! g.empty() && genre.find (lower (g)) != std::string::npos)
                    return true;
            for (const auto& a : request.excludedArtists)
                if (! a.empty() && artist == lower (a))
                    return true;
            return false;
        };

        int added = 0;
        try
        {
            data::LibraryDatabase db (control::toStdPath (paths.databaseFile()));
            std::vector<control::OnlineTrack> picks;
            for (const auto& t : found)
                if (t.streamable && t.durationSeconds >= 90.0 && t.durationSeconds <= 900.0 && ! excluded (t)
                    && db.trackForOnline (t.provider, t.id) == 0)
                    picks.push_back (t);
            // Popular first, with some variety.
            std::stable_sort (picks.begin(), picks.end(), [] (const auto& a, const auto& b) { return a.plays > b.plays; });
            if (picks.size() > static_cast<std::size_t> (count) * 3)
                picks.resize (static_cast<std::size_t> (count) * 3);
            std::shuffle (picks.begin(), picks.end(), std::mt19937 { std::random_device {}() });

            control::LibraryScanner scanner (paths);
            for (const auto& t : picks)
            {
                if (added >= count || ! alive->load())
                    break;
                setActivity ("AI DJ: streaming \"" + utf8 (t.title) + "\" from Audius (" + juce::String (added + 1) + " of "
                             + juce::String (count) + ")");
                auto r = control::addOnlineTrack (db, scanner, *streamCache, t, [this] (std::int64_t, std::int64_t) { return alive->load(); });
                if (r.trackId != 0 && ! r.alreadyInLibrary)
                {
                    ++added;
                    onMessageThread ([this, id = r.trackId] {
                        if (onTrackAdded)
                            onTrackAdded (id);
                    });
                }
            }
        }
        catch (const std::exception&)
        {
        }
        crateRunning.store (false);
        setActivity (added > 0 ? "AI DJ: added " + juce::String (added) + " songs from Audius; they join the mix once analysed"
                               : juce::String());
        onMessageThread ([this] { trimCache(); });
    });
}

//==============================================================================
juce::String OnlineServices::spotifyClientId() const
{
    return utf8 (services.db().setting ("spotify.clientId", ""));
}

void OnlineServices::setSpotifyClientId (const juce::String& id)
{
    const auto clean = id.trim().retainCharacters ("0123456789abcdefABCDEF");
    services.db().setSetting ("spotify.clientId", clean.toStdString());
    std::lock_guard<std::mutex> g (spotifyLock);
    if (spotify.getClientId() != clean.toStdString())
    {
        spotify.setClientId (clean.toStdString());
        spotify.setTokens ({});
        control::CredentialStore::remove (kSpotifyVault, "refresh_token");
    }
    sendChangeMessage();
}

bool OnlineServices::spotifyConnected() const
{
    auto& self = const_cast<OnlineServices&> (*this);
    std::lock_guard<std::mutex> g (self.spotifyLock);
    return spotify.signedIn();
}

void OnlineServices::connectSpotify (std::function<void (juce::String)> done)
{
    if (spotifyClientId().isEmpty())
    {
        done ("Enter your Spotify Client ID in Settings > Music sources first");
        return;
    }
    cancelSignIn.store (false);
    const auto pkce = control::makePkce();
    const auto url = control::spotifyAuthorizeUrl (spotifyClientId().toStdString(), pkce);
    addJob ([this, pkce, url, done] {
        setActivity ("Waiting for you to sign in to Spotify in your browser...");
        onMessageThread ([url] { juce::URL::createWithoutParsing (utf8 (url)).launchInDefaultBrowser(); });
        const auto cb = control::waitForOAuthCallback (control::kSpotifyRedirectPort, 180000, &cancelSignIn);
        std::string error = cb.error;
        if (error.empty() && cb.state != pkce.state)
            error = "the sign-in answer did not match (please try again)";
        if (error.empty())
        {
            std::lock_guard<std::mutex> g (spotifyLock);
            error = spotify.exchangeCode (cb.code, pkce.verifier);
            if (error.empty())
                if (auto e = control::CredentialStore::store (kSpotifyVault, "refresh_token", spotify.getTokens().refresh); ! e.empty())
                    error = e;
        }
        setActivity ({});
        onMessageThread ([this, error, done] {
            sendChangeMessage();
            done (utf8 (error));
        });
    });
}

void OnlineServices::disconnectSpotify()
{
    {
        std::lock_guard<std::mutex> g (spotifyLock);
        spotify.setTokens ({});
    }
    control::CredentialStore::remove (kSpotifyVault, "refresh_token");
    sendChangeMessage();
}

void OnlineServices::spotifyPlaylists (std::function<void (std::vector<control::SpotifyPlaylist>, juce::String)> done)
{
    addJob ([this, done] {
        setActivity ("Reading your Spotify playlists...");
        std::string error;
        std::vector<control::SpotifyPlaylist> lists;
        {
            std::lock_guard<std::mutex> g (spotifyLock);
            lists = spotify.playlists (error);
            const auto me = spotify.currentUserId (error);
            // Spotify only shares the songs of playlists you own or collaborate on.
            for (auto& p : lists)
                if (! me.empty() && p.ownerId != me)
                    p.ownerName = "followed: Spotify does not share its songs";
            if (! spotify.signedIn())
                error = error.empty() ? "Connect Spotify again" : error;
        }
        setActivity ({});
        onMessageThread ([lists = std::move (lists), error, done] { done (lists, utf8 (error)); });
    });
}

void OnlineServices::importSpotify (const juce::String& playlistId, const juce::String& name,
                                    std::function<void (control::ImportSummary, juce::String)> done)
{
    if (importing.exchange (true))
    {
        done ({}, "An import is already running");
        return;
    }
    cancelImporting.store (false);
    const auto paths = services.paths();
    const auto id = playlistId.toStdString(), title = name.toStdString();
    addJob ([this, id, title, paths, done] {
        setActivity ("Reading the songs from Spotify...");
        std::string error;
        std::vector<control::SpotifyTrack> songs;
        {
            std::lock_guard<std::mutex> g (spotifyLock);
            songs = id == "liked" ? spotify.likedSongs (2000, error) : spotify.playlistTracks (id, 2000, error);
            if (auto refresh = spotify.getTokens().refresh; ! refresh.empty())
                control::CredentialStore::store (kSpotifyVault, "refresh_token", refresh);
        }
        control::ImportSummary summary;
        if (error.empty() && songs.empty())
            error = "Spotify returned no songs for this list (for playlists you only follow, Spotify does not share the songs)";
        if (error.empty())
        {
            try
            {
                data::LibraryDatabase db (control::toStdPath (paths.databaseFile()));
                control::LibraryScanner scanner (paths);
                summary = control::importSongs (db, scanner, *streamCache, "Spotify: " + title, songs,
                                                [this] (const control::ImportProgress& p) {
                                                    setActivity ("Importing from Spotify: " + juce::String (p.done) + " of "
                                                                 + juce::String (p.total) + "  " + utf8 (p.current));
                                                    return ! cancelImporting.load() && alive->load();
                                                });
            }
            catch (const std::exception& e)
            {
                error = e.what();
            }
        }
        importing.store (false);
        setActivity ({});
        onMessageThread ([this, summary, error, done] {
            for (const auto t : summary.newTrackIds)
                if (onTrackAdded)
                    onTrackAdded (t);
            trimCache();
            done (summary, utf8 (error));
        });
    });
}

//==============================================================================
double OnlineServices::cacheLimitGb() const
{
    return juce::jlimit (1.0, 500.0, juce::String (services.db().setting ("online.cacheGb", "10")).getDoubleValue());
}

void OnlineServices::setCacheLimitGb (double gb)
{
    services.db().setSetting ("online.cacheGb", juce::String (gb).toStdString());
    trimCache();
    sendChangeMessage();
}

void OnlineServices::trimCache()
{
    std::set<std::string> keep;
    for (int d = 0; d < AppServices::kNumDecks; ++d)
        if (const auto id = services.deck (d).trackId(); id != 0)
            if (auto rec = services.db().track (id))
                keep.insert (juce::File (utf8 (rec->filePath)).getFullPathName().toStdString());
    const auto limit = static_cast<std::int64_t> (cacheLimitGb() * 1024.0 * 1024.0 * 1024.0);
    addJob ([this, keep, limit] { streamCache->trim (limit, keep); });
}

void OnlineServices::clearCache()
{
    std::set<std::string> keep;
    for (int d = 0; d < AppServices::kNumDecks; ++d)
        if (const auto id = services.deck (d).trackId(); id != 0)
            if (auto rec = services.db().track (id))
                keep.insert (juce::File (utf8 (rec->filePath)).getFullPathName().toStdString());
    streamCache->trim (0, keep);
    sendChangeMessage();
}

} // namespace aidj::app
