#include "../audio/TestSignals.h"

#include "aidj/analysis/DemoTrack.h"
#include "aidj/control/AnalysisService.h"
#include "aidj/control/AutoDj.h"
#include "aidj/control/MidiMapping.h"
#include "aidj/control/MusicServices.h"
#include "aidj/control/SessionReport.h"
#include "aidj/control/UpdateCheck.h"
#include "aidj/control/DemoLibrary.h"
#include "aidj/control/DeckController.h"
#include "aidj/control/LibraryScanner.h"

#include <set>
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

namespace
{
juce::File writeDemo (const juce::File& file, double bpm, int rootMidi, bool minor, std::uint32_t seed)
{
    analysis::DemoTrackSpec spec;
    spec.bpm = bpm;
    spec.rootMidi = rootMidi;
    spec.minor = minor;
    spec.seed = seed;
    spec.sections = analysis::shortDemoStructure();
    const auto mono = analysis::renderDemoTrack (spec);
    juce::AudioBuffer<float> buf (2, static_cast<int> (mono.size()));
    for (int ch = 0; ch < 2; ++ch)
        std::copy (mono.begin(), mono.end(), buf.getWritePointer (ch));
    juce::WavAudioFormat wav;
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> os (file.createOutputStream().release());
    REQUIRE (os != nullptr);
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os, juce::AudioFormatWriterOptions {}
                                                                              .withSampleRate (44100.0)
                                                                              .withNumChannels (2)
                                                                              .withBitsPerSample (16)));
    REQUIRE (w != nullptr);
    REQUIRE (w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples()));
    return file;
}
} // namespace

TEST_CASE ("Autopilot plays a session: picks tracks, beat-matches transitions and records history", "[control][autodj]")
{
    Env env;
    data::LibraryDatabase db (control::toStdPath (env.paths.databaseFile()));
    control::LibraryScanner scanner (env.paths);
    control::ScanReport report;
    audio::TrackLoader decoder;
    const std::array<std::tuple<const char*, double, int, bool>, 3> demos { {
        { "Demo A.wav", 126.0, 57, true }, { "Demo B.wav", 128.0, 60, false }, { "Demo C.wav", 124.0, 52, true } } };
    std::uint32_t seed = 1;
    for (const auto& [name, bpm, root, minor] : demos)
    {
        const auto f = writeDemo (env.music.getChildFile (name), bpm, root, minor, seed++);
        const auto id = scanner.importOne (db, f, report);
        REQUIRE (id != 0);
        REQUIRE (control::AnalysisService::analyseTrack (db, decoder, id));
    }

    audio::AudioEngine engine;
    const double sr = 44100.0;
    const int block = 512;
    engine.prepareToPlay (block, sr);
    control::TrackLoadService loader;
    control::DeckController deckA (0, engine, db, loader), deckB (1, engine, db, loader);
    control::AutoDj dj (engine, db, loader, { &deckA, &deckB });
    dj.setSynchronousLoading (true);

    const auto error = dj.start (brain::parseSessionRequest ("20 minutes of house, long blends"), control::DjMode::autopilot, 7);
    REQUIRE (error.empty());
    juce::AudioBuffer<float> buffer (2, block);
    std::vector<float> rmsPerSecond;
    double acc = 0.0;
    int accN = 0;
    double worstPhaseError = 0.0;
    int mixingBlocks = 0;
    std::int64_t lastPhaseLog = 0;
    for (std::int64_t i = 0; i < static_cast<std::int64_t> (12 * 60 * sr / block); ++i)
    {
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, block));
        for (int k = 0; k < block; ++k)
        {
            acc += static_cast<double> (buffer.getSample (0, k)) * buffer.getSample (0, k);
            if (++accN == static_cast<int> (sr))
            {
                rmsPerSecond.push_back (static_cast<float> (std::sqrt (acc / accN)));
                acc = 0.0;
                accN = 0;
            }
        }
        if (i % 4 == 0)
        {
            dj.tick();
            const auto a = engine.snapshot (0), b = engine.snapshot (1);
            if (a.playing && b.playing && a.gridBpm > 0.0 && b.gridBpm > 0.0)
            {
                // Both decks audible together: their beats must line up (sync settles within a beat).
                ++mixingBlocks;
                if (i - lastPhaseLog > 0)
                {
                    auto d = a.beatPhase - b.beatPhase;
                    d -= std::round (d);
                    if (mixingBlocks > 20)
                        worstPhaseError = std::max (worstPhaseError, std::abs (d));
                    // Tempo faders match exactly; the effective rate may differ briefly while sync corrects phase.
                    CHECK (std::abs (a.gridBpm * a.tempoRatio - b.gridBpm * b.tempoRatio) < 0.02);
                    CHECK (std::abs (a.effectiveBpm - b.effectiveBpm) < 0.5);
                }
            }
        }
        if (dj.status().transitionsDone >= 2 || dj.status().phase == control::AutoDjStatus::Phase::idle)
            break;
    }

    const auto& st = dj.status();
    INFO (st.message);
    CHECK (st.transitionsDone >= 2);
    CHECK (st.tracksPlayed >= 3);
    CHECK (mixingBlocks > 0);
    CHECK (worstPhaseError < 0.03);   // beats within 3 % of a beat (~14 ms at 128 BPM)

    // The music never stopped: no silent second after the first one.
    for (std::size_t s = 1; s < rmsPerSecond.size(); ++s)
    {
        INFO ("second " << s);
        CHECK (rmsPerSecond[s] > 0.01f);
    }

    // History was recorded.
    const auto sessions = db.sessions();
    REQUIRE (sessions.size() == 1);
    const auto tracks = db.sessionTracks (sessions[0].id);
    CHECK (tracks.size() >= 3);
    const auto transitions = db.transitions (sessions[0].id);
    REQUIRE (transitions.size() >= 2);
    CHECK (transitions[0].status == "done");
    CHECK_FALSE (transitions[0].explanation.empty());
    CHECK (transitions[0].technique == "bass-swap blend");
    // Three different tracks: nothing repeated.
    CHECK (tracks[0].trackId != tracks[1].trackId);
    CHECK (tracks[1].trackId != tracks[2].trackId);
    CHECK (tracks[0].trackId != tracks[2].trackId);

    dj.emergencyStop();
    CHECK (dj.status().phase == control::AutoDjStatus::Phase::stopped);
    CHECK_FALSE (dj.active());
}

namespace
{
/** Library track + analysis for an in-memory click track with a given section layout. */
std::pair<brain::Candidate, std::shared_ptr<const audio::DecodedTrack>>
makeClickCandidate (data::LibraryDatabase& db, std::int64_t& nextName, double bpm, const std::string& genre,
                    std::vector<std::pair<core::SectionLabel, int>> layout)
{
    const auto bar = 4 * 60.0 / bpm;
    core::TrackAnalysis a;
    a.status = core::AnalysisStatus::done;
    a.bpm = bpm;
    a.bpmConfidence = 0.9;
    a.tempoStability = 1.0;
    a.key = core::MusicalKey { 9, true };
    a.keyConfidence = 0.6;
    a.energy = 0.7;
    double t = 0.0;
    for (const auto& [label, bars] : layout)
    {
        a.sections.push_back ({ t, t + bars * bar, label, 0.8, 0.7, 0.0, bars });
        t += bars * bar;
    }
    a.beats = core::makeBeatGrid (bpm, 0.0, t);
    a.firstDownbeat = 0.0;
    for (std::size_t i = 0; i < a.beats.size(); i += 4)
        a.downbeats.push_back (a.beats[i]);
    a.energyCurve.assign (static_cast<std::size_t> (t), 0.7f);
    a.mixPoints.push_back ({ 0.0, core::MixPointKind::entry, a.sections.front().label, 0.9, 0.5, false, 16, "Start of the intro" });
    a.mixPoints.push_back ({ a.sections.back().start, core::MixPointKind::exit, a.sections.back().label, 0.9, 0.5, false,
                             a.sections.back().bars, "Start of the outro" });

    data::TrackRecord rec;
    rec.filePath = "/virtual/click" + std::to_string (++nextName) + ".wav";
    rec.title = "Click " + std::to_string (nextName);
    rec.durationSeconds = t;
    rec.genreTag = genre;
    const auto id = db.upsertTrack (rec);
    db.saveAnalysis (id, a);

    brain::Candidate c;
    c.id = id;
    c.title = rec.title;
    c.genre = genre;
    c.durationSeconds = t;
    c.analysis = std::make_shared<const core::TrackAnalysis> (*db.analysis (id));
    return { c, test::clickTrack (t, bpm, 0.0) };
}

struct ScriptRun
{
    bool outgoingStopped = false, incomingPlaying = false;
    double worstPhase = 0.0;
    float quietest = 1.0f;   // lowest RMS over any 0.5 s window while the music should be playing
    double outgoingMaxPos = 0.0;
};

ScriptRun runPlan (audio::AudioEngine& engine, const brain::TransitionPlan& plan, double seconds)
{
    for (const auto& c : plan.setup)
        REQUIRE (engine.post (c) == core::CommandError::none);
    auto script = plan.script;
    REQUIRE (engine.submitScript (script).empty());
    ScriptRun r;
    const double sr = 44100.0;
    const int block = 512;
    juce::AudioBuffer<float> buffer (2, block);
    double acc = 0.0;
    int n = 0;
    for (int i = 0; i < static_cast<int> (seconds * sr / block); ++i)
    {
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, block));
        for (int k = 0; k < block; ++k)
        {
            acc += static_cast<double> (buffer.getSample (0, k)) * buffer.getSample (0, k);
            if (++n == static_cast<int> (sr / 2))
            {
                r.quietest = std::min (r.quietest, static_cast<float> (std::sqrt (acc / n)));
                acc = 0.0;
                n = 0;
            }
        }
        const auto a = engine.snapshot (0), b = engine.snapshot (1);
        r.outgoingMaxPos = std::max (r.outgoingMaxPos, a.positionSeconds);
        if (a.playing && b.playing)
        {
            auto d = a.beatPhase - b.beatPhase;
            d -= std::round (d);
            r.worstPhase = std::max (r.worstPhase, std::abs (d));
        }
        if (! a.playing && b.playing && engine.masterSnapshot().scriptStepsDone >= 2)
        {
            r.outgoingStopped = true;
            r.incomingPlaying = true;
        }
    }
    return r;
}
} // namespace

TEST_CASE ("Advanced transitions run through the real engine: loop-out and build-up into the drop", "[control][advanced]")
{
    using L = core::SectionLabel;
    Env env;
    data::LibraryDatabase db (control::toStdPath (env.paths.databaseFile()));
    audio::AudioEngine engine;
    engine.prepareToPlay (512, 44100.0);
    control::TrackLoadService loader;
    control::DeckController deckA (0, engine, db, loader), deckB (1, engine, db, loader);
    std::int64_t names = 0;

    SECTION ("loop-out: the outgoing ending loops on the beat until the blend is done")
    {
        auto [a, audioA] = makeClickCandidate (db, names, 124.0, "house",
                                               { { L::intro, 16 }, { L::drop, 32 }, { L::breakdown, 8 }, { L::drop, 16 }, { L::outro, 2 } });
        auto [b, audioB] = makeClickCandidate (db, names, 126.0, "house",
                                               { { L::intro, 16 }, { L::drop, 32 }, { L::breakdown, 8 }, { L::drop, 16 }, { L::outro, 16 } });
        REQUIRE (deckA.loadDecoded (a.id, audioA).isEmpty());
        REQUIRE (deckB.loadDecoded (b.id, audioB).isEmpty());
        const auto from = a.durationSeconds - 24.0;
        deckA.seek (from);
        deckA.play();
        brain::TransitionRequest req;
        req.from = &a;
        req.to = &b;
        req.fromPosition = from;
        const auto plan = brain::planTransition (req);
        REQUIRE (plan.ok());
        REQUIRE (plan.technique == brain::TransitionTechnique::loopOut);
        const auto r = runPlan (engine, plan, 60.0);
        CHECK (r.outgoingStopped);
        CHECK (r.incomingPlaying);
        CHECK (r.outgoingMaxPos < a.durationSeconds - 0.01);   // never ran off the end: it looped
        CHECK (r.worstPhase < 0.03);
        CHECK (r.quietest > 0.01f);
    }

    SECTION ("build-up into the drop: the incoming drop lands as the outgoing drop ends")
    {
        const std::vector<std::pair<L, int>> layout { { L::intro, 16 }, { L::buildup, 8 }, { L::drop, 16 }, { L::outro, 16 } };
        auto [a, audioA] = makeClickCandidate (db, names, 174.0, "drum and bass", layout);
        auto [b, audioB] = makeClickCandidate (db, names, 172.0, "drum and bass", layout);
        REQUIRE (deckA.loadDecoded (a.id, audioA).isEmpty());
        REQUIRE (deckB.loadDecoded (b.id, audioB).isEmpty());
        const auto from = a.analysis->sections[2].start;   // start of the drop
        deckA.seek (from);
        deckA.play();
        brain::TransitionRequest req;
        req.from = &a;
        req.to = &b;
        req.fromPosition = from;
        const auto plan = brain::planTransition (req);
        REQUIRE (plan.ok());
        REQUIRE (plan.technique == brain::TransitionTechnique::buildToDrop);
        const auto r = runPlan (engine, plan, 40.0);
        CHECK (r.outgoingStopped);
        CHECK (r.worstPhase < 0.03);
        CHECK (r.quietest > 0.01f);
        // The outgoing deck stopped at the end of its drop; the incoming is past the start of its drop.
        CHECK_THAT (engine.snapshot (0).positionSeconds, WithinAbs (a.analysis->sections[2].end, 0.1));
        CHECK (engine.snapshot (1).positionSeconds > b.analysis->sections[2].start);
    }
}

TEST_CASE ("Switching between Manual, Autopilot and Co-pilot never interrupts the music", "[control][modes]")
{
    Env env;
    data::LibraryDatabase db (control::toStdPath (env.paths.databaseFile()));
    control::LibraryScanner scanner (env.paths);
    control::ScanReport report;
    audio::TrackLoader decoder;
    std::vector<std::int64_t> ids;
    for (const auto& f : control::writeDemoLibrary (env.music, 3, true))
    {
        const auto id = scanner.importOne (db, f, report);
        REQUIRE (control::AnalysisService::analyseTrack (db, decoder, id));
        ids.push_back (id);
    }

    audio::AudioEngine engine;
    const double sr = 44100.0;
    const int block = 512;
    engine.prepareToPlay (block, sr);
    control::TrackLoadService loader;
    control::DeckController deckA (0, engine, db, loader), deckB (1, engine, db, loader);
    control::AutoDj dj (engine, db, loader, { &deckA, &deckB });
    dj.setSynchronousLoading (true);

    juce::AudioBuffer<float> buffer (2, block);
    float quietest = 1.0f;
    double acc = 0.0;
    int accN = 0;
    auto renderSeconds = [&] (double seconds, const std::function<bool()>& until = {}) {
        for (int i = 0; i < static_cast<int> (seconds * sr / block); ++i)
        {
            engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, block));
            for (int k = 0; k < block; ++k)
            {
                acc += static_cast<double> (buffer.getSample (0, k)) * buffer.getSample (0, k);
                if (++accN == static_cast<int> (sr / 2))
                {
                    quietest = std::min (quietest, static_cast<float> (std::sqrt (acc / accN)));
                    acc = 0.0;
                    accN = 0;
                }
            }
            if (i % 4 == 0)
                dj.tick();
            if (until && until())
                return true;
        }
        return false;
    };

    SECTION ("manual -> Autopilot -> Co-pilot -> Autopilot -> manual during a mix")
    {
        // Manual: the user is playing track 1 on deck A.
        auto first = loader.decodeNow (juce::File (juce::String (db.track (ids[0])->filePath)));
        REQUIRE (deckA.loadDecoded (ids[0], first.track).isEmpty());
        deckA.play();
        renderSeconds (5.0);
        const auto before = engine.snapshot (0).positionSeconds;

        // Autopilot takes over the playing deck: no restart, no gap.
        REQUIRE (dj.start (brain::parseSessionRequest ("30 minutes house"), control::DjMode::autopilot, 3).empty());
        CHECK (dj.status().currentDeck == 0);
        CHECK (dj.status().currentId == ids[0]);
        renderSeconds (0.5);
        CHECK (engine.snapshot (0).playing);
        CHECK (engine.snapshot (0).positionSeconds > before);
        CHECK (dj.status().phase == control::AutoDjStatus::Phase::armed);

        // Co-pilot: the planned mix is withdrawn and becomes a suggestion; the music continues.
        dj.setMode (control::DjMode::copilot);
        CHECK (dj.status().phase == control::AutoDjStatus::Phase::awaitingApproval);
        CHECK (engine.snapshot (0).playing);
        renderSeconds (2.0);
        dj.approveNext();
        CHECK (dj.status().phase == control::AutoDjStatus::Phase::armed);

        // Back to Autopilot, then wait for the mix to start and switch to manual in the middle.
        dj.setMode (control::DjMode::autopilot);
        REQUIRE (renderSeconds (200.0, [&] { return dj.status().phase == control::AutoDjStatus::Phase::mixing; }));
        renderSeconds (3.0);
        dj.stop (false);
        CHECK_FALSE (dj.active());
        // The engine finishes the transition on its own: deck B carries on, deck A stops.
        renderSeconds (40.0);
        CHECK (engine.snapshot (1).playing);
        CHECK_FALSE (engine.snapshot (0).playing);
        CHECK (quietest > 0.01f);
    }

    SECTION ("Co-pilot 'prepare': the AI cues the next track, the user mixes, the AI follows")
    {
        dj.setCopilotLevel (control::CopilotLevel::prepare);
        REQUIRE (dj.start (brain::parseSessionRequest ("30 minutes house"), control::DjMode::copilot, 5).empty());
        renderSeconds (1.0);
        const auto& st = dj.status();
        REQUIRE (st.currentDeck == 0);
        REQUIRE (st.nextId != 0);
        // Prepared on deck B, nothing scheduled.
        CHECK (deckB.trackId() == st.nextId);
        CHECK (engine.masterSnapshot().activeScriptId == 0);
        CHECK (st.transitionSummary.rfind ("Suggested:", 0) == 0);
        const auto suggested = st.nextId;

        // The user mixes: starts deck B, then stops deck A.
        deckB.play();
        renderSeconds (4.0);
        deckA.pause();
        renderSeconds (1.0);
        CHECK (dj.status().currentDeck == 1);
        CHECK (dj.status().currentId == suggested);
        CHECK (dj.status().transitionsDone == 1);
        CHECK (dj.status().nextId != 0);   // and suggests the following one
        const auto t = db.transitions (dj.status().sessionId);
        REQUIRE (t.size() == 1);
        CHECK (t[0].technique == "manual");
        CHECK (t[0].userOverride);
        CHECK (quietest > 0.01f);
    }

    SECTION ("A planned set is played in order, then the AI carries on by itself")
    {
        REQUIRE (dj.start (brain::parseSessionRequest ("30 minutes house"), control::DjMode::autopilot, 4, {}, { ids[2], ids[0] }).empty());
        renderSeconds (1.0);
        CHECK (dj.status().currentId == ids[2]);
        CHECK (dj.status().nextId == ids[0]);
        CHECK (dj.status().nextReason.find ("planned set") != std::string::npos);
        CHECK (dj.status().queued == 0);
        // Editing the queue mid-session re-plans the next track.
        dj.setQueue ({ ids[1] });
        renderSeconds (0.5);
        CHECK (dj.status().nextId == ids[1]);
        dj.stop (true);
    }

    SECTION ("Feedback: likes, skips and transition ratings are stored and learned")
    {
        REQUIRE (dj.start (brain::parseSessionRequest ("30 minutes house"), control::DjMode::autopilot, 9).empty());
        renderSeconds (1.0);
        const auto first = dj.status().currentId;
        REQUIRE (first != 0);
        dj.rateCurrent (true);
        CHECK (dj.preferences().signals() == 1);
        CHECK (dj.status().learning.find ("learned from 1") != std::string::npos);

        // "Not this one": skipped, and the AI mixes into the next track straight away.
        const auto nextId = dj.status().nextId;
        REQUIRE (nextId != 0);
        dj.skipCurrent();
        INFO ("phase " << control::toString (dj.status().phase) << " msg " << dj.status().message << " next " << dj.status().nextId << " cur " << dj.status().currentId);
        const bool switched = renderSeconds (90.0, [&] { return dj.status().currentId == nextId; });
        INFO ("after: phase " << control::toString (dj.status().phase) << " msg " << dj.status().message << " next " << dj.status().nextId << " cur " << dj.status().currentId << " trans " << dj.status().transitionSummary);
        REQUIRE (switched);
        bool sawSkip = false, sawLike = false;
        for (const auto& f : db.feedback())
        {
            sawSkip = sawSkip || (f.kind == "skip" && f.targetId == first);
            sawLike = sawLike || (f.kind == "like" && f.targetId == first);
        }
        CHECK (sawSkip);
        CHECK (sawLike);

        // Thumbs up for the transition that just happened.
        dj.rateLastTransition (true);
        const auto rated = db.ratedTransitions();
        REQUIRE (rated.size() == 1);
        CHECK (rated[0].rating == 1);
        CHECK (dj.preferences().signals() == 3);
        CHECK (quietest > 0.01f);
        const auto sid = dj.status().sessionId;
        dj.stop (true);

        // Session history report and CSV.
        const auto text = control::sessionReport (db, sid);
        CHECK (text.find ("Request: 30 minutes house") != std::string::npos);
        CHECK (text.find ("Tracks (2)") != std::string::npos);
        CHECK (text.find ("you rated it good") != std::string::npos);
        const auto csv = control::sessionCsv (db, sid);
        CHECK (std::count (csv.begin(), csv.end(), '\n') == 3);
        CHECK (csv.find (",1\n") != std::string::npos);   // the rating of the transition
        db.deleteSession (sid);
        CHECK (db.sessionTracks (sid).empty());
        CHECK (db.transitions (sid).empty());
    }
}

TEST_CASE ("MIDI learn, mapping and saved mappings", "[control][midi]")
{
    using control::MidiAction;
    using control::MidiEvent;
    control::MidiMap map;
    CHECK_FALSE (map.process ({ MidiEvent::Kind::controlChange, 1, 7, 100 }));

    // Learn: move the fader you want for deck B's volume.
    map.beginLearn (MidiAction::volume, 1);
    CHECK (map.isLearning());
    CHECK_FALSE (map.learn ({ MidiEvent::Kind::noteOff, 1, 40, 0 }));   // releases are ignored
    CHECK (map.learn ({ MidiEvent::Kind::controlChange, 2, 7, 90 }));
    CHECK_FALSE (map.isLearning());
    auto c = map.process ({ MidiEvent::Kind::controlChange, 2, 7, 127 });
    REQUIRE (c);
    CHECK (c->action == MidiAction::volume);
    CHECK (c->deck == 1);
    CHECK_THAT (c->value, WithinAbs (1.0, 1e-9));
    CHECK_FALSE (map.process ({ MidiEvent::Kind::controlChange, 1, 7, 127 }));   // other channel

    // Buttons act on press, not release; a note-on with velocity 0 is a release.
    map.beginLearn (MidiAction::playPause, 0);
    REQUIRE (map.learn ({ MidiEvent::Kind::noteOn, 1, 60, 127 }));
    c = map.process ({ MidiEvent::Kind::noteOn, 1, 60, 100 });
    REQUIRE (c);
    CHECK (c->press);
    CHECK_FALSE (map.process ({ MidiEvent::Kind::noteOn, 1, 60, 0 }));
    CHECK_FALSE (map.process ({ MidiEvent::Kind::noteOff, 1, 60, 0 }));
    CHECK (map.find (MidiAction::playPause, 0)->describe() == "Note C3 ch 1");

    // Jog wheels are relative (two's complement around 0).
    map.beginLearn (MidiAction::jog, 0);
    REQUIRE (map.learn ({ MidiEvent::Kind::controlChange, 1, 33, 1 }));
    CHECK (map.find (MidiAction::jog, 0)->relative);
    CHECK (map.process ({ MidiEvent::Kind::controlChange, 1, 33, 3 })->value > 0.0);
    CHECK (map.process ({ MidiEvent::Kind::controlChange, 1, 33, 125 })->value < 0.0);

    // One control, one action: learning the same button for another action moves it.
    map.beginLearn (MidiAction::aiMixNow, 0);
    REQUIRE (map.learn ({ MidiEvent::Kind::noteOn, 1, 60, 127 }));
    CHECK (map.find (MidiAction::playPause, 0) == nullptr);
    CHECK (map.process ({ MidiEvent::Kind::noteOn, 1, 60, 127 })->action == MidiAction::aiMixNow);

    // Save and load; broken lines are counted and skipped.
    const auto text = map.save();
    control::MidiMap other;
    CHECK (other.load (text + "nonsense line\nvolume 0 cc 99 7 0\n") == 2);
    CHECK (other.all().size() == map.all().size());
    CHECK (other.save() == text);
    other.clear (MidiAction::volume, 1);
    CHECK (other.find (MidiAction::volume, 1) == nullptr);
}

TEST_CASE ("Music services are listed honestly and credentials are never stored in plain text", "[control][services]")
{
    const auto& services = control::musicServices();
    REQUIRE_FALSE (services.empty());
    std::set<std::string> available;
    for (const auto& s : services)
    {
        CHECK_FALSE (s.detail.empty());
        if (s.status == control::MusicService::Status::available)
            available.insert (s.id);
        if (s.id == "drm")
            CHECK (s.status == control::MusicService::Status::notAvailable);   // DRM services never "work"
    }
    CHECK (available == std::set<std::string> { "local", "audius" });   // the others need the user's keys
#if defined(_WIN32)
    REQUIRE (control::CredentialStore::available());
    REQUIRE (control::CredentialStore::store ("test", "unit", "s3cret").empty());
    CHECK (control::CredentialStore::load ("test", "unit") == "s3cret");
    CHECK (control::CredentialStore::remove ("test", "unit"));
    CHECK (control::CredentialStore::load ("test", "unit").empty());
#else
    // Development builds: memory only for this run, nothing on disk.
    CHECK_FALSE (control::CredentialStore::available());
    CHECK (control::CredentialStore::store ("test", "unit", "s3cret").empty());
    CHECK (control::CredentialStore::load ("test", "unit") == "s3cret");
    CHECK (control::CredentialStore::remove ("test", "unit"));
    CHECK (control::CredentialStore::load ("test", "unit").empty());
#endif
}

TEST_CASE ("Update check: versions, manifests and safe links", "[control][updates]")
{
    using core::Version;
    REQUIRE (Version::parse ("1.2.3"));
    CHECK (Version::parse ("v1.2")->toString() == "1.2.0");
    CHECK (Version::parse ("1.2.3-rc.1")->preRelease == "rc.1");
    CHECK_FALSE (Version::parse ("1"));
    CHECK_FALSE (Version::parse ("one.two"));
    CHECK_FALSE (Version::parse ("1.2.3 extra"));
    CHECK (*Version::parse ("1.2.3-rc.1") < *Version::parse ("1.2.3"));
    CHECK (Version::parse ("1.10.0")->compare (*Version::parse ("1.9.9")) == 1);

    const auto current = *Version::parse ("1.0.0");
    auto r = control::evaluateUpdateManifest (R"({"version":"1.1.0","url":"https://example.org/setup.exe","sha256":"ab","notes":"New"})", current);
    CHECK (r.kind == control::UpdateCheckResult::Kind::updateAvailable);
    CHECK (r.info.notes == "New");
    r = control::evaluateUpdateManifest (R"({"version":"1.0.0","url":"https://example.org/setup.exe"})", current);
    CHECK (r.kind == control::UpdateCheckResult::Kind::upToDate);
    r = control::evaluateUpdateManifest (R"({"version":"2.0.0","url":"http://example.org/setup.exe"})", current);
    CHECK (r.kind == control::UpdateCheckResult::Kind::error);   // not HTTPS
    r = control::evaluateUpdateManifest ("not json", current);
    CHECK (r.kind == control::UpdateCheckResult::Kind::error);
    CHECK_FALSE (control::isSafeHttpsUrl ("https://user:pass@example.org/x"));
    CHECK_FALSE (control::isSafeHttpsUrl ("https://example.org/a b"));
    CHECK (control::isSafeHttpsUrl ("https://example.org/a"));
}
