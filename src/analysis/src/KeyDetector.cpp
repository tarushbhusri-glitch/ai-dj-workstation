#include "aidj/analysis/KeyDetector.h"

#include <algorithm>
#include <cmath>

namespace aidj::analysis
{

namespace
{
constexpr std::array<double, 12> kMajor { 0.748, 0.060, 0.488, 0.082, 0.670, 0.460, 0.096, 0.715, 0.104, 0.366, 0.057, 0.400 };
constexpr std::array<double, 12> kMinor { 0.712, 0.084, 0.474, 0.618, 0.049, 0.460, 0.105, 0.747, 0.404, 0.067, 0.133, 0.330 };

double correlation (const std::array<double, 12>& x, const std::array<double, 12>& profile, int shift)
{
    double mx = 0.0, my = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        mx += x[static_cast<std::size_t> (i)];
        my += profile[static_cast<std::size_t> (i)];
    }
    mx /= 12.0;
    my /= 12.0;
    double sxy = 0.0, sxx = 0.0, syy = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        const auto a = x[static_cast<std::size_t> ((i + shift) % 12)] - mx;
        const auto b = profile[static_cast<std::size_t> (i)] - my;
        sxy += a * b;
        sxx += a * a;
        syy += b * b;
    }
    return sxx > 0.0 && syy > 0.0 ? sxy / std::sqrt (sxx * syy) : 0.0;
}

std::array<double, 12> meanChroma (const Features& f, std::size_t from, std::size_t to)
{
    std::array<double, 12> sum {};
    const auto maxRms = f.rms.empty() ? 0.0f : *std::max_element (f.rms.begin(), f.rms.end());
    for (auto i = from; i < to && i < f.numFrames(); ++i)
    {
        // Weight by loudness; skip near-silent frames whose normalised chroma is noise.
        const auto w = maxRms > 0.0f ? f.rms[i] / maxRms : 0.0f;
        if (w < 0.05f)
            continue;
        // Emphasise tonal frames (high harmonic peakiness), de-emphasise drum hits.
        const auto tonal = 0.3 + f.vocalBand[i];
        for (std::size_t k = 0; k < 12; ++k)
            sum[k] += static_cast<double> (f.chroma[i][k]) * w * tonal;
    }
    return sum;
}
} // namespace

KeyResult keyFromChroma (const std::array<double, 12>& chroma)
{
    KeyResult r;
    double total = 0.0;
    for (auto c : chroma)
        total += c;
    if (total <= 0.0)
        return r;
    for (int tonic = 0; tonic < 12; ++tonic)
    {
        r.scores[static_cast<std::size_t> (tonic)] = correlation (chroma, kMajor, tonic);
        r.scores[static_cast<std::size_t> (tonic + 12)] = correlation (chroma, kMinor, tonic);
    }
    const auto best = static_cast<int> (std::max_element (r.scores.begin(), r.scores.end()) - r.scores.begin());
    double second = -1.0;
    for (int i = 0; i < 24; ++i)
        if (i != best)
            second = std::max (second, r.scores[static_cast<std::size_t> (i)]);
    const auto top = r.scores[static_cast<std::size_t> (best)];
    if (top <= 0.2)
        return r;   // no tonal centre (e.g. drums only)
    r.key = core::MusicalKey::fromIndex (best);
    r.confidence = std::clamp ((top - second) * 6.0 + (top - 0.5) * 0.8, 0.0, 1.0);
    return r;
}

KeyResult detectKey (const Features& f)
{
    auto r = keyFromChroma (meanChroma (f, 0, f.numFrames()));
    if (! r.key || f.frameRate <= 0.0)
        return r;

    // Windowed keys for modulation detection.
    const auto window = static_cast<std::size_t> (32.0 * f.frameRate);
    if (f.numFrames() < window * 3)
        return r;
    std::optional<core::MusicalKey> current = r.key;
    std::optional<core::MusicalKey> candidate;
    double candidateTime = 0.0;
    int candidateRuns = 0;
    for (std::size_t start = 0; start + window <= f.numFrames(); start += window / 2)
    {
        const auto local = keyFromChroma (meanChroma (f, start, start + window));
        if (! local.key || local.confidence < 0.25)
            continue;
        if (*local.key == *current)
        {
            candidate.reset();
            candidateRuns = 0;
            continue;
        }
        if (candidate && *candidate == *local.key)
        {
            if (++candidateRuns >= 3)   // three half-overlapping windows = ~64 s
            {
                r.changes.push_back ({ candidateTime, *candidate, local.confidence });
                current = candidate;
                candidate.reset();
                candidateRuns = 0;
            }
        }
        else
        {
            candidate = local.key;
            candidateTime = f.frameTime (start);
            candidateRuns = 1;
        }
    }
    return r;
}

} // namespace aidj::analysis
