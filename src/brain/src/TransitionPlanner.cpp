#include "aidj/brain/TransitionPlanner.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace aidj::brain
{

using core::CommandType;
using core::EngineCommand;
using core::Ramp;
using core::RampShape;
using core::RampTarget;
using core::SectionLabel;

const char* toString (TransitionTechnique t) noexcept
{
    switch (t)
    {
        case TransitionTechnique::bassSwapBlend: return "bass-swap blend";
        case TransitionTechnique::eqBandSwap: return "EQ band swap";
        case TransitionTechnique::filterFade: return "filter fade";
        case TransitionTechnique::vocalSwap: return "vocal swap";
        case TransitionTechnique::buildToDrop: return "build-up into the drop";
        case TransitionTechnique::loopOut: return "loop and blend";
        case TransitionTechnique::echoOut: return "echo out";
        case TransitionTechnique::reverbOut: return "reverb wash";
        case TransitionTechnique::quickCut: return "quick cut";
    }
    return "blend";
}

GenreStyle genreStyle (const std::string& outgoing, const std::string& incoming)
{
    auto lower = [] (std::string s) {
        for (auto& c : s)
            c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
        return s;
    };
    const auto g = lower (incoming.empty() ? outgoing : incoming);
    auto has = [&g] (const char* w) { return g.find (w) != std::string::npos; };
    GenreStyle s;
    if (has ("drum") || has ("dnb") || has ("d&b") || has ("jungle") || has ("dubstep") || has ("bass music"))
        s = { "drum and bass / bass", 16, true, true, false, false };
    else if (has ("hip") || has ("rap") || has ("r&b") || has ("rnb") || has ("pop") || has ("reggaeton") || has ("afrobeat")
             || has ("trap") || has ("bollywood") || has ("latin"))
        s = { "hip hop / pop", 8, false, false, true, false };
    else if (has ("ambient") || has ("downtempo") || has ("chill") || has ("lo-fi") || has ("lofi"))
        s = { "ambient / downtempo", 32, true, false, false, true };
    else if (has ("progressive") || has ("trance") || has ("melodic"))
        s = { "progressive / trance", 32, true, false, false, false };
    else if (has ("house") || has ("techno") || has ("garage") || has ("disco") || has ("minimal") || has ("electro"))
        s = { "house / techno", 16, true, false, false, false };
    return s;
}

namespace
{
std::string clock (double seconds)
{
    const auto s = static_cast<int> (std::max (0.0, seconds));
    std::ostringstream o;
    o << s / 60 << ':' << (s % 60 < 10 ? "0" : "") << s % 60;
    return o.str();
}

double barSeconds (const core::TrackAnalysis& a) { return a.bpm > 0.0 ? a.beatsPerBar * 60.0 / a.bpm : 2.0; }

/** First downbeat at or after t (extrapolating the grid past the last analysed downbeat). */
double downbeatAtOrAfter (const core::TrackAnalysis& a, double t)
{
    if (a.downbeats.empty() || a.bpm <= 0.0)
        return t;
    if (t <= a.downbeats.back() + 1.0e-6)
        return a.nextDownbeat (t);
    const auto bar = barSeconds (a);
    return a.downbeats.back() + std::ceil ((t - a.downbeats.back()) / bar - 1.0e-6) * bar;
}

/** Last downbeat at or before t. */
double downbeatAtOrBefore (const core::TrackAnalysis& a, double t)
{
    if (a.downbeats.empty())
        return t;
    auto it = std::upper_bound (a.downbeats.begin(), a.downbeats.end(), t + 1.0e-6);
    if (it == a.downbeats.begin())
        return a.downbeats.front();
    return *std::prev (it);
}

/** Position `bars` bars before / after t following the grid (negative = before). */
double shiftBars (const core::TrackAnalysis& a, double t, double bars)
{
    if (bars >= 0.0)
        return a.barsAfter (t, bars);
    return t + bars * barSeconds (a);
}

EngineCommand cmd (CommandType type, int deck, double value = 0.0, double value2 = 0.0)
{
    return EngineCommand { type, deck, value, value2 };
}

const core::Section* sectionEndingAt (const core::TrackAnalysis& a, double t, double tol)
{
    for (const auto& s : a.sections)
        if (std::abs (s.end - t) < tol)
            return &s;
    return nullptr;
}

std::string lowerName (SectionLabel l)
{
    std::string n = core::displayName (l);
    for (auto& c : n)
        c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
    return n;
}

struct Point
{
    double t = 0.0;
    double score = 0.5;
    std::string label;    // "the outro", "the end of the drop", ...
    std::string reason;
};

struct Option
{
    TransitionTechnique tech = TransitionTechnique::bassSwapBlend;
    double start = 0.0, entry = 0.0;
    int bars = 16;
    double score = 0.0;
    std::string exitLabel, entryLabel;
    std::vector<std::string> reasons;
    double loopStart = 0.0, loopEnd = 0.0;
};
} // namespace

TransitionPlan planTransition (const TransitionRequest& req, const core::EngineLimits& limits)
{
    TransitionPlan plan;
    if (req.from == nullptr || req.to == nullptr || ! req.from->analysed() || ! req.to->analysed())
    {
        plan.error = "Both tracks need to be analysed before the AI can plan a transition";
        return plan;
    }
    if (req.fromDeck == req.toDeck || req.fromDeck < 0 || req.toDeck < 0 || req.fromDeck >= limits.numDecks
        || req.toDeck >= limits.numDecks)
    {
        plan.error = "Invalid decks for a transition";
        return plan;
    }

    const auto& fa = *req.from->analysis;
    const auto& ta = *req.to->analysis;
    const auto lenA = req.from->durationSeconds > 0.0 ? req.from->durationSeconds : static_cast<double> (fa.energyCurve.size());
    const auto lenB = req.to->durationSeconds > 0.0 ? req.to->durationSeconds : static_cast<double> (ta.energyCurve.size());
    const auto compat = req.compatibility ? *req.compatibility : [&] {
        CompatibilityOptions o;
        o.fromPlaybackRatio = req.fromRatio;
        o.keyLock = req.keyLock;
        return scoreCompatibility (*req.from, *req.to, o);
    }();

    const bool grids = fa.hasBeatgrid() && ta.hasBeatgrid();
    const bool canBeatmatch = grids && compat.beatmatchable;
    const auto rOut = req.fromRatio > 0.0 ? req.fromRatio : 1.0;
    const auto rIn = canBeatmatch ? std::clamp (matchingTempoRatio (fa.bpm * rOut, ta.bpm), limits.kMinTempo, limits.kMaxTempo) : 1.0;
    const auto barA = barSeconds (fa);
    const auto barB = barSeconds (ta);
    const auto lead = std::max (4.0 * rOut, barA);
    const auto earliest = req.fromPosition + lead;
    const auto style = genreStyle (req.from->genre, req.to->genre);
    const auto firstB = ta.downbeats.empty() ? 0.0 : ta.downbeats.front();
    const bool bHasIntro = ! ta.sections.empty() && ta.sections.front().label == SectionLabel::intro;

    //== Exit points on the outgoing track =========================================
    std::vector<Point> exits;
    if (req.mixNow)
    {
        exits.push_back ({ grids ? downbeatAtOrAfter (fa, earliest) : earliest, 1.0, "the next bar", "you asked to mix now" });
    }
    else
    {
        for (const auto& p : fa.mixPoints)
        {
            if (p.kind != core::MixPointKind::exit || p.time < earliest || p.time > lenA - barA)
                continue;
            Point e { p.time, p.score, {}, p.reason };
            if (p.section == SectionLabel::outro)
                e.label = "the outro";
            else if (p.reason.rfind ("End of", 0) == 0)
                e.label = "the end of the " + lowerName (p.section);
            else if (p.section == SectionLabel::breakdown)
                e.label = "the breakdown";
            else
                e.label = "a phrase near the end";
            exits.push_back (e);
        }
        // Mid-song exits: the end of any drop / chorus in the second half.
        for (const auto& s : fa.sections)
        {
            if ((s.label != SectionLabel::drop && s.label != SectionLabel::chorus) || s.end < earliest || s.end < 0.4 * lenA
                || s.end > lenA - 8.0 * barA)
                continue;
            if (std::any_of (exits.begin(), exits.end(), [&] (const Point& e) { return std::abs (e.t - s.end) < barA; }))
                continue;
            exits.push_back ({ s.end, req.midSong ? 0.75 : 0.55, "the end of the " + lowerName (s.label),
                               "End of a " + lowerName (s.label) + " (mid-song exit)" });
        }
        // The last 16 bars on the phrase grid: always a sensible place to start a blend, and the
        // only one when the analysis found no outro (e.g. the track ends on a drop).
        if (grids && ! fa.downbeats.empty())
        {
            const auto lastBar = downbeatAtOrBefore (fa, lenA - 0.05);
            const auto t = shiftBars (fa, lastBar, -16.0);
            if (t >= earliest && t > 0.5 * lenA
                && std::none_of (exits.begin(), exits.end(), [&] (const Point& e) { return std::abs (e.t - t) < barA; }))
                exits.push_back ({ downbeatAtOrBefore (fa, t + 0.01), 0.6, "the last 16 bars", "16 bars before the end" });
        }
        if (exits.empty())
            exits.push_back ({ grids ? downbeatAtOrAfter (fa, earliest) : earliest, 0.5, "the next bar",
                               "no planned exit point left, mixing at the next bar" });
    }

    //== Entry points on the incoming track =========================================
    std::vector<Point> entries;
    for (const auto& p : ta.mixPoints)
        if (p.kind == core::MixPointKind::entry && p.time < 0.6 * lenB)
            entries.push_back ({ p.time, p.score, p.time <= firstB + 0.5 * barB ? "the start" : "the " + lowerName (p.section), p.reason });
    if (entries.empty())
        entries.push_back ({ firstB, 0.5, "the start", "first downbeat" });

    //== Evaluate (exit, entry, technique) candidates ===================================
    std::vector<Option> cands;
    const bool forced = req.force.has_value();
    auto playedFactor = [&] (double start) {
        const auto played = lenA > 0.0 ? start / lenA : 1.0;
        if (req.mixNow)
            return 1.0;
        if (req.midSong)
            return played < 0.3 ? 0.5 : played > 0.85 ? 0.6 : 1.0;   // shorter plays: prefer leaving before the outro
        return played < 0.5 ? 0.35 : played < 0.75 ? 0.7 : 1.0;
    };

    for (const auto& e : exits)
    {
        for (const auto& n : entries)
        {
            Option c;
            c.start = e.t;
            c.entry = n.t;
            c.exitLabel = e.label;
            c.entryLabel = n.label;
            c.score = e.score * n.score * playedFactor (e.t);
            const bool midEntry = n.t > firstB + 1.5 * barB;
            if (midEntry && ! req.midSong && bHasIntro)
                c.score *= 0.6;
            if (e.reason.size() > 0)
                c.reasons.push_back (e.reason);

            const auto barsLeftA = static_cast<int> (std::floor ((lenA - e.t) / barA + 0.02));
            if (barsLeftA < 1)
                continue;

            if (! canBeatmatch)
            {
                c.tech = style.washes ? TransitionTechnique::reverbOut : TransitionTechnique::echoOut;
                c.bars = std::min (style.washes ? 4 : 2, barsLeftA);
                c.reasons.insert (c.reasons.begin(), grids ? "tempos are too far apart to beat-match, so the outgoing track fades out with an effect"
                                                           : "no reliable beat grid, so the outgoing track fades out with an effect");
            }
            else
            {
                const auto* entrySection = ta.sectionAt (n.t + 0.01);
                const int entryBars = entrySection != nullptr ? entrySection->bars : 16;
                int want = style.blendBars;
                if (! req.longBlends)
                    want = std::min (want, 8);
                if (compat.harmonic < 0.45)
                {
                    c.tech = TransitionTechnique::filterFade;
                    want = 8;
                    c.reasons.insert (c.reasons.begin(), "the keys clash, so the overlap is short and filtered");
                }
                else if (style.cuts)
                {
                    c.tech = TransitionTechnique::quickCut;
                    want = 1;
                    c.reasons.insert (c.reasons.begin(), std::string ("quick swap on the phrase suits ") + style.family);
                }
                else if (req.longBlends && style.longBlends && entryBars >= 32 && barsLeftA >= 32)
                {
                    c.tech = TransitionTechnique::eqBandSwap;
                    want = 32;
                    c.reasons.insert (c.reasons.begin(), "long intro and outro: a 32-bar blend swapping highs, mids, then bass");
                }
                else
                {
                    c.tech = TransitionTechnique::bassSwapBlend;
                    if (entryBars >= 8 && entryBars < want)
                        want = entryBars;
                    c.reasons.insert (c.reasons.begin(), "tempos match, so the tracks are blended in time with a bass swap");
                }

                if (c.tech != TransitionTechnique::quickCut && want > barsLeftA)
                {
                    if (barsLeftA >= 8)
                        want = (barsLeftA / 4) * 4;
                    else if (! fa.downbeats.empty())
                    {
                        // Not enough track left: loop the last full 8 (or 4) bars to make room.
                        const auto loopEnd = downbeatAtOrBefore (fa, lenA - 0.05);
                        const int loopBars = barsLeftA >= 4 || loopEnd - 8.0 * barA < earliest ? 4 : 8;
                        const auto loopStart = shiftBars (fa, loopEnd, -loopBars);
                        if (loopStart >= earliest - 1.0e-6 && loopStart >= 0.0 && loopEnd - loopStart > barA)
                        {
                            c.tech = TransitionTechnique::loopOut;
                            c.start = std::max (loopStart, std::min (c.start, loopEnd - barA));
                            c.start = downbeatAtOrBefore (fa, c.start);
                            c.loopStart = loopStart;
                            c.loopEnd = loopEnd;
                            want = std::min (want, 16);
                            c.score *= 0.8;
                            c.reasons.insert (c.reasons.begin(), "the track ends abruptly, so its last bars loop on the beat while the next one comes in");
                        }
                        else
                        {
                            c.tech = TransitionTechnique::quickCut;
                            want = 1;
                        }
                    }
                    else
                    {
                        c.tech = TransitionTechnique::quickCut;
                        want = 1;
                    }
                }
                c.bars = want;

                // Vocal awareness: two vocals on top of each other sound messy.
                const auto aWindowEnd = c.start + std::max (1, want) * barA;
                const auto vA = fa.vocalsBetween (c.start, aWindowEnd);
                const auto vB = ta.vocalsBetween (c.entry, c.entry + std::max (1, want) * barB);
                if (vA > 0.35 && vB > 0.35
                    && (c.tech == TransitionTechnique::bassSwapBlend || c.tech == TransitionTechnique::eqBandSwap
                        || c.tech == TransitionTechnique::filterFade))
                {
                    c.tech = TransitionTechnique::vocalSwap;
                    c.bars = std::min (barsLeftA >= 8 ? 8 : 4, std::max (4, barsLeftA));
                    c.score *= 0.85;
                    c.reasons.insert (c.reasons.begin(), "both tracks have vocals here, so the outgoing vocals are pulled out first");
                }
                else if (vA > 0.35 && vB > 0.35)
                    c.score *= 0.6;
            }
            if (c.tech == TransitionTechnique::quickCut && ! style.cuts && ! req.mixNow)
                c.score *= 0.7;
            cands.push_back (std::move (c));
        }
    }

    // Drop-to-drop: the incoming build-up plays under the outgoing drop and its drop lands as
    // the outgoing drop ends.
    if (canBeatmatch && ! req.mixNow && compat.harmonic >= 0.45)
    {
        for (std::size_t i = 0; i + 1 < ta.sections.size(); ++i)
        {
            const auto& build = ta.sections[i];
            const auto& drop = ta.sections[i + 1];
            if (build.label != SectionLabel::buildup || (drop.label != SectionLabel::drop && drop.label != SectionLabel::chorus)
                || drop.start > 0.6 * lenB)
                continue;
            const int n = std::clamp (build.bars, 4, 16);
            const auto entry = drop.start - n * barB;
            if (entry < 0.0)
                continue;
            for (const auto& e : exits)
            {
                const auto* ending = sectionEndingAt (fa, e.t, barA * 0.5);
                if (ending == nullptr || (ending->label != SectionLabel::drop && ending->label != SectionLabel::chorus))
                    continue;
                const auto start = shiftBars (fa, e.t, -n);
                if (start < earliest || start < ending->start)
                    continue;
                Option c;
                c.tech = TransitionTechnique::buildToDrop;
                c.start = start;
                c.entry = entry;
                c.bars = n;
                c.exitLabel = e.label;
                c.entryLabel = "the build-up";
                c.score = 0.75 * playedFactor (start) * (style.dropSwaps ? 1.25 : 0.95)
                          * (ta.vocalsBetween (entry, drop.start) > 0.35 && fa.vocalsBetween (start, e.t) > 0.35 ? 0.6 : 1.0);
                c.reasons = { "the next track's build-up runs under this drop and its own drop lands right as this one ends",
                              style.dropSwaps ? std::string ("drop-to-drop mixing suits ") + style.family : std::string ("keeps the energy at its peak") };
                cands.push_back (std::move (c));
            }
        }
    }

    for (auto& c : cands)
    {
        const auto bias = std::clamp (req.techniqueBias[static_cast<std::size_t> (c.tech)], -1.0, 1.0);
        if (bias != 0.0)
        {
            c.score *= 1.0 + 0.15 * bias;   // a nudge, never enough to beat a much better option
            if (bias > 0.3)
                c.reasons.push_back ("you have liked this kind of transition before");
        }
    }

    if (forced)
        for (auto& c : cands)
        {
            if (c.tech == *req.force)
                c.score += 10.0;   // still respects the timing rules above
            else if (*req.force == TransitionTechnique::bassSwapBlend && canBeatmatch
                     && c.tech != TransitionTechnique::buildToDrop && c.tech != TransitionTechnique::loopOut)
            {
                c.tech = TransitionTechnique::bassSwapBlend;
                c.score += 10.0;
            }
        }

    if (cands.empty())
    {
        // Too late to blend anything: cut on the next beat.
        Option c;
        c.tech = TransitionTechnique::quickCut;
        c.start = std::min (lenA - 0.05, std::max (req.fromPosition, grids ? fa.nearestBeat (req.fromPosition + 0.25) : req.fromPosition + 0.25));
        c.entry = firstB;
        c.bars = 0;
        c.exitLabel = "right now";
        c.entryLabel = "the start";
        c.reasons = { "the track is about to end, so the next one starts immediately" };
        cands.push_back (c);
    }
    const auto best = *std::max_element (cands.begin(), cands.end(), [] (const Option& a, const Option& b) {
        return a.score < b.score || (a.score == b.score && a.start > b.start);
    });

    //== Geometry ===============================================================
    const auto technique = best.tech;
    const auto start = best.start;
    const bool beatmatch = canBeatmatch && technique != TransitionTechnique::echoOut && technique != TransitionTechnique::reverbOut;
    const auto incomingRatio = beatmatch ? rIn : 1.0;
    const auto beatA = barA / 4.0;
    double end = start;
    switch (technique)
    {
        case TransitionTechnique::quickCut: end = best.bars == 0 ? start + 0.5 * rOut : std::min (lenA - 0.05, start + beatA); break;
        case TransitionTechnique::loopOut: end = best.loopEnd; break;
        default: end = std::min (lenA - 0.05, grids ? fa.barsAfter (start, best.bars) : start + best.bars * barA); break;
    }

    plan.technique = technique;
    plan.startPos = start;
    plan.endPos = end;
    plan.entryPos = best.entry;
    plan.bars = best.bars;
    plan.exitLabel = best.exitLabel;
    plan.entryLabel = best.entryLabel;
    plan.score = std::min (1.0, best.score);
    plan.looped = technique == TransitionTechnique::loopOut;
    plan.beatmatched = beatmatch;
    plan.incomingRatio = incomingRatio;
    plan.incomingKeyLock = req.keyLock && std::abs (incomingRatio - 1.0) > 0.01;
    plan.reasons = best.reasons;

    //== Prepare the incoming deck now ==============================================
    const int A = req.fromDeck, B = req.toDeck;
    const bool killBass = technique != TransitionTechnique::echoOut && technique != TransitionTechnique::reverbOut
                          && technique != TransitionTechnique::quickCut;
    const bool killMids = technique == TransitionTechnique::eqBandSwap;
    const bool fullVolume = technique == TransitionTechnique::quickCut || technique == TransitionTechnique::echoOut
                            || technique == TransitionTechnique::reverbOut;
    plan.setup = {
        cmd (CommandType::syncOff, B),
        cmd (CommandType::clearLoop, B),
        cmd (CommandType::seek, B, best.entry),
        cmd (CommandType::setTempo, B, incomingRatio),
        cmd (CommandType::setKeyLock, B, plan.incomingKeyLock ? 1.0 : 0.0),
        cmd (CommandType::setKeyShift, B, 0.0),
        cmd (CommandType::setEqBand, B, killBass ? 0.0 : 1.0, 0.0),
        cmd (CommandType::setEqBand, B, killMids ? 0.0 : 1.0, 1.0),
        cmd (CommandType::setEqBand, B, 1.0, 2.0),
        cmd (CommandType::setFilter, B, technique == TransitionTechnique::filterFade ? 0.55 : 0.0),
        cmd (CommandType::setFxType, B, 0.0),
        cmd (CommandType::setFxAmount, B, 0.0),
        cmd (CommandType::setGain, B, 1.0),
        cmd (CommandType::setVolume, B, fullVolume ? 1.0 : 0.0),
        cmd (CommandType::setCrossfaderAssign, B, 2.0),   // thru: the AI mixes with the channel faders
        cmd (CommandType::setCrossfaderAssign, A, 2.0),
    };
    if (beatmatch)
        plan.setup.push_back (cmd (CommandType::syncTo, B, static_cast<double> (A), 1.0));   // aligns on play

    //== Script ===============================================================
    auto& s = plan.script;
    s.label = std::string (toString (technique)) + ": " + req.from->title + " -> " + req.to->title;
    auto at = [&] (double pos, EngineCommand c, int anchor = -1) { s.commands.push_back ({ anchor < 0 ? A : anchor, pos, c }); };
    auto rp = [&] (double from, double to, int deck, RampTarget t, double v0, double v1, RampShape sh = RampShape::sCurve, int anchor = -1) {
        s.ramps.push_back (Ramp { anchor < 0 ? A : anchor, from, std::max (from, to), deck, t, v0, v1, sh });
    };
    const auto barsAt = [&] (double frac) {
        return grids && best.bars >= 2 ? fa.barsAfter (start, std::round (best.bars * frac)) : start + frac * (end - start);
    };
    const auto mid = barsAt (0.5);
    const auto swapLen = std::min (barA, 0.5 * (end - mid));

    switch (technique)
    {
        case TransitionTechnique::bassSwapBlend:
            at (start, cmd (CommandType::play, B));
            rp (start, mid, B, RampTarget::volume, 0.0, 1.0, RampShape::easeOut);
            rp (start, mid, A, RampTarget::eqHigh, 1.0, 0.7);
            rp (mid, mid + swapLen, A, RampTarget::eqLow, 1.0, 0.0);
            rp (mid, mid + swapLen, B, RampTarget::eqLow, 0.0, 1.0);
            rp (mid, end, A, RampTarget::volume, 1.0, 0.0, RampShape::easeIn);
            at (end, cmd (CommandType::pause, A));
            break;

        case TransitionTechnique::eqBandSwap:
        {
            const auto q1 = barsAt (0.25), q3 = barsAt (0.75);
            at (start, cmd (CommandType::play, B));
            rp (start, q1, B, RampTarget::volume, 0.0, 1.0, RampShape::easeOut);        // highs (hats) first
            rp (q1, q1 + barA, A, RampTarget::eqHigh, 1.0, 0.35);
            rp (mid, mid + barA, A, RampTarget::eqMid, 1.0, 0.2);                       // then the mids
            rp (mid, mid + barA, B, RampTarget::eqMid, 0.0, 1.0);
            rp (q3, q3 + std::min (barA, 0.5 * (end - q3)), A, RampTarget::eqLow, 1.0, 0.0);   // bass last
            rp (q3, q3 + std::min (barA, 0.5 * (end - q3)), B, RampTarget::eqLow, 0.0, 1.0);
            rp (q3, end, A, RampTarget::volume, 1.0, 0.0, RampShape::easeIn);
            at (end, cmd (CommandType::pause, A));
            break;
        }

        case TransitionTechnique::filterFade:
            at (start, cmd (CommandType::play, B));
            rp (start, mid, B, RampTarget::volume, 0.0, 1.0, RampShape::easeOut);
            rp (start, end, B, RampTarget::filter, 0.55, 0.0);
            rp (start, end, A, RampTarget::filter, 0.0, -0.75, RampShape::easeIn);
            rp (mid, mid + swapLen, A, RampTarget::eqLow, 1.0, 0.0);
            rp (mid, mid + swapLen, B, RampTarget::eqLow, 0.0, 1.0);
            rp (mid, end, A, RampTarget::volume, 1.0, 0.0, RampShape::easeIn);
            at (end, cmd (CommandType::pause, A));
            break;

        case TransitionTechnique::vocalSwap:
        {
            const auto oneBar = std::min (barA, 0.25 * (end - start));
            at (start, cmd (CommandType::play, B));
            rp (start, start + oneBar, A, RampTarget::eqMid, 1.0, 0.15);                 // outgoing vocals out
            rp (start, start + oneBar, B, RampTarget::volume, 0.0, 1.0, RampShape::easeOut);
            rp (mid, mid + swapLen, A, RampTarget::eqLow, 1.0, 0.0);
            rp (mid, mid + swapLen, B, RampTarget::eqLow, 0.0, 1.0);
            rp (mid, end, A, RampTarget::volume, 1.0, 0.0, RampShape::easeIn);
            at (end, cmd (CommandType::pause, A));
            break;
        }

        case TransitionTechnique::buildToDrop:
        {
            const auto drop = end;   // outgoing drop ends here, incoming drop starts here
            const auto snap = std::min (0.03, 0.25 * beatA);
            at (start, cmd (CommandType::play, B));
            rp (start, mid, B, RampTarget::volume, 0.0, 0.85, RampShape::easeOut);
            rp (mid, drop - snap, B, RampTarget::volume, 0.85, 1.0, RampShape::linear);
            rp (start, drop - snap, A, RampTarget::eqHigh, 1.0, 0.6);
            rp (drop - snap, drop, B, RampTarget::eqLow, 0.0, 1.0, RampShape::linear);   // the drop hits with full bass
            rp (drop - snap, drop, A, RampTarget::volume, 1.0, 0.0, RampShape::linear);
            at (drop, cmd (CommandType::pause, A));
            break;
        }

        case TransitionTechnique::loopOut:
        {
            // The outgoing deck loops, so everything after the start is timed on the incoming deck.
            at (best.loopStart, cmd (CommandType::setLoop, A, best.loopStart, best.loopEnd));
            at (start, cmd (CommandType::play, B));
            const auto bStart = best.entry;
            const auto bEnd = ta.barsAfter (bStart, best.bars);
            const auto bMid = ta.barsAfter (bStart, best.bars / 2);
            rp (bStart, bMid, B, RampTarget::volume, 0.0, 1.0, RampShape::easeOut, B);
            rp (bStart, bMid, A, RampTarget::eqHigh, 1.0, 0.7, RampShape::sCurve, B);
            rp (bMid, bMid + std::min (barB, 0.5 * (bEnd - bMid)), A, RampTarget::eqLow, 1.0, 0.0, RampShape::sCurve, B);
            rp (bMid, bMid + std::min (barB, 0.5 * (bEnd - bMid)), B, RampTarget::eqLow, 0.0, 1.0, RampShape::sCurve, B);
            rp (bMid, bEnd, A, RampTarget::volume, 1.0, 0.0, RampShape::easeIn, B);
            at (bEnd, cmd (CommandType::pause, A), B);
            at (bEnd, cmd (CommandType::clearLoop, A), B);
            break;
        }

        case TransitionTechnique::echoOut:
        case TransitionTechnique::reverbOut:
        {
            const bool reverb = technique == TransitionTechnique::reverbOut;
            at (start, cmd (CommandType::setFxBeats, A, reverb ? 4.0 : 0.75));
            at (start, cmd (CommandType::setFxType, A, reverb ? 2.0 : 1.0));
            rp (start, start + 0.25 * (end - start), A, RampTarget::fxAmount, 0.0, reverb ? 0.6 : 0.7, RampShape::linear);
            if (reverb)
                rp (start, end, A, RampTarget::filter, 0.0, 0.5, RampShape::easeIn);
            rp (start + 0.25 * (end - start), end, A, RampTarget::volume, 1.0, 0.0, RampShape::easeOut);
            at (start + 0.5 * (end - start), cmd (CommandType::play, B));
            at (end, cmd (CommandType::pause, A));
            break;
        }

        case TransitionTechnique::quickCut:
            at (start, cmd (CommandType::play, B));
            rp (start, std::max (start + 0.01, end), A, RampTarget::volume, 1.0, 0.0, RampShape::linear);
            at (std::max (start + 0.01, end), cmd (CommandType::pause, A));
            break;
    }

    // Tempo glide: a long chain of beat-matched mixes would otherwise drift ever further from
    // the music's own tempo. Once the outgoing track has stopped, ease the incoming track back
    // to its original tempo over 32 bars (anchored to the incoming deck, ~0.1 % per bar).
    if (req.glideTempoBack && beatmatch && std::abs (incomingRatio - 1.0) > 0.004)
    {
        const auto inAtEnd = technique == TransitionTechnique::loopOut ? ta.barsAfter (best.entry, best.bars)
                                                                       : best.entry + (end - start) / rOut * incomingRatio;
        const auto glideStart = (ta.downbeats.empty() ? inAtEnd : downbeatAtOrAfter (ta, inAtEnd)) + 2.0 * barB;
        const auto glideEnd = glideStart + 32.0 * barB;
        if (glideEnd < lenB - 16.0 * barB)
        {
            s.ramps.push_back (Ramp { B, glideStart, glideEnd, B, RampTarget::tempo, incomingRatio, 1.0, RampShape::linear });
            plan.glidesBack = true;
        }
    }

    if (auto e = core::validateScript (s, limits); ! e.empty())
    {
        plan.error = "Planned transition failed validation: " + e;
        return plan;
    }

    std::ostringstream sum;
    if (plan.bars > 1)
        sum << plan.bars << "-bar ";
    sum << toString (technique) << " at " << clock (start) << " (" << plan.exitLabel << " into " << plan.entryLabel << ")";
    if (beatmatch && std::abs (plan.incomingRatio - 1.0) > 0.001)
        sum << ", incoming tempo " << (plan.incomingRatio > 1.0 ? "+" : "")
            << static_cast<double> (std::lround ((plan.incomingRatio - 1.0) * 1000.0)) / 10.0 << "%";
    plan.summary = sum.str();
    return plan;
}

} // namespace aidj::brain
