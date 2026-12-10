#include "../audio/TestSignals.h"

#include "aidj/control/AnalysisService.h"
#include "aidj/control/DeckController.h"
#include "aidj/control/LibraryScanner.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using namespace aidj;
using Catch::Matchers::WithinAbs;

namespace
{
struct Env
{
    Env()
    {
        paths = control::AppPaths::inFolder (tmp.dir.getChildFile ("app"));
        music = tmp.dir.getChildFile ("music");
        music.createDirectory();
    }

    juce::File writeSine (const juce::String& relative, double seconds = 1.0, double freq = 440.0)
    {
        auto f = music.getChildFile (relative);
        f.getParentDirectory().createDirectory();
        juce::WavAudioFormat wav;
        REQUIRE (test::writeSineFile (f, wav, 44100.0, 2, seconds, freq, 0.5f));
        return f;
    }

    void waitIdle (control::LibraryScanner& scanner)
    {
        for (int i = 0; i < 400 && (scanner.isBusy() || ! settled); ++i)
        {
            juce::Thread::sleep (25);
            if (i > 4)
                settled = true;
        }
        while (scanner.isBusy())
            juce::Thread::sleep (25);
    }

    juce::ScopedJuceInitialiser_GUI juceInit;
    test::TempDir tmp;
    control::AppPaths paths;
    juce::File music;
    bool settled = false;
};
} // namespace

TEST_CASE ("Scanner imports a folder, reads tags, finds new files, missing and moved files", "[control][scanner]")
{
    Env env;
    env.writeSine ("Artist One - First Song.wav");
    env.writeSine ("sub/02 - Artist Two - Second.wav", 1.5);
    env.music.getChildFile ("notes.txt").replaceWithText ("not audio");

    control::LibraryScanner scanner (env.paths);
    scanner.importFolder (env.music, true, true);
    env.waitIdle (scanner);

    data::LibraryDatabase db (control::toStdPath (env.paths.databaseFile()));
    REQUIRE (db.trackCount() == 2);
    const auto all = db.tracks ({});
    REQUIRE (all[0].artist == "Artist One");
    REQUIRE (all[0].title == "First Song");
    REQUIRE (all[1].artist == "Artist Two");
    REQUIRE_THAT (all[1].durationSeconds, WithinAbs (1.5, 0.01));
    REQUIRE (all[0].contentHash.size() == 16);
    REQUIRE (db.watchFolders().size() == 1);
    REQUIRE (db.tracksNeedingAnalysis().size() == 2);
    REQUIRE (scanner.lastReport().added == 2);

    // LIB-15: a new file in the watched folder is picked up by a rescan.
    env.writeSine ("Artist Three - Third.wav", 0.5, 660.0);
    scanner.rescanAll();
    env.settled = false;
    env.waitIdle (scanner);
    REQUIRE (db.trackCount() == 3);

    // LIB-07: a moved file keeps its identity; a deleted file is flagged missing.
    const auto first = env.music.getChildFile ("Artist One - First Song.wav");
    const auto moved = env.tmp.dir.getChildFile ("elsewhere/First.wav");
    moved.getParentDirectory().createDirectory();
    REQUIRE (first.moveFileTo (moved));
    env.music.getChildFile ("Artist Three - Third.wav").deleteFile();
    scanner.rescanAll();
    env.settled = false;
    env.waitIdle (scanner);
    data::TrackQuery missing;
    missing.status = data::TrackStatus::missing;
    REQUIRE (db.tracks (missing).size() == 2);

    scanner.importFiles ({ moved });
    env.settled = false;
    env.waitIdle (scanner);
    REQUIRE (db.trackCount() == 3);   // relinked, not duplicated
    REQUIRE (db.tracks (missing).size() == 1);
    REQUIRE (scanner.lastReport().relinked == 1);
}

TEST_CASE ("Import never modifies the original files", "[control][scanner]")
{
    Env env;
    const auto f = env.writeSine ("Untouched.wav");
    juce::MemoryBlock before, after;
    REQUIRE (f.loadFileAsData (before));
    const auto modified = f.getLastModificationTime();
    control::LibraryScanner scanner (env.paths);
    data::LibraryDatabase db (control::toStdPath (env.paths.databaseFile()));
    control::ScanReport report;
    REQUIRE (scanner.importOne (db, f, report) > 0);
    REQUIRE (f.loadFileAsData (after));
    REQUIRE (after == before);
    REQUIRE (f.getLastModificationTime() == modified);

    // Unreadable files are recorded, not fatal.
    auto bad = env.music.getChildFile ("broken.wav");
    bad.replaceWithText ("RIFF garbage");
    REQUIRE (scanner.importOne (db, bad, report) > 0);
    REQUIRE (db.trackByPath (bad.getFullPathName().toStdString())->status == data::TrackStatus::unreadable);
}

TEST_CASE ("Deck controller: cue, hot cues, beat loops, beat jump and sync use the beat grid", "[control][deck]")
{
    Env env;
    data::LibraryDatabase db (":memory:");
    control::TrackLoadService loader (1);
    audio::AudioEngine engine;
    engine.prepareToPlay (512, 48000.0);

    data::TrackRecord rec;
    rec.filePath = "/virtual/clicks.wav";
    rec.title = "Clicks";
    rec.durationSeconds = 30.0;
    const auto id = db.upsertTrack (rec);
    core::TrackAnalysis a;
    a.status = core::AnalysisStatus::done;
    a.bpm = 120.0;
    a.firstDownbeat = 0.25;
    a.beats = core::makeBeatGrid (120.0, 0.25, 30.0);
    for (std::size_t i = 0; i < a.beats.size(); i += 4)
        a.downbeats.push_back (a.beats[i]);
    db.saveAnalysis (id, a);

    control::DeckController deck (0, engine, db, loader);
    REQUIRE (deck.loadDecoded (id, test::clickTrack (30.0, 120.0, 0.25)).isEmpty());
    REQUIRE (deck.bpm() == 120.0);
    REQUIRE_THAT (deck.cuePoint(), WithinAbs (0.25, 1e-9));   // defaults to the first downbeat
    test::render (engine, 0.05, 48000.0);
    REQUIRE_THAT (engine.snapshot (0).positionSeconds, WithinAbs (0.25, 1e-3));
    REQUIRE_THAT (engine.snapshot (0).gridBpm, WithinAbs (120.0, 1e-9));

    deck.play();
    test::render (engine, 1.6, 48000.0);
    REQUIRE (db.track (id)->playCount == 1);

    deck.beatLoop (4);   // 2 seconds from the current beat (1.75 s)
    test::render (engine, 0.05, 48000.0);
    auto s = engine.snapshot (0);
    REQUIRE (s.looping);
    REQUIRE_THAT (s.loopStart, WithinAbs (1.75, 1e-6));
    REQUIRE_THAT (s.loopEnd, WithinAbs (3.75, 1e-6));
    deck.halveLoop();
    test::render (engine, 0.05, 48000.0);
    REQUIRE_THAT (engine.snapshot (0).loopEnd, WithinAbs (2.75, 1e-6));
    deck.exitLoop();

    deck.triggerHotCue (1);   // set at the nearest beat
    REQUIRE (deck.hotCue (1).has_value());
    REQUIRE (std::fmod (*deck.hotCue (1) - 0.25, 0.5) < 1e-6);
    REQUIRE (db.cuePoints (id).size() == 1);

    deck.beatJump (8);   // +4 s
    const auto before = engine.snapshot (0).positionSeconds;
    test::render (engine, 0.05, 48000.0);
    REQUIRE (engine.snapshot (0).positionSeconds > before + 3.5);

    deck.cue();   // playing -> back to cue, paused
    test::render (engine, 0.1, 48000.0);
    s = engine.snapshot (0);
    REQUIRE_FALSE (s.playing);
    REQUIRE_THAT (s.positionSeconds, WithinAbs (0.25, 1e-3));

    deck.setTempoPercent (5.0);
    test::render (engine, 0.02, 48000.0);
    REQUIRE_THAT (engine.snapshot (0).tempoRatio, WithinAbs (1.05, 1e-9));
}

TEST_CASE ("Analysis service analyses an imported file and stores the beat grid", "[control][analysis]")
{
    Env env;
    // 30 s click track at 125 BPM written to disk as a WAV.
    const auto clicks = test::clickTrack (30.0, 125.0, 0.2);
    auto file = env.music.getChildFile ("clicks.wav");
    {
        juce::WavAudioFormat wav;
        auto stream = file.createOutputStream();
        REQUIRE (stream != nullptr);
        std::unique_ptr<juce::OutputStream> out (stream.release());
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions {}.withSampleRate (clicks->sampleRate)
                                                    .withNumChannels (2).withBitsPerSample (16));
        REQUIRE (writer != nullptr);
        const float* chans[] = { clicks->left.data(), clicks->right.data() };
        REQUIRE (writer->writeFromFloatArrays (chans, 2, static_cast<int> (clicks->numFrames)));
    }

    data::LibraryDatabase db (control::toStdPath (env.paths.databaseFile()));
    control::LibraryScanner scanner (env.paths);
    control::ScanReport report;
    const auto id = scanner.importOne (db, file, report);
    REQUIRE (id != 0);
    REQUIRE (db.tracksNeedingAnalysis (0).size() == 1);

    audio::TrackLoader loader;
    double lastProgress = 0.0;
    REQUIRE (control::AnalysisService::analyseTrack (db, loader, id, nullptr, [&] (double p) { lastProgress = p; }));
    CHECK (lastProgress == 1.0);
    const auto a = db.analysis (id);
    REQUIRE (a.has_value());
    CHECK (a->status == core::AnalysisStatus::done);
    CHECK_THAT (a->bpm, WithinAbs (125.0, 0.05));
    CHECK (a->modelVersions.find ("beats=") != std::string::npos);
    // The library row shows the analysed BPM and the track leaves the queue.
    CHECK_THAT (db.track (id)->bpm, WithinAbs (125.0, 0.05));
    CHECK (db.tracksNeedingAnalysis (0).empty());

    // Too-short files fail honestly instead of producing a made-up grid.
    const auto shortFile = env.writeSine ("short.wav", 1.0);
    const auto shortId = scanner.importOne (db, shortFile, report);
    REQUIRE (shortId != 0);
    CHECK_FALSE (control::AnalysisService::analyseTrack (db, loader, shortId));
    CHECK (db.analysis (shortId).value_or (core::TrackAnalysis {}).status != core::AnalysisStatus::done);
}

TEST_CASE ("Beat-grid corrections on a deck are stored and survive reloading", "[control][analysis]")
{
    Env env;
    data::LibraryDatabase db (control::toStdPath (env.paths.databaseFile()));
    audio::AudioEngine engine;
    engine.prepareToPlay (512, 44100.0);
    control::TrackLoadService loader;
    control::DeckController deck (0, engine, db, loader);

    data::TrackRecord rec;
    rec.filePath = env.music.getChildFile ("x.wav").getFullPathName().toStdString();
    rec.durationSeconds = 30.0;
    const auto id = db.upsertTrack (rec);
    core::TrackAnalysis a;
    a.status = core::AnalysisStatus::done;
    a.bpm = 70.0;
    a.beats = core::makeBeatGrid (70.0, 0.1, 30.0);
    a.firstDownbeat = 0.1;
    db.saveAnalysis (id, a);

    REQUIRE (deck.loadDecoded (id, test::clickTrack (30.0, 140.0, 0.1)).isEmpty());
    REQUIRE (deck.analysis() != nullptr);
    CHECK_THAT (deck.bpm(), WithinAbs (70.0, 1e-9));
    deck.scaleBpm (2.0);   // the user fixes a half-time detection
    CHECK_THAT (deck.bpm(), WithinAbs (140.0, 1e-9));
    deck.setDownbeatAt (0.53);   // nearest beat at 140 BPM from 0.1 is 0.5286
    CHECK_THAT (deck.analysis()->firstDownbeat, WithinAbs (0.1 + 60.0 / 140.0, 1e-3));

    // A fresh read from the database applies the stored correction.
    const auto stored = db.analysis (id);
    CHECK_THAT (stored->bpm, WithinAbs (140.0, 1e-9));
    deck.resetGrid();
    CHECK_THAT (deck.bpm(), WithinAbs (70.0, 1e-9));
}
