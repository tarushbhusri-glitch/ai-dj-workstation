#include "aidj/analysis/Features.h"

#include "aidj/analysis/Fft.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace aidj::analysis
{

std::size_t Features::frameAt (double seconds) const noexcept
{
    if (seconds <= 0.0 || frameRate <= 0.0 || onset.empty())
        return 0;
    return std::min (onset.size() - 1, static_cast<std::size_t> (seconds * frameRate + 0.5));
}

std::vector<float> toMono (const float* left, const float* right, std::size_t frames, double sourceRate, double targetRate)
{
    std::vector<float> mono (frames);
    for (std::size_t i = 0; i < frames; ++i)
        mono[i] = 0.5f * (left[i] + (right != nullptr ? right[i] : left[i]));
    if (sourceRate <= 0.0 || std::abs (sourceRate - targetRate) < 1.0)
        return mono;

    const auto ratio = sourceRate / targetRate;
    if (ratio > 1.0)
    {
        // Simple anti-alias: moving average over the decimation factor (adequate for analysis).
        const auto width = std::max<std::size_t> (1, static_cast<std::size_t> (std::floor (ratio)));
        std::vector<float> smoothed (frames);
        double acc = 0.0;
        for (std::size_t i = 0; i < frames; ++i)
        {
            acc += mono[i];
            if (i >= width)
                acc -= mono[i - width];
            smoothed[i] = static_cast<float> (acc / static_cast<double> (std::min (i + 1, width)));
        }
        mono.swap (smoothed);
    }
    const auto outFrames = static_cast<std::size_t> (static_cast<double> (frames) / ratio);
    std::vector<float> out (outFrames);
    for (std::size_t i = 0; i < outFrames; ++i)
    {
        const auto pos = static_cast<double> (i) * ratio;
        const auto i0 = static_cast<std::size_t> (pos);
        const auto frac = static_cast<float> (pos - static_cast<double> (i0));
        const auto a = mono[std::min (i0, frames - 1)];
        const auto b = mono[std::min (i0 + 1, frames - 1)];
        out[i] = a + (b - a) * frac;
    }
    return out;
}

bool computeFeatures (const std::vector<float>& mono, const FeatureOptions& options, Features& out,
                      const std::atomic<bool>* cancel, const std::function<void (double)>& progress)
{
    out = {};
    out.sampleRate = options.targetRate;
    out.hopSize = options.hopSize;
    out.frameRate = options.targetRate / options.hopSize;
    out.durationSeconds = static_cast<double> (mono.size()) / options.targetRate;

    const auto n = static_cast<std::size_t> (options.frameSize);
    const auto hop = static_cast<std::size_t> (options.hopSize);
    if (mono.size() < n)
        return true;
    const auto numFrames = (mono.size() - n) / hop + 1;

    Fft fft (options.frameSize);
    std::vector<float> window (n), frame (n), mags;
    for (std::size_t i = 0; i < n; ++i)
        window[i] = static_cast<float> (0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * static_cast<double> (i) / static_cast<double> (n)));

    const auto bins = n / 2 + 1;
    const auto binHz = options.targetRate / static_cast<double> (n);
    auto binOf = [&] (double hz) { return std::min (bins - 1, static_cast<std::size_t> (hz / binHz)); };
    const auto lowEnd = binOf (150.0), midEnd = binOf (2500.0);
    const auto vocalStart = binOf (250.0), vocalEnd = binOf (3500.0);

    // Pitch class of each bin in the chroma range (200 Hz .. 2.5 kHz; lower notes are not
    // resolved by a 2048-point frame at 22 kHz).
    std::vector<int> pitchClass (bins, -1);
    for (std::size_t b = binOf (200.0); b <= binOf (2500.0); ++b)
    {
        const auto hz = static_cast<double> (b) * binHz;
        if (hz <= 0.0)
            continue;
        const auto midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
        pitchClass[b] = static_cast<int> (std::lround (midi)) % 12;
        if (pitchClass[b] < 0)
            pitchClass[b] += 12;
    }

    // Onset bands: 24 log-spaced bands from 30 Hz to 11 kHz, so the many high-frequency bins of a
    // hi-hat do not outweigh a kick drum (per-band rather than per-bin spectral flux).
    constexpr int kOnsetBands = 24;
    std::vector<std::size_t> bandEdge (kOnsetBands + 1);
    for (int i = 0; i <= kOnsetBands; ++i)
        bandEdge[static_cast<std::size_t> (i)] = std::max<std::size_t> (1, binOf (30.0 * std::pow (11000.0 / 30.0, i / static_cast<double> (kOnsetBands))));
    std::vector<float> prevBandLog (kOnsetBands, 0.0f);
    const auto lowBands = [&]
    {
        int k = 0;
        while (k < kOnsetBands && bandEdge[static_cast<std::size_t> (k + 1)] <= lowEnd)
            ++k;
        return std::max (1, k);
    }();

    out.onset.resize (numFrames);
    out.onsetLow.resize (numFrames);
    out.rms.resize (numFrames);
    out.bandLow.resize (numFrames);
    out.bandMid.resize (numFrames);
    out.bandHigh.resize (numFrames);
    out.centroid.resize (numFrames);
    out.vocalBand.resize (numFrames);
    out.vocalMotion.resize (numFrames);
    std::array<std::vector<float>, 4> vocalHistory;
    out.chroma.resize (numFrames);

    for (std::size_t f = 0; f < numFrames; ++f)
    {
        if ((f & 255) == 0)
        {
            if (cancel != nullptr && cancel->load())
                return false;
            if (progress)
                progress (static_cast<double> (f) / static_cast<double> (numFrames));
        }
        const auto* src = mono.data() + f * hop;
        double sumSq = 0.0;
        for (std::size_t i = 0; i < n; ++i)
        {
            frame[i] = src[i] * window[i];
            sumSq += static_cast<double> (src[i]) * src[i];
        }
        out.rms[f] = static_cast<float> (std::sqrt (sumSq / static_cast<double> (n)));
        fft.magnitudes (frame.data(), mags);

        double flux = 0.0, fluxLow = 0.0, eLow = 0.0, eMid = 0.0, eHigh = 0.0, weighted = 0.0, total = 0.0;
        std::array<float, 12> chroma {};
        for (std::size_t b = 1; b < bins; ++b)
        {
            const auto m = mags[b];
            const auto e = static_cast<double> (m) * m;
            if (b <= lowEnd)
                eLow += e;
            else if (b <= midEnd)
                eMid += e;
            else
                eHigh += e;
            weighted += e * static_cast<double> (b) * binHz;
            total += e;
            if (pitchClass[b] >= 0)
                chroma[static_cast<std::size_t> (pitchClass[b])] += std::sqrt (m);
        }
        flux = 0.0;
        fluxLow = 0.0;
        for (int k = 0; k < kOnsetBands; ++k)
        {
            const auto a = bandEdge[static_cast<std::size_t> (k)];
            const auto b = std::max (a + 1, bandEdge[static_cast<std::size_t> (k + 1)]);
            double e = 0.0;
            for (auto bin = a; bin < b && bin < bins; ++bin)
                e += mags[bin];
            const auto lg = static_cast<float> (std::log1p (10.0 * e / static_cast<double> (b - a)));
            const auto d = lg - prevBandLog[static_cast<std::size_t> (k)];
            prevBandLog[static_cast<std::size_t> (k)] = lg;
            if (d > 0.0f)
            {
                flux += d;
                if (k < lowBands)
                    fluxLow += d;
            }
        }
        out.onset[f] = static_cast<float> (flux);
        out.onsetLow[f] = static_cast<float> (fluxLow);
        const auto et = std::max (1.0e-12, eLow + eMid + eHigh);
        out.bandLow[f] = static_cast<float> (eLow / et);
        out.bandMid[f] = static_cast<float> (eMid / et);
        out.bandHigh[f] = static_cast<float> (eHigh / et);
        out.centroid[f] = static_cast<float> (total > 0.0 ? weighted / total : 0.0);

        // Harmonic peakiness in the vocal range: share of energy in local spectral peaks.
        double peakE = 0.0, bandE = 0.0;
        for (std::size_t b = std::max<std::size_t> (vocalStart, 2); b + 2 < std::min (vocalEnd, bins); ++b)
        {
            const auto e = static_cast<double> (mags[b]) * mags[b];
            bandE += e;
            if (mags[b] > mags[b - 1] && mags[b] > mags[b + 1] && mags[b] > mags[b - 2] && mags[b] > mags[b + 2])
                peakE += e;
        }
        out.vocalBand[f] = static_cast<float> (bandE > 1.0e-12 ? peakE / bandE : 0.0);

        // Pitch motion in the vocal band: share of the strong spectral peaks (>= 1/8 of the
        // strongest) that were not peaks ~90 ms earlier. Sustained chords and pads keep their
        // peaks; sung lines glide and change notes. Weak noise peaks from drums are ignored.
        {
            auto& previous = vocalHistory[f % 4];   // peak map of frame f-4
            const auto lo = std::max<std::size_t> (vocalStart, 2), hi = std::min (vocalEnd, bins) - 2;
            float strongest = 0.0f;
            for (auto b = lo; b < hi; ++b)
                strongest = std::max (strongest, mags[b]);
            std::vector<float> peaks (bins, 0.0f);
            double moved = 0.0, peakTotal = 0.0;
            for (auto b = lo; b < hi; ++b)
            {
                const auto m = mags[b];
                if (m < strongest * 0.125f || ! (m > mags[b - 1] && m > mags[b + 1] && m >= mags[b - 2] && m >= mags[b + 2]))
                    continue;
                peaks[b] = m;
                const auto e = static_cast<double> (m) * m;
                peakTotal += e;
                const bool wasPeak = ! previous.empty() && (previous[b] > 0.0f || previous[b - 1] > 0.0f || previous[b + 1] > 0.0f);
                if (! wasPeak)
                    moved += e;
            }
            out.vocalMotion[f] = static_cast<float> (peakTotal > 0.0 ? moved / peakTotal : 0.0);
            previous.swap (peaks);
        }

        float cmax = 0.0f;
        for (auto c : chroma)
            cmax = std::max (cmax, c);
        if (cmax > 0.0f)
            for (auto& c : chroma)
                c /= cmax;
        out.chroma[f] = chroma;
    }
    if (! out.onset.empty())
        out.onset[0] = out.onsetLow[0] = 0.0f;   // first frame has no predecessor

    auto normalise = [] (std::vector<float>& v)
    {
        const auto mx = v.empty() ? 0.0f : *std::max_element (v.begin(), v.end());
        if (mx > 0.0f)
            for (auto& x : v)
                x /= mx;
    };
    normalise (out.onset);
    normalise (out.onsetLow);
    if (progress)
        progress (1.0);
    return true;
}

} // namespace aidj::analysis
