#include "aidj/analysis/RhythmAnalyzer.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <numeric>

namespace aidj::analysis
{

namespace
{
double sampleAt (const std::vector<float>& v, double index)
{
    if (index < 0.0 || index >= static_cast<double> (v.size() - 1))
        return 0.0;
    const auto i = static_cast<std::size_t> (index);
    const auto frac = index - static_cast<double> (i);
    return v[i] + (v[i + 1] - v[i]) * frac;
}

double median (std::vector<double> v)
{
    if (v.empty())
        return 0.0;
    std::nth_element (v.begin(), v.begin() + static_cast<std::ptrdiff_t> (v.size() / 2), v.end());
    return v[v.size() / 2];
}

/** Phase-coherent onset energy for a period (in frames): |sum o(t) e^{-i 2 pi t / P}|. */
std::complex<double> combResponse (const std::vector<float>& env, double periodFrames, std::size_t from = 0,
                                   std::size_t to = static_cast<std::size_t> (-1))
{
    std::complex<double> acc { 0.0, 0.0 };
    const auto w = 2.0 * std::numbers::pi / periodFrames;
    // Recurrence for e^{-i w t} to avoid a sin/cos per frame.
    const std::complex<double> step { std::cos (w), -std::sin (w) };
    std::complex<double> rot { std::cos (w * static_cast<double> (from)), -std::sin (w * static_cast<double> (from)) };
    to = std::min (to, env.size());
    for (std::size_t t = from; t < to; ++t)
    {
        acc += static_cast<double> (env[t]) * rot;
        rot *= step;
        if ((t & 1023) == 1023)
            rot /= std::abs (rot);   // keep unit length
    }
    return acc;
}
} // namespace

std::vector<float> beatOnsetEnvelope (const Features& f)
{
    const auto n = f.numFrames();
    std::vector<float> env (n);
    for (std::size_t i = 0; i < n; ++i)
        env[i] = f.onset[i] + 0.7f * f.onsetLow[i];
    // Remove the local mean (~0.4 s) and half-wave rectify.
    const auto half = std::max<std::size_t> (2, static_cast<std::size_t> (0.2 * f.frameRate));
    std::vector<double> prefix (n + 1, 0.0);
    for (std::size_t i = 0; i < n; ++i)
        prefix[i + 1] = prefix[i] + env[i];
    std::vector<float> out (n);
    for (std::size_t i = 0; i < n; ++i)
    {
        const auto a = i > half ? i - half : 0;
        const auto b = std::min (n, i + half + 1);
        const auto mean = (prefix[b] - prefix[a]) / static_cast<double> (b - a);
        out[i] = static_cast<float> (std::max (0.0, env[i] - mean));
    }
    const auto mx = out.empty() ? 0.0f : *std::max_element (out.begin(), out.end());
    if (mx > 0.0f)
        for (auto& x : out)
            x /= mx;
    return out;
}

RhythmResult analyseRhythm (const Features& f, const RhythmOptions& options)
{
    RhythmResult r;
    r.beatsPerBar = options.beatsPerBar;
    const auto env = beatOnsetEnvelope (f);
    const auto n = env.size();
    const auto fr = f.frameRate;
    if (n < static_cast<std::size_t> (fr * 4.0))   // need a few seconds
        return r;
    double envSum = 0.0;
    for (auto x : env)
        envSum += x;
    if (envSum <= 1.0e-6)
        return r;

    //== 1. Coarse tempo from phase-coherent comb responses ======================
    // |sum o(t) e^{-i 2 pi t / P}| is large only when onsets repeat with period P *and* stay in
    // phase, which rejects the 3:2 and 2:3 confusions an autocorrelation is prone to.
    const auto lagFor = [fr] (double bpm) { return 60.0 * fr / bpm; };
    // Summed over ~20 s chunks: each chunk's response is ~3 BPM wide, so a 0.25 BPM search step
    // cannot miss the main lobe, and slow tempo drift does not cancel the sum.
    const auto chunk = static_cast<std::size_t> (20.0 * fr);
    auto chunkedResponse = [&] (double cand)
    {
        double sum = 0.0;
        for (std::size_t a = 0; a < n; a += chunk)
            sum += std::abs (combResponse (env, lagFor (cand), a, a + chunk));
        return sum;
    };
    double bestScore = -1.0, bpm = 0.0;
    for (double cand = 50.0; cand <= 220.0; cand += 0.25)
    {
        const auto octaves = std::log2 (cand / options.priorBpm);
        const auto prior = std::exp (-0.5 * octaves * octaves / (0.8 * 0.8));
        const auto score = prior * chunkedResponse (cand);
        if (score > bestScore)
        {
            bestScore = score;
            bpm = cand;
        }
    }
    if (bpm <= 0.0)
        return r;
    // Fast candidates (> 160) are halved when every other beat is weaker: c(B/2) ~ strong - weak,
    // c(B) ~ strong + weak. Hip-hop at 90 with off-beat hats halves; drum & bass at 174 (kick and
    // snare alternate, both strong) stays.
    if (bpm > 160.0 && bpm / 2.0 >= options.minBpm)
    {
        const auto full = chunkedResponse (bpm);
        const auto half = chunkedResponse (bpm / 2.0);
        if (full > 0.0 && half / full > 0.35)
            bpm /= 2.0;
    }
    while (bpm < options.minBpm)
        bpm *= 2.0;
    while (bpm > options.maxBpm)
        bpm /= 2.0;

    //== 2. Dynamic-programming beat tracking ===================================
    const auto period = lagFor (bpm);
    std::vector<double> score (n, 0.0);
    std::vector<long> back (n, -1);
    const double tightness = 100.0;
    const auto lo = static_cast<long> (std::round (period * 0.5));
    const auto hi = static_cast<long> (std::round (period * 2.0));
    for (std::size_t t = 0; t < n; ++t)
    {
        double best = 0.0;
        long arg = -1;
        for (long d = lo; d <= hi; ++d)
        {
            const auto prev = static_cast<long> (t) - d;
            if (prev < 0)
                break;
            const auto penalty = std::log (static_cast<double> (d) / period);
            const auto s = score[static_cast<std::size_t> (prev)] - tightness * penalty * penalty;
            if (arg < 0 || s > best)
            {
                best = s;
                arg = prev;
            }
        }
        score[t] = env[t] + (arg >= 0 ? std::max (0.0, best) : 0.0);
        back[t] = arg >= 0 && best > 0.0 ? arg : -1;
    }
    // Backtrace from the best score in the last period.
    std::size_t end = n - 1;
    {
        const auto from = n > static_cast<std::size_t> (period) ? n - static_cast<std::size_t> (period) : 0;
        double best = -1.0;
        for (std::size_t t = from; t < n; ++t)
            if (score[t] > best)
            {
                best = score[t];
                end = t;
            }
    }
    std::vector<double> tracked;
    for (long t = static_cast<long> (end); t >= 0; t = back[static_cast<std::size_t> (t)])
    {
        tracked.push_back (static_cast<double> (t) / fr);
        if (back[static_cast<std::size_t> (t)] < 0)
            break;
    }
    std::reverse (tracked.begin(), tracked.end());

    //== 3. Constant-grid fit at 0.01 BPM resolution =============================
    // Fitted at twice the tempo (the eighth-note grid): kicks, off-beat bass and hats all add in
    // phase there, whereas at the beat rate they partly cancel, and the cancelling share changes
    // from section to section, which would bias the peak. The beat phase is chosen afterwards.
    double bestMag = -1.0, fineBpm = bpm, phase = 0.0;
    for (double cand = bpm - 1.0; cand <= bpm + 1.0; cand += 0.01)
    {
        const auto resp = combResponse (env, lagFor (2.0 * cand));
        const auto mag = std::abs (resp);
        if (mag > bestMag)
        {
            bestMag = mag;
            fineBpm = cand;
            phase = std::arg (resp);
        }
    }
    // Snap to a whole or half BPM when within 0.03 (most produced music uses round tempos).
    for (const double step : { 1.0, 0.5 })
    {
        const auto snapped = std::round (fineBpm / step) * step;
        if (std::abs (snapped - fineBpm) <= 0.03)
        {
            const auto resp = combResponse (env, lagFor (2.0 * snapped));
            if (std::abs (resp) >= bestMag * 0.995)
            {
                fineBpm = snapped;
                phase = std::arg (resp);
            }
            break;
        }
    }
    const auto gridPeriod = lagFor (fineBpm);   // frames
    const auto halfPeriod = gridPeriod / 2.0;
    auto offsetFrames = std::fmod (-phase / (2.0 * std::numbers::pi) * halfPeriod, halfPeriod);
    if (offsetFrames < 0.0)
        offsetFrames += halfPeriod;
    // Beat or off-beat? Kicks (low-band onsets) sit on the beat.
    {
        double onA = 0.0, onB = 0.0;
        for (double t = offsetFrames; t < static_cast<double> (n); t += gridPeriod)
        {
            onA += sampleAt (f.onsetLow, t) + 0.3 * sampleAt (env, t);
            onB += sampleAt (f.onsetLow, t + halfPeriod) + 0.3 * sampleAt (env, t + halfPeriod);
        }
        if (onB > onA)
            offsetFrames += halfPeriod;
    }
    // Small local search (+-2 frames) to land exactly on the onset peaks.
    {
        double bestS = -1.0, bestOff = offsetFrames;
        for (double d = -2.0; d <= 2.0; d += 0.1)
        {
            double s = 0.0;
            for (double t = offsetFrames + d; t < static_cast<double> (n); t += gridPeriod)
                s += sampleAt (env, t);
            if (s > bestS)
            {
                bestS = s;
                bestOff = offsetFrames + d;
            }
        }
        offsetFrames = bestOff;
        while (offsetFrames < 0.0)
            offsetFrames += gridPeriod;
    }
    // A frame starting at t sees an attack strongly once it reaches the louder part of the Hann
    // window, so flux peaks appear ~0.7 frame lengths *before* the true onset time (calibrated on
    // synthetic kicks). `latency` is subtracted from frame times, hence negative.
    const auto latency = -0.733 * 4.0 * f.hopSize / f.sampleRate;   // frame = 4 hops

    std::vector<double> grid;
    while (offsetFrames / fr - latency - gridPeriod / fr >= -0.06)
        offsetFrames -= gridPeriod;
    for (double t = offsetFrames; t < static_cast<double> (n) + gridPeriod * 2.0; t += gridPeriod)
        if (t / fr - latency >= -0.06)
            grid.push_back (std::max (0.0, t / fr - latency));
    while (! grid.empty() && grid.back() > f.durationSeconds)
        grid.pop_back();

    // Stability: does the tracked tempo stay at the grid tempo? Local tempo from windows of 16
    // tracked beats; a window is steady when it is within 1.5 % of the grid period. (Phase
    // disagreements, e.g. the tracker following off-beat bass for a while, are not tempo changes.)
    {
        const auto gridSeconds = gridPeriod / fr;
        int windows = 0, steady = 0;
        for (std::size_t i = 0; i + 16 < tracked.size(); i += 8)
        {
            const auto local = (tracked[i + 16] - tracked[i]) / 16.0;
            ++windows;
            const auto ratio = local / gridSeconds;
            // Accept half / double time stretches of the tracker as steady too.
            if (std::abs (ratio - 1.0) < 0.015 || std::abs (ratio - 2.0) < 0.03 || std::abs (ratio - 0.5) < 0.0075)
                ++steady;
        }
        r.stability = windows == 0 ? 1.0 : static_cast<double> (steady) / static_cast<double> (windows);
    }
    r.tempoChanges = r.stability < 0.6 && tracked.size() > 32;
    if (r.tempoChanges)
    {
        std::vector<double> ibi;
        for (std::size_t i = 1; i < tracked.size(); ++i)
            ibi.push_back (tracked[i] - tracked[i - 1]);
        const auto med = median (ibi);
        r.bpm = med > 0.0 ? 60.0 / med : bpm;
        for (auto& b : tracked)
            b = std::max (0.0, b - latency);
        r.beats = tracked;
    }
    else
    {
        r.bpm = fineBpm;
        r.beats = grid;
    }

    //== 4. Confidence and alternatives =======================================
    {
        // Peak salience of the chosen period vs the typical comb response at other tempi.
        std::vector<double> others;
        for (double cand = 60.0; cand <= 200.0; cand += 3.7)
            if (std::abs (cand / r.bpm - 1.0) > 0.04 && std::abs (cand / (2.0 * r.bpm) - 1.0) > 0.04
                && std::abs (cand / (0.5 * r.bpm) - 1.0) > 0.04)
                others.push_back (std::abs (combResponse (env, lagFor (cand))));
        const auto typical = median (others);
        const auto salience = typical > 0.0 ? bestMag / typical : 1.0;
        r.confidence = std::clamp ((salience - 1.5) / 4.0, 0.0, 1.0) * (0.4 + 0.6 * r.stability);
    }
    for (const double m : { 0.5, 2.0, 2.0 / 3.0, 1.5 })
    {
        const auto alt = r.bpm * m;
        if (alt >= 50.0 && alt <= 220.0)
            r.alternatives.push_back (std::round (alt * 100.0) / 100.0);
    }

    // Beat strength: onset on beats vs between beats.
    {
        double on = 0.0, off = 0.0;
        for (auto b : r.beats)
        {
            on += sampleAt (env, (b + latency) * fr);
            off += sampleAt (env, (b + latency) * fr + gridPeriod * 0.5);
        }
        r.beatStrength = on + off > 0.0 ? std::clamp ((on - off) / (on + off) * 1.5, 0.0, 1.0) : 0.0;
    }

    //== 5. Downbeats ==========================================================
    const auto bpb = std::max (1, options.beatsPerBar);
    if (r.beats.size() >= static_cast<std::size_t> (bpb * 2))
    {
        std::vector<double> phaseScore (static_cast<std::size_t> (bpb), 0.0);
        auto chromaAround = [&] (double t0, double t1)
        {
            std::array<double, 12> c {};
            const auto a = f.frameAt (std::max (0.0, t0)), b = f.frameAt (std::max (0.0, t1));
            for (auto i = a; i < b; ++i)
                for (std::size_t k = 0; k < 12; ++k)
                    c[k] += f.chroma[i][k];
            const auto norm = std::sqrt (std::inner_product (c.begin(), c.end(), c.begin(), 0.0));
            if (norm > 0.0)
                for (auto& x : c)
                    x /= norm;
            return c;
        };
        const auto beatLen = 60.0 / std::max (1.0, r.bpm);
        for (std::size_t i = 0; i < r.beats.size(); ++i)
        {
            const auto t = r.beats[i];
            const auto fi = f.frameAt (t + latency);
            const auto kick = f.onsetLow[fi];
            const auto bass = f.bandLow[fi] * f.rms[fi];
            const auto before = chromaAround (t - beatLen, t), after = chromaAround (t, t + beatLen);
            const auto change = 1.0 - std::inner_product (before.begin(), before.end(), after.begin(), 0.0);
            phaseScore[i % static_cast<std::size_t> (bpb)] += kick + 2.0 * bass + 1.5 * std::max (0.0, change);
        }
        const auto bestPhase = static_cast<std::size_t> (std::max_element (phaseScore.begin(), phaseScore.end()) - phaseScore.begin());
        auto sorted = phaseScore;
        std::sort (sorted.rbegin(), sorted.rend());
        r.downbeatConfidence = sorted[0] > 0.0 ? std::clamp ((sorted[0] - sorted[1]) / sorted[0] * 4.0, 0.0, 1.0) : 0.0;
        for (std::size_t i = bestPhase; i < r.beats.size(); i += static_cast<std::size_t> (bpb))
            r.downbeats.push_back (r.beats[i]);
        r.firstDownbeat = r.downbeats.empty() ? 0.0 : r.downbeats.front();
    }
    return r;
}

} // namespace aidj::analysis
