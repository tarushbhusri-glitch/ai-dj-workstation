#pragma once

#include <string>

namespace aidj::core
{

/** Formats seconds as "m:ss.t" (e.g. 83.46 -> "1:23.4"). Negative/NaN values format as "0:00.0". */
[[nodiscard]] std::string formatPlaybackTime (double seconds);

/** Converts a linear gain to decibels; returns `floorDb` for gains at or below the floor. */
[[nodiscard]] double gainToDecibels (double gain, double floorDb = -100.0) noexcept;

/** Converts decibels to linear gain; values at or below `floorDb` return 0. */
[[nodiscard]] double decibelsToGain (double decibels, double floorDb = -100.0) noexcept;

} // namespace aidj::core
