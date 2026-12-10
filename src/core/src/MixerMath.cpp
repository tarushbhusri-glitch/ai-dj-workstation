#include "aidj/core/MixerMath.h"

#include <algorithm>
#include <cmath>

namespace aidj::core
{

namespace
{
constexpr double kPi = 3.14159265358979323846;

double clamp (double v, double lo, double hi) noexcept
{
    if (! std::isfinite (v))
        return lo;
    return std::min (hi, std::max (lo, v));
}
} // namespace

CrossfaderGains crossfaderGains (double position, CrossfaderCurve curve) noexcept
{
    const auto x = (clamp (position, -1.0, 1.0) + 1.0) * 0.5;   // 0 = full A, 1 = full B

    switch (curve)
    {
        case CrossfaderCurve::smooth:
            return { std::cos (x * kPi * 0.5), std::sin (x * kPi * 0.5) };

        case CrossfaderCurve::dipless:
            return { std::min (1.0, 2.0 * (1.0 - x)), std::min (1.0, 2.0 * x) };

        case CrossfaderCurve::sharp:
        {
            constexpr double slope = 16.0;   // full level after 1/16 of the travel
            return { std::min (1.0, slope * (1.0 - x)), std::min (1.0, slope * x) };
        }
    }
    return {};
}

double crossfaderGainFor (CrossfaderAssign assign, double position, CrossfaderCurve curve) noexcept
{
    if (assign == CrossfaderAssign::thru)
        return 1.0;

    const auto g = crossfaderGains (position, curve);
    return assign == CrossfaderAssign::a ? g.a : g.b;
}

double eqKnobToGain (double knob) noexcept
{
    const auto k = clamp (knob, 0.0, 1.0);
    if (k <= 0.01)
        return 0.0;   // kill
    if (k <= 0.5)
    {
        const auto r = k / 0.5;
        return r * r;   // -inf .. 0 dB, -12 dB at a quarter turn
    }
    const auto db = 6.0 * (k - 0.5) / 0.5;
    return std::pow (10.0, db / 20.0);
}

double eqGainToKnob (double gain) noexcept
{
    const auto g = clamp (gain, 0.0, 4.0);
    if (g <= 0.0)
        return 0.0;
    if (g <= 1.0)
        return 0.5 * std::sqrt (g);
    const auto db = 20.0 * std::log10 (g);
    return std::min (1.0, 0.5 + 0.5 * db / 6.0);
}

FilterSetting filterKnobToCutoffs (double knob, double sampleRate) noexcept
{
    FilterSetting s;
    const auto k = clamp (knob, -1.0, 1.0);
    const auto nyquistSafe = std::max (1000.0, 0.45 * (sampleRate > 0.0 ? sampleRate : 44100.0));
    s.lowPassHz = std::min (20000.0, nyquistSafe);
    s.highPassHz = 20.0;

    if (k < -kFilterDeadZone)
    {
        // Exponential sweep: 20 kHz at the dead zone down to 60 Hz at full travel.
        const auto t = (-k - kFilterDeadZone) / (1.0 - kFilterDeadZone);
        s.lowPassActive = true;
        s.lowPassHz = std::min (s.lowPassHz, 20000.0 * std::pow (60.0 / 20000.0, t));
    }
    else if (k > kFilterDeadZone)
    {
        // 20 Hz up to 10 kHz.
        const auto t = (k - kFilterDeadZone) / (1.0 - kFilterDeadZone);
        s.highPassActive = true;
        s.highPassHz = std::min (nyquistSafe, 20.0 * std::pow (10000.0 / 20.0, t));
    }
    return s;
}

} // namespace aidj::core
