#include "aidj/analysis/StructureAnalyzer.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace aidj::analysis
{

namespace
{
double meanOf (const std::vector<float>& v, std::size_t a, std::size_t b)
{
    b = std::min (b, v.size());
    if (a >= b)
        return 0.0;
    double s = 0.0;
    for (auto i = a; i < b; ++i)
        s += v[i];
    return s / static_cast<double> (b - a);
}

double percentile (std::vector<float> v, double p)
{
    if (v.empty())
        return 0.0;
    const auto k = static_cast<std::size_t> (std::clamp (p, 0.0, 1.0) * static_cast<double> (v.size() - 1));
    std::nth_element (v.begin(), v.begin() + static_cast<std::ptrdiff_t> (k), v.end());
    return v[k];
}

double vocalsIn (const std::vector<float>& activity, double from, double to)
{
    if (activity.empty() || to <= from)
        return 0.0;
    const auto a = static_cast<std::size_t> (std::max (0.0, from));
    const auto b = std::min (activity.size(), static_cast<std::size_t> (std::max (0.0, std::ceil (to))));
    if (a >= b)
        return 0.0;
    int on = 0;
    for (auto i = a; i < b; ++i)
        on += activity[i] >= 0.5f ? 1 : 0;
    return static_cast<double> (on) / static_cast<double> (b - a);
}

struct Bar
{
    double start = 0.0, end = 0.0;
    std::vector<double> features;
    double energy = 0.0;   // absolute 0..1
    double low = 0.0;
    double vocals = 0.0;
    double kick = 0.0;    // mean low-band onset strength (drums present?)
    double tonal = 0.0;   // mean harmonic peakiness (chords / melody present?)
};
} // namespace

std::vector<core::MixPoint> findMixPoints (const std::vector<core::Section>& sections, const std::vector<float>& vocalActivity,
                                           double bpm, double durationSeconds)
{
    std::vector<core::MixPoint> points;
    if (sections.empty())
        return points;
    const auto barLen = bpm > 0.0 ? 4.0 * 60.0 / bpm : 8.0;
    const auto eightBars = 8.0 * barLen;
    using L = core::SectionLabel;

    auto add = [&] (double t, core::MixPointKind kind, const core::Section& s, double base, const std::string& why)
    {
        core::MixPoint p;
        p.time = t;
        p.kind = kind;
        p.section = s.label;
        p.energy = s.energy;
        p.phraseBars = s.bars;
        const auto vocals = kind == core::MixPointKind::entry ? vocalsIn (vocalActivity, t, t + eightBars)
                                                               : vocalsIn (vocalActivity, t - eightBars, t);
        p.vocalsNearby = vocals >= 0.35;
        p.score = std::clamp (base - (p.vocalsNearby ? 0.25 : 0.0) + (s.bars >= 16 ? 0.05 : 0.0), 0.0, 1.0);
        p.reason = why + (p.vocalsNearby ? " (vocals nearby)" : "");
        for (const auto& q : points)
            if (q.kind == kind && std::abs (q.time - t) < barLen)
                return;
        points.push_back (p);
    };

    const auto& first = sections.front();
    add (first.start, core::MixPointKind::entry, first,
         first.label == L::intro ? 0.9 : 0.6,
         first.label == L::intro ? "Start of the intro: mix in over the beat-only opening" : "Track start");
    for (std::size_t i = 1; i < sections.size(); ++i)
    {
        const auto& s = sections[i];
        if (i == 1 && first.label == L::intro && i + 1 < sections.size())
            add (s.start, core::MixPointKind::entry, s, 0.7, std::string ("Start of the first ") + core::displayName (s.label));
        if (s.label == L::breakdown && s.start < durationSeconds * 0.6)
            add (s.start, core::MixPointKind::entry, s, 0.45, "Start of a breakdown (mid-song entry)");
    }

    const auto& last = sections.back();
    if (last.label == L::outro)
        add (last.start, core::MixPointKind::exit, last, 0.9, "Start of the outro: begin the next track here");
    // End of the last high-energy section.
    for (auto it = sections.rbegin(); it != sections.rend(); ++it)
        if (it->label == L::drop || it->label == L::chorus)
        {
            add (it->end, core::MixPointKind::exit, *it, 0.65, std::string ("End of the last ") + core::displayName (it->label));
            break;
        }
    // Breakdowns in the second half are good exits for shorter mixes.
    for (const auto& s : sections)
        if (s.label == L::breakdown && s.start > durationSeconds * 0.5)
            add (s.start, core::MixPointKind::exit, s, 0.5, "Breakdown in the second half (shorter mix)");
    // Fallback: 32 bars before the end on the phrase grid.
    {
        const auto t = std::max (durationSeconds * 0.5, durationSeconds - 32.0 * barLen);
        const auto& s = *std::find_if (sections.rbegin(), sections.rend(), [t] (const core::Section& x) { return x.start <= t; });
        const auto snapped = s.start + std::floor ((t - s.start) / (8.0 * barLen)) * 8.0 * barLen;
        add (snapped, core::MixPointKind::exit, s, 0.4, "32 bars before the end");
    }
    std::sort (points.begin(), points.end(), [] (const core::MixPoint& a, const core::MixPoint& b) { return a.time < b.time; });
    return points;
}

StructureResult analyseStructure (const Features& f, const RhythmResult& rhythm)
{
    StructureResult r;
    const auto seconds = static_cast<std::size_t> (std::ceil (f.durationSeconds));
    if (seconds == 0 || f.numFrames() == 0)
        return r;

    //== Energy curve, loudness, brightness ====================================
    std::vector<float> loudDb (seconds);
    r.energyCurve.resize (seconds);
    r.vocalActivity.resize (seconds);
    const auto fps = static_cast<std::size_t> (std::max (1.0, std::round (f.frameRate)));
    double brightSum = 0.0, rmsSq = 0.0;
    for (std::size_t s = 0; s < seconds; ++s)
    {
        const auto a = f.frameAt (static_cast<double> (s)), b = std::min (f.numFrames(), a + fps);
        double sq = 0.0, onset = 0.0, high = 0.0, vocal = 0.0, mid = 0.0, motion = 0.0;
        for (auto i = a; i < b; ++i)
        {
            sq += static_cast<double> (f.rms[i]) * f.rms[i];
            onset += f.onset[i];
            high += f.bandHigh[i];
            mid += f.bandMid[i];
            vocal += f.vocalBand[i];
            motion += f.vocalMotion[i];
        }
        const auto cnt = static_cast<double> (std::max<std::size_t> (1, b - a));
        const auto rms = std::sqrt (sq / cnt);
        rmsSq += sq;
        const auto db = 20.0 * std::log10 (std::max (rms, 1.0e-6));
        loudDb[s] = static_cast<float> (db);
        const auto loud = std::clamp ((db + 38.0) / 30.0, 0.0, 1.0);        // -38 dBFS .. -8 dBFS
        const auto density = std::clamp (onset / cnt * 4.0, 0.0, 1.0);
        const auto bright = std::clamp (high / cnt * 3.0, 0.0, 1.0);
        brightSum += bright;
        r.energyCurve[s] = static_cast<float> (std::clamp (0.62 * loud + 0.23 * density + 0.15 * bright, 0.0, 1.0));
        // Tonal content that keeps moving in pitch (sung or melodic lead line).
        const auto tonal = std::clamp ((vocal / cnt - 0.25) / 0.15, 0.0, 1.0);
        const auto moving = std::clamp ((motion / cnt - 0.04) / 0.08, 0.0, 1.0);
        const auto midShare = std::clamp ((mid / cnt - 0.1) / 0.2, 0.0, 1.0);
        const auto v = tonal * moving * midShare;
        r.vocalActivity[s] = static_cast<float> (loud > 0.15 ? v : 0.0);
    }
    // Smooth vocal activity over 3 s (sung phrases are longer than single synth stabs).
    {
        auto src = r.vocalActivity;
        for (std::size_t s = 0; s < seconds; ++s)
            r.vocalActivity[s] = static_cast<float> (meanOf (src, s > 1 ? s - 1 : 0, s + 2));
    }
    r.loudnessDb = 10.0 * std::log10 (std::max (1.0e-12, rmsSq / static_cast<double> (f.numFrames())));
    r.brightness = brightSum / static_cast<double> (seconds);
    r.vocalRatio = vocalsIn (r.vocalActivity, 0.0, static_cast<double> (seconds));
    r.vocalConfidence = 0.3;
    {
        auto sorted = r.energyCurve;
        std::sort (sorted.begin(), sorted.end());
        const auto start = sorted.size() * 2 / 5;
        r.energy = meanOf (sorted, start, sorted.size());
        r.dynamics = std::clamp ((percentile (loudDb, 0.9) - percentile (loudDb, 0.2)) / 20.0, 0.0, 1.0);
    }

    //== Bars =================================================================
    std::vector<double> boundaries = rhythm.downbeats;
    if (boundaries.size() < 8)
    {
        boundaries.clear();
        for (double t = 0.0; t < f.durationSeconds; t += 8.0)
            boundaries.push_back (t);
    }
    std::vector<Bar> bars;
    for (std::size_t i = 0; i < boundaries.size(); ++i)
    {
        Bar b;
        b.start = boundaries[i];
        b.end = i + 1 < boundaries.size() ? boundaries[i + 1] : f.durationSeconds;
        if (b.end - b.start < 0.25)
            continue;
        const auto fa = f.frameAt (b.start), fb = std::max (fa + 1, f.frameAt (b.end));
        std::array<double, 12> chroma {};
        for (auto k = fa; k < fb; ++k)
            for (std::size_t c = 0; c < 12; ++c)
                chroma[c] += f.chroma[k][c];
        const auto norm = std::sqrt (std::inner_product (chroma.begin(), chroma.end(), chroma.begin(), 0.0));
        b.energy = meanOf (r.energyCurve, static_cast<std::size_t> (b.start), static_cast<std::size_t> (std::ceil (b.end)));
        b.low = meanOf (f.bandLow, fa, fb);
        b.kick = meanOf (f.onsetLow, fa, fb);
        b.tonal = meanOf (f.vocalBand, fa, fb);
        b.vocals = vocalsIn (r.vocalActivity, b.start, b.end);
        b.features = { 3.0 * b.energy, 2.0 * b.low, 2.0 * meanOf (f.bandHigh, fa, fb), 2.0 * meanOf (f.onset, fa, fb), b.vocals,
                       3.0 * b.tonal, 2.0 * b.kick };
        for (auto c : chroma)
            b.features.push_back (norm > 0.0 ? 0.6 * c / norm : 0.0);
        bars.push_back (std::move (b));
    }
    if (bars.empty())
        return r;

    //== Novelty and boundaries ==============================================
    const auto nb = bars.size();
    const auto dims = bars.front().features.size();
    // Novelty = distance between the mean features of the bars before and after each bar, with
    // 8-bar windows (long sections) and 4-bar windows (short build-ups); the larger counts.
    const std::size_t L = 4;
    std::vector<double> novelty (nb, 0.0);
    for (const std::size_t w : { std::size_t { 4 }, std::size_t { 8 } })
    {
        if (nb < 2 * w)
            continue;
        for (std::size_t b = w; b + w <= nb; ++b)
        {
            double dist = 0.0;
            for (std::size_t d = 0; d < dims; ++d)
            {
                double before = 0.0, after = 0.0;
                for (std::size_t k = 0; k < w; ++k)
                {
                    before += bars[b - 1 - k].features[d];
                    after += bars[b + k].features[d];
                }
                const auto diff = (after - before) / static_cast<double> (w);
                dist += diff * diff;
            }
            novelty[b] = std::max (novelty[b], std::sqrt (dist));
        }
    }
    // Phrase grid anchored at the first bar with real content (loud enough).
    std::size_t firstMusic = 0;
    while (firstMusic < nb && bars[firstMusic].energy < 0.12)
        ++firstMusic;
    if (firstMusic >= nb)
        firstMusic = 0;
    const auto meanNov = std::accumulate (novelty.begin(), novelty.end(), 0.0) / static_cast<double> (nb);
    double varNov = 0.0;
    for (auto v : novelty)
        varNov += (v - meanNov) * (v - meanNov);
    const auto threshold = meanNov + 0.25 * std::sqrt (varNov / static_cast<double> (nb));

    std::vector<std::pair<std::size_t, double>> candidates;
    for (std::size_t b = L; b + L <= nb; ++b)
    {
        const bool onPhrase = b >= firstMusic && (b - firstMusic) % 4 == 0;
        if (! onPhrase || novelty[b] < threshold)
            continue;
        // Local maximum among phrase-aligned neighbours.
        const auto prev = b >= 4 ? novelty[b - 4] : 0.0;
        const auto next = b + 4 < nb ? novelty[b + 4] : 0.0;
        if (novelty[b] >= prev && novelty[b] >= next)
            candidates.emplace_back (b, novelty[b]);
    }
    std::sort (candidates.begin(), candidates.end(), [] (auto& a, auto& b) { return a.second > b.second; });
    std::vector<std::size_t> cuts;
    const auto maxSections = std::max<std::size_t> (2, static_cast<std::size_t> (f.durationSeconds / 25.0));
    for (const auto& [b, v] : candidates)
    {
        bool tooClose = false;
        for (auto c : cuts)
            if ((b > c ? b - c : c - b) < 8)
                tooClose = true;
        if (b < 8 || b + 8 > nb)
            tooClose = true;   // sections are at least 8 bars long
        if (b < firstMusic + 8 && firstMusic > 0 && b != firstMusic)
            tooClose = tooClose || (b - firstMusic) < 8;
        if (! tooClose)
            cuts.push_back (b);
        if (cuts.size() + 1 >= maxSections)
            break;
    }
    if (firstMusic > 0 && std::find (cuts.begin(), cuts.end(), firstMusic) == cuts.end())
        cuts.push_back (firstMusic);
    cuts.push_back (0);
    cuts.push_back (nb);
    std::sort (cuts.begin(), cuts.end());
    cuts.erase (std::unique (cuts.begin(), cuts.end()), cuts.end());

    //== Sections and labels ==================================================
    struct Seg { std::size_t a, b; double energy, low, vocals, rise, novelty, kick = 0.0, tonal = 0.0, intensity = 0.0; };
    std::vector<Seg> segs;
    for (std::size_t i = 0; i + 1 < cuts.size(); ++i)
    {
        Seg s { cuts[i], cuts[i + 1], 0.0, 0.0, 0.0, 0.0, cuts[i] < nb ? novelty[cuts[i]] : 0.0 };
        for (auto k = s.a; k < s.b; ++k)
        {
            s.energy += bars[k].energy;
            s.low += bars[k].low;
            s.vocals += bars[k].vocals;
            s.kick += bars[k].kick;
            s.tonal += bars[k].tonal;
        }
        s.kick /= static_cast<double> (s.b - s.a);
        s.tonal /= static_cast<double> (s.b - s.a);
        const auto len = static_cast<double> (s.b - s.a);
        s.energy /= len;
        s.low /= len;
        s.vocals /= len;
        const auto q = std::max<std::size_t> (1, (s.b - s.a) / 4);
        double head = 0.0, tail = 0.0;
        for (std::size_t k = 0; k < q; ++k)
        {
            head += bars[s.a + k].energy;
            tail += bars[s.b - 1 - k].energy;
        }
        s.rise = (tail - head) / static_cast<double> (q);
        segs.push_back (s);
    }
    double eMin = 1.0, eMax = 0.0;
    for (const auto& s : segs)
    {
        eMin = std::min (eMin, s.energy);
        eMax = std::max (eMax, s.energy);
    }
    if (eMax - eMin < 0.06 && segs.size() <= 2)
    {
        // No real contrast (loops, very short tracks): one section, no invented structure.
        Seg whole = segs.front();
        whole.b = segs.back().b;
        segs.assign (1, whole);
    }
    const auto maxNov = std::max (1.0e-9, *std::max_element (novelty.begin(), novelty.end()));
    // Relative measures across the sections of this track (0 = least, 1 = most).
    auto relative = [&segs] (double Seg::*field)
    {
        double lo = 1.0e9, hi = -1.0e9;
        for (const auto& s : segs)
        {
            lo = std::min (lo, s.*field);
            hi = std::max (hi, s.*field);
        }
        std::vector<double> out;
        for (const auto& s : segs)
            out.push_back (hi - lo > 1.0e-9 ? (s.*field - lo) / (hi - lo) : 0.5);
        return out;
    };
    const auto relEnergy = relative (&Seg::energy);
    const auto relKick = relative (&Seg::kick);
    const auto relTonal = relative (&Seg::tonal);
    double kickMax = 0.0;
    for (const auto& s : segs)
        kickMax = std::max (kickMax, s.kick);
    for (std::size_t i = 0; i < segs.size(); ++i)
        segs[i].intensity = 0.45 * relEnergy[i] + 0.3 * relKick[i] + 0.25 * relTonal[i];
    using L_ = core::SectionLabel;
    for (std::size_t i = 0; i < segs.size(); ++i)
    {
        const auto& s = segs[i];
        const auto rel = s.intensity;
        core::Section sec;
        sec.start = bars[s.a].start;
        sec.end = s.b < nb ? bars[s.b].start : f.durationSeconds;
        if (i == 0)
            sec.start = 0.0;
        if (i + 1 == segs.size())
            sec.end = f.durationSeconds;
        sec.bars = static_cast<int> (s.b - s.a);
        sec.energy = s.energy;
        sec.vocalRatio = s.vocals;
        const bool many = segs.size() > 2;
        const bool first = i == 0 && segs.size() > 1, last = i + 1 == segs.size() && segs.size() > 1;
        const bool drumsOut = kickMax > 0.0 && s.kick < 0.35 * kickMax;
        const bool nextPeak = i + 1 < segs.size() && segs[i + 1].intensity >= 0.7 && segs[i + 1].intensity > rel + 0.1;
        const bool prevHigher = i > 0 && segs[i - 1].intensity > rel + 0.1;
        if (first && (rel < 0.6 || nextPeak || ! many))
            sec.label = L_::intro;
        else if (last && (rel < 0.6 || prevHigher || ! many))
            sec.label = L_::outro;
        else if (drumsOut)
            sec.label = L_::breakdown;
        else if (i + 1 < segs.size() && sec.bars <= 16 && s.rise > 0.01
                 && (segs[i + 1].intensity > rel + 0.05 || segs[i + 1].low > s.low + 0.1))
            sec.label = L_::buildup;   // short and rising into a bigger section
        else if (rel >= 0.7)
            sec.label = (s.low > 0.3 && s.vocals < 0.5) ? L_::drop : L_::chorus;
        else if (drumsOut || rel < 0.3)
            sec.label = L_::breakdown;
        else if (nextPeak && (s.rise > 0.0 || sec.bars <= 16))
            sec.label = L_::buildup;
        else
            sec.label = s.vocals >= 0.35 ? L_::verse : L_::instrumental;
        if (segs.size() == 1)
            sec.label = s.vocals >= 0.35 ? L_::verse : L_::instrumental;
        sec.confidence = std::clamp (0.35 + 0.4 * (s.novelty / maxNov) + (first || last ? 0.1 : 0.0), 0.0, 0.85);
        r.sections.push_back (sec);
    }
    // Merge adjacent sections that ended up with the same label.
    for (std::size_t i = 1; i < r.sections.size();)
    {
        if (r.sections[i].label == r.sections[i - 1].label)
        {
            auto& p = r.sections[i - 1];
            const auto& c = r.sections[i];
            const auto total = static_cast<double> (p.bars + c.bars);
            p.energy = (p.energy * p.bars + c.energy * c.bars) / total;
            p.vocalRatio = (p.vocalRatio * p.bars + c.vocalRatio * c.bars) / total;
            p.end = c.end;
            p.bars += c.bars;
            r.sections.erase (r.sections.begin() + static_cast<std::ptrdiff_t> (i));
        }
        else
        {
            ++i;
        }
    }
    r.mixPoints = findMixPoints (r.sections, r.vocalActivity, rhythm.bpm, f.durationSeconds);
    return r;
}

} // namespace aidj::analysis
