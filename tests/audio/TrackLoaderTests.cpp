#include "TestSignals.h"

#include "aidj/audio/TrackLoader.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using namespace aidj;
using Catch::Matchers::WithinAbs;

TEST_CASE ("TrackLoader registers WAV, AIFF, FLAC, Ogg Vorbis and MP3 decoders", "[audio][loader]")
{
    audio::TrackLoader loader;
    const auto names = loader.registeredFormatNames().joinIntoString ("|").toLowerCase();
    INFO (names.toStdString());
    REQUIRE (names.contains ("wav"));
    REQUIRE (names.contains ("aiff"));
    REQUIRE (names.contains ("flac"));
    REQUIRE (names.contains ("ogg"));
    REQUIRE (names.contains ("mp3"));
    REQUIRE (loader.fileWildcard().contains ("*.mp3"));
}

TEST_CASE ("TrackLoader opens generated lossless and Vorbis files", "[audio][loader]")
{
    test::TempDir tmp;
    juce::WavAudioFormat wav;
    juce::AiffAudioFormat aiff;
    juce::FlacAudioFormat flac;
    juce::OggVorbisAudioFormat ogg;

    struct Case { juce::AudioFormat* format; const char* name; double rate; int channels; };
    const Case cases[] = { { &wav, "tone.wav", 44100.0, 2 },
                           { &wav, "mono.wav", 48000.0, 1 },
                           { &aiff, "tone.aiff", 44100.0, 2 },
                           { &flac, "tone.flac", 96000.0, 2 },
                           { &ogg, "tone.ogg", 44100.0, 2 } };
    const auto index = GENERATE (Catch::Generators::range (0, 5));
    const auto& c = cases[index];
    CAPTURE (c.name);

    const auto file = tmp.dir.getChildFile (c.name);
    REQUIRE (test::writeSineFile (file, *c.format, c.rate, c.channels, 1.5, 440.0, 0.5f));

    audio::TrackLoader loader;
    const auto opened = loader.open (file);
    INFO (opened.error.toStdString());
    REQUIRE (opened.ok());
    REQUIRE (opened.error.isEmpty());
    REQUIRE (opened.info.sampleRate == c.rate);
    REQUIRE (opened.info.numChannels == static_cast<unsigned int> (c.channels));
    REQUIRE_THAT (opened.info.lengthSeconds(), WithinAbs (1.5, 0.05));
}

TEST_CASE ("TrackLoader decodes the MP3 fixture", "[audio][loader][mp3]")
{
    audio::TrackLoader loader;
    const auto opened = loader.open (test::fixture ("sine_440hz_1s.mp3"));
    INFO (opened.error.toStdString());
    REQUIRE (opened.ok());
    REQUIRE (opened.info.sampleRate == 44100.0);
    REQUIRE (opened.info.numChannels == 2u);
    REQUIRE_THAT (opened.info.lengthSeconds(), WithinAbs (1.0, 0.1));
}

TEST_CASE ("TrackLoader reports clear errors for bad input", "[audio][loader]")
{
    test::TempDir tmp;
    audio::TrackLoader loader;

    SECTION ("missing file")
    {
        const auto r = loader.open (tmp.dir.getChildFile ("nope.wav"));
        REQUIRE_FALSE (r.ok());
        REQUIRE (r.error.startsWith ("File not found"));
    }
    SECTION ("empty file")
    {
        const auto f = tmp.dir.getChildFile ("empty.wav");
        REQUIRE (f.create().wasOk());
        const auto r = loader.open (f);
        REQUIRE_FALSE (r.ok());
        REQUIRE (r.error.startsWith ("File is empty"));
    }
    SECTION ("unsupported extension")
    {
        const auto f = tmp.dir.getChildFile ("notes.txt");
        REQUIRE (f.replaceWithText ("hello"));
        const auto r = loader.open (f);
        REQUIRE_FALSE (r.ok());
        REQUIRE (r.error.startsWith ("Unsupported file type"));
    }
    SECTION ("corrupt file with audio extension")
    {
        const auto f = tmp.dir.getChildFile ("corrupt.wav");
        REQUIRE (f.replaceWithText ("this is definitely not RIFF data, just text pretending to be audio"));
        const auto r = loader.open (f);
        REQUIRE_FALSE (r.ok());
        REQUIRE (r.error.startsWith ("Could not decode"));
    }
}

TEST_CASE ("Opening a track never modifies the source file", "[audio][loader]")
{
    test::TempDir tmp;
    juce::WavAudioFormat wav;
    const auto file = tmp.dir.getChildFile ("keep.wav");
    REQUIRE (test::writeSineFile (file, wav, 44100.0, 2, 0.5, 440.0, 0.5f));

    juce::MemoryBlock before;
    REQUIRE (file.loadFileAsData (before));
    const auto modified = file.getLastModificationTime();

    {
        audio::TrackLoader loader;
        auto opened = loader.open (file);
        REQUIRE (opened.ok());
        juce::AudioBuffer<float> buf (2, 1024);
        opened.reader->read (&buf, 0, 1024, 0, true, true);
    }

    juce::MemoryBlock after;
    REQUIRE (file.loadFileAsData (after));
    REQUIRE (before == after);
    REQUIRE (file.getLastModificationTime() == modified);
}
