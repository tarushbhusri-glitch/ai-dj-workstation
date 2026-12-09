#include "TestSignals.h"

#include "aidj/audio/AudioEngine.h"
#include "aidj/audio/TrackLoader.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <atomic>
#include <cstdlib>
#include <new>

using namespace aidj;
using core::CommandError;
using core::CommandType;
using Catch::Matchers::WithinAbs;

//==============================================================================
// Allocation tracking: counts operator new calls made on a thread while armed.
namespace
{
thread_local bool trackAllocations = false;
std::atomic<int> allocationCount { 0 };
} // namespace

void* operator new (std::size_t size)
{
    if (trackAllocations)
        allocationCount.fetch_add (1, std::memory_order_relaxed);
    if (auto* p = std::malloc (size == 0 ? 1 : size))
        return p;
    throw std::bad_alloc();
}
void* operator new[] (std::size_t size) { return operator new (size); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }

//==============================================================================
namespace
{
constexpr double deviceRate = 48000.0;
constexpr double fileRate = 44100.0;
constexpr float amplitude = 0.5f;
const double sineRms = amplitude / std::sqrt (2.0);

struct Fixture
{
    explicit Fixture (juce::TimeSliceThread* thread = nullptr, double seconds = 2.0)
        : engine ([thread] { audio::AudioEngine::Options o; o.readAheadThread = thread; return o; }())
    {
        juce::WavAudioFormat wav;
        file = tmp.dir.getChildFile ("sine.wav");
        REQUIRE (test::writeSineFile (file, wav, fileRate, 2, seconds, 440.0, amplitude));
        engine.prepareToPlay (512, deviceRate);
    }

    CommandError load (int deck = 0)
    {
        auto opened = loader.open (file);
        REQUIRE (opened.ok());
        return engine.loadTrack (deck, std::move (opened));
    }

    CommandError send (CommandType type, int deck = 0, double value = 0.0)
    {
        return engine.post ({ type, deck, value });
    }

    test::TempDir tmp;
    juce::File file;
    audio::TrackLoader loader;
    audio::AudioEngine engine;
};

std::size_t samples (double seconds) { return static_cast<std::size_t> (seconds * deviceRate); }
} // namespace

//==============================================================================
TEST_CASE ("Engine outputs silence until play is requested", "[audio][engine]")
{
    Fixture f;
    REQUIRE (f.load() == CommandError::none);

    const auto out = test::render (f.engine, 0.25, deviceRate);
    REQUIRE (test::peak (out) == 0.0f);

    const auto s = f.engine.snapshot (0);
    REQUIRE (s.loaded);
    REQUIRE_FALSE (s.playing);
    REQUIRE_THAT (s.lengthSeconds, WithinAbs (2.0, 0.001));
    REQUIRE (s.trackName == "sine");
}

TEST_CASE ("Engine plays a 44.1 kHz file correctly on a 48 kHz device", "[audio][engine]")
{
    Fixture f;
    REQUIRE (f.load() == CommandError::none);
    REQUIRE (f.send (CommandType::play) == CommandError::none);

    std::vector<float> right;
    const auto left = test::render (f.engine, 1.0, deviceRate, 512, &right);

    // Skip the 10 ms fade-in, then check level and pitch (pitch proves sample-rate conversion).
    const auto from = samples (0.05);
    REQUIRE_THAT (test::rms (left, from), WithinAbs (sineRms, 0.01));
    REQUIRE_THAT (test::rms (right, from), WithinAbs (sineRms, 0.01));
    REQUIRE_THAT (test::estimateFrequency (left, deviceRate, from), WithinAbs (440.0, 1.0));
    REQUIRE (test::peak (left) <= amplitude + 0.01f);

    const auto s = f.engine.snapshot (0);
    REQUIRE (s.playing);
    REQUIRE_THAT (s.positionSeconds, WithinAbs (1.0, 0.02));
    REQUIRE_THAT (static_cast<double> (s.peakLevel), WithinAbs (amplitude, 0.02));
}

TEST_CASE ("Start of playback is faded in (no click)", "[audio][engine]")
{
    Fixture f;
    f.load();
    f.send (CommandType::play);
    const auto out = test::render (f.engine, 0.1, deviceRate);

    // During the first 2 ms the fade gain is below 0.2, so the output must be quiet.
    REQUIRE (test::peak (out, 0, samples (0.002)) < 0.2f * amplitude + 1e-3f);
    REQUIRE (test::peak (out, samples (0.02), samples (0.1)) > 0.45f);
}

TEST_CASE ("Pause fades out and holds the position; play resumes", "[audio][engine]")
{
    Fixture f;
    f.load();
    f.send (CommandType::play);
    test::render (f.engine, 0.5, deviceRate);

    REQUIRE (f.send (CommandType::pause) == CommandError::none);
    const auto afterPause = test::render (f.engine, 0.2, deviceRate);
    REQUIRE (test::peak (afterPause, samples (0.03)) == 0.0f);

    const auto s1 = f.engine.snapshot (0);
    REQUIRE_FALSE (s1.playing);
    REQUIRE_THAT (s1.positionSeconds, WithinAbs (0.51, 0.02));

    test::render (f.engine, 0.5, deviceRate);
    REQUIRE_THAT (f.engine.snapshot (0).positionSeconds, WithinAbs (s1.positionSeconds, 1e-9));

    f.send (CommandType::play);
    test::render (f.engine, 0.25, deviceRate);
    REQUIRE (f.engine.snapshot (0).playing);
    REQUIRE_THAT (f.engine.snapshot (0).positionSeconds, WithinAbs (s1.positionSeconds + 0.25, 0.02));
}

TEST_CASE ("Stop fades out and returns to the start", "[audio][engine]")
{
    Fixture f;
    f.load();
    f.send (CommandType::play);
    test::render (f.engine, 0.5, deviceRate);
    f.send (CommandType::stop);
    test::render (f.engine, 0.1, deviceRate);

    const auto s = f.engine.snapshot (0);
    REQUIRE_FALSE (s.playing);
    REQUIRE (s.positionSeconds == 0.0);
}

TEST_CASE ("Seek moves the playhead", "[audio][engine]")
{
    Fixture f;
    f.load();
    REQUIRE (f.send (CommandType::seek, 0, 1.5) == CommandError::none);
    test::render (f.engine, 0.01, deviceRate);
    REQUIRE_THAT (f.engine.snapshot (0).positionSeconds, WithinAbs (1.5, 0.001));

    f.send (CommandType::play);
    test::render (f.engine, 0.2, deviceRate);
    REQUIRE_THAT (f.engine.snapshot (0).positionSeconds, WithinAbs (1.7, 0.02));
}

TEST_CASE ("Playback stops by itself at the end of the track and can restart", "[audio][engine]")
{
    Fixture f (nullptr, 0.5);
    f.load();
    f.send (CommandType::play);
    const auto out = test::render (f.engine, 1.0, deviceRate);

    const auto s = f.engine.snapshot (0);
    REQUIRE_FALSE (s.playing);
    REQUIRE_THAT (s.positionSeconds, WithinAbs (0.5, 0.01));
    REQUIRE (test::peak (out, samples (0.6)) == 0.0f);

    f.send (CommandType::play);   // play at end restarts from the top
    test::render (f.engine, 0.1, deviceRate);
    REQUIRE (f.engine.snapshot (0).playing);
    REQUIRE_THAT (f.engine.snapshot (0).positionSeconds, WithinAbs (0.1, 0.02));
}

TEST_CASE ("Deck gain is applied smoothly", "[audio][engine]")
{
    Fixture f;
    f.load();
    f.send (CommandType::play);
    REQUIRE (f.send (CommandType::setGain, 0, 0.5) == CommandError::none);
    const auto out = test::render (f.engine, 0.5, deviceRate);
    REQUIRE_THAT (test::rms (out, samples (0.1)), WithinAbs (sineRms * 0.5, 0.01));
}

TEST_CASE ("Invalid commands are rejected before reaching the audio thread", "[audio][engine]")
{
    Fixture f;
    REQUIRE (f.send (CommandType::play) == CommandError::notLoaded);
    REQUIRE (f.send (CommandType::play, 7) == CommandError::invalidDeck);
    REQUIRE (f.send (CommandType::setGain, 0, 10.0) == CommandError::invalidGain);
    REQUIRE (f.send (CommandType::loadTrack) == CommandError::notLoaded);

    f.load();
    REQUIRE (f.send (CommandType::seek, 0, 99.0) == CommandError::invalidSeekPosition);
    REQUIRE (f.send (CommandType::play) == CommandError::none);

    audio::OpenedTrack failed;
    REQUIRE (f.engine.loadTrack (0, std::move (failed)) == CommandError::notLoaded);
    REQUIRE (f.engine.loadTrack (5, f.loader.open (f.file)) == CommandError::invalidDeck);
}

TEST_CASE ("Replacing and unloading tracks retires old ones off the audio thread", "[audio][engine]")
{
    Fixture f;
    f.load();
    f.send (CommandType::play);
    test::render (f.engine, 0.1, deviceRate);

    REQUIRE (f.load() == CommandError::none);          // replace while playing
    test::render (f.engine, 0.05, deviceRate);
    REQUIRE (f.engine.collectGarbage() == 1);
    REQUIRE_FALSE (f.engine.snapshot (0).playing);    // a new track starts paused

    REQUIRE (f.send (CommandType::unloadTrack) == CommandError::none);
    test::render (f.engine, 0.05, deviceRate);
    REQUIRE (f.engine.collectGarbage() == 1);
    REQUIRE_FALSE (f.engine.snapshot (0).loaded);
    REQUIRE (f.send (CommandType::play) == CommandError::notLoaded);
}

TEST_CASE ("Two decks are mixed independently", "[audio][engine]")
{
    Fixture f;
    f.load (0);
    f.load (1);
    f.send (CommandType::play, 0);
    f.send (CommandType::play, 1);
    f.send (CommandType::setGain, 1, 0.0);   // deck B muted -> output equals deck A alone
    const auto out = test::render (f.engine, 0.5, deviceRate);
    REQUIRE_THAT (test::rms (out, samples (0.1)), WithinAbs (sineRms, 0.01));
    REQUIRE (f.engine.snapshot (1).playing);
}

TEST_CASE ("Mono and multichannel device layouts are handled", "[audio][engine]")
{
    Fixture f;
    f.load();
    f.send (CommandType::play);
    test::render (f.engine, 0.05, deviceRate);

    juce::AudioBuffer<float> mono (1, 512);
    f.engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&mono, 0, 512));
    REQUIRE (mono.getMagnitude (0, 0, 512) > 0.4f);

    juce::AudioBuffer<float> quad (4, 512);
    f.engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&quad, 0, 512));
    REQUIRE (quad.getMagnitude (0, 0, 512) > 0.4f);
    REQUIRE (quad.getMagnitude (2, 0, 512) == 0.0f);
    REQUIRE (quad.getMagnitude (3, 0, 512) == 0.0f);
}

TEST_CASE ("Device sample-rate change keeps pitch correct", "[audio][engine]")
{
    Fixture f;
    f.load();
    f.engine.prepareToPlay (256, 96000.0);   // e.g. user switched device
    f.send (CommandType::play);
    const auto out = test::render (f.engine, 0.5, 96000.0, 256);
    REQUIRE_THAT (test::estimateFrequency (out, 96000.0, 9600), WithinAbs (440.0, 1.0));
}

TEST_CASE ("Read-ahead (background thread) playback works and the audio callback does not allocate",
           "[audio][engine][realtime]")
{
    juce::TimeSliceThread thread ("test read-ahead");
    thread.startThread();

    {
        Fixture f (&thread);
        REQUIRE (f.load() == CommandError::none);
        REQUIRE (f.send (CommandType::play) == CommandError::none);

        juce::AudioBuffer<float> buffer (2, 512);
        double sumSquares = 0.0;
        int measuredBlocks = 0;
        int allocations = 0;

        for (int b = 0; b < 150; ++b)   // ~1.6 s, with a seek and a pause in the middle
        {
            if (b == 50)
                f.send (CommandType::seek, 0, 0.2);
            if (b == 100)
                f.send (CommandType::setGain, 0, 0.8);

            allocationCount = 0;
            trackAllocations = true;
            f.engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, 512));
            trackAllocations = false;
            allocations += allocationCount.load();

            if (b > 5 && b < 50)
            {
                for (int i = 0; i < 512; ++i)
                    sumSquares += static_cast<double> (buffer.getSample (0, i)) * buffer.getSample (0, i);
                ++measuredBlocks;
            }

            juce::Thread::sleep (1);   // give the read-ahead thread time, like a real device would
        }

        REQUIRE (allocations == 0);
        REQUIRE_THAT (std::sqrt (sumSquares / (measuredBlocks * 512.0)), WithinAbs (sineRms, 0.02));
    }

    thread.stopThread (1000);
}

TEST_CASE ("Allocation tracker self-check (guards the real-time test above)", "[audio][realtime]")
{
    static int* volatile sink = nullptr;   // volatile: stops the compiler eliding new/delete
    allocationCount = 0;
    trackAllocations = true;
    sink = new int (42);
    trackAllocations = false;
    delete sink;
    REQUIRE (allocationCount.load() == 1);
}

TEST_CASE ("MP3 files play through the engine at the right level and pitch", "[audio][engine][mp3]")
{
    audio::TrackLoader loader;
    audio::AudioEngine engine;
    engine.prepareToPlay (512, deviceRate);
    REQUIRE (engine.loadTrack (0, loader.open (test::fixture ("sine_440hz_1s.mp3"))) == CommandError::none);
    REQUIRE (engine.post ({ CommandType::play, 0, 0.0 }) == CommandError::none);

    const auto out = test::render (engine, 0.8, deviceRate);
    REQUIRE_THAT (test::rms (out, samples (0.1), samples (0.7)), WithinAbs (sineRms, 0.02));
    REQUIRE_THAT (test::estimateFrequency (out, deviceRate, samples (0.1), samples (0.7)), WithinAbs (440.0, 2.0));
}
