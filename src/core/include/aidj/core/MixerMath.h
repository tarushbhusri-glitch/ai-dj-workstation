#pragma once
// Pure mixer maths shared by the audio engine, the UI and the AI DJ layer: crossfader
// curves, EQ knob law, filter knob law, tempo ranges. No state, no allocation.

#include <cstdint>

namespace aidj::core
{

enum class CrossfaderCurve : std::uint8_t
{
    smooth = 0,   // constant power: no volume dip in the middle, gentle blends
    dipless = 1,  // both sides at full level across the middle, fades only near the ends
    sharp = 2     // scratch / cut curve: a deck reaches full level within a few percent of travel
};

enum class CrossfaderAssign : std::uint8_t
{
    a = 0,
    b = 1,
    thru = 2
};

struct CrossfaderGains
{
    double a = 1.0;
    double b = 1.0;
};

/** Gains for both crossfader sides at `position` (-1 = full A, +1 = full B). Values are clamped. */
[[nodiscard]] CrossfaderGains crossfaderGains (double position, CrossfaderCurve curve) noexcept;

/** Gain a deck receives from the crossfader given its assignment. */
[[nodiscard]] double crossfaderGainFor (CrossfaderAssign assign, double position, CrossfaderCurve curve) noexcept;

/** EQ knob law. knob 0..1: 0 = kill (gain 0), 0.5 = unity, 1 = +6 dB. */
[[nodiscard]] double eqKnobToGain (double knob) noexcept;
[[nodiscard]] double eqGainToKnob (double gain) noexcept;

/** Cut-offs for the single-knob DJ filter. knob -1..+1: negative = low-pass, positive = high-pass. */
struct FilterSetting
{
    bool lowPassActive = false;
    bool highPassActive = false;
    double lowPassHz = 20000.0;
    double highPassHz = 20.0;
};

inline constexpr double kFilterDeadZone = 0.02;

[[nodiscard]] FilterSetting filterKnobToCutoffs (double knob, double sampleRate) noexcept;

/** Tempo fader ranges offered in the UI (percent either side of the original tempo). */
inline constexpr double kTempoRangesPercent[] = { 6.0, 10.0, 16.0, 50.0 };

/** Fader percent -> playback ratio, e.g. +8 % -> 1.08. */
[[nodiscard]] constexpr double tempoRatioFromPercent (double percent) noexcept { return 1.0 + percent / 100.0; }

/** Effective BPM of a deck playing at `ratio`. */
[[nodiscard]] constexpr double effectiveBpm (double originalBpm, double ratio) noexcept { return originalBpm * ratio; }

} // namespace aidj::core
