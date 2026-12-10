// aidj_analyze - runs the music-intelligence analysis on audio files and prints the result.
//
//   aidj_analyze <file> [<file> ...]   prints tempo, grid, key, energy, sections and mixing points
//
// Exit code 0 if every file was analysed, 1 otherwise. Never modifies the files.

#include "aidj/analysis/Analyzer.h"
#include "aidj/audio/DecodedTrack.h"
#include "aidj/core/TimeFormat.h"

#include <juce_events/juce_events.h>

#include <chrono>
#include <iostream>

using namespace aidj;

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;   // needed by platform decoders on Windows
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));
    args.removeString ("--sections");
    args.removeString ("--mixpoints");
    if (args.isEmpty())
    {
        std::cout << "usage: aidj_analyze <file> [<file> ...]\n";
        return 2;
    }

    audio::TrackLoader loader;
    int failures = 0;
    for (const auto& path : args)
    {
        const juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile (path);
        const auto t0 = std::chrono::steady_clock::now();
        const auto decoded = audio::decodeFile (loader, file);
        if (! decoded.ok())
        {
            std::cout << path << ": decode failed: " << decoded.error << "\n";
            ++failures;
            continue;
        }
        const auto& tr = *decoded.track;
        const auto t1 = std::chrono::steady_clock::now();
        const auto a = analysis::analyseAudio (tr.left.data(), tr.right.data(), tr.numFrames, tr.sampleRate);
        const auto t2 = std::chrono::steady_clock::now();
        const auto ms = [] (auto d) { return std::chrono::duration_cast<std::chrono::milliseconds> (d).count(); };

        std::cout << file.getFileName() << "\n";
        if (a.status != core::AnalysisStatus::done)
        {
            std::cout << "  analysis failed: " << a.error << "\n";
            ++failures;
            continue;
        }
        std::cout << "  length      " << core::formatPlaybackTime (tr.lengthSeconds()) << "  (decode " << ms (t1 - t0)
                  << " ms, analysis " << ms (t2 - t1) << " ms)\n"
                  << "  bpm         " << a.bpm << "  confidence " << a.bpmConfidence << "  stability " << a.tempoStability
                  << (a.tempoChanges ? "  (tempo changes)" : "") << "\n"
                  << "  beats       " << a.beats.size() << "  first downbeat " << a.firstDownbeat << " s\n"
                  << "  key         " << (a.key ? a.key->name() + " (" + a.key->camelot() + ")" : std::string ("none"))
                  << "  confidence " << a.keyConfidence << "\n"
                  << "  energy      " << a.energy << "  loudness " << a.loudnessDb << " dBFS  danceability " << a.danceability << "\n"
                  << "  vocals      " << a.vocalRatio << " (estimate, confidence " << a.vocalConfidence << ")\n"
                  << "  mood        " << a.mood << " (estimate)\n"
                  << "  sections    " << a.sections.size() << "\n";
        for (const auto& s : a.sections)
            std::cout << "    " << core::formatPlaybackTime (s.start) << " - " << core::formatPlaybackTime (s.end) << "  "
                      << core::displayName (s.label) << "  " << s.bars << " bars  energy " << s.energy << "\n";
        for (const auto& p : a.mixPoints)
                std::cout << "    " << (p.kind == core::MixPointKind::entry ? "IN  " : "OUT ") << core::formatPlaybackTime (p.time)
                          << "  score " << p.score << "  " << p.reason << "\n";
    }
    return failures == 0 ? 0 : 1;
}
