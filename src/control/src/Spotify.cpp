#include "aidj/control/Spotify.h"

#include "aidj/core/Sha256.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cctype>
#include <random>
#include <set>
#include <sstream>

namespace aidj::control
{

namespace
{
std::string str (const juce::var& v)
{
    return v.isVoid() || v.isUndefined() ? std::string() : v.toString().toStdString();
}

std::string randomToken (std::size_t length)
{
    static const char* chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~";
    std::random_device rd;   // OS entropy (rand_s on MSVC, /dev/urandom elsewhere)
    std::uniform_int_distribution<int> pick (0, 65);
    std::string s;
    for (std::size_t i = 0; i < length; ++i)
        s.push_back (chars[pick (rd)]);
    return s;
}

double nowMs() { return static_cast<double> (juce::Time::currentTimeMillis()); }

std::vector<std::string> words (const std::string& normalised)
{
    std::vector<std::string> out;
    std::istringstream in (normalised);
    std::string w;
    while (in >> w)
        out.push_back (w);
    return out;
}

std::string lowerAscii (std::string s)
{
    for (auto& c : s)
        c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
    return s;
}
} // namespace

std::string SpotifyTrack::artistLine() const
{
    std::string s;
    for (const auto& a : artists)
        s += (s.empty() ? "" : ", ") + a;
    return s;
}

PkceChallenge makePkce()
{
    PkceChallenge p;
    p.verifier = randomToken (64);
    const auto digest = core::sha256 (p.verifier);
    p.challenge = core::base64Url (digest.data(), digest.size());
    p.state = randomToken (24);
    return p;
}

std::string spotifyAuthorizeUrl (const std::string& clientId, const PkceChallenge& pkce)
{
    return "https://accounts.spotify.com/authorize?"
         + formEncode ({ { "client_id", clientId }, { "response_type", "code" }, { "redirect_uri", kSpotifyRedirectUri },
                         { "code_challenge_method", "S256" }, { "code_challenge", pkce.challenge }, { "state", pkce.state },
                         { "scope", kSpotifyScopes } });
}

OAuthCallback parseOAuthCallback (const std::string& requestLine)
{
    OAuthCallback out;
    const auto first = requestLine.find (' ');
    const auto second = requestLine.find (' ', first + 1);
    if (first == std::string::npos)
    {
        out.error = "bad request";
        return out;
    }
    const auto target = requestLine.substr (first + 1, second == std::string::npos ? std::string::npos : second - first - 1);
    const auto q = target.find ('?');
    const auto path = target.substr (0, q);
    if (path != "/callback")
    {
        out.error = "not the sign-in address";
        return out;
    }
    const auto params = parseQuery (q == std::string::npos ? std::string() : target.substr (q + 1));
    if (auto it = params.find ("code"); it != params.end())
        out.code = it->second;
    if (auto it = params.find ("state"); it != params.end())
        out.state = it->second;
    if (auto it = params.find ("error"); it != params.end())
        out.error = it->second.empty() ? "sign-in refused" : it->second;
    else if (out.code.empty())
        out.error = "no sign-in code";
    return out;
}

OAuthCallback waitForOAuthCallback (int port, int timeoutMs, const std::atomic<bool>* cancel)
{
    OAuthCallback out;
    juce::StreamingSocket listener;
    if (! listener.createListener (port, "127.0.0.1"))
    {
        out.error = "port " + std::to_string (port) + " on this PC is in use by another program";
        return out;
    }
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
    while (juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        if (cancel != nullptr && cancel->load())
        {
            out.error = "cancelled";
            return out;
        }
        if (listener.waitUntilReady (true, 250) != 1)
            continue;
        std::unique_ptr<juce::StreamingSocket> client (listener.waitForNextConnection());
        if (client == nullptr)
            continue;
        std::string request;
        char buffer[2048];
        while (request.find ("\r\n\r\n") == std::string::npos && request.size() < 16384)
        {
            if (client->waitUntilReady (true, 2000) != 1)
                break;
            const auto n = client->read (buffer, sizeof (buffer), false);
            if (n <= 0)
                break;
            request.append (buffer, static_cast<std::size_t> (n));
        }
        const auto line = request.substr (0, request.find ("\r\n"));
        auto parsed = parseOAuthCallback (line);
        const bool isCallback = parsed.error != "not the sign-in address" && parsed.error != "bad request";
        const std::string body = ! isCallback ? "Not found"
                               : parsed.error.empty()
                                   ? "<html><body style=\"font-family:sans-serif;background:#111;color:#eee;padding:40px\">"
                                     "<h2>Spotify is connected</h2><p>You can close this tab and go back to AI DJ Workstation.</p>"
                                     "</body></html>"
                                   : "<html><body style=\"font-family:sans-serif;padding:40px\"><h2>Spotify sign-in did not "
                                     "finish</h2><p>Go back to AI DJ Workstation and try again.</p></body></html>";
        const std::string response = std::string (isCallback ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found")
                                   + "\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: "
                                   + std::to_string (body.size()) + "\r\n\r\n" + body;
        client->write (response.data(), static_cast<int> (response.size()));
        client->close();
        if (isCallback)
            return parsed;
    }
    out.error = "the sign-in timed out";
    return out;
}

//==============================================================================
SpotifyClient::SpotifyClient (HttpClient& h) : http (h) {}

std::string SpotifyClient::tokenRequest (const std::vector<std::pair<std::string, std::string>>& fields)
{
    HttpRequest req;
    req.method = "POST";
    req.url = "https://accounts.spotify.com/api/token";
    req.headers = { { "Content-Type", "application/x-www-form-urlencoded" } };
    req.body = formEncode (fields);
    const auto r = http.send (req);
    if (! r.ok())
    {
        if (! r.error.empty())
            return "Spotify could not be reached (" + r.error + ")";
        const auto json = juce::JSON::parse (juce::String::fromUTF8 (r.body.c_str()));
        const auto detail = str (json.getProperty ("error_description", {}));
        return "Spotify refused the sign-in" + (detail.empty() ? std::string() : " (" + detail + ")");
    }
    const auto json = juce::JSON::parse (juce::String::fromUTF8 (r.body.c_str()));
    tokens.access = str (json.getProperty ("access_token", {}));
    if (const auto refresh = str (json.getProperty ("refresh_token", {})); ! refresh.empty())
        tokens.refresh = refresh;
    const double expiresIn = json.getProperty ("expires_in", 3600);
    tokens.expiresAtMs = nowMs() + 1000.0 * (expiresIn > 0 ? expiresIn : 3600.0);
    return tokens.access.empty() ? "Spotify sent no access token" : std::string();
}

std::string SpotifyClient::exchangeCode (const std::string& code, const std::string& verifier)
{
    if (clientId.empty())
        return "Enter your Spotify Client ID first";
    return tokenRequest ({ { "grant_type", "authorization_code" }, { "code", code }, { "redirect_uri", kSpotifyRedirectUri },
                           { "client_id", clientId }, { "code_verifier", verifier } });
}

bool SpotifyClient::ensureToken (std::string& error)
{
    if (! tokens.access.empty() && nowMs() < tokens.expiresAtMs - 60000.0)
        return true;
    if (tokens.refresh.empty() || clientId.empty())
    {
        error = "Connect Spotify first";
        return false;
    }
    error = tokenRequest ({ { "grant_type", "refresh_token" }, { "refresh_token", tokens.refresh }, { "client_id", clientId } });
    if (! error.empty())
    {
        tokens = {};
        error += ". Connect Spotify again.";
        return false;
    }
    return true;
}

HttpResponse SpotifyClient::get (const std::string& url, std::string& error)
{
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        if (! ensureToken (error))
            return {};
        HttpRequest req;
        req.url = url;
        req.headers = { { "Authorization", "Bearer " + tokens.access } };
        auto r = http.send (req);
        if (r.status == 401 && attempt == 0)
        {
            tokens.access.clear();
            continue;
        }
        if (r.status == 429 && attempt < 2)
        {
            const auto wait = std::clamp (std::atoi (r.header ("retry-after").c_str()), 1, 10);
            juce::Thread::sleep (wait * 1000);
            continue;
        }
        if (! r.ok())
        {
            if (! r.error.empty())
                error = "Spotify could not be reached (" + r.error + ")";
            else if (r.status == 403)
                error = "Spotify refused access (403). In Development Mode only users added to your Spotify app can sign in.";
            else
                error = "Spotify answered " + std::to_string (r.status);
        }
        return r;
    }
    return {};
}

std::string SpotifyClient::currentUserId (std::string& error)
{
    const auto r = get ("https://api.spotify.com/v1/me", error);
    if (! r.ok())
        return {};
    return str (juce::JSON::parse (juce::String::fromUTF8 (r.body.c_str())).getProperty ("id", {}));
}

std::vector<SpotifyTrack> SpotifyClient::parseTrackPage (const std::string& json, std::string& nextUrl)
{
    std::vector<SpotifyTrack> out;
    const auto root = juce::JSON::parse (juce::String::fromUTF8 (json.c_str()));
    nextUrl = str (root.getProperty ("next", {}));
    const auto* items = root.getProperty ("items", {}).getArray();
    if (items == nullptr)
        return out;
    for (const auto& entry : *items)
    {
        // Saved tracks: { "track": {...} }; playlist items (2026 API): { "item": {...} }.
        auto t = entry.getProperty ("item", {});
        if (! t.isObject())
            t = entry.getProperty ("track", {});
        if (! t.isObject())
            continue;
        const auto type = str (t.getProperty ("type", "track"));
        if (type != "track")
            continue;   // podcast episodes
        SpotifyTrack s;
        s.id = str (t.getProperty ("id", {}));
        s.title = str (t.getProperty ("name", {}));
        s.album = str (t.getProperty ("album", {}).getProperty ("name", {}));
        s.isrc = str (t.getProperty ("external_ids", {}).getProperty ("isrc", {}));
        s.durationSeconds = static_cast<double> (t.getProperty ("duration_ms", 0)) / 1000.0;
        if (const auto* artists = t.getProperty ("artists", {}).getArray())
            for (const auto& a : *artists)
                if (auto name = str (a.getProperty ("name", {})); ! name.empty())
                    s.artists.push_back (name);
        if (! s.title.empty())
            out.push_back (std::move (s));
    }
    return out;
}

std::vector<SpotifyPlaylist> SpotifyClient::parsePlaylistPage (const std::string& json, std::string& nextUrl)
{
    std::vector<SpotifyPlaylist> out;
    const auto root = juce::JSON::parse (juce::String::fromUTF8 (json.c_str()));
    nextUrl = str (root.getProperty ("next", {}));
    const auto* items = root.getProperty ("items", {}).getArray();
    if (items == nullptr)
        return out;
    for (const auto& p : *items)
    {
        if (! p.isObject())
            continue;
        SpotifyPlaylist pl;
        pl.id = str (p.getProperty ("id", {}));
        pl.name = str (p.getProperty ("name", {}));
        pl.ownerId = str (p.getProperty ("owner", {}).getProperty ("id", {}));
        pl.ownerName = str (p.getProperty ("owner", {}).getProperty ("display_name", {}));
        auto counts = p.getProperty ("items", {});
        if (! counts.isObject())
            counts = p.getProperty ("tracks", {});
        pl.trackCount = static_cast<int> (counts.getProperty ("total", 0));
        if (! pl.id.empty())
            out.push_back (std::move (pl));
    }
    return out;
}

std::vector<SpotifyTrack> SpotifyClient::trackPages (std::string url, int maxTracks, std::string& error)
{
    std::vector<SpotifyTrack> out;
    for (int page = 0; ! url.empty() && page < 200 && static_cast<int> (out.size()) < maxTracks; ++page)
    {
        if (urlHost (url) != "api.spotify.com")
            break;
        const auto r = get (url, error);
        if (! r.ok())
            break;
        std::string next;
        auto tracks = parseTrackPage (r.body, next);
        out.insert (out.end(), tracks.begin(), tracks.end());
        url = next;
    }
    if (static_cast<int> (out.size()) > maxTracks)
        out.resize (static_cast<std::size_t> (maxTracks));
    return out;
}

std::vector<SpotifyPlaylist> SpotifyClient::playlists (std::string& error)
{
    std::vector<SpotifyPlaylist> out;
    std::string url = "https://api.spotify.com/v1/me/playlists?limit=50";
    for (int page = 0; ! url.empty() && page < 40; ++page)
    {
        if (urlHost (url) != "api.spotify.com")
            break;
        const auto r = get (url, error);
        if (! r.ok())
            break;
        std::string next;
        auto list = parsePlaylistPage (r.body, next);
        out.insert (out.end(), list.begin(), list.end());
        url = next;
    }
    return out;
}

std::vector<SpotifyTrack> SpotifyClient::likedSongs (int maxTracks, std::string& error)
{
    return trackPages ("https://api.spotify.com/v1/me/tracks?limit=50", maxTracks, error);
}

std::vector<SpotifyTrack> SpotifyClient::playlistTracks (const std::string& playlistId, int maxTracks, std::string& error)
{
    if (playlistId.empty() || ! std::all_of (playlistId.begin(), playlistId.end(), [] (char c) { return std::isalnum (static_cast<unsigned char> (c)) != 0; }))
    {
        error = "invalid playlist id";
        return {};
    }
    return trackPages ("https://api.spotify.com/v1/playlists/" + playlistId + "/items?limit=50&additional_types=track", maxTracks, error);
}

//==============================================================================
std::string normaliseForMatch (const std::string& input)
{
    // Fold common accented Latin letters (UTF-8, two bytes) to ASCII.
    static const std::vector<std::pair<std::string, char>> folds {
        { "\xC3\xA0", 'a' }, { "\xC3\xA1", 'a' }, { "\xC3\xA2", 'a' }, { "\xC3\xA3", 'a' }, { "\xC3\xA4", 'a' }, { "\xC3\xA5", 'a' },
        { "\xC3\xA7", 'c' }, { "\xC3\xA8", 'e' }, { "\xC3\xA9", 'e' }, { "\xC3\xAA", 'e' }, { "\xC3\xAB", 'e' }, { "\xC3\xAC", 'i' },
        { "\xC3\xAD", 'i' }, { "\xC3\xAE", 'i' }, { "\xC3\xAF", 'i' }, { "\xC3\xB1", 'n' }, { "\xC3\xB2", 'o' }, { "\xC3\xB3", 'o' },
        { "\xC3\xB4", 'o' }, { "\xC3\xB5", 'o' }, { "\xC3\xB6", 'o' }, { "\xC3\xB8", 'o' }, { "\xC3\xB9", 'u' }, { "\xC3\xBA", 'u' },
        { "\xC3\xBB", 'u' }, { "\xC3\xBC", 'u' }, { "\xC3\xBD", 'y' }, { "\xC3\x9F", 's' } };
    std::string s;
    for (std::size_t i = 0; i < input.size(); ++i)
    {
        bool folded = false;
        if (static_cast<unsigned char> (input[i]) == 0xC3 && i + 1 < input.size())
        {
            const auto lowered = std::string { input[i], static_cast<char> (static_cast<unsigned char> (input[i + 1]) | 0x20) };
            for (const auto& [from, to] : folds)
                if (lowered == from)
                {
                    s.push_back (to);
                    ++i;
                    folded = true;
                    break;
                }
        }
        if (! folded)
            s.push_back (static_cast<char> (std::tolower (static_cast<unsigned char> (input[i]))));
    }
    s = lowerAscii (s);

    // Drop bracketed credits and neutral version notes: (feat. X), [Radio Edit], (Original Mix), (2011 Remaster).
    static const std::vector<std::string> neutral { "feat", "ft.", "with ", "remaster", "radio edit", "original mix",
                                                    "extended mix", "album version", "single version", "explicit", "clean" };
    for (const auto* open : { "(", "[" })
    {
        const char close = *open == '(' ? ')' : ']';
        std::size_t pos = 0;
        while ((pos = s.find (open, pos)) != std::string::npos)
        {
            const auto end = s.find (close, pos);
            if (end == std::string::npos)
                break;
            const auto inside = s.substr (pos + 1, end - pos - 1);
            if (std::any_of (neutral.begin(), neutral.end(), [&] (const auto& w) { return inside.find (w) != std::string::npos; }))
                s.erase (pos, end - pos + 1);
            else
                pos = end + 1;
        }
    }
    // " - Remastered 2011", " - Radio Edit"
    if (const auto dash = s.find (" - "); dash != std::string::npos)
    {
        const auto tail = s.substr (dash + 3);
        if (std::any_of (neutral.begin(), neutral.end(), [&] (const auto& w) { return tail.find (w) != std::string::npos; }))
            s.resize (dash);
    }
    // "feat. X" outside brackets
    for (const auto* marker : { " feat. ", " feat ", " ft. ", " featuring " })
        if (const auto f = s.find (marker); f != std::string::npos)
            s.resize (f);

    std::string out;
    for (const char c : s)
    {
        const auto u = static_cast<unsigned char> (c);
        if (std::isalnum (u) || u >= 0x80)
            out.push_back (c);
        else if (c == '&')
            out += " and ";
        else
            out.push_back (' ');
    }
    // collapse spaces
    std::string collapsed;
    for (const auto& w : words (out))
        collapsed += (collapsed.empty() ? "" : " ") + w;
    return collapsed;
}

double textSimilarity (const std::string& a, const std::string& b)
{
    const auto wa = words (normaliseForMatch (a)), wb = words (normaliseForMatch (b));
    if (wa.empty() || wb.empty())
        return 0.0;
    const std::multiset<std::string> sa (wa.begin(), wa.end());
    std::multiset<std::string> sb (wb.begin(), wb.end());
    int common = 0;
    for (const auto& w : sa)
        if (auto it = sb.find (w); it != sb.end())
        {
            ++common;
            sb.erase (it);
        }
    return 2.0 * common / static_cast<double> (wa.size() + wb.size());
}

double matchScore (const SpotifyTrack& wanted, const MatchCandidate& c)
{
    if (! wanted.isrc.empty() && ! c.isrc.empty() && lowerAscii (wanted.isrc) == lowerAscii (c.isrc))
        return 1.0;

    // Uploads often say "Artist - Title" in the title field.
    std::string candTitle = c.title, candArtist = c.artist;
    double title = textSimilarity (wanted.title, candTitle);
    std::string leftOfDash;
    if (const auto dash = c.title.find (" - "); dash != std::string::npos)
    {
        leftOfDash = c.title.substr (0, dash);
        title = std::max (title, textSimilarity (wanted.title, c.title.substr (dash + 3)));
    }

    double artist = 0.0;
    for (const auto& a : wanted.artists)
    {
        artist = std::max (artist, textSimilarity (a, candArtist));
        if (! leftOfDash.empty())
            artist = std::max (artist, textSimilarity (a, leftOfDash));
    }
    if (wanted.artists.size() > 1)
        artist = std::max (artist, textSimilarity (wanted.artistLine(), candArtist));

    double duration = 0.5;
    if (wanted.durationSeconds > 0.0 && c.durationSeconds > 0.0)
    {
        const auto d = std::abs (wanted.durationSeconds - c.durationSeconds);
        duration = d <= 3.0 ? 1.0 : d <= 10.0 ? 0.7 : d <= 30.0 ? 0.3 : 0.0;
    }

    double score = 0.55 * title + 0.30 * artist + 0.15 * duration;

    // A remix, cover or live take is a different recording.
    static const std::vector<std::string> versions { "remix", "bootleg", "vip", "mashup", "flip", "rework", "cover", "live",
                                                     "acoustic", "instrumental", "karaoke", "sped", "slowed", "nightcore", "edit" };
    const auto want = words (normaliseForMatch (wanted.title));
    const auto have = words (normaliseForMatch (c.title));
    for (const auto& v : versions)
    {
        const bool inWant = std::find (want.begin(), want.end(), v) != want.end();
        const bool inHave = std::find (have.begin(), have.end(), v) != have.end();
        if (inWant != inHave)
        {
            score -= 0.25;
            break;
        }
    }
    return std::clamp (score, 0.0, 1.0);
}

std::vector<BuyLink> buyLinks (const std::string& title, const std::string& artist)
{
    const auto q = urlEncode (artist.empty() ? title : artist + " " + title);
    return { { "Beatport", "https://www.beatport.com/search?q=" + q },
             { "Bandcamp", "https://bandcamp.com/search?q=" + q },
             { "Juno Download", "https://www.junodownload.com/search/?q%5Ball%5D%5B%5D=" + q } };
}

} // namespace aidj::control
