#pragma once
// Spotify playlist / Liked Songs import (metadata only).
//
// Spotify's audio is DRM-protected and its terms forbid using it in DJ software, so the app
// never plays or records Spotify. It only reads the user's song lists through the official Web
// API (Authorization Code with PKCE, user's own Client ID, loopback redirect), then finds a
// playable copy of each song in the user's library, on Audius or on SoundCloud. Songs with no
// playable copy are listed with links to stores that sell DRM-free downloads.

#include "aidj/control/Http.h"

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace aidj::control
{

constexpr int kSpotifyRedirectPort = 43821;
inline constexpr const char* kSpotifyRedirectUri = "http://127.0.0.1:43821/callback";
inline constexpr const char* kSpotifyScopes = "user-library-read playlist-read-private playlist-read-collaborative";

struct SpotifyTrack
{
    std::string id, title, album, isrc;
    std::vector<std::string> artists;
    double durationSeconds = 0.0;
    [[nodiscard]] std::string artistLine() const;
};

struct SpotifyPlaylist
{
    std::string id, name, ownerId, ownerName;
    int trackCount = 0;
};

struct SpotifyTokens
{
    std::string access, refresh;
    double expiresAtMs = 0.0;
};

struct PkceChallenge
{
    std::string verifier, challenge, state;
};

/** New random verifier (64 chars), its S256 challenge and a random state. */
[[nodiscard]] PkceChallenge makePkce();
[[nodiscard]] std::string spotifyAuthorizeUrl (const std::string& clientId, const PkceChallenge& pkce);

struct OAuthCallback
{
    std::string code, state, error;
};

/** Parses the browser's request line ("GET /callback?code=..&state=.. HTTP/1.1"). */
[[nodiscard]] OAuthCallback parseOAuthCallback (const std::string& requestLine);
/** Listens on 127.0.0.1:`port` for the sign-in redirect and answers the browser with a short
    page. Blocks up to `timeoutMs` (or until `cancel`). */
OAuthCallback waitForOAuthCallback (int port, int timeoutMs, const std::atomic<bool>* cancel = nullptr);

class SpotifyClient
{
public:
    explicit SpotifyClient (HttpClient& http);

    void setClientId (std::string id) { clientId = std::move (id); }
    [[nodiscard]] const std::string& getClientId() const noexcept { return clientId; }
    void setTokens (SpotifyTokens t) { tokens = std::move (t); }
    [[nodiscard]] const SpotifyTokens& getTokens() const noexcept { return tokens; }
    [[nodiscard]] bool signedIn() const noexcept { return ! tokens.refresh.empty() || ! tokens.access.empty(); }

    /** Exchanges the sign-in code. Returns an error text, empty on success. */
    std::string exchangeCode (const std::string& code, const std::string& verifier);

    std::string currentUserId (std::string& error);
    std::vector<SpotifyPlaylist> playlists (std::string& error);
    std::vector<SpotifyTrack> likedSongs (int maxTracks, std::string& error);
    std::vector<SpotifyTrack> playlistTracks (const std::string& playlistId, int maxTracks, std::string& error);

    static std::vector<SpotifyTrack> parseTrackPage (const std::string& json, std::string& nextUrl);
    static std::vector<SpotifyPlaylist> parsePlaylistPage (const std::string& json, std::string& nextUrl);

private:
    bool ensureToken (std::string& error);
    HttpResponse get (const std::string& url, std::string& error);
    std::string tokenRequest (const std::vector<std::pair<std::string, std::string>>& fields);
    std::vector<SpotifyTrack> trackPages (std::string url, int maxTracks, std::string& error);

    HttpClient& http;
    std::string clientId;
    SpotifyTokens tokens;
};

//==============================================================================
// Matching songs from another service to playable tracks.

/** Lower case, accents of common Latin letters removed, "(feat. X)", "- Remastered 2011" and
    punctuation dropped. */
[[nodiscard]] std::string normaliseForMatch (const std::string& text);
/** 0..1 similarity of two titles or artist names (word overlap). */
[[nodiscard]] double textSimilarity (const std::string& a, const std::string& b);

struct MatchCandidate
{
    std::string title, artist, isrc;
    double durationSeconds = 0.0;
};

/** 0..1: how likely `candidate` is the same recording as `wanted`. Same ISRC = 1. */
[[nodiscard]] double matchScore (const SpotifyTrack& wanted, const MatchCandidate& candidate);
constexpr double kMatchThreshold = 0.74;

struct BuyLink
{
    std::string store, url;
};
/** Store searches for a DRM-free download of a song (opens in the browser). */
[[nodiscard]] std::vector<BuyLink> buyLinks (const std::string& title, const std::string& artist);

} // namespace aidj::control
