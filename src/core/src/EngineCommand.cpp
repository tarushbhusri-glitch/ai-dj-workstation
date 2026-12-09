#include "aidj/core/EngineCommand.h"

#include <cmath>

namespace aidj::core
{

CommandError validateCommand (const EngineCommand& command,
                              const EngineLimits& limits,
                              const DeckValidationState& deck) noexcept
{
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
            if (! std::isfinite (command.value) || command.value < 0.0
                || command.value > EngineLimits::kMaxDeckGain)
                return CommandError::invalidGain;
            return CommandError::none;

        case CommandType::pause:
        case CommandType::stop:
        case CommandType::loadTrack:
        case CommandType::unloadTrack:
            return CommandError::none;
    }

    return CommandError::none;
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
    }
    return "Unknown error";
}

std::string_view toString (CommandType type) noexcept
{
    switch (type)
    {
        case CommandType::play:        return "play";
        case CommandType::pause:       return "pause";
        case CommandType::stop:        return "stop";
        case CommandType::seek:        return "seek";
        case CommandType::setGain:     return "setGain";
        case CommandType::loadTrack:   return "loadTrack";
        case CommandType::unloadTrack: return "unloadTrack";
    }
    return "unknown";
}

} // namespace aidj::core
