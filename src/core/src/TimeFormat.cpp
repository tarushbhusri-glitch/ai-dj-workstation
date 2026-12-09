#include "aidj/core/TimeFormat.h"

#include <cmath>
#include <cstdio>

namespace aidj::core
{

std::string formatPlaybackTime (double seconds)
{
    if (! std::isfinite (seconds) || seconds < 0.0)
        seconds = 0.0;

    // Work in tenths so that rounding can never produce "0:60.0".
    const auto tenths = static_cast<long long> (std::floor (seconds * 10.0 + 1.0e-6));
    const auto minutes = tenths / 600;
    const auto secs = (tenths / 10) % 60;
    const auto frac = tenths % 10;

    char buffer[48];
    std::snprintf (buffer, sizeof (buffer), "%lld:%02lld.%lld", minutes, secs, frac);
    return buffer;
}

double gainToDecibels (double gain, double floorDb) noexcept
{
    if (! (gain > 0.0))
        return floorDb;
    const auto db = 20.0 * std::log10 (gain);
    return db > floorDb ? db : floorDb;
}

double decibelsToGain (double decibels, double floorDb) noexcept
{
    if (decibels <= floorDb)
        return 0.0;
    return std::pow (10.0, decibels / 20.0);
}

} // namespace aidj::core
