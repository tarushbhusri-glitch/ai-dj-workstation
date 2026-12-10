// Online music: Audius / SoundCloud streaming into the cache and library, HLS assembly,
// Spotify import (parsing, sign-in redirect, matching). The network is replaced by FakeHttp;
// one hidden test ("[.live]") talks to the real Audius API.
#include "../audio/TestSignals.h"

#include "aidj/control/AnalysisService.h"
#include "aidj/control/DemoLibrary.h"
#include "aidj/control/LibraryScanner.h"
#include "aidj/control/OnlineMusic.h"
#include "aidj/control/PlaylistImport.h"
#include "aidj/control/Spotify.h"
#include "aidj/control/StreamCache.h"
#include "aidj/control/TrackLoadService.h"
#include "aidj/control/UpdateCheck.h"
#include "aidj/core/MusicalKey.h"
#include "aidj/core/Sha256.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <thread>

using namespace aidj;
using Catch::Matchers::WithinAbs;

namespace
{
struct FakeHttp final : control::HttpClient
{
    using Handler = std::function<control::HttpResponse (const control::HttpRequest&)>;
    std::vector<std::pair<std::string, Handler>> routes;   // URL prefix -> handler
    std::vector<control::HttpRequest> log;
    std::mutex lock;

    void on (std::string prefix, Handler h) { routes.emplace_back (std::move (prefix), std::move (h)); }
    void onBody (std::string prefix, std::string body, int status = 200)
    {
        on (std::move (prefix), [body, status] (const control::HttpRequest&) { return control::HttpResponse { status, body, {}, {} }; });
    }

    control::HttpResponse send (const control::HttpRequest& r) override
    {
        Handler h;
        {
            std::lock_guard<std::mutex> g (lock);
            log.push_back (r);
            for (const auto& [prefix, handler] : routes)
                if (r.url.rfind (prefix, 0) == 0)
                {
                    h = handler;
                    break;
                }
        }
        if (! h)
            return { 404, "not found", {}, {} };
        return h (r);
    }

    std::string download (const control::HttpRequest& r, const juce::File& dest, const control::DownloadProgress& progress,
                          std::int64_t maxBytes) override
    {
        auto resp = send (r);
        if (! resp.ok())
            return "the server answered " + std::to_string (resp.status);
        if (static_cast<std::int64_t> (resp.body.size()) > maxBytes)
            return "the file is too large";
        dest.getParentDirectory().createDirectory();
        dest.replaceWithData (resp.body.data(), resp.body.size());
        if (progress)
            progress (static_cast<std::int64_t> (resp.body.size()), static_cast<std::int64_t> (resp.body.size()));
        return {};
    }

    int count (const std::string& prefix)
    {
        std::lock_guard<std::mutex> g (lock);
        int n = 0;
        for (const auto& r : log)
            n += r.url.rfind (prefix, 0) == 0 ? 1 : 0;
        return n;
    }
};

/** A short demo track (beats + chords) the analyser can fully analyse. */
std::string demoBytes()
{
    test::TempDir tmp;
    const auto files = control::writeDemoLibrary (tmp.dir, 1, true);
    REQUIRE (files.size() == 1);
    juce::MemoryBlock mb;
    files[0].loadFileAsData (mb);
    return std::string (static_cast<const char*> (mb.getData()), mb.getSize());
}

std::string wavBytes (double seconds, double freq)
{
    test::TempDir tmp;
    auto f = tmp.dir.getChildFile ("t.wav");
    juce::WavAudioFormat wav;
    REQUIRE (test::writeSineFile (f, wav, 44100.0, 2, seconds, freq, 0.4f));
    juce::MemoryBlock mb;
    f.loadFileAsData (mb);
    return std::string (static_cast<const char*> (mb.getData()), mb.getSize());
}

const char* kAudiusJson = R"J({"data":[
 {"id":"JbKjZ","title":"I'm No Magician (House Edit)","user":{"name":"Vincent","handle":"itsVincent_"},"genre":"Electronic",
  "mood":"Upbeat","duration":337,"bpm":126,"musical_key":"A minor","play_count":52067,"is_streamable":true,
  "is_stream_gated":false,"is_available":true,"permalink":"/itsVincent_/im-no-magician","isrc":null,
  "artwork":{"480x480":"https://example.org/a.jpg"}},
 {"id":"Gated1","title":"Fans only","user":{"name":"X"},"duration":200,"is_streamable":true,"is_stream_gated":true,
  "musical_key":"B flat major"},
 {"id":"../etc","title":"Bad id","user":{"name":"Y"}},
 {"id":"Off1","title":"Not streamable","user":{"handle":"zed"},"duration":100,"is_streamable":false}
]})J";

struct OnlineEnv
{
    OnlineEnv()
    {
        paths = control::AppPaths::inFolder (tmp.dir.getChildFile ("app"));
        db = std::make_unique<data::LibraryDatabase> (control::toStdPath (paths.databaseFile()));
        scanner = std::make_unique<control::LibraryScanner> (paths);
        cache = std::make_unique<control::StreamCache> (paths.streamCacheDir());
        audius = std::make_shared<control::AudiusProvider> (http);
        cache->addProvider (audius);
        control::setRemoteFileResolver (cache->root(), [c = cache.get()] (const juce::File& f) { return c->ensureLocal (f); });
    }
    ~OnlineEnv() { control::setRemoteFileResolver ({}, {}); }

    juce::ScopedJuceInitialiser_GUI juceInit;
    test::TempDir tmp;
    control::AppPaths paths;
    FakeHttp http;
    std::unique_ptr<data::LibraryDatabase> db;
    std::unique_ptr<control::LibraryScanner> scanner;
    std::unique_ptr<control::StreamCache> cache;
    std::shared_ptr<control::AudiusProvider> audius;
};
} // namespace

TEST_CASE ("SHA-256 and the PKCE challenge match the published test vectors", "[control][online][spotify]")
{
    CHECK (core::toHex (core::sha256 ("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK (core::toHex (core::sha256 ("")) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK (core::toHex (core::sha256 (std::string (1000, 'a'))) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
    // RFC 7636 appendix B
    const auto digest = core::sha256 ("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk");
    CHECK (core::base64Url (digest.data(), digest.size()) == "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM");

    const auto a = control::makePkce(), b = control::makePkce();
    CHECK (a.verifier.size() == 64);
    CHECK (a.verifier != b.verifier);
    CHECK (a.state != b.state);
    const auto url = control::spotifyAuthorizeUrl ("abc123", a);
    CHECK (url.rfind ("https://accounts.spotify.com/authorize?", 0) == 0);
    CHECK (url.find ("code_challenge_method=S256") != std::string::npos);
    CHECK (url.find ("redirect_uri=http%3A%2F%2F127.0.0.1%3A43821%2Fcallback") != std::string::npos);
    CHECK (url.find ("scope=user-library-read%20playlist-read-private") != std::string::npos);

    CHECK (control::base64 ("id:secret") == "aWQ6c2VjcmV0");
    CHECK (control::urlEncode ("a b&c/ü") == "a%20b%26c%2F%C3%BC");
    const auto q = control::parseQuery ("code=AQ%2Bx&state=s1&empty=&plus=a+b");
    CHECK (q.at ("code") == "AQ+x");
    CHECK (q.at ("plus") == "a b");
    CHECK (control::urlHost ("https://API.Example.com:443/x?y") == "api.example.com");
    CHECK (control::urlHost ("http://example.com/") == "");
}

TEST_CASE ("Audius results are parsed with honest stream availability", "[control][online][audius]")
{
    std::string error;
    const auto tracks = control::AudiusProvider::parseTracks (kAudiusJson, error);
    REQUIRE (error.empty());
    REQUIRE (tracks.size() == 3);   // the unsafe id is dropped
    CHECK (tracks[0].id == "JbKjZ");
    CHECK (tracks[0].artist == "Vincent");
    CHECK (tracks[0].bpm == 126.0);
    CHECK (tracks[0].key == "A minor");
    CHECK (tracks[0].durationSeconds == 337.0);
    CHECK (tracks[0].permalink == "https://audius.co/itsVincent_/im-no-magician");
    CHECK (tracks[0].streamable);
    CHECK_FALSE (tracks[1].streamable);
    CHECK (tracks[1].unavailableReason.find ("unlock") != std::string::npos);
    CHECK (tracks[1].key == "Bb major");
    CHECK (core::parseKey (tracks[1].key).has_value());
    CHECK (tracks[2].artist == "zed");
    CHECK_FALSE (tracks[2].streamable);

    CHECK (control::AudiusProvider::parseTracks ("<html>", error).empty());
    CHECK_FALSE (error.empty());

    CHECK (control::AudiusProvider::closestGenre ("deep house sunset") == "Deep House");
    CHECK (control::AudiusProvider::closestGenre ("house party") == "House");
    CHECK (control::AudiusProvider::closestGenre ("dnb") == "Drum & Bass");
    CHECK (control::AudiusProvider::closestGenre ("hip hop") == "Hip-Hop/Rap");
    CHECK (control::AudiusProvider::closestGenre ("") == "");
}

TEST_CASE ("An Audius track streams into the cache, joins the library and comes back after cache clean-up",
           "[control][online][audius]")
{
    OnlineEnv env;
    const auto audio = demoBytes();
    env.http.onBody ("https://api.audius.co/v1/tracks/search", kAudiusJson);
    env.http.on ("https://api.audius.co/v1/tracks/JbKjZ/stream", [audio] (const control::HttpRequest& r) {
        CHECK (r.url.find ("app_name=AIDJWorkstation") != std::string::npos);
        return control::HttpResponse { 200, audio, {}, {} };
    });

    std::string error;
    const auto results = env.audius->search ("house", 10, error);
    REQUIRE (error.empty());
    REQUIRE_FALSE (results.empty());
    CHECK (env.http.log.back().url.find ("query=house") != std::string::npos);

    const auto added = control::addOnlineTrack (*env.db, *env.scanner, *env.cache, results[0]);
    REQUIRE (added.error.empty());
    REQUIRE (added.trackId != 0);
    CHECK_FALSE (added.alreadyInLibrary);

    const auto rec = env.db->track (added.trackId);
    REQUIRE (rec);
    CHECK (rec->title == "I'm No Magician (House Edit)");
    CHECK (rec->artist == "Vincent");
    CHECK (rec->genreTag == "Electronic");
    CHECK (rec->taggedBpm == 126.0);
    CHECK (rec->onlineProvider == "audius");
    CHECK (rec->analysisStatus == core::AnalysisStatus::pending);   // queued for the AI DJ
    const juce::File file (juce::String (rec->filePath));
    CHECK (file.isAChildOf (env.paths.streamCacheDir()));
    CHECK (file.hasFileExtension ("wav"));   // format taken from the content, not assumed
    CHECK (control::isStreamCacheFile (file));

    const auto src = env.db->onlineSource (added.trackId);
    REQUIRE (src);
    CHECK (src->remoteId == "JbKjZ");
    CHECK (env.db->trackForOnline ("audius", "JbKjZ") == added.trackId);

    // Adding again does not stream again.
    const auto again = control::addOnlineTrack (*env.db, *env.scanner, *env.cache, results[0]);
    CHECK (again.alreadyInLibrary);
    CHECK (again.trackId == added.trackId);
    CHECK (env.http.count ("https://api.audius.co/v1/tracks/JbKjZ/stream") == 1);

    // Not streamable: refused with the reason, nothing fetched.
    const auto gated = control::addOnlineTrack (*env.db, *env.scanner, *env.cache, results[1]);
    CHECK (gated.trackId == 0);
    CHECK (gated.error.find ("unlock") != std::string::npos);

    // The analysis worker can read it.
    {
        audio::TrackLoader loader;
        CHECK (control::AnalysisService::analyseTrack (*env.db, loader, added.trackId));
        CHECK (env.db->track (added.trackId)->analysisStatus == core::AnalysisStatus::done);
    }

    // Cache trimmed away -> loading streams it again to the same path.
    REQUIRE (env.cache->trim (0) >= 1);
    REQUIRE_FALSE (file.existsAsFile());
    control::TrackLoadService loads (1, 1);
    const auto decoded = loads.decodeNow (file);
    CHECK (decoded.ok());
    CHECK (file.existsAsFile());
    CHECK (env.http.count ("https://api.audius.co/v1/tracks/JbKjZ/stream") == 2);

    // A rescan never marks streamed tracks missing, even while they are out of the cache.
    env.cache->trim (0);
    env.scanner->rescanAll();
    for (int i = 0; i < 200 && env.scanner->isBusy(); ++i)
        juce::Thread::sleep (20);
    CHECK (env.db->track (added.trackId)->status == data::TrackStatus::ok);

    // Offline: the load fails with a message, the track is not marked missing.
    env.http.routes.clear();
    env.cache->trim (0);
    const auto offline = control::TrackLoadService (1, 1).decodeNow (file);
    CHECK_FALSE (offline.ok());
    CHECK (offline.error.contains ("stream"));
}

TEST_CASE ("Stream cache: size limit keeps protected and recent files", "[control][online][cache]")
{
    test::TempDir tmp;
    control::StreamCache cache (tmp.dir.getChildFile ("streams"));
    auto make = [&] (const char* name, int kb, int ageSeconds)
    {
        auto f = cache.root().getChildFile ("audius").getChildFile (name);
        f.getParentDirectory().createDirectory();
        f.replaceWithData (std::string (static_cast<std::size_t> (kb) * 1024, 'x').data(), static_cast<std::size_t> (kb) * 1024);
        f.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::seconds (ageSeconds));
        return f;
    };
    const auto old = make ("a.mp3", 100, 3000), playing = make ("b.mp3", 100, 2000), recent = make ("c.mp3", 100, 10);
    CHECK (cache.sizeBytes() == 300 * 1024);
    std::string provider, id;
    CHECK (cache.parse (old, provider, id));
    CHECK (provider == "audius");
    CHECK (id == "a");
    CHECK_FALSE (cache.parse (tmp.dir.getChildFile ("elsewhere.mp3"), provider, id));

    CHECK (cache.trim (150 * 1024, { playing.getFullPathName().toStdString() }) == 2);
    CHECK_FALSE (old.existsAsFile());
    CHECK (playing.existsAsFile());   // on a deck: never removed
    CHECK_FALSE (recent.existsAsFile());
    CHECK (cache.find ("audius", "b") == playing);
    CHECK_FALSE (cache.find ("audius", "zzz").existsAsFile());
    CHECK_FALSE (cache.find ("../x", "a").existsAsFile());
}

TEST_CASE ("SoundCloud: keys, token reuse, honest access levels and stream choice", "[control][online][soundcloud]")
{
    FakeHttp http;
    int tokenCalls = 0;
    http.on ("https://secure.soundcloud.com/oauth/token", [&] (const control::HttpRequest& r) {
        ++tokenCalls;
        CHECK (r.method == "POST");
        bool basic = false;
        for (const auto& [k, v] : r.headers)
            basic = basic || (k == "Authorization" && v == "Basic " + control::base64 ("cid:csecret"));
        if (! basic)
            return control::HttpResponse { 401, "{}", {}, {} };
        return control::HttpResponse { 200, R"({"access_token":"tok1","refresh_token":"ref1","expires_in":3600})", {}, {} };
    });
    http.on ("https://api.soundcloud.com/tracks?", [] (const control::HttpRequest& r) {
        bool auth = false;
        for (const auto& [k, v] : r.headers)
            auth = auth || (k == "Authorization" && v == "OAuth tok1");
        CHECK (auth);
        CHECK (r.url.find ("access=playable") != std::string::npos);
        return control::HttpResponse { 200, R"({"collection":[
            {"urn":"soundcloud:tracks:123","title":"Open Track","user":{"username":"djx"},"duration":240000,"genre":"House",
             "bpm":124,"access":"playable","permalink_url":"https://soundcloud.com/djx/open"},
            {"id":456,"title":"Preview only","user":{"username":"label"},"duration":30000,"access":"preview"},
            {"id":789,"title":"Blocked","user":{"username":"label"},"access":"blocked"}],"next_href":null})", {}, {} };
    });

    control::SoundCloudProvider sc (http);
    CHECK_FALSE (sc.ready());
    std::string error;
    CHECK (sc.search ("x", 5, error).empty());
    CHECK (error.find ("client ID") != std::string::npos);

    sc.setCredentials ({ "cid", "wrong" });
    CHECK_FALSE (sc.verify().empty());
    sc.setCredentials ({ "cid", "csecret" });
    CHECK (sc.ready());
    CHECK (sc.verify().empty());

    error.clear();
    const auto tracks = sc.search ("house", 10, error);
    REQUIRE (error.empty());
    REQUIRE (tracks.size() == 3);
    CHECK (tracks[0].id == "123");
    CHECK (tracks[0].artist == "djx");
    CHECK (tracks[0].durationSeconds == 240.0);
    CHECK (tracks[0].streamable);
    CHECK (tracks[1].id == "456");
    CHECK_FALSE (tracks[1].streamable);
    CHECK (tracks[1].unavailableReason.find ("preview") != std::string::npos);
    CHECK_FALSE (tracks[2].streamable);
    sc.search ("techno", 10, error);
    CHECK (tokenCalls == 2);   // wrong key, verify; the token is then reused for both searches

    using SC = control::SoundCloudProvider;
    CHECK (SC::chooseStream (R"({"http_mp3_128_url":"https://a/mp3","hls_aac_160_url":"https://a/hls"})") == std::pair<std::string, bool> { "https://a/mp3", false });
    CHECK (SC::chooseStream (R"({"hls_aac_96_url":"https://a/96","hls_aac_160_url":"https://a/160"})") == std::pair<std::string, bool> { "https://a/160", true });
    CHECK (SC::chooseStream (R"({"preview_mp3_128_url":"https://a/p"})").first.empty());   // previews are never used
}

TEST_CASE ("HLS: playlists resolve, fMP4 and MPEG-TS streams are assembled into one file", "[control][online][hls]")
{
    CHECK (control::resolveUrl ("https://cdn.x/a/b/list.m3u8?sig=1", "seg1.m4s") == "https://cdn.x/a/b/seg1.m4s");
    CHECK (control::resolveUrl ("https://cdn.x/a/b/list.m3u8", "/root/seg.ts") == "https://cdn.x/root/seg.ts");
    CHECK (control::resolveUrl ("https://cdn.x/a/list.m3u8", "https://other/seg") == "https://other/seg");

    const auto master = control::parseHlsPlaylist ("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=160000\nmedia/160.m3u8\n", "https://cdn.x/p/master.m3u8");
    CHECK (master.isMaster);
    REQUIRE (master.variants.size() == 1);
    CHECK (master.variants[0] == "https://cdn.x/p/media/160.m3u8");

    const auto media = control::parseHlsPlaylist ("#EXTM3U\r\n#EXT-X-MAP:URI=\"init.mp4\"\r\n#EXTINF:10,\r\ns1.m4s\r\n#EXTINF:10,\r\ns2.m4s\r\n#EXT-X-ENDLIST\r\n",
                                                  "https://cdn.x/p/media/160.m3u8");
    CHECK (media.initSegment == "https://cdn.x/p/media/init.mp4");
    CHECK (media.segments == std::vector<std::string> { "https://cdn.x/p/media/s1.m4s", "https://cdn.x/p/media/s2.m4s" });
    CHECK_FALSE (media.encrypted);
    CHECK (control::parseHlsPlaylist ("#EXT-X-KEY:METHOD=AES-128,URI=\"k\"\na.ts\n", "https://x/").encrypted);
    CHECK_FALSE (control::parseHlsPlaylist ("#EXT-X-KEY:METHOD=NONE\na.ts\n", "https://x/").encrypted);

    // MPEG-TS: two packets of an audio PES carrying ADTS bytes, plus a video PID that must be ignored.
    auto packet = [] (int pid, bool start, const std::string& payload, bool pesHeader, int streamId)
    {
        std::string p (188, '\xFF');
        p[0] = 0x47;
        p[1] = static_cast<char> ((start ? 0x40 : 0) | ((pid >> 8) & 0x1F));
        p[2] = static_cast<char> (pid & 0xFF);
        std::string body;
        if (pesHeader)
            body = std::string ("\x00\x00\x01", 3) + static_cast<char> (streamId) + std::string ("\x00\x00\x80\x80\x05", 5) + std::string (5, '\x21');
        body += payload;
        const auto stuffing = 184 - static_cast<int> (body.size());
        if (stuffing > 0)
        {
            p[3] = 0x30;   // adaptation + payload
            p[4] = static_cast<char> (stuffing - 1);
            if (stuffing > 1)
                p[5] = 0;
            std::memcpy (&p[4 + stuffing], body.data(), body.size());
        }
        else
        {
            p[3] = 0x10;
            std::memcpy (&p[4], body.data(), 184);
        }
        return p;
    };
    const std::string adtsA = "\xFF\xF1" + std::string (60, 'A'), adtsB = std::string (100, 'B');
    const auto ts = packet (0x100, true, "VIDEO", true, 0xE0) + packet (0x101, true, adtsA, true, 0xC0)
                  + packet (0x101, false, adtsB, false, 0) + packet (0x100, false, "MOREVIDEO", false, 0);
    CHECK (control::transportStreamToAdts (ts) == adtsA + adtsB);
    CHECK (control::transportStreamToAdts ("not a transport stream").empty());

    // fMP4 assembly through downloadHls, with the auth header only for the API host.
    FakeHttp http;
    http.on ("https://api.soundcloud.com/hls", [] (const control::HttpRequest& r) {
        CHECK_FALSE (r.followRedirects);
        CHECK (r.headers.size() == 1);
        return control::HttpResponse { 302, {}, { { "location", "https://cdn.x/p/media/160.m3u8" } }, {} };
    });
    http.on ("https://cdn.x/p/media/160.m3u8", [] (const control::HttpRequest& r) {
        CHECK (r.headers.empty());   // the token never goes to the CDN
        return control::HttpResponse { 200, "#EXTM3U\n#EXT-X-MAP:URI=\"init.mp4\"\ns1.m4s\ns2.m4s\n", {}, {} };
    });
    http.onBody ("https://cdn.x/p/media/init.mp4", std::string ("\0\0\0\x18" "ftypM4A ", 12));
    http.onBody ("https://cdn.x/p/media/s1.m4s", "SEG1");
    http.onBody ("https://cdn.x/p/media/s2.m4s", "SEG2");
    test::TempDir tmp;
    std::string error;
    int steps = 0;
    const auto file = control::downloadHls (http, "https://api.soundcloud.com/hls", tmp.dir.getChildFile ("t"),
                                            { { "Authorization", "OAuth tok" } }, "api.soundcloud.com",
                                            [&] (std::int64_t, std::int64_t) { ++steps; return true; }, error);
    REQUIRE (error.empty());
    CHECK (file.getFileName() == "t.m4a");
    juce::MemoryBlock written;
    file.loadFileAsData (written);
    CHECK (std::string (static_cast<const char*> (written.getData()), written.getSize()).substr (12) == "SEG1SEG2");
    CHECK (written.getSize() == 12 + 8);
    CHECK (steps == 2);
}

TEST_CASE ("Spotify: song lists, playlists and the sign-in redirect", "[control][online][spotify]")
{
    std::string next;
    const auto liked = control::SpotifyClient::parseTrackPage (R"({"items":[
        {"added_at":"x","track":{"type":"track","id":"t1","name":"Strobe","duration_ms":634000,"album":{"name":"For Lack"},
          "artists":[{"name":"deadmau5"}],"external_ids":{"isrc":"USUS10900001"}}},
        {"item":{"type":"track","id":"t2","name":"Levels","duration_ms":199000,"artists":[{"name":"Avicii"}]}},
        {"item":{"type":"episode","id":"e1","name":"A podcast"}},
        {"track":null}],"next":"https://api.spotify.com/v1/me/tracks?offset=50"})", next);
    REQUIRE (liked.size() == 2);
    CHECK (liked[0].title == "Strobe");
    CHECK (liked[0].isrc == "USUS10900001");
    CHECK (liked[0].durationSeconds == 634.0);
    CHECK (liked[1].artistLine() == "Avicii");
    CHECK (next == "https://api.spotify.com/v1/me/tracks?offset=50");

    const auto lists = control::SpotifyClient::parsePlaylistPage (R"({"items":[
        {"id":"p1","name":"Gym","owner":{"id":"me","display_name":"Me"},"items":{"total":12}},
        {"id":"p2","name":"Old style","owner":{"id":"other"},"tracks":{"total":40}}],"next":null})", next);
    REQUIRE (lists.size() == 2);
    CHECK (lists[0].trackCount == 12);
    CHECK (lists[1].trackCount == 40);
    CHECK (next.empty());

    auto cb = control::parseOAuthCallback ("GET /callback?code=AQB%2Fx&state=s123 HTTP/1.1");
    CHECK (cb.error.empty());
    CHECK (cb.code == "AQB/x");
    CHECK (cb.state == "s123");
    CHECK (control::parseOAuthCallback ("GET /callback?error=access_denied&state=s HTTP/1.1").error == "access_denied");
    CHECK (control::parseOAuthCallback ("GET /favicon.ico HTTP/1.1").error == "not the sign-in address");

    // The loopback listener answers the browser and returns the code.
    juce::ScopedJuceInitialiser_GUI init;
    const int port = 43000 + juce::Random::getSystemRandom().nextInt (900);
    control::OAuthCallback got;
    std::thread server ([&] { got = control::waitForOAuthCallback (port, 5000); });
    std::string reply;
    for (int attempt = 0; attempt < 50 && reply.empty(); ++attempt)
    {
        juce::Thread::sleep (50);
        juce::StreamingSocket favicon;
        if (! favicon.connect ("127.0.0.1", port, 500))
            continue;
        const std::string req1 = "GET /favicon.ico HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
        favicon.write (req1.data(), static_cast<int> (req1.size()));
        char buf[512];
        favicon.read (buf, sizeof (buf), false);
        juce::StreamingSocket s;
        REQUIRE (s.connect ("127.0.0.1", port, 1000));
        const std::string req = "GET /callback?code=abc&state=xyz HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
        s.write (req.data(), static_cast<int> (req.size()));
        char buffer[4096];
        const auto n = s.read (buffer, sizeof (buffer), true);
        if (n > 0)
            reply.assign (buffer, static_cast<std::size_t> (n));
    }
    server.join();
    CHECK (got.code == "abc");
    CHECK (got.state == "xyz");
    CHECK (reply.find ("200 OK") != std::string::npos);
    CHECK (reply.find ("Spotify is connected") != std::string::npos);

    // Code exchange, paging and refresh against a fake Spotify.
    FakeHttp http;
    int tokenCalls = 0;
    http.on ("https://accounts.spotify.com/api/token", [&] (const control::HttpRequest& r) {
        ++tokenCalls;
        const auto form = control::parseQuery (r.body);
        if (form.at ("grant_type") == "authorization_code")
        {
            CHECK (form.at ("code_verifier") == "verifier");
            CHECK (form.at ("redirect_uri") == control::kSpotifyRedirectUri);
            CHECK (form.at ("client_id") == "client");
            return control::HttpResponse { 200, R"({"access_token":"A1","refresh_token":"R1","expires_in":3600})", {}, {} };
        }
        CHECK (form.at ("refresh_token") == "R1");
        return control::HttpResponse { 200, R"({"access_token":"A2","expires_in":3600})", {}, {} };
    });
    http.onBody ("https://api.spotify.com/v1/me/tracks?limit=50",
                 R"({"items":[{"track":{"type":"track","name":"One","artists":[{"name":"A"}]}}],"next":"https://api.spotify.com/v1/me/tracks?offset=1"})");
    http.onBody ("https://api.spotify.com/v1/me/tracks?offset=1",
                 R"({"items":[{"track":{"type":"track","name":"Two","artists":[{"name":"B"}]}}],"next":"https://evil.example/steal"})");
    control::SpotifyClient spotify (http);
    spotify.setClientId ("client");
    REQUIRE (spotify.exchangeCode ("code", "verifier").empty());
    CHECK (spotify.getTokens().refresh == "R1");
    std::string error;
    const auto songs = spotify.likedSongs (100, error);
    CHECK (error.empty());
    REQUIRE (songs.size() == 2);   // stops at a "next" link that leaves api.spotify.com
    CHECK (http.count ("https://evil.example") == 0);

    auto expired = spotify.getTokens();
    expired.expiresAtMs = 0;
    spotify.setTokens (expired);
    spotify.likedSongs (1, error);
    CHECK (spotify.getTokens().access == "A2");
    CHECK (spotify.getTokens().refresh == "R1");   // kept when Spotify does not send a new one
    CHECK (tokenCalls == 2);
}

TEST_CASE ("Song matching finds the same recording and rejects remixes and covers", "[control][online][matching]")
{
    using control::normaliseForMatch;
    CHECK (normaliseForMatch ("Strobe (Radio Edit)") == "strobe");
    CHECK (normaliseForMatch ("Wake Me Up - Remastered 2011") == "wake me up");
    CHECK (normaliseForMatch ("Titanium (feat. Sia)") == "titanium");
    CHECK (normaliseForMatch ("Beyonc\xC3\xA9 & Jay") == "beyonce and jay");
    CHECK (normaliseForMatch ("Song ft. Somebody") == "song");

    control::SpotifyTrack want;
    want.title = "Titanium (feat. Sia)";
    want.artists = { "David Guetta", "Sia" };
    want.durationSeconds = 245;
    CHECK (control::matchScore (want, { "Titanium", "David Guetta", {}, 246 }) >= control::kMatchThreshold);
    CHECK (control::matchScore (want, { "David Guetta - Titanium ft. Sia", "some uploader", {}, 244 }) >= control::kMatchThreshold);
    CHECK (control::matchScore (want, { "Titanium (Alesso Remix)", "David Guetta", {}, 330 }) < control::kMatchThreshold);
    CHECK (control::matchScore (want, { "Titanium (Acoustic Cover)", "Jane Doe", {}, 240 }) < control::kMatchThreshold);
    CHECK (control::matchScore (want, { "Totally Different", "David Guetta", {}, 245 }) < control::kMatchThreshold);
    want.isrc = "GBDUW1100008";
    CHECK (control::matchScore (want, { "Ttnm", "DG", "gbduw1100008", 0 }) == 1.0);

    const auto links = control::buyLinks ("Strobe", "deadmau5");
    REQUIRE (links.size() == 3);
    CHECK (links[0].url == "https://www.beatport.com/search?q=deadmau5%20Strobe");
    for (const auto& l : links)
        CHECK (control::isSafeHttpsUrl (l.url));
}

TEST_CASE ("Spotify import: library first, then Audius, unmatched songs kept with store links", "[control][online][import]")
{
    OnlineEnv env;
    // A local file the user already owns.
    auto own = env.tmp.dir.getChildFile ("music/Avicii - Levels.wav");
    own.getParentDirectory().createDirectory();
    juce::WavAudioFormat wav;
    REQUIRE (test::writeSineFile (own, wav, 44100.0, 2, 1.0, 440.0, 0.4f));
    control::ScanReport report;
    const auto ownId = env.scanner->importOne (*env.db, own, report);
    REQUIRE (ownId != 0);

    const auto audio = wavBytes (1.5, 220.0);
    env.http.on ("https://api.audius.co/v1/tracks/search", [] (const control::HttpRequest& r) {
        if (r.url.find ("Magician") != std::string::npos)
            return control::HttpResponse { 200, kAudiusJson, {}, {} };
        return control::HttpResponse { 200, R"({"data":[]})", {}, {} };
    });
    env.http.onBody ("https://api.audius.co/v1/tracks/JbKjZ/stream", audio);

    std::vector<control::SpotifyTrack> songs(3);
    songs[0].title = "Levels - Radio Edit";
    songs[0].artists = { "Avicii" };
    songs[1].title = "I'm No Magician (House Edit)";
    songs[1].artists = { "Vincent" };
    songs[1].durationSeconds = 336;
    songs[2].title = "Some Major Label Hit";
    songs[2].artists = { "Famous Artist" };

    std::vector<int> seen;
    const auto summary = control::importSongs (*env.db, *env.scanner, *env.cache, "Spotify: Test", songs,
                                               [&] (const control::ImportProgress& p) { seen.push_back (p.done); return true; });
    CHECK (summary.total == 3);
    CHECK (summary.fromLibrary == 1);
    CHECK (summary.fromAudius == 1);
    CHECK (summary.unmatched == 1);
    CHECK (summary.newTrackIds.size() == 1);
    CHECK (seen.back() == 3);

    const auto ids = env.db->playlistTrackIds (summary.playlistId);
    REQUIRE (ids.size() == 2);
    CHECK (ids[0] == ownId);
    CHECK (env.db->track (ids[1])->onlineProvider == "audius");

    const auto items = env.db->importItems (summary.playlistId);
    REQUIRE (items.size() == 3);
    CHECK (items[0].matchedFrom == "library");
    CHECK (items[1].matchedFrom == "audius");
    CHECK (items[2].matchedTrackId == 0);
    CHECK (items[2].artist == "Famous Artist");

    // Cancelling stops early but keeps what was matched.
    const auto cancelled = control::importSongs (*env.db, *env.scanner, *env.cache, "Spotify: Cancel", songs,
                                                 [] (const control::ImportProgress& p) { return p.done < 1; });
    CHECK (cancelled.cancelled);
    CHECK (env.db->importItems (cancelled.playlistId).size() == 1);
}

TEST_CASE ("Live Audius search and stream (needs internet)", "[.live][online]")
{
    juce::ScopedJuceInitialiser_GUI init;
    control::JuceHttpClient http;
    control::AudiusProvider audius (http);
    std::string error;
    const auto tracks = audius.search ("deep house", 5, error);
    INFO (error);
    REQUIRE_FALSE (tracks.empty());
    const auto popular = audius.popular ("House", 5, error);
    CHECK_FALSE (popular.empty());
    const control::OnlineTrack* pick = nullptr;
    for (const auto& t : tracks)
        if (t.streamable && t.durationSeconds < 600)
        {
            pick = &t;
            break;
        }
    REQUIRE (pick != nullptr);
    test::TempDir tmp;
    const auto file = audius.fetchAudio (pick->id, tmp.dir.getChildFile (pick->id), {}, error);
    INFO (error);
    REQUIRE (file.existsAsFile());
    audio::TrackLoader loader;
    const auto decoded = audio::decodeFile (loader, file);
    INFO (decoded.error);
    CHECK (decoded.ok());
}

