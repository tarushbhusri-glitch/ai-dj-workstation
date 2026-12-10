// aidj_automix - runs the Autopilot offline and renders the mix to a WAV file.
//
//   aidj_automix --demo [N] [--short] [--minutes M] [--request "text"] [--out mix.wav] [--seed S]
//   aidj_automix <music folder> [--minutes M] [--request "text"] [--out mix.wav] [--seed S]
//
// Imports the music into a temporary library (the files are never modified), analyses it,
// then lets the AI DJ play a session through the real audio engine faster than real time.
// Prints every decision with its reasons and checks that beat-matched transitions really
// stay on the beat. Exit code 0 = at least one transition and every blend was on beat.

#include "aidj/control/AnalysisService.h"
#include "aidj/control/AutoDj.h"
#include "aidj/control/DemoLibrary.h"
#include "aidj/control/LibraryScanner.h"
#include "aidj/core/TimeFormat.h"

#include <cmath>
#include <iostream>

using namespace aidj;

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));
    auto option = [&] (const char* name, const juce::String& fallback) {
        const auto i = args.indexOf (name);
        return i >= 0 && i + 1 < args.size() ? args[i + 1] : fallback;
    };
    if (args.isEmpty() || args.contains ("--help"))
    {
        std::cout << "usage: aidj_automix (--demo [N] [--short] | <music folder>) [--minutes M] [--request \"text\"]"
                     " [--out mix.wav] [--seed S]\n";
        return 2;
    }

    juce::TemporaryFile tempRoot;
    const auto root = tempRoot.getFile();
    root.createDirectory();
    const auto paths = control::AppPaths::inFolder (root.getChildFile ("app"));
    audio::TrackLoader decoder;
    juce::Array<juce::File> files;
    if (args.contains ("--demo"))
    {
        const auto n = option ("--demo", "4");
        const int count = n.startsWith ("--") ? 4 : n.getIntValue();
        files = control::writeDemoLibrary (root.getChildFile ("demo"), count > 0 ? count : 4, args.contains ("--short"));
        std::cout << "Wrote " << files.size() << " synthetic demo tracks\n";
    }
    else
    {
        const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile (args[0]);
        if (! folder.isDirectory())
        {
            std::cerr << "Not a folder: " << folder.getFullPathName() << "\n";
            return 2;
        }
        files = control::LibraryScanner::findAudioFiles (folder, true, decoder);
    }

    data::LibraryDatabase db (control::toStdPath (paths.databaseFile()));
    control::LibraryScanner scanner (paths);
    control::ScanReport report;
    int analysed = 0;
    for (const auto& f : files)
    {
        const auto id = scanner.importOne (db, f, report);
        if (id == 0)
            continue;
        std::cout << "Analysing " << f.getFileName() << " ... " << std::flush;
        if (control::AnalysisService::analyseTrack (db, decoder, id))
        {
            const auto t = db.track (id);
            std::cout << t->bpm << " BPM, " << (t->key ? t->key->camelot() : std::string ("?")) << "\n";
            ++analysed;
        }
        else
            std::cout << "failed: " << db.analysis (id).value_or (core::TrackAnalysis {}).error << "\n";
    }
    if (analysed < 2)
    {
        std::cerr << "Need at least two analysable tracks\n";
        return 1;
    }

    const double sr = 44100.0;
    const int block = 512;
    audio::AudioEngine engine;
    engine.prepareToPlay (block, sr);
    control::TrackLoadService loader;
    control::DeckController deckA (0, engine, db, loader), deckB (1, engine, db, loader);
    control::AutoDj dj (engine, db, loader, { &deckA, &deckB });
    dj.setSynchronousLoading (true);

    const auto minutes = option ("--minutes", "15").getDoubleValue();
    auto request = brain::parseSessionRequest (option ("--request", "").toStdString());
    request.durationMinutes = minutes;
    const auto seed = static_cast<std::uint64_t> (option ("--seed", "1").getLargeIntValue());
    if (const auto e = dj.start (request, control::DjMode::autopilot, seed); ! e.empty())
    {
        std::cerr << e << "\n";
        return 1;
    }
    std::cout << "\nSession: " << dj.status().request << "\n\n";

    const auto outFile = juce::File::getCurrentWorkingDirectory().getChildFile (option ("--out", "automix.wav"));
    outFile.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (outFile);
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (16));
    if (writer == nullptr)
    {
        std::cerr << "Cannot write " << outFile.getFullPathName() << "\n";
        return 1;
    }

    juce::AudioBuffer<float> buffer (2, block);
    const auto maxBlocks = static_cast<std::int64_t> ((minutes * 60.0 + 600.0) * sr / block);
    double worstPhase = 0.0, mixSeconds = 0.0;
    int lastTransitions = 0;
    std::string lastPlan, lastNext;
    for (std::int64_t i = 0; i < maxBlocks; ++i)
    {
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, block));
        writer->writeFromAudioSampleBuffer (buffer, 0, block);
        if (i % 4 != 0)
            continue;
        dj.tick();
        const auto& st = dj.status();
        const auto now = static_cast<double> (i * block) / sr;
        if (st.nextId != 0 && st.nextTitle != lastNext)
        {
            lastNext = st.nextTitle;
            std::cout << "[" << core::formatPlaybackTime (now) << "] next: " << st.nextTitle << "  (score "
                      << std::lround (st.nextScore) << ")\n        why: " << st.nextReason << "\n";
        }
        if (! st.transitionSummary.empty() && st.transitionSummary != lastPlan)
        {
            lastPlan = st.transitionSummary;
            std::cout << "        plan: " << st.transitionSummary << "\n";
            for (const auto& r : st.transitionReasons)
                std::cout << "              - " << r << "\n";
        }
        if (st.transitionsDone != lastTransitions)
        {
            lastTransitions = st.transitionsDone;
            std::cout << "[" << core::formatPlaybackTime (now) << "] mixed into: " << st.currentTitle << "\n";
        }
        const auto a = engine.snapshot (0), b = engine.snapshot (1);
        if (a.playing && b.playing && a.gridBpm > 0.0 && b.gridBpm > 0.0 && a.syncLockedTo + b.syncLockedTo > -2)
        {
            mixSeconds += 4.0 * block / sr;
            auto d = a.beatPhase - b.beatPhase;
            d -= std::round (d);
            if (mixSeconds > 0.5)   // allow sync to settle on the first beat
                worstPhase = std::max (worstPhase, std::abs (d));
        }
        if (st.phase == control::AutoDjStatus::Phase::idle || st.phase == control::AutoDjStatus::Phase::error)
            break;
    }
    writer.reset();

    const auto& st = dj.status();
    std::cout << "\n" << st.message << "\nTracks played: " << st.tracksPlayed << ", transitions: " << st.transitionsDone
              << "\nTime with two decks beat-matched: " << std::lround (mixSeconds) << " s, worst beat offset: "
              << static_cast<double> (std::lround (worstPhase * 1000.0)) / 10.0 << "% of a beat\n"
              << "Mix written to " << outFile.getFullPathName() << "\n";
    const bool ok = st.transitionsDone >= 1 && worstPhase < 0.05;
    std::cout << (ok ? "PASS" : "FAIL") << "\n";
    return ok ? 0 : 1;
}
