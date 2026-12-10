#include "aidj/audio/TrackLoader.h"

#include "aidj/audio/PlatformFormats.h"
#include "aidj/core/SupportedFormats.h"

namespace aidj::audio
{

TrackLoader::TrackLoader()
{
    formats.registerBasicFormats();
    registerPlatformFormats (formats);
}

OpenedTrack TrackLoader::open (const juce::File& file)
{
    OpenedTrack result;
    result.info.file = file;

    if (! file.existsAsFile())
    {
        result.error = "File not found: " + file.getFullPathName();
        return result;
    }

    if (file.getSize() == 0)
    {
        result.error = "File is empty: " + file.getFileName();
        return result;
    }

    const auto extension = file.getFileExtension().toStdString();
    if (! core::isKnownExtension (extension) || ! canDecodeExtension (file.getFileExtension()))
    {
        result.error = "Unsupported file type '" + file.getFileExtension() + "'";
        return result;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr)
    {
        result.error = "Could not decode " + file.getFileName()
                     + " (corrupt file or no decoder available on this platform)";
        return result;
    }

    if (reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0 || reader->numChannels == 0)
    {
        result.error = "File contains no playable audio: " + file.getFileName();
        return result;
    }

    result.info.formatName = reader->getFormatName();
    result.info.sampleRate = reader->sampleRate;
    result.info.lengthInSamples = reader->lengthInSamples;
    result.info.numChannels = reader->numChannels;
    result.info.bitsPerSample = reader->bitsPerSample;
    result.reader = std::move (reader);
    return result;
}

juce::String TrackLoader::fileWildcard() const
{
    juce::StringArray patterns;
    for (const auto& f : core::knownFormats())
    {
        const auto ext = juce::String (f.extension.data(), f.extension.size());
        if (canDecodeExtension (ext))
            patterns.add ("*" + ext);
    }
    return patterns.joinIntoString (";");
}

bool TrackLoader::canDecodeExtension (const juce::String& extension) const
{
    const auto ext = extension.startsWithChar ('.') ? extension.toLowerCase() : "." + extension.toLowerCase();
    for (int i = 0; i < formats.getNumKnownFormats(); ++i)
        for (const auto& e : formats.getKnownFormat (i)->getFileExtensions())
            if (e.toLowerCase() == ext)
                return true;
    return false;
}

juce::StringArray TrackLoader::registeredFormatNames() const
{
    juce::StringArray names;
    for (int i = 0; i < formats.getNumKnownFormats(); ++i)
        names.add (formats.getKnownFormat (i)->getFormatName());
    return names;
}

} // namespace aidj::audio
