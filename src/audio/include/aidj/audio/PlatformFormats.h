#pragma once
// Platform decoder adapters (spec Part 3.2: platform-specific code lives behind adapters).
// Windows: AAC / M4A through Media Foundation (OS codec, no extra licence or DLL to ship).
// Other platforms: nothing extra is registered.

#include <juce_audio_formats/juce_audio_formats.h>

namespace aidj::audio
{

/** Registers decoders provided by the operating system, if any. */
void registerPlatformFormats (juce::AudioFormatManager& manager);

/** Human-readable list of platform decoders, e.g. "Media Foundation (AAC/M4A)". Empty if none. */
[[nodiscard]] juce::String describePlatformFormats();

} // namespace aidj::audio
