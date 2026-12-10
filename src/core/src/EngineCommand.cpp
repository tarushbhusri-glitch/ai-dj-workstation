#include "aidj/core/EngineCommand.h"

#include <cmath>

namespace aidj::core
{

namespace
{
bool inRange (double v, double lo, double hi) noexcept
{
    return std::isfinite (v) && v >= lo && v <= hi;
}
} // namespace

bool isGlobalCommand (CommandType type) noexcept
{
    switch (type)
    {
        case CommandType::setCrossfader:
        case CommandType::setCrossfaderCurve:
        case CommandType::setMasterGain:
        case CommandType::setHeadphoneMix:
        case CommandType::emergencyFade:
            return true;
        default:
            return false;
    }
}

CommandError validateCommand (const EngineCommand& command,
                              const EngineLimits& limits,
                              const DeckValidationState& deck) noexcept
{
    using L = EngineLimits;

    if (isGlobalCommand (command.type))
    {
        switch (command.type)
        {
            case CommandType::setCrossfader:
                return inRange (command.value, -1.0, 1.0) ? CommandError::none : CommandError::invalidValue;
            case CommandType::setCrossfaderCurve:
                return inRange (command.value, 0.0, 2.0) ? CommandError::none : CommandError::invalidValue;
            case CommandType::setMasterGain:
                return inRange (command.value, 0.0, L::kMaxMasterGain) ? CommandError::none : CommandError::invalidGain;
            case CommandType::setHeadphoneMix:
                return inRange (command.value, 0.0, 1.0) ? CommandError::none : CommandError::invalidValue;
            case CommandType::emergencyFade:
                return std::isfinite (command.value) && command.value <= 60.0 ? CommandError::none
                                                                               : CommandError::invalidValue;
            default:
                return CommandError::none;
        }
    }

    if (command.deck < 0 || command.deck >= limits.numDecks)
        return CommandError::invalidDeck;

    switch (command.type)
    {
        case CommandType::play:
            return deck.loaded ? CommandError::none : CommandError::notLoaded;

        case CommandType::seek:
            if (! deck.loaded)
                return CommandError::notLoaded;
            if (! std::isfinite (command.value) || command.value < 0.0
                || (deck.lengthSeconds > 0.0 && command.value > deck.lengthSeconds))
                return CommandError::invalidSeekPosition;
            return CommandError::none;

        case CommandType::setGain:
            return inRange (command.value, 0.0, L::kMaxDeckGain) ? CommandError::none : CommandError::invalidGain;

        case CommandType::setTempo:
            return inRange (command.value, L::kMinTempo, L::kMaxTempo) ? CommandError::none : CommandError::invalidValue;

        case CommandType::setKeyLock:
        case CommandType::setCueMonitor:
            return std::isfinite (command.value) ? CommandError::none : CommandError::invalidValue;

        case CommandType::setKeyShift:
            return inRange (command.value, -L::kMaxKeyShift, L::kMaxKeyShift) ? CommandError::none
                                                                              : CommandError::invalidValue;

        case CommandType::setEqBand:
            if (! inRange (command.value2, 0.0, 2.0) || command.value2 != std::floor (command.value2))
                return CommandError::invalidValue;
            return inRange (command.value, 0.0, L::kMaxEqGain) ? CommandError::none : CommandError::invalidGain;

        case CommandType::setFilter:
            return inRange (command.value, -1.0, 1.0) ? CommandError::none : CommandError::invalidValue;

        case CommandType::setVolume:
            return inRange (command.value, 0.0, 1.0) ? CommandError::none : CommandError::invalidGain;

        case CommandType::setCrossfaderAssign:
            return (command.value == 0.0 || command.value == 1.0 || command.value == 2.0) ? CommandError::none
                                                                                           : CommandError::invalidValue;

        case CommandType::setLoop:
            if (! deck.loaded)
                return CommandError::notLoaded;
            if (! std::isfinite (command.value) || ! std::isfinite (command.value2) || command.value < 0.0
                || command.value2 - command.value < L::kMinLoopSeconds
                || (deck.lengthSeconds > 0.0 && command.value2 > deck.lengthSeconds + 1.0e-6))
                return CommandError::invalidValue;
            return CommandError::none;

        case CommandType::nudge:
            return inRange (command.value, -L::kMaxNudge, L::kMaxNudge) ? CommandError::none
                                                                        : CommandError::invalidValue;

        case CommandType::setBeatgrid:
            if (command.value == 0.0)
                return CommandError::none;
            return inRange (command.value, L::kMinBpm, L::kMaxBpm) && std::isfinite (command.value2)
                       ? CommandError::none
                       : CommandError::invalidValue;

        case CommandType::syncTo:
        {
            const auto other = command.value;
            if (! std::isfinite (other) || other != std::floor (other) || other < 0.0 || other >= limits.numDecks
                || static_cast<int> (other) == command.deck)
                return CommandError::invalidValue;
            return deck.loaded ? CommandError::none : CommandError::notLoaded;
        }

        case CommandType::setFxType:
            return (inRange (command.value, 0.0, L::kNumFxTypes - 1.0) && command.value == std::floor (command.value))
                       ? CommandError::none
                       : CommandError::invalidValue;

        case CommandType::setFxAmount:
            return inRange (command.value, 0.0, 1.0) ? CommandError::none : CommandError::invalidValue;

        case CommandType::setFxBeats:
            return inRange (command.value, L::kMinFxBeats, L::kMaxFxBeats) ? CommandError::none
                                                                          : CommandError::invalidValue;

        case CommandType::pause:
        case CommandType::stop:
        case CommandType::loadTrack:
        case CommandType::unloadTrack:
        case CommandType::clearLoop:
        case CommandType::syncOff:
            return CommandError::none;

        default:
            return CommandError::none;
    }
}

std::string_view toString (CommandError error) noexcept
{
    switch (error)
    {
        case CommandError::none:                return "OK";
        case CommandError::invalidDeck:         return "Invalid deck index";
        case CommandError::invalidSeekPosition: return "Seek position is outside the track";
        case CommandError::invalidGain:         return "Gain is outside the allowed range";
        case CommandError::notLoaded:           return "No track is loaded on this deck";
        case CommandError::queueFull:           return "Audio engine command queue is full";
        case CommandError::invalidValue:        return "Value is outside the allowed range";
    }
    return "Unknown error";
}

std::string_view toString (CommandType type) noexcept
{
    switch (type)
    {
        case CommandType::play:                return "play";
        case CommandType::pause:               return "pause";
        case CommandType::stop:                return "stop";
        case CommandType::seek:                return "seek";
        case CommandType::setGain:             return "setGain";
        case CommandType::loadTrack:           return "loadTrack";
        case CommandType::unloadTrack:         return "unloadTrack";
        case CommandType::setTempo:            return "setTempo";
        case CommandType::setKeyLock:          return "setKeyLock";
        case CommandType::setKeyShift:         return "setKeyShift";
        case CommandType::setEqBand:           return "setEqBand";
        case CommandType::setFilter:           return "setFilter";
        case CommandType::setVolume:           return "setVolume";
        case CommandType::setCueMonitor:       return "setCueMonitor";
        case CommandType::setCrossfaderAssign: return "setCrossfaderAssign";
        case CommandType::setLoop:             return "setLoop";
        case CommandType::clearLoop:           return "clearLoop";
        case CommandType::nudge:               return "nudge";
        case CommandType::setBeatgrid:         return "setBeatgrid";
        case CommandType::syncTo:              return "syncTo";
        case CommandType::syncOff:             return "syncOff";
        case CommandType::setFxType:           return "setFxType";
        case CommandType::setFxAmount:         return "setFxAmount";
        case CommandType::setFxBeats:          return "setFxBeats";
        case CommandType::setCrossfader:       return "setCrossfader";
        case CommandType::setCrossfaderCurve:  return "setCrossfaderCurve";
        case CommandType::setMasterGain:       return "setMasterGain";
        case CommandType::setHeadphoneMix:     return "setHeadphoneMix";
        case CommandType::emergencyFade:       return "emergencyFade";
    }
    return "unknown";
}

} // namespace aidj::core
