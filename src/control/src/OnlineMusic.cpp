#include "aidj/control/OnlineMusic.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace aidj::control
{

namespace
{
constexpr std::int64_t kMaxAudioBytes = 400LL * 1024 * 1024;   // a 3-hour WAV would still fit

std::string str (const juce::var& v)
{
    return v.isVoid() || v.isUndefined() ? std::string() : v.toString().toStdString();
}

double num (const juce::var& v)
{
    if (v.isInt() || v.isInt64() || v.isDouble())
        return static_cast<double> (v);
    if (v.isString())
        return v.toString().getDoubleValue();
    return 0.0;
}

std::string lowerAscii (std::string s)
{
    for (auto& c : s)
        c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
    return s;
}

/** Renames a downloaded file to the extension its content shows. */
juce::File settleExtension (const juce::File& downloaded, const juce::File& destWithoutExtension, std::string& error)
{
    const auto ext = sniffAudioExtension (downloaded);
    if (ext.empty())
    {
        downloaded.deleteFile();
        error = "the service did not send audio this app can play";
        return {};
    }
    const auto final = destWithoutExtension.withFileExtension (ext.c_str());
    final.deleteFile();
    if (! downloaded.moveFileTo (final))
    {
        error = "could not write to the stream cache";
        return {};
    }
    return final;
}

double nowMs() { return static_cast<double> (juce::Time::currentTimeMillis()); }

HttpRequest getRequest (std::string url)
{
    HttpRequest r;
    r.url = std::move (url);
    return r;
}
} // namespace

bool isSafeRemoteId (const std::string& id)
{
    if (id.empty() || id.size() > 64)
        return false;
    return std::all_of (id.begin(), id.end(), [] (char c) { return std::isalnum (static_cast<unsigned char> (c)) || c == '-' || c == '_'; });
}

//==============================================================================
AudiusProvider::AudiusProvider (HttpClient& h, std::string appName) : http (h), app (std::move (appName)) {}

const std::vector<std::string>& AudiusProvider::genres()
{
    static const std::vector<std::string> list {
        "Electronic", "House", "Deep House", "Tech House", "Progressive House", "Future House", "Tropical House", "Techno",
        "Trance", "Drum & Bass", "Dubstep", "Trap", "Disco", "Electro", "Downtempo", "Hardstyle", "Future Bass", "Moombahton",
        "Jersey Club", "Jungle", "Glitch Hop", "Lo-Fi", "Hip-Hop/Rap", "R&B/Soul", "Pop", "Hyperpop", "Rock", "Alternative",
        "Metal", "Punk", "Funk", "Jazz", "Blues", "Reggae", "Dancehall", "Latin", "World", "Ambient", "Experimental",
        "Classical", "Soundtrack", "Acoustic", "Folk", "Country" };
    return list;
}

std::string AudiusProvider::closestGenre (const std::string& text)
{
    const auto t = lowerAscii (text);
    if (t.empty())
        return {};
    // Exact names first, longest first so "deep house" wins over "house".
    auto sorted = genres();
    std::sort (sorted.begin(), sorted.end(), [] (const auto& a, const auto& b) { return a.size() > b.size(); });
    for (const auto& g : sorted)
        if (t.find (lowerAscii (g)) != std::string::npos)
            return g;
    static const std::vector<std::pair<std::string, std::string>> aliases {
        { "dnb", "Drum & Bass" }, { "d&b", "Drum & Bass" }, { "drum and bass", "Drum & Bass" }, { "hip hop", "Hip-Hop/Rap" },
        { "hip-hop", "Hip-Hop/Rap" }, { "rap", "Hip-Hop/Rap" }, { "rnb", "R&B/Soul" }, { "r&b", "R&B/Soul" }, { "soul", "R&B/Soul" },
        { "lofi", "Lo-Fi" }, { "lo fi", "Lo-Fi" }, { "edm", "Electronic" }, { "dance", "Electronic" }, { "club", "House" },
        { "afro", "World" }, { "bollywood", "World" }, { "bhangra", "World" }, { "reggaeton", "Latin" }, { "salsa", "Latin" },
        { "chill", "Downtempo" }, { "commercial", "Pop" }, { "garage", "Electronic" }, { "breaks", "Electronic" } };
    for (const auto& [alias, g] : aliases)
        if (t.find (alias) != std::string::npos)
            return g;
    return {};
}

std::vector<OnlineTrack> AudiusProvider::parseTracks (const std::string& json, std::string& error)
{
    std::vector<OnlineTrack> out;
    const auto root = juce::JSON::parse (juce::String::fromUTF8 (json.c_str()));
    const auto* data = root.getProperty ("data", {}).getArray();
    if (data == nullptr)
    {
        error = "Audius sent an answer this app does not understand";
        return out;
    }
    for (const auto& v : *data)
    {
        OnlineTrack t;
        t.provider = "audius";
        t.id = str (v.getProperty ("id", {}));
        if (! isSafeRemoteId (t.id))
            continue;
        t.title = str (v.getProperty ("title", {}));
        const auto user = v.getProperty ("user", {});
        t.artist = str (user.getProperty ("name", {}));
        if (t.artist.empty())
            t.artist = str (user.getProperty ("handle", {}));
        t.genre = str (v.getProperty ("genre", {}));
        t.mood = str (v.getProperty ("mood", {}));
        t.key = str (v.getProperty ("musical_key", {}));   // "B flat major" -> "Bb major"
        for (const auto& [from, to] : { std::pair<std::string, std::string> { " flat", "b" }, { " sharp", "#" } })
            if (const auto at = t.key.find (from); at != std::string::npos)
                t.key.replace (at, from.size(), to);
        t.isrc = str (v.getProperty ("isrc", {}));
        t.durationSeconds = num (v.getProperty ("duration", {}));
        t.bpm = num (v.getProperty ("bpm", {}));
        t.plays = static_cast<long long> (num (v.getProperty ("play_count", {})));
        t.artworkUrl = str (v.getProperty ("artwork", {}).getProperty ("480x480", {}));
        if (const auto link = str (v.getProperty ("permalink", {})); ! link.empty() && link.front() == '/')
            t.permalink = "https://audius.co" + link;
        const auto streamable = v.getProperty ("is_streamable", true);
        if (! static_cast<bool> (streamable))
            t.unavailableReason = "the artist has not made it streamable";
        else if (static_cast<bool> (v.getProperty ("is_stream_gated", false)))
            t.unavailableReason = "the artist only lets fans who unlock it on Audius stream it";
        else if (static_cast<bool> (v.getProperty ("is_delete", false)) || ! static_cast<bool> (v.getProperty ("is_available", true)))
            t.unavailableReason = "it is no longer available";
        t.streamable = t.unavailableReason.empty();
        out.push_back (std::move (t));
    }
    return out;
}

std::vector<OnlineTrack> AudiusProvider::search (const std::string& query, int limit, std::string& error)
{
    const auto r = http.send (getRequest ("https://api.audius.co/v1/tracks/search?query=" + urlEncode (query) + "&limit="
                                             + std::to_string (std::clamp (limit, 1, 100)) + "&app_name=" + urlEncode (app)));
    if (! r.ok())
    {
        error = r.error.empty() ? "Audius answered " + std::to_string (r.status) : "Audius could not be reached (" + r.error + ")";
        return {};
    }
    return parseTracks (r.body, error);
}

std::vector<OnlineTrack> AudiusProvider::popular (const std::string& genre, int limit, std::string& error)
{
    std::string url = "https://api.audius.co/v1/tracks/trending?time=month&app_name=" + urlEncode (app);
    if (! genre.empty())
        url += "&genre=" + urlEncode (genre);
    const auto r = http.send (getRequest (url));
    if (! r.ok())
    {
        error = r.error.empty() ? "Audius answered " + std::to_string (r.status) : "Audius could not be reached (" + r.error + ")";
        return {};
    }
    auto tracks = parseTracks (r.body, error);
    if (static_cast<int> (tracks.size()) > limit)
        tracks.resize (static_cast<std::size_t> (std::max (0, limit)));
    return tracks;
}

juce::File AudiusProvider::fetchAudio (const std::string& trackId, const juce::File& dest, const DownloadProgress& progress,
                                       std::string& error)
{
    if (! isSafeRemoteId (trackId))
    {
        error = "invalid Audius track id";
        return {};
    }
    HttpRequest req;
    req.url = "https://api.audius.co/v1/tracks/" + trackId + "/stream?app_name=" + urlEncode (app);
    req.timeoutMs = 30000;
    const auto temp = dest.withFileExtension ("download");
    if (auto e = http.download (req, temp, progress, kMaxAudioBytes); ! e.empty())
    {
        error = "Audius stream failed: " + e;
        return {};
    }
    return settleExtension (temp, dest, error);
}

//==============================================================================
SoundCloudProvider::SoundCloudProvider (HttpClient& h) : http (h) {}

bool SoundCloudProvider::ready() const
{
    std::lock_guard<std::mutex> g (lock);
    return creds.complete();
}

void SoundCloudProvider::setCredentials (SoundCloudCredentials c)
{
    std::lock_guard<std::mutex> g (lock);
    if (c.clientId != creds.clientId || c.clientSecret != creds.clientSecret)
    {
        token.clear();
        refreshToken.clear();
        tokenExpiry = 0.0;
    }
    creds = std::move (c);
}

std::string SoundCloudProvider::verify()
{
    std::string error;
    {
        std::lock_guard<std::mutex> g (lock);
        token.clear();
        tokenExpiry = 0.0;
    }
    (void) accessToken (error);
    return error;
}

std::string SoundCloudProvider::accessToken (std::string& error)
{
    std::lock_guard<std::mutex> g (lock);
    if (! creds.complete())
    {
        error = "SoundCloud needs your client ID and client secret (Settings > Music sources)";
        return {};
    }
    if (! token.empty() && nowMs() < tokenExpiry - 60000.0)
        return token;

    auto request = [&] (const std::vector<std::pair<std::string, std::string>>& fields)
    {
        HttpRequest req;
        req.method = "POST";
        req.url = "https://secure.soundcloud.com/oauth/token";
        req.headers = { { "Authorization", "Basic " + base64 (creds.clientId + ":" + creds.clientSecret) },
                        { "Content-Type", "application/x-www-form-urlencoded" },
                        { "Accept", "application/json; charset=utf-8" } };
        req.body = formEncode (fields);
        return http.send (req);
    };

    HttpResponse r;
    if (! refreshToken.empty())
        r = request ({ { "grant_type", "refresh_token" }, { "refresh_token", refreshToken },
                       { "client_id", creds.clientId }, { "client_secret", creds.clientSecret } });
    if (! r.ok())
        r = request ({ { "grant_type", "client_credentials" } });
    if (! r.ok())
    {
        token.clear();
        refreshToken.clear();
        if (! r.error.empty())
            error = "SoundCloud could not be reached (" + r.error + ")";
        else if (r.status == 401 || r.status == 400)
            error = "SoundCloud did not accept the client ID and secret";
        else if (r.status == 429)
            error = "SoundCloud says too many sign-ins: wait an hour and try again";
        else
            error = "SoundCloud answered " + std::to_string (r.status);
        return {};
    }
    const auto json = juce::JSON::parse (juce::String::fromUTF8 (r.body.c_str()));
    token = str (json.getProperty ("access_token", {}));
    refreshToken = str (json.getProperty ("refresh_token", {}));
    const auto expiresIn = num (json.getProperty ("expires_in", 3600));
    tokenExpiry = nowMs() + 1000.0 * (expiresIn > 0 ? expiresIn : 3600.0);
    if (token.empty())
        error = "SoundCloud sent no access token";
    return token;
}

HttpResponse SoundCloudProvider::apiGet (const std::string& url, std::string& error)
{
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        const auto t = accessToken (error);
        if (t.empty())
            return {};
        HttpRequest req;
        req.url = url;
        req.headers = { { "Authorization", "OAuth " + t }, { "Accept", "application/json; charset=utf-8" } };
        auto r = http.send (req);
        if (r.status == 401 && attempt == 0)
        {
            std::lock_guard<std::mutex> g (lock);
            token.clear();
            continue;
        }
        if (! r.ok())
            error = r.error.empty() ? "SoundCloud answered " + std::to_string (r.status) : "SoundCloud could not be reached (" + r.error + ")";
        return r;
    }
    return {};
}

std::vector<OnlineTrack> SoundCloudProvider::parseTracks (const std::string& json, std::string& error)
{
    std::vector<OnlineTrack> out;
    const auto root = juce::JSON::parse (juce::String::fromUTF8 (json.c_str()));
    const juce::Array<juce::var>* list = root.isArray() ? root.getArray() : root.getProperty ("collection", {}).getArray();
    if (list == nullptr)
    {
        error = "SoundCloud sent an answer this app does not understand";
        return out;
    }
    for (const auto& v : *list)
    {
        OnlineTrack t;
        t.provider = "soundcloud";
        auto id = str (v.getProperty ("urn", {}));
        if (const auto colon = id.rfind (':'); colon != std::string::npos)
            id = id.substr (colon + 1);
        if (id.empty())
        {
            const auto n = v.getProperty ("id", {});
            id = n.isDouble() ? std::to_string (static_cast<long long> (static_cast<double> (n))) : str (n);
        }
        t.id = id;
        if (! isSafeRemoteId (t.id))
            continue;
        t.title = str (v.getProperty ("title", {}));
        t.artist = str (v.getProperty ("metadata_artist", {}));
        if (t.artist.empty())
            t.artist = str (v.getProperty ("user", {}).getProperty ("username", {}));
        t.genre = str (v.getProperty ("genre", {}));
        t.key = str (v.getProperty ("key_signature", {}));
        t.isrc = str (v.getProperty ("isrc", {}));
        t.durationSeconds = num (v.getProperty ("duration", {})) / 1000.0;
        t.bpm = num (v.getProperty ("bpm", {}));
        t.plays = static_cast<long long> (num (v.getProperty ("playback_count", {})));
        t.artworkUrl = str (v.getProperty ("artwork_url", {}));
        t.permalink = str (v.getProperty ("permalink_url", {}));
        const auto access = str (v.getProperty ("access", "playable"));
        if (access == "preview")
            t.unavailableReason = "SoundCloud only allows a short preview of it";
        else if (access == "blocked")
            t.unavailableReason = "SoundCloud blocks it in your country";
        else if (v.hasProperty ("streamable") && ! static_cast<bool> (v.getProperty ("streamable", true)))
            t.unavailableReason = "the artist has not made it streamable";
        t.streamable = t.unavailableReason.empty();
        out.push_back (std::move (t));
    }
    return out;
}

std::vector<OnlineTrack> SoundCloudProvider::search (const std::string& query, int limit, std::string& error)
{
    const auto r = apiGet ("https://api.soundcloud.com/tracks?q=" + urlEncode (query) + "&access=playable&limit="
                               + std::to_string (std::clamp (limit, 1, 200)) + "&linked_partitioning=true",
                           error);
    if (! r.ok())
        return {};
    return parseTracks (r.body, error);
}

std::pair<std::string, bool> SoundCloudProvider::chooseStream (const std::string& json)
{
    const auto root = juce::JSON::parse (juce::String::fromUTF8 (json.c_str()));
    for (const auto* key : { "http_mp3_128_url" })
        if (auto u = str (root.getProperty (key, {})); ! u.empty())
            return { u, false };
    for (const auto* key : { "hls_aac_160_url", "hls_aac_96_url", "hls_mp3_128_url" })
        if (auto u = str (root.getProperty (key, {})); ! u.empty())
            return { u, true };
    return {};
}

juce::File SoundCloudProvider::fetchAudio (const std::string& trackId, const juce::File& dest, const DownloadProgress& progress,
                                           std::string& error)
{
    if (! isSafeRemoteId (trackId))
    {
        error = "invalid SoundCloud track id";
        return {};
    }
    const auto streams = apiGet ("https://api.soundcloud.com/tracks/soundcloud:tracks:" + trackId + "/streams", error);
    if (! streams.ok())
    {
        if (streams.status == 404 || streams.status == 403)
            error = "SoundCloud does not allow this track to be streamed";
        return {};
    }
    const auto [url, hls] = chooseStream (streams.body);
    if (url.empty())
    {
        error = "SoundCloud offered no full-length stream for this track";
        return {};
    }
    const auto t = accessToken (error);
    if (t.empty())
        return {};
    const std::vector<std::pair<std::string, std::string>> auth { { "Authorization", "OAuth " + t } };
    if (hls)
        return downloadHls (http, url, dest, auth, "api.soundcloud.com", progress, error);

    HttpRequest req;
    req.url = url;
    req.timeoutMs = 30000;
    if (urlHost (url) == "api.soundcloud.com")
        req.headers = auth;
    const auto temp = dest.withFileExtension ("download");
    if (auto e = http.download (req, temp, progress, kMaxAudioBytes); ! e.empty())
    {
        error = "SoundCloud stream failed: " + e;
        return {};
    }
    return settleExtension (temp, dest, error);
}

//==============================================================================
std::string resolveUrl (const std::string& base, const std::string& ref)
{
    if (ref.rfind ("https://", 0) == 0 || ref.rfind ("http://", 0) == 0)
        return ref;
    const auto schemeEnd = base.find ("://");
    if (schemeEnd == std::string::npos)
        return ref;
    const auto hostEnd = base.find ('/', schemeEnd + 3);
    const auto origin = base.substr (0, hostEnd);
    if (! ref.empty() && ref.front() == '/')
        return origin + ref;
    auto path = base.substr (0, base.find_first_of ("?#", schemeEnd + 3));
    const auto slash = path.rfind ('/');
    if (slash == std::string::npos || slash < schemeEnd + 3)
        return origin + "/" + ref;
    return path.substr (0, slash + 1) + ref;
}

HlsPlaylist parseHlsPlaylist (const std::string& text, const std::string& baseUrl)
{
    HlsPlaylist p;
    bool nextIsVariant = false;
    std::size_t start = 0;
    while (start < text.size())
    {
        auto end = text.find ('\n', start);
        if (end == std::string::npos)
            end = text.size();
        auto line = text.substr (start, end - start);
        start = end + 1;
        while (! line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back();
        if (line.empty())
            continue;
        if (line.rfind ("#EXT-X-STREAM-INF", 0) == 0)
        {
            p.isMaster = true;
            nextIsVariant = true;
        }
        else if (line.rfind ("#EXT-X-MAP:", 0) == 0)
        {
            const auto uri = line.find ("URI=\"");
            if (uri != std::string::npos)
            {
                const auto close = line.find ('"', uri + 5);
                p.initSegment = resolveUrl (baseUrl, line.substr (uri + 5, close - uri - 5));
            }
        }
        else if (line.rfind ("#EXT-X-KEY:", 0) == 0)
        {
            if (line.find ("METHOD=NONE") == std::string::npos)
                p.encrypted = true;
        }
        else if (line.front() != '#')
        {
            if (nextIsVariant)
                p.variants.push_back (resolveUrl (baseUrl, line));
            else
                p.segments.push_back (resolveUrl (baseUrl, line));
            nextIsVariant = false;
        }
    }
    return p;
}

std::string transportStreamToAdts (const std::string& ts)
{
    constexpr std::size_t kPacket = 188;
    std::string out;
    int audioPid = -1;
    bool inPes = false;
    for (std::size_t off = 0; off + kPacket <= ts.size(); off += kPacket)
    {
        const auto* p = reinterpret_cast<const unsigned char*> (ts.data() + off);
        if (p[0] != 0x47)
        {
            // Lost sync: look for the next sync byte.
            const auto next = ts.find ('\x47', off + 1);
            if (next == std::string::npos)
                break;
            off = next - kPacket;
            continue;
        }
        const bool unitStart = (p[1] & 0x40) != 0;
        const int pid = ((p[1] & 0x1F) << 8) | p[2];
        const int adaptation = (p[3] >> 4) & 3;
        std::size_t pos = 4;
        if (adaptation == 2)
            continue;   // no payload
        if (adaptation == 3)
            pos += 1u + p[4];
        if (pos >= kPacket)
            continue;
        if (unitStart && pos + 9 <= kPacket && p[pos] == 0 && p[pos + 1] == 0 && p[pos + 2] == 1)
        {
            const int streamId = p[pos + 3];
            const bool isAudio = streamId >= 0xC0 && streamId <= 0xDF;
            if (audioPid < 0 && isAudio)
                audioPid = pid;
            if (pid != audioPid)
                continue;
            inPes = isAudio;
            pos += 9u + p[pos + 8];
            if (pos > kPacket)
                continue;
        }
        else if (pid != audioPid || ! inPes)
            continue;
        out.append (reinterpret_cast<const char*> (p + pos), kPacket - pos);
    }
    return out;
}

juce::File downloadHls (HttpClient& http, const std::string& playlistUrl, const juce::File& dest,
                        const std::vector<std::pair<std::string, std::string>>& authHeaders, const std::string& authHost,
                        const DownloadProgress& progress, std::string& error)
{
    // Fetch with redirects followed by hand so relative segment paths resolve against the real location.
    auto fetch = [&] (std::string url, std::string& finalUrl) -> HttpResponse
    {
        for (int hop = 0; hop < 6; ++hop)
        {
            HttpRequest req;
            req.url = url;
            req.followRedirects = false;
            req.timeoutMs = 20000;
            if (urlHost (url) == authHost)
                req.headers = authHeaders;
            auto r = http.send (req);
            if (r.error.empty() && r.status >= 300 && r.status < 400 && ! r.header ("location").empty())
            {
                url = resolveUrl (url, r.header ("location"));
                continue;
            }
            finalUrl = url;
            return r;
        }
        return HttpResponse { 0, {}, {}, "too many redirects" };
    };

    std::string where;
    auto r = fetch (playlistUrl, where);
    if (! r.ok())
    {
        error = "the stream playlist could not be loaded (" + (r.error.empty() ? "HTTP " + std::to_string (r.status) : r.error) + ")";
        return {};
    }
    auto playlist = parseHlsPlaylist (r.body, where);
    if (playlist.isMaster && ! playlist.variants.empty())
    {
        r = fetch (playlist.variants.front(), where);
        if (! r.ok())
        {
            error = "the stream playlist could not be loaded";
            return {};
        }
        playlist = parseHlsPlaylist (r.body, where);
    }
    if (playlist.encrypted)
    {
        error = "this stream is encrypted, so it cannot be used for mixing";
        return {};
    }
    if (playlist.segments.empty())
    {
        error = "the stream playlist has no audio";
        return {};
    }
    if (playlist.segments.size() > 4000)
    {
        error = "the stream is too long";
        return {};
    }

    std::string data;
    auto get = [&] (const std::string& url) -> bool
    {
        std::string ignored;
        auto s = fetch (url, ignored);
        if (! s.ok())
        {
            error = "a part of the stream could not be loaded (" + (s.error.empty() ? "HTTP " + std::to_string (s.status) : s.error) + ")";
            return false;
        }
        data += s.body;
        if (static_cast<std::int64_t> (data.size()) > kMaxAudioBytes)
        {
            error = "the stream is too large";
            return false;
        }
        return true;
    };

    std::string kind;   // ".m4a", ".aac", ".mp3"
    if (! playlist.initSegment.empty())
    {
        kind = ".m4a";
        if (! get (playlist.initSegment))
            return {};
    }
    const auto total = static_cast<std::int64_t> (playlist.segments.size());
    for (std::int64_t i = 0; i < total; ++i)
    {
        const auto before = data.size();
        if (! get (playlist.segments[static_cast<std::size_t> (i)]))
            return {};
        if (kind.empty())
        {
            const auto first = static_cast<unsigned char> (data[before]);
            kind = first == 0x47 ? ".ts" : ".raw";
        }
        if (kind == ".ts")
        {
            auto adts = transportStreamToAdts (data.substr (before));
            data.resize (before);
            data += adts;
        }
        if (progress && ! progress (i + 1, total))
        {
            error = "cancelled";
            return {};
        }
    }

    const auto temp = dest.withFileExtension ("download");
    temp.getParentDirectory().createDirectory();
    if (! temp.replaceWithData (data.data(), data.size()))
    {
        error = "could not write to the stream cache";
        return {};
    }
    if (kind == ".m4a")
    {
        const auto final = dest.withFileExtension ("m4a");
        final.deleteFile();
        temp.moveFileTo (final);
        return final;
    }
    return settleExtension (temp, dest, error);
}

std::string sniffAudioExtension (const juce::File& file)
{
    juce::FileInputStream in (file);
    if (! in.openedOk())
        return {};
    unsigned char b[40] {};
    const auto n = in.read (b, sizeof (b));
    if (n < 12)
        return {};
    auto is = [&] (int at, const char* s) { return std::memcmp (b + at, s, std::strlen (s)) == 0; };
    if (is (0, "ID3"))
        return ".mp3";
    if (is (0, "fLaC"))
        return ".flac";
    if (is (0, "RIFF") && is (8, "WAVE"))
        return ".wav";
    if (is (0, "FORM") && (is (8, "AIFF") || is (8, "AIFC")))
        return ".aiff";
    if (is (0, "OggS"))
        return n >= 36 && is (28, "OpusHead") ? ".opus" : ".ogg";
    if (is (4, "ftyp"))
        return ".m4a";
    if (b[0] == 0xFF && (b[1] & 0xE0) == 0xE0)
        return (b[1] & 0x06) == 0 ? ".aac" : ".mp3";
    return {};
}

} // namespace aidj::control
