#include "aidj/data/LibraryDatabase.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <filesystem>

using namespace aidj;
using namespace aidj::data;
using Catch::Matchers::WithinAbs;

namespace
{
TrackRecord makeTrack (const std::string& path, const std::string& title, const std::string& artist,
                       const std::string& genre = "House", double duration = 300.0, const std::string& hash = {})
{
    TrackRecord t;
    t.filePath = path;
    t.title = title;
    t.artist = artist;
    t.album = "Album";
    t.genreTag = genre;
    t.durationSeconds = duration;
    t.format = "MP3";
    t.contentHash = hash;
    return t;
}

core::TrackAnalysis makeAnalysis (double bpm, int keyIndex, double energy)
{
    core::TrackAnalysis a;
    a.status = core::AnalysisStatus::done;
    a.bpm = bpm;
    a.bpmConfidence = 0.8;
    a.bpmAlternatives = { bpm / 2, bpm * 2 };
    a.beats = core::makeBeatGrid (bpm, 0.1, 300.0);
    a.downbeats = { 0.1, 2.1 };
    a.firstDownbeat = 0.1;
    a.key = core::MusicalKey::fromIndex (keyIndex);
    a.keyConfidence = 0.7;
    a.energy = energy;
    a.energyCurve = std::vector<float> (300, static_cast<float> (energy));
    a.vocalActivity = std::vector<float> (300, 0.3f);
    a.vocalRatio = 0.3;
    a.genre = "Tech House";
    a.genreConfidence = 0.4;
    a.mood = "uplifting";
    a.sections.push_back ({ 0.0, 32.0, core::SectionLabel::intro, 0.7, 0.3, 0.0, 16 });
    a.sections.push_back ({ 32.0, 96.0, core::SectionLabel::drop, 0.6, 0.9, 0.2, 32 });
    a.mixPoints.push_back ({ 0.1, core::MixPointKind::entry, core::SectionLabel::intro, 0.9, 0.3, false, 16, "Intro" });
    a.modelVersions = "test-1";
    return a;
}
} // namespace

TEST_CASE ("Fresh database migrates to the latest schema; reopening keeps data", "[data][schema]")
{
    const auto file = std::filesystem::temp_directory_path() / "aidj_schema_test.db";
    std::filesystem::remove (file);
    {
        LibraryDatabase db (file);
        REQUIRE (db.currentVersion() == LibraryDatabase::schemaVersion());
        db.upsertTrack (makeTrack ("/music/a.mp3", "A", "Artist"));
    }
    {
        LibraryDatabase db (file);
        REQUIRE (db.trackCount() == 1);
        db.raw().setUserVersion (LibraryDatabase::schemaVersion() + 5);
    }
    REQUIRE_THROWS_AS (LibraryDatabase (file), DatabaseError);   // refuses a newer schema
    std::filesystem::remove (file);
    std::filesystem::remove (file.string() + "-wal");
    std::filesystem::remove (file.string() + "-shm");
}

TEST_CASE ("Tracks: insert, update by path, user-edited metadata survives re-scan", "[data][tracks]")
{
    LibraryDatabase db (":memory:");
    const auto id = db.upsertTrack (makeTrack ("/music/one.mp3", "One", "Band"));
    REQUIRE (id > 0);
    REQUIRE (db.upsertTrack (makeTrack ("/music/one.mp3", "One (tag v2)", "Band")) == id);
    REQUIRE (db.track (id)->title == "One (tag v2)");

    db.updateMetadata (id, "My Title", "My Artist", "My Album", "Disco");
    db.upsertTrack (makeTrack ("/music/one.mp3", "Tag Title", "Tag Artist"));
    const auto t = db.track (id);
    REQUIRE (t->title == "My Title");
    REQUIRE (t->artist == "My Artist");
    REQUIRE (t->genreTag == "Disco");
    REQUIRE (t->metadataUserEdited);
    REQUIRE (db.trackByPath ("/music/one.mp3")->id == id);
    REQUIRE_FALSE (db.trackByPath ("/nope.mp3").has_value());
}

TEST_CASE ("Search, filter and sort (LIB-08/09)", "[data][search]")
{
    LibraryDatabase db (":memory:");
    const auto a = db.upsertTrack (makeTrack ("/m/a.mp3", "Sunrise", "Alpha", "House"));
    const auto b = db.upsertTrack (makeTrack ("/m/b.mp3", "Midnight", "Beta", "Techno"));
    const auto c = db.upsertTrack (makeTrack ("/m/c.mp3", "Sunset 50%", "Gamma", "Bollywood"));
    db.saveAnalysis (a, makeAnalysis (124.0, 21, 0.6));   // A minor
    db.saveAnalysis (b, makeAnalysis (132.0, 16, 0.9));   // E minor (9A)
    db.saveAnalysis (c, makeAnalysis (98.0, 9, 0.4));     // A major

    TrackQuery q;
    q.text = "sun";
    REQUIRE (db.tracks (q).size() == 2);
    q.text = "sun alpha";
    REQUIRE (db.tracks (q).size() == 1);
    q.text = "50%";
    REQUIRE (db.tracks (q).size() == 1);   // LIKE wildcards are escaped
    q.text = "%";
    REQUIRE (db.tracks (q).size() == 1);   // literal percent sign only
    q.text = "_";
    REQUIRE (db.tracks (q).empty());

    TrackQuery bpm;
    bpm.bpmMin = 120.0;
    bpm.bpmMax = 130.0;
    REQUIRE (db.tracks (bpm).size() == 1);

    TrackQuery key;
    key.key = core::MusicalKey::fromIndex (21);
    REQUIRE (db.tracks (key).size() == 1);
    key.includeCompatibleKeys = true;   // 8A neighbours: 9A (E minor), 8B (C major), 7A
    REQUIRE (db.tracks (key).size() == 2);

    TrackQuery genre;
    genre.genre = "tech house";   // predicted genre wins over the tag
    REQUIRE (db.tracks (genre).size() == 3);

    TrackQuery sorted;
    sorted.sortBy = SortField::bpm;
    sorted.ascending = false;
    const auto byBpm = db.tracks (sorted);
    REQUIRE (byBpm.front().id == b);
    REQUIRE (byBpm.back().id == c);
    REQUIRE (byBpm.front().key == core::MusicalKey::fromIndex (16));

    TrackQuery energy;
    energy.energyMin = 0.5;
    REQUIRE (db.tracks (energy).size() == 2);
}

TEST_CASE ("Analysis storage round-trips and corrections survive re-analysis (LIB-13/14)", "[data][analysis]")
{
    LibraryDatabase db (":memory:");
    const auto id = db.upsertTrack (makeTrack ("/m/a.mp3", "A", "B"));
    REQUIRE (db.tracksNeedingAnalysis().size() == 1);
    db.setAnalysisStatus (id, core::AnalysisStatus::running);
    REQUIRE (db.track (id)->analysisStatus == core::AnalysisStatus::running);

    db.saveAnalysis (id, makeAnalysis (126.0, 3, 0.7));
    REQUIRE (db.tracksNeedingAnalysis().empty());
    auto a = db.analysis (id);
    REQUIRE (a.has_value());
    REQUIRE (a->status == core::AnalysisStatus::done);
    REQUIRE (a->bpm == 126.0);
    REQUIRE (a->beats.size() == core::makeBeatGrid (126.0, 0.1, 300.0).size());
    REQUIRE (a->energyCurve.size() == 300);
    REQUIRE (a->key == core::MusicalKey::fromIndex (3));
    REQUIRE (a->sections.size() == 2);
    REQUIRE (a->sections[1].label == core::SectionLabel::drop);
    REQUIRE (a->mixPoints.size() == 1);
    REQUIRE (a->mixPoints[0].reason == "Intro");

    core::AnalysisCorrection corr;
    corr.bpm = 128.0;
    corr.key = core::MusicalKey { 9, true };
    corr.sections = std::vector<core::Section> { { 0.0, 300.0, core::SectionLabel::chorus } };
    db.saveCorrection (id, corr);

    db.saveAnalysis (id, makeAnalysis (125.0, 4, 0.7));   // re-analysis
    a = db.analysis (id);
    REQUIRE (a->bpm == 128.0);
    REQUIRE (a->key == core::MusicalKey { 9, true });
    REQUIRE (a->sections.size() == 1);
    REQUIRE (a->sections[0].userEdited);
    REQUIRE (db.rawAnalysis (id)->bpm == 125.0);
    REQUIRE (db.track (id)->bpm == 128.0);

    db.clearCorrection (id);
    REQUIRE (db.analysis (id)->bpm == 125.0);
}

TEST_CASE ("Playlists (LIB-10)", "[data][playlists]")
{
    LibraryDatabase db (":memory:");
    const auto t1 = db.upsertTrack (makeTrack ("/m/1.mp3", "1", "x", "House", 100));
    const auto t2 = db.upsertTrack (makeTrack ("/m/2.mp3", "2", "x", "House", 200));
    const auto t3 = db.upsertTrack (makeTrack ("/m/3.mp3", "3", "x", "House", 300));
    const auto p = db.createPlaylist ("Warm-up");
    db.appendToPlaylist (p, { t1, t2, t3 });
    db.appendToPlaylist (p, { t1 });   // duplicates allowed
    REQUIRE (db.playlistTrackIds (p) == std::vector<std::int64_t> { t1, t2, t3, t1 });

    db.movePlaylistItem (p, 2, 0);
    REQUIRE (db.playlistTrackIds (p) == std::vector<std::int64_t> { t3, t1, t2, t1 });
    db.removeFromPlaylist (p, 3);
    REQUIRE (db.playlistTrackIds (p) == std::vector<std::int64_t> { t3, t1, t2 });

    TrackQuery q;
    q.playlistId = p;
    const auto rows = db.tracks (q);
    REQUIRE (rows.size() == 3);
    REQUIRE (rows[0].id == t3);

    db.renamePlaylist (p, "Opening");
    auto lists = db.playlists();
    REQUIRE (lists.size() == 1);
    REQUIRE (lists[0].name == "Opening");
    REQUIRE (lists[0].trackCount == 3);
    REQUIRE_THAT (lists[0].totalSeconds, WithinAbs (600.0, 1e-9));

    db.removeTrack (t1);   // positions stay contiguous
    REQUIRE (db.playlistTrackIds (p) == std::vector<std::int64_t> { t3, t2 });
    db.deletePlaylist (p);
    REQUIRE (db.playlists().empty());
    REQUIRE (db.trackCount() == 2);
}

TEST_CASE ("Duplicates, missing files, relocation, recently played, cues (LIB-06/07/11, MIX-14)", "[data][library]")
{
    LibraryDatabase db (":memory:");
    const auto a = db.upsertTrack (makeTrack ("/m/a.mp3", "Song", "Artist", "Pop", 200.0, "hash1"));
    const auto b = db.upsertTrack (makeTrack ("/backup/a.mp3", "Song", "Artist", "Pop", 200.0, "hash1"));
    const auto c = db.upsertTrack (makeTrack ("/m/a.flac", "Song", "Artist feat. Guest", "Pop", 201.0, "hash2"));
    const auto d = db.upsertTrack (makeTrack ("/m/d.mp3", "Song (Extended Mix)", "Artist", "Pop", 400.0, "hash3"));

    const auto dupes = db.duplicateGroups();
    REQUIRE (dupes.size() == 1);
    REQUIRE (dupes[0] == std::vector<std::int64_t> { a, b });
    const auto probable = db.probableDuplicateGroups();
    REQUIRE (probable.size() == 1);
    REQUIRE (probable[0] == std::vector<std::int64_t> { a, b, c });
    REQUIRE (db.tracksWithHash ("hash3").front().id == d);

    db.setStatus (a, TrackStatus::missing);
    TrackQuery missing;
    missing.status = TrackStatus::missing;
    REQUIRE (db.tracks (missing).size() == 1);
    db.relocate (a, "/new/place/a.mp3");
    REQUIRE (db.track (a)->status == TrackStatus::ok);
    REQUIRE (db.track (a)->filePath == "/new/place/a.mp3");

    db.markPlayed (c);
    db.markPlayed (c);
    REQUIRE (db.track (c)->playCount == 2);
    const auto recent = db.recentlyPlayed (10);
    REQUIRE (recent.size() == 1);
    REQUIRE (recent[0].id == c);

    db.setCuePoint (a, { 0, 12.5, "" });
    db.setCuePoint (a, { 1, 30.0, "Drop" });
    db.setCuePoint (a, { 1, 31.0, "Drop!" });
    const auto cues = db.cuePoints (a);
    REQUIRE (cues.size() == 2);
    REQUIRE (cues[1].time == 31.0);
    REQUIRE (cues[1].label == "Drop!");
    db.removeCuePoint (a, 0);
    REQUIRE (db.cuePoints (a).size() == 1);

    db.setRating (a, 9);
    REQUIRE (db.track (a)->rating == 5);

    db.deleteHistoryAndFeedback();
    REQUIRE (db.recentlyPlayed (10).empty());
}

TEST_CASE ("Watch folders and settings", "[data][library]")
{
    LibraryDatabase db (":memory:");
    const auto id = db.addWatchFolder ("/music", true);
    REQUIRE (db.addWatchFolder ("/music", false) == id);
    auto folders = db.watchFolders();
    REQUIRE (folders.size() == 1);
    REQUIRE_FALSE (folders[0].recursive);
    db.markFolderScanned (id);
    REQUIRE_FALSE (db.watchFolders()[0].lastScanAt.empty());
    db.removeWatchFolder (id);
    REQUIRE (db.watchFolders().empty());

    db.setSetting ("ui.mode", "beginner");
    REQUIRE (db.setting ("ui.mode") == "beginner");
    REQUIRE (db.setting ("missing", "fallback") == "fallback");
    REQUIRE (normaliseForMatching ("Daft  Punk feat. X") == "daft punk");
}

TEST_CASE ("Sessions, transitions and feedback are recorded and can be deleted", "[data][history]")
{
    LibraryDatabase db (":memory:");
    const auto a = db.upsertTrack (makeTrack ("/m/a.mp3", "Alpha", "One"));
    const auto b = db.upsertTrack (makeTrack ("/m/b.mp3", "Beta", "Two"));

    const auto session = db.startSession ("autopilot", "1 hour deep house");
    const auto st1 = db.addSessionTrack (session, a, "ai");
    const auto st2 = db.addSessionTrack (session, b, "user");
    db.endSessionTrack (st1, false);
    db.endSessionTrack (st2, true);
    db.addSessionOverride (session);

    TransitionRecord t;
    t.sessionId = session;
    t.outgoingTrackId = a;
    t.incomingTrackId = b;
    t.exitSeconds = 200.0;
    t.durationSeconds = 30.0;
    t.technique = "bass-swap blend";
    t.score = 82.0;
    t.explanation = "keys match";
    const auto tid = db.addTransition (t);
    db.setTransitionStatus (tid, "done");
    db.rateTransition (tid, 5);   // clamped to +1
    db.addFeedback ("skip", "track", b);

    const auto sessions = db.sessions();
    REQUIRE (sessions.size() == 1);
    CHECK (sessions[0].mode == "autopilot");
    CHECK (sessions[0].trackCount == 2);
    CHECK (sessions[0].userOverrides == 1);
    db.endSession (session);
    CHECK_FALSE (db.sessions()[0].endedAt.empty());

    const auto tracks = db.sessionTracks (session);
    REQUIRE (tracks.size() == 2);
    CHECK (tracks[0].position == 1);
    CHECK (tracks[0].title == "Alpha");
    CHECK (tracks[1].skipped);
    CHECK (tracks[1].chosenBy == "user");

    const auto ts = db.transitions (session);
    REQUIRE (ts.size() == 1);
    CHECK (ts[0].status == "done");
    CHECK (ts[0].technique == "bass-swap blend");
    REQUIRE (ts[0].rating);
    CHECK (*ts[0].rating == 1);
    CHECK (db.feedback().size() == 1);

    db.deleteHistoryAndFeedback();
    CHECK (db.sessions().empty());
    CHECK (db.feedback().empty());
}
