#pragma once
// Opens local audio files and turns them into decoders the engine can play.
// Runs on the message thread or a background thread, never on the audio thread.

#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>

namespace aidj::audio
{

struct TrackInfo
{
    juce::File file;
    juce::String formatName;
    double sampleRate = 0.0;
    juce::int64 lengthInSamples = 0;
    unsigned int numChannels = 0;
    unsigned int bitsPerSample = 0;

    [[nodiscard]] double lengthSeconds() const noexcept
    {
        return sampleRate > 0.0 ? static_cast<double> (lengthInSamples) / sampleRate : 0.0;
    }
};

struct OpenedTrack
{
    std::unique_ptr<juce::AudioFormatReader> reader;   // null on failure
    TrackInfo info;
    juce::String error;                                // empty on success

    [[nodiscard]] bool ok() const noexcept { return reader != nullptr; }
};

class TrackLoader
{
public:
    TrackLoader();

    /** Opens a file for reading. The file itself is never modified. */
    [[nodiscard]] OpenedTrack open (const juce::File& file);

    /** Wildcard for file choosers, e.g. "*.wav;*.mp3;...". */
    [[nodiscard]] juce::String fileWildcard() const;

    /** True if a registered decoder handles this extension (with or without the dot). */
    [[nodiscard]] bool canDecodeExtension (const juce::String& extension) const;

    /** Names of decoders registered on this platform. */
    [[nodiscard]] juce::StringArray registeredFormatNames() const;

    [[nodiscard]] juce::AudioFormatManager& formatManager() noexcept { return formats; }

private:
    juce::AudioFormatManager formats;

    JUCE_DECLARE_NON_COPYABLE (TrackLoader)
};

} // namespace aidj::audio
