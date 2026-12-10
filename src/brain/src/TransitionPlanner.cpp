#include "aidj/brain/TransitionPlanner.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace aidj::brain
{

using core::CommandType;
using core::EngineCommand;
using core::Ramp;
using core::RampShape;
using core::RampTarget;

const char* toString (TransitionTechnique t) noexcept
{
    switch (t)
    {
        case TransitionTechnique::bassSwapBlend: return "bass-swap blend";
        case TransitionTechnique::filterFade: return "filter fade";
        case TransitionTechnique::echoOut: return "echo out";
        case TransitionTechnique::quickCut: return "quick cut";
    }
    return "blend";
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

EngineCommand cmd (CommandType type, int deck, double value = 0.0, double value2 = 0.0)
{
    return EngineCommand { type, deck, value, value2 };
}

Ramp ramp (int anchor, double s, double e, int deck, RampTarget target, double from, double to,
           RampShape shape = RampShape::sCurve)
{
    return Ramp { anchor, s, std::max (s, e), deck, target, from, to, shape };
}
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
    const auto fromLen = req.from->durationSeconds > 0.0 ? req.from->durationSeconds
                                                         : (fa.energyCurve.empty() ? 0.0 : static_cast<double> (fa.energyCurve.size()));
    const auto compat = req.compatibility ? *req.compatibility : [&] {
        CompatibilityOptions o;
        o.fromPlaybackRatio = req.fromRatio;
        o.keyLock = req.keyLock;
        return scoreCompatibility (*req.from, *req.to, o);
    }();

    const bool grids = fa.hasBeatgrid() && ta.hasBeatgrid();
    const auto rOut = req.fromRatio > 0.0 ? req.fromRatio : 1.0;
    const auto bar = barSeconds (fa);                          // outgoing bar in its own audio seconds
    const auto lead = std::max (4.0 * rOut, 1.0 * bar);        // time to get the incoming deck ready

    //== Technique =============================================================
    auto technique = TransitionTechnique::bassSwapBlend;
    if (! grids || ! compat.beatmatchable)
    {
        technique = TransitionTechnique::echoOut;
        plan.reasons.push_back (grids ? "tempos are too far apart to beat-match, so the outgoing track echoes out"
                                      : "no reliable beat grid, so the outgoing track echoes out");
    }
    else if (compat.harmonic < 0.45)
    {
        technique = TransitionTechnique::filterFade;
        plan.reasons.push_back ("the keys clash, so the overlap is short and filtered");
    }
    else
    {
        plan.reasons.push_back ("tempos match, so the tracks are blended in time with a bass swap");
    }
    if (req.force)
        technique = *req.force;

    //== Exit point (where the incoming track starts) ================================
    const auto earliest = req.fromPosition + lead;
    double start = -1.0;
    if (! req.mixNow)
    {
        const core::MixPoint* best = nullptr;
        for (const auto& p : fa.mixPoints)
            if (p.kind == core::MixPointKind::exit && p.time >= earliest && p.time < fromLen - 2.0 * bar
                && (best == nullptr || p.score > best->score))
                best = &p;
        if (best != nullptr)
        {
            start = best->time;
            plan.reasons.push_back (best->reason.empty() ? "planned exit point" : best->reason);
        }
    }
    if (start < 0.0)
    {
        start = grids ? downbeatAtOrAfter (fa, earliest) : earliest;
        if (! req.mixNow)
            plan.reasons.push_back ("no planned exit point left, mixing at the next bar");
    }

    //== Length ================================================================
    int wantBars = 16;
    switch (technique)
    {
        case TransitionTechnique::bassSwapBlend:
        {
            wantBars = req.longBlends ? 16 : 8;
            const auto introBars = ! ta.sections.empty() && ta.sections.front().label == core::SectionLabel::intro
                                       ? ta.sections.front().bars : 0;
            const auto outroBars = ! fa.sections.empty() && fa.sections.back().label == core::SectionLabel::outro
                                       ? fa.sections.back().bars : 0;
            if (req.longBlends && introBars >= 32 && outroBars >= 32)
                wantBars = 32;
            else if (introBars >= 8 && introBars < wantBars)
                wantBars = introBars;
            break;
        }
        case TransitionTechnique::filterFade: wantBars = 8; break;
        case TransitionTechnique::echoOut: wantBars = 2; break;
        case TransitionTechnique::quickCut: wantBars = 1; break;
    }
    // Never run past the end of the outgoing track.
    const auto barsLeft = static_cast<int> (std::floor ((fromLen - start) / bar + 0.02));
    if (barsLeft < 1)
    {
        // Too late to blend: cut right away on the next beat.
        technique = TransitionTechnique::quickCut;
        start = std::min (fromLen - 0.05, std::max (req.fromPosition, grids ? fa.nearestBeat (req.fromPosition + 0.25) : req.fromPosition + 0.25));
        wantBars = 0;
        plan.reasons.push_back ("the track is about to end, so the next one starts immediately");
    }
    else if (wantBars > barsLeft)
    {
        wantBars = barsLeft >= 4 ? (barsLeft / 4) * 4 : barsLeft;
        if (technique == TransitionTechnique::bassSwapBlend && wantBars < 4)
            technique = TransitionTechnique::quickCut, wantBars = 1;
    }
    plan.bars = wantBars;
    const auto end = wantBars > 0 ? std::min (fromLen - 0.05, grids ? fa.barsAfter (start, wantBars) : start + wantBars * bar)
                                  : start + 0.5 * rOut;

    //== Entry point on the incoming track ===========================================
    double entry = ta.downbeats.empty() ? 0.0 : ta.downbeats.front();
    {
        const core::MixPoint* best = nullptr;
        for (const auto& p : ta.mixPoints)
            if (p.kind == core::MixPointKind::entry && p.time < 0.5 * req.to->durationSeconds
                && (best == nullptr || p.score > best->score))
                best = &p;
        if (best != nullptr)
            entry = best->time;
    }

    //== Tempo =================================================================
    const bool beatmatch = grids && technique != TransitionTechnique::echoOut && compat.beatmatchable;
    plan.beatmatched = beatmatch;
    plan.incomingRatio = beatmatch ? std::clamp (matchingTempoRatio (fa.bpm * rOut, ta.bpm), limits.kMinTempo, limits.kMaxTempo)
                                   : 1.0;
    plan.incomingKeyLock = req.keyLock && std::abs (plan.incomingRatio - 1.0) > 0.01;
    plan.technique = technique;
    plan.startPos = start;
    plan.endPos = end;
    plan.entryPos = entry;

    //== Prepare the incoming deck now ==============================================
    const int A = req.fromDeck, B = req.toDeck;
    const bool killBass = technique == TransitionTechnique::bassSwapBlend || technique == TransitionTechnique::filterFade;
    plan.setup = {
        cmd (CommandType::syncOff, B),
        cmd (CommandType::seek, B, entry),
        cmd (CommandType::setTempo, B, plan.incomingRatio),
        cmd (CommandType::setKeyLock, B, plan.incomingKeyLock ? 1.0 : 0.0),
        cmd (CommandType::setKeyShift, B, 0.0),
        cmd (CommandType::setEqBand, B, killBass ? 0.0 : 1.0, 0.0),
        cmd (CommandType::setEqBand, B, 1.0, 1.0),
        cmd (CommandType::setEqBand, B, 1.0, 2.0),
        cmd (CommandType::setFilter, B, technique == TransitionTechnique::filterFade ? 0.55 : 0.0),
        cmd (CommandType::setFxType, B, 0.0),
        cmd (CommandType::setFxAmount, B, 0.0),
        cmd (CommandType::setGain, B, 1.0),
        cmd (CommandType::setVolume, B, (technique == TransitionTechnique::quickCut || technique == TransitionTechnique::echoOut) ? 1.0 : 0.0),
        cmd (CommandType::setCrossfaderAssign, B, 2.0),   // thru: the AI mixes with the channel faders
        cmd (CommandType::setCrossfaderAssign, A, 2.0),
    };
    if (beatmatch)
        plan.setup.push_back (cmd (CommandType::syncTo, B, static_cast<double> (A), 1.0));   // aligns on play

    //== Script ===============================================================
    auto& s = plan.script;
    s.label = std::string (toString (technique)) + ": " + req.from->title + " -> " + req.to->title;
    auto at = [&] (double pos, EngineCommand c) { s.commands.push_back ({ A, pos, c }); };
    auto rp = [&] (double from, double to, int deck, RampTarget t, double v0, double v1, RampShape sh = RampShape::sCurve) {
        s.ramps.push_back (ramp (A, from, to, deck, t, v0, v1, sh));
    };
    const auto mid = wantBars >= 2 && grids ? fa.barsAfter (start, wantBars / 2) : 0.5 * (start + end);

    switch (technique)
    {
        case TransitionTechnique::bassSwapBlend:
        {
            at (start, cmd (CommandType::play, B));
            rp (start, mid, B, RampTarget::volume, 0.0, 1.0, RampShape::easeOut);
            rp (start, mid, A, RampTarget::eqHigh, 1.0, 0.7);
            const auto swapLen = std::min (bar, 0.5 * (end - mid));
            rp (mid, mid + swapLen, A, RampTarget::eqLow, 1.0, 0.0);
            rp (mid, mid + swapLen, B, RampTarget::eqLow, 0.0, 1.0);
            rp (mid, end, A, RampTarget::volume, 1.0, 0.0, RampShape::easeIn);
            at (end, cmd (CommandType::pause, A));
            break;
        }
        case TransitionTechnique::filterFade:
        {
            at (start, cmd (CommandType::play, B));
            rp (start, mid, B, RampTarget::volume, 0.0, 1.0, RampShape::easeOut);
            rp (start, end, B, RampTarget::filter, 0.55, 0.0);
            rp (start, end, A, RampTarget::filter, 0.0, -0.75, RampShape::easeIn);
            const auto swapLen = std::min (bar, 0.5 * (end - mid));
            rp (mid, mid + swapLen, A, RampTarget::eqLow, 1.0, 0.0);
            rp (mid, mid + swapLen, B, RampTarget::eqLow, 0.0, 1.0);
            rp (mid, end, A, RampTarget::volume, 1.0, 0.0, RampShape::easeIn);
            at (end, cmd (CommandType::pause, A));
            break;
        }
        case TransitionTechnique::echoOut:
        {
            // Echo the last bar of the outgoing track, drop its volume, start the incoming clean.
            at (start, cmd (CommandType::setFxBeats, A, 0.75));
            at (start, cmd (CommandType::setFxType, A, 1.0));
            rp (start, start + 0.25 * (end - start), A, RampTarget::fxAmount, 0.0, 0.7, RampShape::linear);
            rp (start + 0.25 * (end - start), end, A, RampTarget::volume, 1.0, 0.0, RampShape::easeOut);
            at (start + 0.5 * (end - start), cmd (CommandType::play, B));
            at (end, cmd (CommandType::pause, A));
            break;
        }
        case TransitionTechnique::quickCut:
        {
            at (start, cmd (CommandType::play, B));
            rp (start, std::max (start + 0.01, end), A, RampTarget::volume, 1.0, 0.0, RampShape::linear);
            at (std::max (start + 0.01, end), cmd (CommandType::pause, A));
            break;
        }
    }

    // Tempo glide: a long chain of beat-matched mixes would otherwise drift ever further from
    // the music's own tempo. Once the outgoing track has stopped, ease the incoming track back
    // to its original tempo over 32 bars (anchored to the incoming deck, ~0.1 % per bar).
    if (req.glideTempoBack && beatmatch && std::abs (plan.incomingRatio - 1.0) > 0.004)
    {
        const auto rIn = plan.incomingRatio;
        const auto inBar = barSeconds (ta);
        const auto inAtEnd = entry + (end - start) / rOut * rIn;
        const auto glideStart = (ta.downbeats.empty() ? inAtEnd : downbeatAtOrAfter (ta, inAtEnd)) + 2.0 * inBar;
        const auto glideEnd = glideStart + 32.0 * inBar;
        if (glideEnd < req.to->durationSeconds - 16.0 * inBar)
        {
            s.ramps.push_back (ramp (B, glideStart, glideEnd, B, RampTarget::tempo, rIn, 1.0, RampShape::linear));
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
    sum << toString (technique) << " at " << clock (start);
    if (beatmatch && std::abs (plan.incomingRatio - 1.0) > 0.001)
        sum << ", incoming tempo " << (plan.incomingRatio > 1.0 ? "+" : "") << static_cast<double> (std::lround ((plan.incomingRatio - 1.0) * 1000.0)) / 10.0 << "%";
    plan.summary = sum.str();
    return plan;
}

} // namespace aidj::brain
