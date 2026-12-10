#pragma once
// Windows-only: AAC / M4A decoding through Media Foundation's IMFSourceReader.
// Compiled only when JUCE_WINDOWS. Media Foundation ships with Windows 10/11 desktop
// editions ("N" editions need the free Media Feature Pack); if it is missing the format is
// simply not registered and .m4a files are reported as unsupported.

#include <juce_audio_formats/juce_audio_formats.h>

namespace aidj::audio
{

class MediaFoundationAudioFormat final : public juce::AudioFormat
{
public:
    MediaFoundationAudioFormat();
    ~MediaFoundationAudioFormat() override;

    /** True if Media Foundation can be started on this machine. */
    static bool isAvailable();

    juce::Array<int> getPossibleSampleRates() override { return {}; }
    juce::Array<int> getPossibleBitDepths() override { return {}; }
    bool canDoStereo() override { return true; }
    bool canDoMono() override { return true; }
    bool isCompressed() override { return true; }

    juce::AudioFormatReader* createReaderFor (juce::InputStream* sourceStream, bool deleteStreamIfOpeningFails) override;

    std::unique_ptr<juce::AudioFormatWriter> createWriterFor (std::unique_ptr<juce::OutputStream>&,
                                                              const juce::AudioFormatWriterOptions&) override
    {
        return nullptr;   // decode only
    }
    using juce::AudioFormat::createWriterFor;

private:
    bool started = false;
};

} // namespace aidj::audio
