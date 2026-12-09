#include "aidj/core/EngineCommand.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace aidj::core;

namespace
{
const EngineLimits limits {};
const DeckValidationState loadedDeck { true, 180.0 };
const DeckValidationState emptyDeck {};
} // namespace

TEST_CASE ("Commands for a non-existent deck are rejected", "[core][commands]")
{
    REQUIRE (validateCommand ({ CommandType::play, -1, 0.0 }, limits, loadedDeck) == CommandError::invalidDeck);
    REQUIRE (validateCommand ({ CommandType::play, limits.numDecks, 0.0 }, limits, loadedDeck) == CommandError::invalidDeck);
}

TEST_CASE ("Play requires a loaded track", "[core][commands]")
{
    REQUIRE (validateCommand ({ CommandType::play, 0, 0.0 }, limits, emptyDeck) == CommandError::notLoaded);
    REQUIRE (validateCommand ({ CommandType::play, 0, 0.0 }, limits, loadedDeck) == CommandError::none);
}

TEST_CASE ("Seek positions must be finite and inside the track", "[core][commands]")
{
    REQUIRE (validateCommand ({ CommandType::seek, 0, 10.0 }, limits, loadedDeck) == CommandError::none);
    REQUIRE (validateCommand ({ CommandType::seek, 0, 180.0 }, limits, loadedDeck) == CommandError::none);
    REQUIRE (validateCommand ({ CommandType::seek, 0, -0.1 }, limits, loadedDeck) == CommandError::invalidSeekPosition);
    REQUIRE (validateCommand ({ CommandType::seek, 0, 180.5 }, limits, loadedDeck) == CommandError::invalidSeekPosition);
    REQUIRE (validateCommand ({ CommandType::seek, 0, std::numeric_limits<double>::quiet_NaN() }, limits, loadedDeck)
             == CommandError::invalidSeekPosition);
    REQUIRE (validateCommand ({ CommandType::seek, 0, 1.0 }, limits, emptyDeck) == CommandError::notLoaded);
}

TEST_CASE ("Gain is limited to 0..+6 dB", "[core][commands]")
{
    REQUIRE (validateCommand ({ CommandType::setGain, 0, 0.0 }, limits, emptyDeck) == CommandError::none);
    REQUIRE (validateCommand ({ CommandType::setGain, 0, 1.0 }, limits, emptyDeck) == CommandError::none);
    REQUIRE (validateCommand ({ CommandType::setGain, 0, 2.0 }, limits, emptyDeck) == CommandError::none);
    REQUIRE (validateCommand ({ CommandType::setGain, 0, 2.01 }, limits, emptyDeck) == CommandError::invalidGain);
    REQUIRE (validateCommand ({ CommandType::setGain, 0, -1.0 }, limits, emptyDeck) == CommandError::invalidGain);
    REQUIRE (validateCommand ({ CommandType::setGain, 0, std::numeric_limits<double>::infinity() }, limits, emptyDeck)
             == CommandError::invalidGain);
}

TEST_CASE ("Pause and stop are always safe", "[core][commands]")
{
    REQUIRE (validateCommand ({ CommandType::pause, 0, 0.0 }, limits, emptyDeck) == CommandError::none);
    REQUIRE (validateCommand ({ CommandType::stop, 1, 0.0 }, limits, emptyDeck) == CommandError::none);
}

TEST_CASE ("Every error and command has a readable name", "[core][commands]")
{
    for (auto e : { CommandError::none, CommandError::invalidDeck, CommandError::invalidSeekPosition,
                    CommandError::invalidGain, CommandError::notLoaded, CommandError::queueFull })
        REQUIRE_FALSE (toString (e).empty());

    REQUIRE (toString (CommandType::seek) == "seek");
}
