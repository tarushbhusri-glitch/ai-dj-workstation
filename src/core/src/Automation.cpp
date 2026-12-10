#include "aidj/core/Automation.h"

#include <algorithm>
#include <cmath>

namespace aidj::core
{

double evaluateRamp (const Ramp& ramp, double pos) noexcept
{
    const auto span = ramp.endPos - ramp.startPos;
    double t = span > 1.0e-9 ? (pos - ramp.startPos) / span : (pos >= ramp.endPos ? 1.0 : 0.0);
    t = std::clamp (t, 0.0, 1.0);
    switch (ramp.shape)
    {
        case RampShape::linear: break;
        case RampShape::easeIn: t = t * t; break;
        case RampShape::easeOut: t = 1.0 - (1.0 - t) * (1.0 - t); break;
        case RampShape::sCurve: t = t * t * (3.0 - 2.0 * t); break;
    }
    return ramp.from + (ramp.to - ramp.from) * t;
}

bool isValidRampValue (RampTarget target, double v) noexcept
{
    if (! std::isfinite (v))
        return false;
    switch (target)
    {
        case RampTarget::volume:
        case RampTarget::fxAmount: return v >= 0.0 && v <= 1.0;
        case RampTarget::eqLow:
        case RampTarget::eqMid:
        case RampTarget::eqHigh: return v >= 0.0 && v <= EngineLimits::kMaxEqGain;
        case RampTarget::filter:
        case RampTarget::crossfader: return v >= -1.0 && v <= 1.0;
        case RampTarget::trim: return v >= 0.0 && v <= EngineLimits::kMaxDeckGain;
        case RampTarget::tempo: return v >= EngineLimits::kMinTempo && v <= EngineLimits::kMaxTempo;
    }
    return false;
}

bool commandOverridesRamp (const EngineCommand& c, const Ramp& r) noexcept
{
    switch (r.target)
    {
        case RampTarget::crossfader: return c.type == CommandType::setCrossfader;
        case RampTarget::volume: return c.type == CommandType::setVolume && c.deck == r.deck;
        case RampTarget::filter: return c.type == CommandType::setFilter && c.deck == r.deck;
        case RampTarget::trim: return c.type == CommandType::setGain && c.deck == r.deck;
        case RampTarget::fxAmount: return c.type == CommandType::setFxAmount && c.deck == r.deck;
        case RampTarget::tempo:
            return (c.type == CommandType::setTempo || c.type == CommandType::syncTo) && c.deck == r.deck;
        case RampTarget::eqLow:
        case RampTarget::eqMid:
        case RampTarget::eqHigh:
        {
            const auto band = r.target == RampTarget::eqLow ? 0.0 : r.target == RampTarget::eqMid ? 1.0 : 2.0;
            return c.type == CommandType::setEqBand && c.deck == r.deck && c.value2 == band;
        }
    }
    return false;
}

std::string validateScript (const AutomationScript& script, const EngineLimits& limits)
{
    if (script.commands.size() > 512 || script.ramps.size() > 512)
        return "Script has too many steps";

    for (const auto& tc : script.commands)
    {
        if (tc.anchorDeck < 0 || tc.anchorDeck >= limits.numDecks)
            return "Command anchored to an invalid deck";
        if (! std::isfinite (tc.anchorPos) || tc.anchorPos < 0.0)
            return "Command has an invalid anchor position";
        if (tc.command.type == CommandType::loadTrack || tc.command.type == CommandType::unloadTrack)
            return "Scripts cannot load or unload tracks";
        // Track state is checked at execution time; validate value ranges with a permissive deck state.
        const DeckValidationState permissive { true, 0.0 };
        if (const auto e = validateCommand (tc.command, limits, permissive); e != CommandError::none)
            return std::string ("Invalid command '") + std::string (toString (tc.command.type)) + "': "
                 + std::string (toString (e));
    }

    for (const auto& r : script.ramps)
    {
        if (r.anchorDeck < 0 || r.anchorDeck >= limits.numDecks)
            return "Ramp anchored to an invalid deck";
        if (r.target != RampTarget::crossfader && (r.deck < 0 || r.deck >= limits.numDecks))
            return "Ramp targets an invalid deck";
        if (! std::isfinite (r.startPos) || ! std::isfinite (r.endPos) || r.startPos < 0.0 || r.endPos < r.startPos)
            return "Ramp has an invalid time range";
        if (! isValidRampValue (r.target, r.from) || ! isValidRampValue (r.target, r.to))
            return "Ramp value out of range";
    }
    return {};
}

} // namespace aidj::core
