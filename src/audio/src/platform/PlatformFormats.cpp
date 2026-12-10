#include "aidj/audio/PlatformFormats.h"

#if JUCE_WINDOWS
 #include "MediaFoundationFormat.h"
#endif

namespace aidj::audio
{

void registerPlatformFormats (juce::AudioFormatManager& manager)
{
#if JUCE_WINDOWS
    if (MediaFoundationAudioFormat::isAvailable())
        manager.registerFormat (new MediaFoundationAudioFormat(), false);
#else
    juce::ignoreUnused (manager);
#endif
}

juce::String describePlatformFormats()
{
#if JUCE_WINDOWS
    return MediaFoundationAudioFormat::isAvailable() ? "Media Foundation (AAC/M4A)" : juce::String();
#else
    return {};
#endif
}

} // namespace aidj::audio
