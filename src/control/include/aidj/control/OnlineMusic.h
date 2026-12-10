#pragma once
// Online music sources (spec Part 11; user request 2026-12-10: "access to songs without
// downloading files by hand").
//
//   Audius      open music platform with a public API: search, trending and full-length
//               streams for tracks the artist made streamable. No key needed.
//   SoundCloud  official API with the user's own app credentials (client ID + secret from
//               soundcloud.com/you/apps). Only tracks the API reports as "playable" are offered.
//
// A chosen track is streamed into the app's private stream cache (never a user folder), added
// to the library with its source, analysed like any other track and then played from the
// cache. Nothing here touches DRM-protected services.

#include "aidj/control/Http.h"

#include <juce_core/juce_core.h>

#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace aidj::control
{

struct OnlineTrack
{
    std::string provider;        // "audius", "soundcloud"
    std::string id;              // provider's track id (letters, digits)
    std::string title, artist, genre, mood, key, isrc;
    std::string artworkUrl, permalink;
    double durationSeconds = 0.0;
    double bpm = 0.0;            // as reported by the service (0 = unknown)
    long long plays = 0;
    bool streamable = true;
    std::string unavailableReason;   // why it cannot be streamed, if not streamable
};

class OnlineProvider
{
public:
    virtual ~OnlineProvider() = default;
    [[nodiscard]] virtual std::string id() const = 0;
    [[nodiscard]] virtual std::string name() const = 0;
    /** True when it can be used now (keys entered, enabled). */
    [[nodiscard]] virtual bool ready() const = 0;
    /** Searches by free text; sets `error` on failure. */
    virtual std::vector<OnlineTrack> search (const std::string& query, int limit, std::string& error) = 0;
    /** Popular tracks, optionally in one of the provider's genres. Default: a search for the genre. */
    virtual std::vector<OnlineTrack> popular (const std::string& genre, int limit, std::string& error)
    {
        return search (genre, limit, error);
    }
    /** Streams the full track into `destWithoutExtension` + the right extension. Returns the
        written file (or a non-existent one with `error` set). */
    virtual juce::File fetchAudio (const std::string& trackId, const juce::File& destWithoutExtension,
                                   const DownloadProgress& progress, std::string& error) = 0;
};

//==============================================================================
class AudiusProvider final : public OnlineProvider
{
public:
    explicit AudiusProvider (HttpClient& http, std::string appName = "AIDJWorkstation");
    std::string id() const override { return "audius"; }
    std::string name() const override { return "Audius"; }
    bool ready() const override { return enabled; }
    void setEnabled (bool e) noexcept { enabled = e; }

    std::vector<OnlineTrack> search (const std::string& query, int limit, std::string& error) override;
    std::vector<OnlineTrack> popular (const std::string& genre, int limit, std::string& error) override;
    juce::File fetchAudio (const std::string& trackId, const juce::File& destWithoutExtension,
                           const DownloadProgress& progress, std::string& error) override;

    /** Parses an Audius API "data" array response. */
    static std::vector<OnlineTrack> parseTracks (const std::string& json, std::string& error);
    /** Audius genre names, and the closest one for a free-text genre ("deep house" -> "Deep House"). */
    static const std::vector<std::string>& genres();
    static std::string closestGenre (const std::string& text);

private:
    HttpClient& http;
    std::string app;
    bool enabled = true;
};

//==============================================================================
struct SoundCloudCredentials
{
    std::string clientId, clientSecret;
    [[nodiscard]] bool complete() const noexcept { return ! clientId.empty() && ! clientSecret.empty(); }
};

class SoundCloudProvider final : public OnlineProvider
{
public:
    explicit SoundCloudProvider (HttpClient& http);
    std::string id() const override { return "soundcloud"; }
    std::string name() const override { return "SoundCloud"; }
    bool ready() const override;
    void setCredentials (SoundCloudCredentials c);
    /** Requests a token now: returns an error text, empty when the keys work. */
    std::string verify();

    std::vector<OnlineTrack> search (const std::string& query, int limit, std::string& error) override;
    juce::File fetchAudio (const std::string& trackId, const juce::File& destWithoutExtension,
                           const DownloadProgress& progress, std::string& error) override;

    static std::vector<OnlineTrack> parseTracks (const std::string& json, std::string& error);
    /** Chooses the best stream from a /streams response: progressive MP3 if offered, else HLS AAC
        (160 then 96 kbps), else HLS MP3. Returns {url, isHls}. */
    static std::pair<std::string, bool> chooseStream (const std::string& json);

private:
    std::string accessToken (std::string& error);
    HttpResponse apiGet (const std::string& url, std::string& error);

    HttpClient& http;
    mutable std::mutex lock;
    SoundCloudCredentials creds;
    std::string token, refreshToken;
    double tokenExpiry = 0.0;   // ms since epoch
};

//==============================================================================
// HLS (RFC 8216) helpers: SoundCloud serves its streams as HLS playlists.
struct HlsPlaylist
{
    bool isMaster = false;
    std::vector<std::string> variants;    // master playlist: media playlist URLs, in order
    std::string initSegment;              // EXT-X-MAP (fragmented MP4)
    std::vector<std::string> segments;
    bool encrypted = false;               // EXT-X-KEY other than NONE: not supported
};

[[nodiscard]] std::string resolveUrl (const std::string& base, const std::string& reference);
[[nodiscard]] HlsPlaylist parseHlsPlaylist (const std::string& text, const std::string& baseUrl);
/** Extracts the AAC (ADTS) audio elementary stream from MPEG transport stream data. Returns
    empty if there is none. */
[[nodiscard]] std::string transportStreamToAdts (const std::string& ts);
/** Downloads an HLS stream into one playable file (.m4a for fMP4, .aac for TS/ADTS, .mp3).
    `authHeader` is sent only to `authHost`. */
juce::File downloadHls (HttpClient& http, const std::string& playlistUrl, const juce::File& destWithoutExtension,
                        const std::vector<std::pair<std::string, std::string>>& authHeaders, const std::string& authHost,
                        const DownloadProgress& progress, std::string& error);

/** File extension (".mp3", ".m4a", ".flac", ".wav", ".ogg", ".aac") from the first bytes, "" if unknown. */
[[nodiscard]] std::string sniffAudioExtension (const juce::File& file);

/** Track ids are used in URLs and file names: letters, digits, '-' and '_' only, 1..64 chars. */
[[nodiscard]] bool isSafeRemoteId (const std::string& id);

} // namespace aidj::control
