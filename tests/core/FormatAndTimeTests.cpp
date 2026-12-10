#include "aidj/core/SupportedFormats.h"
#include "aidj/core/TimeFormat.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <limits>

using namespace aidj::core;
using Catch::Matchers::WithinAbs;

TEST_CASE ("Playback time formatting", "[core][time]")
{
    REQUIRE (formatPlaybackTime (0.0) == "0:00.0");
    REQUIRE (formatPlaybackTime (83.46) == "1:23.4");
    REQUIRE (formatPlaybackTime (59.99) == "0:59.9");
    REQUIRE (formatPlaybackTime (600.0) == "10:00.0");
    REQUIRE (formatPlaybackTime (-3.0) == "0:00.0");
    REQUIRE (formatPlaybackTime (std::numeric_limits<double>::quiet_NaN()) == "0:00.0");
}

TEST_CASE ("Gain / decibel conversion", "[core][gain]")
{
    REQUIRE_THAT (gainToDecibels (1.0), WithinAbs (0.0, 1e-9));
    REQUIRE_THAT (gainToDecibels (0.5), WithinAbs (-6.0206, 1e-3));
    REQUIRE_THAT (gainToDecibels (0.0), WithinAbs (-100.0, 1e-9));
    REQUIRE_THAT (decibelsToGain (6.0206), WithinAbs (2.0, 1e-3));
    REQUIRE_THAT (decibelsToGain (-200.0), WithinAbs (0.0, 1e-12));

    for (double g : { 0.01, 0.1, 0.7, 1.0, 1.9 })
        REQUIRE_THAT (decibelsToGain (gainToDecibels (g)), WithinAbs (g, 1e-9));
}

TEST_CASE ("Supported extensions are case-insensitive and dot-optional", "[core][formats]")
{
    for (auto ext : { ".wav", "WAV", ".Mp3", "flac", ".ogg", ".aiff", ".aif", ".opus" })
        REQUIRE (isSupportedExtension (ext));

    REQUIRE_FALSE (isSupportedExtension (".txt"));
    REQUIRE_FALSE (isSupportedExtension (""));
    REQUIRE_FALSE (isSupportedExtension (".m4a"));   // needs the platform (Media Foundation) decoder
    REQUIRE (isKnownExtension (".M4A"));
    REQUIRE_FALSE (isKnownExtension (".txt"));
    REQUIRE (normaliseExtension ("MP3") == ".mp3");
}

TEST_CASE ("Every format named in the spec is tracked", "[core][formats]")
{
    bool hasAac = false, hasMp3 = false, hasFlac = false, hasOgg = false, hasWav = false, hasAiff = false;
    for (const auto& f : knownFormats())
    {
        hasAac  |= f.extension == ".m4a";
        hasMp3  |= f.extension == ".mp3";
        hasFlac |= f.extension == ".flac";
        hasOgg  |= f.extension == ".ogg";
        hasWav  |= f.extension == ".wav";
        hasAiff |= f.extension == ".aiff";
    }
    REQUIRE ((hasAac && hasMp3 && hasFlac && hasOgg && hasWav && hasAiff));
}
