#include "TestSignals.h"

#include "aidj/audio/AudioEngine.h"
#include "aidj/audio/DecodedTrack.h"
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
    explicit Fixture (double seconds = 2.0, double frequency = 440.0)
    {
        juce::WavAudioFormat wav;
        file = tmp.dir.getChildFile ("sine.wav");
        REQUIRE (test::writeSineFile (file, wav, fileRate, 2, seconds, frequency, amplitude));
        engine.prepareToPlay (512, deviceRate);
    }

    CommandError load (int deck = 0)
    {
        auto decoded = audio::decodeFile (loader, file);
        REQUIRE (decoded.ok());
        return engine.loadTrack (deck, decoded.track);
    }

    CommandError send (CommandType type, int deck = 0, double value = 0.0, double value2 = 0.0)
    {
        return engine.post ({ type, deck, value, value2 });
    }

    test::TempDir tmp;
    juce::File file;
    audio::TrackLoader loader;
    audio::AudioEngine engine;
};

std::size_t samples (double seconds) { return static_cast<std::size_t> (seconds * deviceRate); }

/** Engine with in-memory tracks; renders through `blocks` calls tracking allocations. */
int renderCountingAllocations (audio::AudioEngine& engine, int blocks, int blockSize = 512)
{
    juce::AudioBuffer<float> buffer (2, blockSize);
    int allocations = 0;
    for (int b = 0; b < blocks; ++b)
    {
        allocationCount = 0;
        trackAllocations = true;
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, blockSize));
        trackAllocations = false;
        allocations += allocationCount.load();
    }
    return allocations;
}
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

    // Skip the fade-in, then check level and pitch (pitch proves sample-rate conversion).
    const auto from = samples (0.05);
    REQUIRE_THAT (test::rms (left, from), WithinAbs (sineRms, 0.01));
    REQUIRE_THAT (test::rms (right, from), WithinAbs (sineRms, 0.01));
    REQUIRE_THAT (test::estimateFrequency (left, deviceRate, from), WithinAbs (440.0, 1.0));
    REQUIRE (test::peak (left) <= amplitude + 0.02f);

    const auto s = f.engine.snapshot (0);
    REQUIRE (s.playing);
    REQUIRE_THAT (s.positionSeconds, WithinAbs (1.0, 0.02));
    REQUIRE_THAT (static_cast<double> (s.peakLevel), WithinAbs (amplitude, 0.03));
}

TEST_CASE ("Start of playback is faded in (no click)", "[audio][engine]")
{
    Fixture f;
    f.load();
    f.send (CommandType::play);
    const auto out = test::render (f.engine, 0.1, deviceRate);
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
    REQUIRE (test::peak (afterPause, samples (0.03)) < 1.0e-4f);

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

TEST_CASE ("Seek moves the playhead, with a de-click fade while playing", "[audio][engine]")
{
    Fixture f;
    f.load();
    REQUIRE (f.send (CommandType::seek, 0, 1.5) == CommandError::none);
    test::render (f.engine, 0.01, deviceRate);
    REQUIRE_THAT (f.engine.snapshot (0).positionSeconds, WithinAbs (1.5, 0.001));

    f.send (CommandType::play);
    test::render (f.engine, 0.2, deviceRate);
    REQUIRE_THAT (f.engine.snapshot (0).positionSeconds, WithinAbs (1.7, 0.02));

    f.send (CommandType::seek, 0, 0.2);
    test::render (f.engine, 0.1, deviceRate);
    REQUIRE_THAT (f.engine.snapshot (0).positionSeconds, WithinAbs (0.3, 0.02));
}

TEST_CASE ("Playback stops by itself at the end of the track and can restart", "[audio][engine]")
{
    Fixture f (0.5);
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

TEST_CASE ("Trim, channel fader and master gain are applied smoothly", "[audio][engine][mixer]")
{
    Fixture f;
    f.load();
    f.send (CommandType::play);
    REQUIRE (f.send (CommandType::setGain, 0, 0.5) == CommandError::none);
    auto out = test::render (f.engine, 0.5, deviceRate);
    REQUIRE_THAT (test::rms (out, samples (0.1)), WithinAbs (sineRms * 0.5, 0.01));

    REQUIRE (f.send (CommandType::setVolume, 0, 0.5) == CommandError::none);
    out = test::render (f.engine, 0.3, deviceRate);
    REQUIRE_THAT (test::rms (out, samples (0.1)), WithinAbs (sineRms * 0.25, 0.01));

    REQUIRE (f.engine.post ({ CommandType::setMasterGain, -1, 2.0 }) == CommandError::none);
    out = test::render (f.engine, 0.3, deviceRate);
    REQUIRE_THAT (test::rms (out, samples (0.1)), WithinAbs (sineRms * 0.5, 0.01));
}

TEST_CASE ("Invalid commands are rejected before reaching the audio thread", "[audio][engine]")
{
    Fixture f;
    REQUIRE (f.send (CommandType::play) == CommandError::notLoaded);
    REQUIRE (f.send (CommandType::play, 7) == CommandError::invalidDeck);
    REQUIRE (f.send (CommandType::setGain, 0, 10.0) == CommandError::invalidGain);
    REQUIRE (f.send (CommandType::loadTrack) == CommandError::notLoaded);
    REQUIRE (f.send (CommandType::setTempo, 0, 3.0) == CommandError::invalidValue);
    REQUIRE (f.send (CommandType::setEqBand, 0, 1.0, 3.0) == CommandError::invalidValue);

    f.load();
    REQUIRE (f.send (CommandType::seek, 0, 99.0) == CommandError::invalidSeekPosition);
    REQUIRE (f.send (CommandType::setLoop, 0, 1.0, 0.5) == CommandError::invalidValue);
    REQUIRE (f.send (CommandType::play) == CommandError::none);

    REQUIRE (f.engine.loadTrack (0, nullptr) == CommandError::notLoaded);
    REQUIRE (f.engine.loadTrack (5, test::sineTrack (1.0, 440.0, 0.5)) == CommandError::invalidDeck);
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
    f.send (CommandType::setVolume, 1, 0.0);   // deck B closed -> output equals deck A alone
    const auto out = test::render (f.engine, 0.5, deviceRate);
    REQUIRE_THAT (test::rms (out, samples (0.1)), WithinAbs (sineRms, 0.01));
    REQUIRE (f.engine.snapshot (1).playing);
}

TEST_CASE ("Crossfader curves", "[audio][engine][mixer]")
{
    using core::CrossfaderCurve;
    for (auto c : { CrossfaderCurve::smooth, CrossfaderCurve::dipless, CrossfaderCurve::sharp })
    {
        const auto left = core::crossfaderGains (-1.0, c);
        const auto right = core::crossfaderGains (1.0, c);
        REQUIRE_THAT (left.a, WithinAbs (1.0, 1e-9));
        REQUIRE_THAT (left.b, WithinAbs (0.0, 1e-9));
        REQUIRE_THAT (right.a, WithinAbs (0.0, 1e-9));
        REQUIRE_THAT (right.b, WithinAbs (1.0, 1e-9));
    }
    const auto mid = core::crossfaderGains (0.0, CrossfaderCurve::smooth);
    REQUIRE_THAT (mid.a * mid.a + mid.b * mid.b, WithinAbs (1.0, 1e-9));   // constant power
    const auto dip = core::crossfaderGains (0.0, CrossfaderCurve::dipless);
    REQUIRE_THAT (dip.a, WithinAbs (1.0, 1e-9));
    REQUIRE (core::crossfaderGains (-0.8, CrossfaderCurve::sharp).b == 1.0);

    // In the engine: full right silences deck A (assigned to side A by default).
    Fixture f;
    f.load (0);
    f.send (CommandType::play, 0);
    REQUIRE (f.engine.post ({ CommandType::setCrossfader, -1, 1.0 }) == CommandError::none);
    const auto out = test::render (f.engine, 0.3, deviceRate);
    REQUIRE (test::peak (out, samples (0.05)) < 1.0e-4f);

    // Thru assignment ignores the crossfader.
    f.send (CommandType::setCrossfaderAssign, 0, 2.0);
    const auto thru = test::render (f.engine, 0.3, deviceRate);
    REQUIRE_THAT (test::rms (thru, samples (0.1)), WithinAbs (sineRms, 0.01));
}

TEST_CASE ("EQ kills remove their band; unity EQ is transparent in level", "[audio][engine][mixer]")
{
    audio::AudioEngine engine;
    engine.prepareToPlay (512, deviceRate);

    SECTION ("low kill removes a 60 Hz tone")
    {
        engine.loadTrack (0, test::sineTrack (2.0, 60.0, 0.5));
        engine.post ({ CommandType::play, 0 });
        auto out = test::render (engine, 0.5, deviceRate);
        REQUIRE_THAT (test::rms (out, samples (0.2)), WithinAbs (sineRms, 0.02));
        engine.post ({ CommandType::setEqBand, 0, 0.0, 0.0 });
        out = test::render (engine, 0.5, deviceRate);
        REQUIRE (test::rms (out, samples (0.2)) < sineRms * 0.05);
    }

    SECTION ("high kill removes a 8 kHz tone but keeps the mids")
    {
        engine.loadTrack (0, test::sineTrack (2.0, 8000.0, 0.5));
        engine.loadTrack (1, test::sineTrack (2.0, 800.0, 0.5));
        engine.post ({ CommandType::play, 0 });
        engine.post ({ CommandType::play, 1 });
        engine.post ({ CommandType::setEqBand, 0, 0.0, 2.0 });
        engine.post ({ CommandType::setEqBand, 1, 0.0, 2.0 });
        test::render (engine, 0.2, deviceRate);
        engine.post ({ CommandType::setVolume, 1, 0.0 });
        auto hi = test::render (engine, 0.4, deviceRate);
        REQUIRE (test::rms (hi, samples (0.2)) < sineRms * 0.06);
        engine.post ({ CommandType::setVolume, 1, 1.0 });
        engine.post ({ CommandType::setVolume, 0, 0.0 });
        auto mid = test::render (engine, 0.4, deviceRate);
        REQUIRE (test::rms (mid, samples (0.2)) > sineRms * 0.8);
    }
}

TEST_CASE ("Filter knob: low-pass and high-pass", "[audio][engine][mixer]")
{
    audio::AudioEngine engine;
    engine.prepareToPlay (512, deviceRate);
    engine.loadTrack (0, test::sineTrack (3.0, 5000.0, 0.5));
    engine.loadTrack (1, test::sineTrack (3.0, 100.0, 0.5));
    engine.post ({ CommandType::play, 0 });
    engine.post ({ CommandType::setVolume, 1, 0.0 });

    engine.post ({ CommandType::setFilter, 0, -0.9 });   // strong low-pass
    auto out = test::render (engine, 0.5, deviceRate);
    REQUIRE (test::rms (out, samples (0.2)) < sineRms * 0.05);

    engine.post ({ CommandType::setFilter, 0, 0.0 });    // off
    out = test::render (engine, 0.5, deviceRate);
    REQUIRE_THAT (test::rms (out, samples (0.2)), WithinAbs (sineRms, 0.03));

    engine.post ({ CommandType::play, 1 });
    engine.post ({ CommandType::setVolume, 1, 1.0 });
    engine.post ({ CommandType::setVolume, 0, 0.0 });
    engine.post ({ CommandType::setFilter, 1, 0.7 });    // high-pass well above 100 Hz
    out = test::render (engine, 0.5, deviceRate);
    REQUIRE (test::rms (out, samples (0.25)) < sineRms * 0.1);

    const auto lp = core::filterKnobToCutoffs (-1.0, 48000.0);
    REQUIRE (lp.lowPassActive);
    REQUIRE_THAT (lp.lowPassHz, WithinAbs (60.0, 0.5));
    REQUIRE_FALSE (core::filterKnobToCutoffs (0.01, 48000.0).highPassActive);
}

TEST_CASE ("Tempo without key lock changes speed and pitch together", "[audio][engine][tempo]")
{
    audio::AudioEngine engine;
    engine.prepareToPlay (512, deviceRate);
    engine.loadTrack (0, test::sineTrack (4.0, 440.0, 0.5));
    engine.post ({ CommandType::setTempo, 0, 1.25 });
    engine.post ({ CommandType::play, 0 });
    const auto out = test::render (engine, 1.0, deviceRate);
    REQUIRE_THAT (test::estimateFrequency (out, deviceRate, samples (0.1)), WithinAbs (550.0, 2.0));
    REQUIRE_THAT (engine.snapshot (0).positionSeconds, WithinAbs (1.25, 0.03));
}

TEST_CASE ("Key lock keeps the pitch while the tempo changes (time-stretching)", "[audio][engine][tempo]")
{
    audio::AudioEngine engine;
    engine.prepareToPlay (512, deviceRate);
    engine.loadTrack (0, test::sineTrack (6.0, 440.0, 0.5));
    engine.post ({ CommandType::setKeyLock, 0, 1.0 });
    engine.post ({ CommandType::setTempo, 0, 1.2 });
    engine.post ({ CommandType::play, 0 });
    const auto out = test::render (engine, 2.0, deviceRate);

    const auto s = engine.snapshot (0);
    REQUIRE (s.keyLock);
    REQUIRE_THAT (s.positionSeconds, WithinAbs (2.4, 0.06));
    REQUIRE_THAT (test::estimateFrequency (out, deviceRate, samples (0.5)), WithinAbs (440.0, 4.0));
    REQUIRE (test::rms (out, samples (0.5)) > sineRms * 0.6);

    SECTION ("key shift transposes without changing speed")
    {
        engine.post ({ CommandType::setTempo, 0, 1.0 });
        engine.post ({ CommandType::setKeyShift, 0, 12.0 });
        const auto before = engine.snapshot (0).positionSeconds;
        const auto shifted = test::render (engine, 1.5, deviceRate);
        REQUIRE_THAT (test::estimateFrequency (shifted, deviceRate, samples (0.5)), WithinAbs (880.0, 8.0));
        REQUIRE_THAT (engine.snapshot (0).positionSeconds - before, WithinAbs (1.5, 0.08));
    }
}

TEST_CASE ("Loops repeat seamlessly until cleared", "[audio][engine][loop]")
{
    audio::AudioEngine engine;
    engine.prepareToPlay (512, deviceRate);
    engine.loadTrack (0, test::clickTrack (8.0, 120.0));
    engine.post ({ CommandType::play, 0 });
    test::render (engine, 0.1, deviceRate);
    REQUIRE (engine.post ({ CommandType::setLoop, 0, 0.0, 1.0 }) == CommandError::none);   // two beats
    const auto out = test::render (engine, 3.0, deviceRate);
    auto s = engine.snapshot (0);
    REQUIRE (s.looping);
    REQUIRE (s.positionSeconds < 1.0);

    // Clicks continue every 0.5 s across the loop seam.
    const auto onsets = test::onsetTimes (out, deviceRate, 0.2f, 0.2);
    REQUIRE (onsets.size() >= 5);
    for (std::size_t i = 1; i < onsets.size(); ++i)
        REQUIRE_THAT (onsets[i] - onsets[i - 1], WithinAbs (0.5, 0.01));

    engine.post ({ CommandType::clearLoop, 0 });
    test::render (engine, 2.0, deviceRate);
    s = engine.snapshot (0);
    REQUIRE_FALSE (s.looping);
    REQUIRE (s.positionSeconds > 1.5);
}

TEST_CASE ("Beat sync matches tempo and aligns beats between decks", "[audio][engine][sync]")
{
    audio::AudioEngine engine;
    engine.prepareToPlay (512, deviceRate);
    engine.loadTrack (0, test::clickTrack (20.0, 120.0, 0.0));
    engine.loadTrack (1, test::clickTrack (20.0, 125.0, 0.1));
    engine.post ({ CommandType::setBeatgrid, 0, 120.0, 0.0 });
    engine.post ({ CommandType::setBeatgrid, 1, 125.0, 0.1 });
    engine.post ({ CommandType::play, 0 });
    test::render (engine, 1.13, deviceRate);   // deck A mid-beat

    engine.post ({ CommandType::seek, 1, 2.0 });
    engine.post ({ CommandType::syncTo, 1, 0.0, 1.0 });
    engine.post ({ CommandType::play, 1 });
    test::render (engine, 4.0, deviceRate);

    const auto a = engine.snapshot (0);
    const auto b = engine.snapshot (1);
    REQUIRE (b.syncLockedTo == 0);
    REQUIRE_THAT (b.effectiveBpm, WithinAbs (120.0, 0.5));
    auto phaseDiff = b.beatPhase - a.beatPhase;
    phaseDiff -= std::round (phaseDiff);
    REQUIRE (std::abs (phaseDiff) < 0.02);

    // Master tempo change is followed.
    engine.post ({ CommandType::setTempo, 0, 1.05 });
    test::render (engine, 2.0, deviceRate);
    REQUIRE_THAT (engine.snapshot (1).effectiveBpm, WithinAbs (126.0, 0.8));

    engine.post ({ CommandType::syncOff, 1 });
    test::render (engine, 0.05, deviceRate);
    REQUIRE (engine.snapshot (1).syncLockedTo == -1);
}

TEST_CASE ("Automation scripts run against deck positions", "[audio][engine][automation]")
{
    audio::AudioEngine engine;
    engine.prepareToPlay (512, deviceRate);
    engine.loadTrack (0, test::sineTrack (10.0, 440.0, 0.5));
    engine.loadTrack (1, test::sineTrack (10.0, 660.0, 0.5));
    engine.post ({ CommandType::setVolume, 1, 0.0 });
    engine.post ({ CommandType::play, 0 });

    core::AutomationScript script;
    script.label = "test blend";
    script.commands.push_back ({ 0, 1.0, { CommandType::play, 1 } });
    script.ramps.push_back ({ 0, 1.0, 2.0, 1, core::RampTarget::volume, 0.0, 1.0, core::RampShape::linear });
    script.ramps.push_back ({ 0, 1.5, 2.5, 0, core::RampTarget::volume, 1.0, 0.0, core::RampShape::sCurve });
    script.ramps.push_back ({ 0, 1.0, 2.0, 0, core::RampTarget::eqLow, 1.0, 0.0, core::RampShape::linear });
    REQUIRE (engine.submitScript (script).empty());

    test::render (engine, 0.5, deviceRate);
    REQUIRE_FALSE (engine.snapshot (1).playing);
    REQUIRE (engine.masterSnapshot().activeScriptId != 0);

    test::render (engine, 0.6, deviceRate);   // past 1.0 s on deck A
    REQUIRE (engine.snapshot (1).playing);
    REQUIRE_THAT (engine.snapshot (1).positionSeconds, WithinAbs (0.1, 0.02));   // started sample-accurately

    test::render (engine, 2.0, deviceRate);   // past the end of all ramps
    const auto m = engine.masterSnapshot();
    REQUIRE (m.scriptFinished);
    REQUIRE (m.activeScriptId == 0);
    REQUIRE_THAT (engine.snapshot (0).volume, WithinAbs (0.0, 1e-6));
    REQUIRE_THAT (engine.snapshot (1).volume, WithinAbs (1.0, 1e-6));
    REQUIRE_THAT (engine.snapshot (0).eq[0], WithinAbs (0.0, 1e-6));
    REQUIRE (engine.collectGarbage() >= 1);

    SECTION ("invalid scripts are rejected")
    {
        core::AutomationScript bad;
        bad.ramps.push_back ({ 0, 2.0, 1.0, 0, core::RampTarget::volume, 0.0, 1.0, core::RampShape::linear });
        REQUIRE_FALSE (engine.submitScript (bad).empty());
        core::AutomationScript bad2;
        bad2.commands.push_back ({ 5, 1.0, { CommandType::play, 0 } });
        REQUIRE_FALSE (engine.submitScript (bad2).empty());
        core::AutomationScript bad3;
        bad3.ramps.push_back ({ 0, 1.0, 2.0, 0, core::RampTarget::volume, 0.0, 1.5, core::RampShape::linear });
        REQUIRE_FALSE (engine.submitScript (bad3).empty());
    }
}

TEST_CASE ("Manual takeover cancels the script ramp on the touched control only", "[audio][engine][automation]")
{
    audio::AudioEngine engine;
    engine.prepareToPlay (512, deviceRate);
    engine.loadTrack (0, test::sineTrack (10.0, 440.0, 0.5));
    engine.post ({ CommandType::play, 0 });

    core::AutomationScript script;
    script.ramps.push_back ({ 0, 0.5, 2.0, 0, core::RampTarget::volume, 1.0, 0.0, core::RampShape::linear });
    script.ramps.push_back ({ 0, 0.5, 2.0, 0, core::RampTarget::eqHigh, 1.0, 0.0, core::RampShape::linear });
    REQUIRE (engine.submitScript (script).empty());
    test::render (engine, 1.0, deviceRate);

    engine.post ({ CommandType::setVolume, 0, 0.8 });   // the DJ grabs the fader
    test::render (engine, 2.0, deviceRate);
    const auto s = engine.snapshot (0);
    REQUIRE_THAT (s.volume, WithinAbs (0.8, 1e-6));       // user value kept
    REQUIRE_THAT (s.eq[2], WithinAbs (0.0, 1e-6));        // other ramp still completed
    REQUIRE (engine.masterSnapshot().lastFinishedScriptId != 0);
}

TEST_CASE ("Echo tail continues after the channel fader closes", "[audio][engine][fx]")
{
    audio::AudioEngine engine;
    engine.prepareToPlay (512, deviceRate);
    engine.loadTrack (0, test::clickTrack (10.0, 120.0));
    engine.post ({ CommandType::setBeatgrid, 0, 120.0, 0.0 });
    engine.post ({ CommandType::setFxType, 0, 1.0 });
    engine.post ({ CommandType::setFxBeats, 0, 0.75 });
    engine.post ({ CommandType::setFxAmount, 0, 0.8 });
    engine.post ({ CommandType::play, 0 });
    test::render (engine, 1.0, deviceRate);
    engine.post ({ CommandType::setVolume, 0, 0.0 });
    test::render (engine, 0.05, deviceRate);
    const auto tail = test::render (engine, 1.0, deviceRate);
    REQUIRE (test::peak (tail) > 0.02f);   // echoes still ringing
    REQUIRE (engine.snapshot (0).fxType == 1);
}

TEST_CASE ("Emergency fade silences the master and stops decks; restore re-enables output", "[audio][engine]")
{
    Fixture f;
    f.load();
    f.send (CommandType::play);
    test::render (f.engine, 0.2, deviceRate);
    REQUIRE (f.engine.post ({ CommandType::emergencyFade, -1, 0.5 }) == CommandError::none);
    const auto out = test::render (f.engine, 0.7, deviceRate);
    REQUIRE (test::peak (out, samples (0.55)) < 1.0e-4f);
    REQUIRE_FALSE (f.engine.snapshot (0).playing);
    REQUIRE (f.engine.masterSnapshot().emergencyFadeActive);

    f.engine.post ({ CommandType::emergencyFade, -1, -1.0 });
    f.send (CommandType::play);
    const auto again = test::render (f.engine, 0.3, deviceRate);
    REQUIRE (test::peak (again, samples (0.15)) > 0.4f);
}

TEST_CASE ("Mono, stereo and 4-channel (headphone cue) layouts are handled", "[audio][engine]")
{
    Fixture f;
    f.load();
    f.send (CommandType::play);
    test::render (f.engine, 0.05, deviceRate);

    juce::AudioBuffer<float> mono (1, 512);
    f.engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&mono, 0, 512));
    REQUIRE (mono.getMagnitude (0, 0, 512) > 0.4f);

    // Headphones carry the master at the default 50 % cue/master mix when nothing is cued...
    juce::AudioBuffer<float> quad (4, 512);
    f.engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&quad, 0, 512));
    REQUIRE (quad.getMagnitude (0, 0, 512) > 0.4f);
    REQUIRE_THAT (quad.getMagnitude (2, 0, 512), WithinAbs (0.5 * quad.getMagnitude (0, 0, 512), 0.03));

    // ...and a cued deck reaches the headphones even with its fader closed.
    f.send (CommandType::setCueMonitor, 0, 1.0);
    f.send (CommandType::setVolume, 0, 0.0);
    f.engine.post ({ CommandType::setHeadphoneMix, -1, 0.0 });
    for (int i = 0; i < 10; ++i)
        f.engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&quad, 0, 512));
    REQUIRE (quad.getMagnitude (0, 0, 512) < 1.0e-4f);
    REQUIRE (quad.getMagnitude (2, 0, 512) > 0.4f);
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

TEST_CASE ("The audio callback never allocates, even with key lock, EQ, filter, FX, sync and scripts",
           "[audio][engine][realtime]")
{
    audio::AudioEngine engine;
    engine.prepareToPlay (512, deviceRate);
    engine.loadTrack (0, test::clickTrack (30.0, 124.0));
    engine.loadTrack (1, test::clickTrack (30.0, 126.0, 0.2));
    engine.post ({ CommandType::setBeatgrid, 0, 124.0, 0.0 });
    engine.post ({ CommandType::setBeatgrid, 1, 126.0, 0.2 });
    engine.post ({ CommandType::play, 0 });
    renderCountingAllocations (engine, 4);   // let the first messages settle

    core::AutomationScript script;
    script.commands.push_back ({ 0, 1.0, { CommandType::play, 1 } });
    script.ramps.push_back ({ 0, 1.0, 3.0, 0, core::RampTarget::eqLow, 1.0, 0.0, core::RampShape::linear });
    script.ramps.push_back ({ 0, 1.0, 3.0, 0, core::RampTarget::crossfader, -1.0, 1.0, core::RampShape::sCurve });
    REQUIRE (engine.submitScript (script).empty());

    int allocations = 0;
    const std::vector<core::EngineCommand> commands {
        { CommandType::setKeyLock, 0, 1.0 }, { CommandType::setTempo, 0, 1.06 }, { CommandType::setFilter, 0, -0.5 },
        { CommandType::setFxType, 0, 1.0 },  { CommandType::setFxAmount, 0, 0.5 }, { CommandType::syncTo, 1, 0.0, 1.0 },
        { CommandType::setLoop, 0, 2.0, 4.0 }, { CommandType::seek, 1, 3.0 },      { CommandType::setFxType, 1, 2.0 },
        { CommandType::setFxAmount, 1, 0.4 }, { CommandType::setKeyShift, 1, -2.0 }, { CommandType::clearLoop, 0 },
        { CommandType::setFxType, 0, 3.0 },  { CommandType::setFxType, 0, 4.0 },    { CommandType::setCueMonitor, 1, 1.0 },
    };
    for (const auto& c : commands)
    {
        REQUIRE (engine.post (c) == CommandError::none);
        allocations += renderCountingAllocations (engine, 20);
    }
    REQUIRE (allocations == 0);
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
    auto decoded = audio::decodeFile (loader, test::fixture ("sine_440hz_1s.mp3"));
    REQUIRE (decoded.ok());
    REQUIRE (! decoded.track->waveform.empty());
    REQUIRE (engine.loadTrack (0, decoded.track) == CommandError::none);
    REQUIRE (engine.post ({ CommandType::play, 0, 0.0 }) == CommandError::none);

    const auto out = test::render (engine, 0.8, deviceRate);
    REQUIRE_THAT (test::rms (out, samples (0.1), samples (0.7)), WithinAbs (sineRms, 0.02));
    REQUIRE_THAT (test::estimateFrequency (out, deviceRate, samples (0.1), samples (0.7)), WithinAbs (440.0, 2.0));
}
