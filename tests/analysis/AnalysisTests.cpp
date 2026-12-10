// Music intelligence tests on synthetic audio with known ground truth.

#include "aidj/analysis/Analyzer.h"
#include "aidj/analysis/KeyDetector.h"
#include "aidj/analysis/StructureAnalyzer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <numbers>
#include <random>
#include <vector>

using namespace aidj;

namespace
{
constexpr double kRate = 44100.0;

struct Synth
{
    std::vector<float> out;
    explicit Synth (double seconds) : out (static_cast<std::size_t> (seconds * kRate), 0.0f) {}

    void kick (double t, float gain = 0.9f)
    {
        const auto start = static_cast<std::size_t> (t * kRate);
        for (std::size_t i = 0; i < static_cast<std::size_t> (0.25 * kRate) && start + i < out.size(); ++i)
        {
            const auto tt = static_cast<double> (i) / kRate;
            const auto f = 50.0 + 110.0 * std::exp (-tt * 35.0);
            out[start + i] += gain * static_cast<float> (std::sin (2.0 * std::numbers::pi * f * tt) * std::exp (-tt * 9.0));
        }
    }
    void hat (double t, std::mt19937& rng, float gain = 0.15f)
    {
        std::uniform_real_distribution<float> d (-1.0f, 1.0f);
        const auto start = static_cast<std::size_t> (t * kRate);
        for (std::size_t i = 0; i < static_cast<std::size_t> (0.04 * kRate) && start + i < out.size(); ++i)
            out[start + i] += gain * d (rng) * static_cast<float> (std::exp (-static_cast<double> (i) / kRate * 80.0));
    }
    void tone (double t0, double t1, double hz, float gain)
    {
        const auto a = static_cast<std::size_t> (t0 * kRate), b = std::min (out.size(), static_cast<std::size_t> (t1 * kRate));
        for (auto i = a; i < b; ++i)
        {
            const auto tt = static_cast<double> (i) / kRate;
            const auto env = std::min (1.0, std::min ((tt - t0) * 50.0, (t1 - tt) * 50.0));
            // A few harmonics so it resembles an instrument.
            const auto s = std::sin (2.0 * std::numbers::pi * hz * tt) + 0.4 * std::sin (4.0 * std::numbers::pi * hz * tt)
                         + 0.2 * std::sin (6.0 * std::numbers::pi * hz * tt);
            out[i] += gain * static_cast<float> (s * env);
        }
    }
    void chord (double t0, double t1, std::initializer_list<int> midi, float gain)
    {
        for (auto m : midi)
            tone (t0, t1, 440.0 * std::pow (2.0, (m - 69) / 12.0), gain);
    }
};

/** Four-on-the-floor loop with an accented bar start (bass note on the downbeat). */
Synth danceLoop (double bpm, double seconds, double firstBeat = 0.0)
{
    Synth s (seconds);
    std::mt19937 rng (7);
    const auto beat = 60.0 / bpm;
    int i = 0;
    for (double t = firstBeat; t < seconds - 0.3; t += beat, ++i)
    {
        s.kick (t, i % 4 == 0 ? 1.0f : 0.75f);
        s.hat (t + beat / 2.0, rng);
        if (i % 4 == 0)
            s.tone (t, t + beat * 0.9, 55.0, 0.25f);
    }
    return s;
}

core::TrackAnalysis analyse (const Synth& s)
{
    return analysis::analyseAudio (s.out.data(), nullptr, s.out.size(), kRate);
}
} // namespace

TEST_CASE ("Tempo is found within 0.1 BPM for steady dance loops", "[analysis][tempo]")
{
    const auto bpm = GENERATE (90.0, 120.0, 124.0, 128.0, 140.0, 174.0);
    const auto a = analyse (danceLoop (bpm, 60.0));
    INFO ("bpm " << bpm << " detected " << a.bpm);
    REQUIRE (a.status == core::AnalysisStatus::done);
    // 174 may legitimately be reported as 87 (half time); accept the octave but check precision.
    const auto detected = std::abs (a.bpm * 2.0 - bpm) < std::abs (a.bpm - bpm) ? a.bpm * 2.0 : a.bpm;
    CHECK (detected == Catch::Approx (bpm).margin (0.1));
    CHECK_FALSE (a.tempoChanges);
    CHECK (a.tempoStability > 0.8);
    CHECK (a.bpmConfidence > 0.3);
}

TEST_CASE ("Beat grid lands on the kicks and the downbeat on the accented beat", "[analysis][beats]")
{
    const double bpm = 126.0, first = 0.37;
    const auto a = analyse (danceLoop (bpm, 40.0, first));
    REQUIRE (a.status == core::AnalysisStatus::done);
    REQUIRE (a.beats.size() > 60);
    const auto beat = 60.0 / bpm;
    int onGrid = 0;
    for (auto b : a.beats)
    {
        const auto phase = std::fmod (b - first + 100.0 * beat, beat);
        if (std::min (phase, beat - phase) < 0.02)
            ++onGrid;
    }
    CHECK (onGrid >= static_cast<int> (a.beats.size()) - 2);
    REQUIRE_FALSE (a.downbeats.empty());
    const auto barPhase = std::fmod (a.firstDownbeat - first + 100.0 * 4.0 * beat, 4.0 * beat);
    CHECK (std::min (barPhase, 4.0 * beat - barPhase) < 0.03);
}

TEST_CASE ("Key detection recognises major and minor chord progressions", "[analysis][key]")
{
    SECTION ("A minor: Am - F - C - G")
    {
        Synth s (32.0);
        const std::initializer_list<int> chords[] = { { 57, 60, 64 }, { 53, 57, 60 }, { 48, 52, 55 }, { 55, 59, 62 } };
        for (int bar = 0; bar < 16; ++bar)
        {
            const auto& c = chords[bar % 4];
            s.chord (bar * 2.0, bar * 2.0 + 1.9, c, 0.1f);
            s.tone (bar * 2.0, bar * 2.0 + 1.9, 440.0 * std::pow (2.0, (*c.begin() - 12 - 69) / 12.0), 0.15f);
        }
        // Extra weight on the tonic as melodies usually give.
        for (int bar = 0; bar < 16; bar += 2)
            s.tone (bar * 2.0, bar * 2.0 + 0.9, 440.0, 0.08f);
        const auto a = analyse (s);
        REQUIRE (a.key.has_value());
        // Am-F-C-G uses exactly the notes of C major; the relative major (8B) is an accepted answer
        // and is harmonically equivalent on the Camelot wheel.
        CHECK (a.key->camelotNumber() == 8);
    }
    SECTION ("D major: D - G - A - D")
    {
        Synth s (32.0);
        const std::initializer_list<int> chords[] = { { 62, 66, 69 }, { 55, 59, 62 }, { 57, 61, 64 }, { 62, 66, 69 } };
        for (int bar = 0; bar < 16; ++bar)
            s.chord (bar * 2.0, bar * 2.0 + 1.9, chords[bar % 4], 0.1f);
        const auto a = analyse (s);
        REQUIRE (a.key.has_value());
        CHECK (a.key->camelot() == "10B");
        CHECK (a.keyConfidence > 0.1);
    }
}

TEST_CASE ("Drums-only audio reports no key rather than inventing one", "[analysis][key]")
{
    const auto a = analysis::keyFromChroma ({ 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 });
    CHECK_FALSE (a.key.has_value());
}

TEST_CASE ("Energy curve and sections follow a quiet-loud-quiet structure", "[analysis][structure]")
{
    // 128 BPM, 1 bar = 1.875 s. Intro 16 bars (kick only, quiet), main 32 bars (full, loud),
    // breakdown 16 bars (pads only), main 32 bars, outro 16 bars (kick only).
    const double bpm = 128.0, bar = 4.0 * 60.0 / bpm;
    const double sections[] = { 16, 32, 16, 32, 16 };
    double total = 0.0;
    for (auto b : sections)
        total += b * bar;
    Synth s (total + 0.5);
    std::mt19937 rng (3);
    double t = 0.0;
    for (int part = 0; part < 5; ++part)
    {
        const auto end = t + sections[part] * bar;
        const bool full = part == 1 || part == 3;
        const bool breakdown = part == 2;
        for (double x = t; x < end - 0.01; x += bar / 4.0)
        {
            if (! breakdown)
                s.kick (x, full ? 0.9f : 0.35f);
            if (full)
            {
                s.hat (x + bar / 8.0, rng, 0.25f);
                s.tone (x, x + bar / 4.0 * 0.8, 55.0, 0.3f);
            }
        }
        if (breakdown || full)
            s.chord (t, end, { 57, 60, 64 }, breakdown ? 0.06f : 0.08f);
        t = end;
    }
    const auto a = analyse (s);
    REQUIRE (a.status == core::AnalysisStatus::done);
    CHECK (a.bpm == Catch::Approx (bpm).margin (0.1));
    REQUIRE (a.sections.size() >= 4);
    CHECK (a.sections.front().label == core::SectionLabel::intro);
    CHECK (a.sections.back().label == core::SectionLabel::outro);
    // The intro ends near bar 16 (30 s).
    CHECK (a.sections.front().end == Catch::Approx (16 * bar).margin (bar * 4.01));
    // A low-energy section exists in the middle (the breakdown).
    bool foundBreakdown = false;
    for (const auto& sec : a.sections)
        if (sec.label == core::SectionLabel::breakdown && sec.start > 40.0 && sec.start < 120.0)
            foundBreakdown = true;
    CHECK (foundBreakdown);
    // Energy curve: the main part is louder than the intro.
    CHECK (a.energyAt (60.0) > a.energyAt (10.0) + 0.1);
    // Mixing points: an entry at the start, an exit at the outro.
    bool entryAtStart = false, exitAtOutro = false;
    for (const auto& p : a.mixPoints)
    {
        if (p.kind == core::MixPointKind::entry && p.time < 1.0)
            entryAtStart = true;
        if (p.kind == core::MixPointKind::exit && std::abs (p.time - a.sections.back().start) < 0.5)
            exitAtOutro = true;
    }
    CHECK (entryAtStart);
    CHECK (exitAtOutro);
}

TEST_CASE ("Analysis rejects silence and very short audio honestly", "[analysis]")
{
    std::vector<float> silence (static_cast<std::size_t> (20.0 * kRate), 0.0f);
    auto a = analysis::analyseAudio (silence.data(), nullptr, silence.size(), kRate);
    CHECK (a.status == core::AnalysisStatus::failed);
    CHECK (a.error == "track is silent");
    std::vector<float> shortClip (static_cast<std::size_t> (2.0 * kRate), 0.1f);
    a = analysis::analyseAudio (shortClip.data(), nullptr, shortClip.size(), kRate);
    CHECK (a.status == core::AnalysisStatus::failed);
}

TEST_CASE ("Analysis is deterministic and reports model versions", "[analysis]")
{
    const auto loop = danceLoop (122.0, 30.0);
    const auto a = analyse (loop), b = analyse (loop);
    CHECK (a.bpm == b.bpm);
    CHECK (a.beats == b.beats);
    CHECK (a.modelVersions.find ("beats=dsp-beat-1") != std::string::npos);
}

TEST_CASE ("Analysis can be cancelled", "[analysis]")
{
    const auto loop = danceLoop (122.0, 30.0);
    std::atomic<bool> cancel { true };
    analysis::AnalysisProgress progress;
    progress.cancel = &cancel;
    const auto a = analysis::analyseAudio (loop.out.data(), nullptr, loop.out.size(), kRate, {}, progress);
    CHECK (a.status == core::AnalysisStatus::failed);
    CHECK (a.error == "cancelled");
}
