#include "aidj/analysis/DemoTrack.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

namespace aidj::analysis
{

std::vector<DemoSection> shortDemoStructure()
{
    return { { "intro", 8 }, { "drop", 16 }, { "breakdown", 8 }, { "drop", 16 }, { "outro", 8 } };
}

std::vector<float> renderDemoTrack (const DemoTrackSpec& spec)
{
    const auto sr = spec.sampleRate;
    const auto beat = 60.0 / spec.bpm;
    const auto bar = 4.0 * beat;
    int totalBars = 0;
    for (const auto& s : spec.sections)
        totalBars += s.bars;
    const auto n = static_cast<std::size_t> ((totalBars * bar + 1.0) * sr);
    std::vector<double> out (n, 0.0);
    std::mt19937 rng (spec.seed);
    std::uniform_real_distribution<double> noise (-1.0, 1.0);
    constexpr auto twoPi = 2.0 * std::numbers::pi;

    std::vector<double> kick (static_cast<std::size_t> (0.3 * sr));
    for (std::size_t i = 0; i < kick.size(); ++i)
    {
        const auto t = static_cast<double> (i) / sr;
        kick[i] = std::sin (twoPi * (50.0 * t + 110.0 / 35.0 * (1.0 - std::exp (-35.0 * t)))) * std::exp (-9.0 * t);
    }
    std::vector<double> hat (static_cast<std::size_t> (0.05 * sr));
    for (std::size_t i = 0; i < hat.size(); ++i)
        hat[i] = noise (rng) * std::exp (-80.0 * static_cast<double> (i) / sr);

    auto add = [&] (const std::vector<double>& sig, double t, double g) {
        const auto s = static_cast<std::size_t> (t * sr);
        for (std::size_t i = 0; i < sig.size() && s + i < n; ++i)
            out[s + i] += g * sig[i];
    };
    auto tone = [&] (double t0, double t1, double hz, double g) {
        const auto s = static_cast<std::size_t> (t0 * sr);
        const auto e = std::min (n, static_cast<std::size_t> (t1 * sr));
        for (auto i = s; i < e; ++i)
        {
            const auto tt = static_cast<double> (i - s) / sr;
            const auto env = std::min ({ 1.0, tt * 40.0, (t1 - t0 - tt) * 40.0 });
            out[i] += g * env
                      * (std::sin (twoPi * hz * tt) + 0.4 * std::sin (2.0 * twoPi * hz * tt) + 0.2 * std::sin (3.0 * twoPi * hz * tt));
        }
    };
    auto hz = [] (int midi) { return 440.0 * std::pow (2.0, (midi - 69) / 12.0); };

    const int third = spec.minor ? 3 : 4;
    const int prog[4] = { 0, spec.minor ? -4 : 5, spec.minor ? 3 : 7, spec.minor ? -2 : -3 };
    double t = 0.0;
    for (const auto& sec : spec.sections)
    {
        const bool intro = sec.name == "intro" || sec.name == "outro";
        const bool build = sec.name == "build";
        const bool drop = sec.name == "drop";
        const bool harmonic = drop || build || sec.name == "breakdown";
        for (int b = 0; b < sec.bars; ++b)
        {
            const auto bt = t + b * bar;
            const auto chord = spec.rootMidi + prog[(b / 2) % 4];
            if (harmonic)
                for (const int m : { chord, chord + third, chord + 7 })
                    tone (bt, bt + bar * 0.98, hz (m + 12), drop ? 0.06 : 0.05);
            const auto rise = static_cast<double> (b) / sec.bars;
            for (int q = 0; q < 4; ++q)
            {
                const auto x = bt + q * beat;
                if (intro)
                {
                    add (kick, x, 0.6);
                    add (hat, x + beat / 2, 0.1);
                }
                if (build)
                {
                    add (kick, x, 0.5 + 0.4 * rise);
                    add (hat, x + beat / 2, 0.1 + 0.15 * rise);
                }
                if (drop)
                {
                    add (kick, x, 0.95);
                    add (hat, x + beat / 2, 0.25);
                    tone (x + beat / 2, x + beat * 0.95, hz (chord - 24), 0.3);
                }
            }
        }
        t += sec.bars * bar;
    }

    double peak = 1.0e-9;
    for (const auto v : out)
        peak = std::max (peak, std::abs (v));
    std::vector<float> result (n);
    for (std::size_t i = 0; i < n; ++i)
        result[i] = static_cast<float> (out[i] / peak * 0.89);
    return result;
}

} // namespace aidj::analysis
