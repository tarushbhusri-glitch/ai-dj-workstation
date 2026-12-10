// Windows-only translation unit (added to the build only on WIN32).
#include "MediaFoundationFormat.h"

#if JUCE_WINDOWS

 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mferror.h>
 #include <mfreadwrite.h>
 #include <propvarutil.h>

 #include <algorithm>
 #include <cstring>
 #include <vector>

namespace aidj::audio
{

namespace
{
template <typename T>
struct ComPtr
{
    T* p = nullptr;
    ComPtr() = default;
    ComPtr (const ComPtr&) = delete;
    ComPtr& operator= (const ComPtr&) = delete;
    ~ComPtr() { reset(); }
    void reset()
    {
        if (p != nullptr)
            p->Release();
        p = nullptr;
    }
    T** put()
    {
        reset();
        return &p;
    }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

/** Balanced COM initialisation for the current thread. */
struct ScopedCom
{
    ScopedCom()
    {
        const auto hr = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
        needsUninit = SUCCEEDED (hr);   // S_OK or S_FALSE must be balanced; RPC_E_CHANGED_MODE must not
    }
    ~ScopedCom()
    {
        if (needsUninit)
            CoUninitialize();
    }
    bool needsUninit = false;
};

const juce::StringArray& extensions()
{
    static const juce::StringArray e { ".m4a", ".aac", ".mp4" };
    return e;
}

class MediaFoundationReader final : public juce::AudioFormatReader
{
public:
    MediaFoundationReader (juce::InputStream* stream, const juce::File& file)
        : juce::AudioFormatReader (stream, "Media Foundation")
    {
        ScopedCom com;
        const auto path = file.getFullPathName();
        if (FAILED (MFCreateSourceReaderFromURL (path.toWideCharPointer(), nullptr, sourceReader.put())))
            return;

        // Only the first audio stream.
        sourceReader->SetStreamSelection (static_cast<DWORD> (MF_SOURCE_READER_ALL_STREAMS), FALSE);
        sourceReader->SetStreamSelection (static_cast<DWORD> (MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);

        ComPtr<IMFMediaType> requested;
        if (FAILED (MFCreateMediaType (requested.put())))
            return;
        requested->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        requested->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_Float);
        if (FAILED (sourceReader->SetCurrentMediaType (static_cast<DWORD> (MF_SOURCE_READER_FIRST_AUDIO_STREAM),
                                                       nullptr, requested.p)))
            return;

        ComPtr<IMFMediaType> actual;
        if (FAILED (sourceReader->GetCurrentMediaType (static_cast<DWORD> (MF_SOURCE_READER_FIRST_AUDIO_STREAM),
                                                       actual.put())))
            return;

        UINT32 rate = 0, channels = 0;
        actual->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
        actual->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &channels);
        if (rate == 0 || channels == 0)
            return;

        PROPVARIANT duration;
        PropVariantInit (&duration);
        LONGLONG hundredNs = 0;
        if (SUCCEEDED (sourceReader->GetPresentationAttribute (static_cast<DWORD> (MF_SOURCE_READER_MEDIASOURCE),
                                                               MF_PD_DURATION, &duration)))
            hundredNs = static_cast<LONGLONG> (duration.uhVal.QuadPart);
        PropVariantClear (&duration);

        sampleRate = rate;
        numChannels = channels;
        bitsPerSample = 32;
        usesFloatingPointData = true;
        lengthInSamples = static_cast<juce::int64> (static_cast<double> (hundredNs) * rate / 1.0e7);
        valid = lengthInSamples > 0;
    }

    ~MediaFoundationReader() override
    {
        ScopedCom com;
        sourceReader.reset();
    }

    bool isValid() const noexcept { return valid; }

    bool readSamples (int* const* destChannels, int numDestChannels, int startOffsetInDestBuffer,
                      juce::int64 startSampleInFile, int numSamples) override
    {
        if (! valid)
            return false;

        ScopedCom com;

        if (startSampleInFile != decodedEnd - static_cast<juce::int64> (pendingFrames()) )
            seekTo (startSampleInFile);

        int written = 0;
        while (written < numSamples)
        {
            // Drop frames before the requested position (decoders resume at a key frame).
            const auto bufferStartFrame = decodedEnd - static_cast<juce::int64> (pendingFrames());
            if (bufferStartFrame < startSampleInFile + written && pendingFrames() > 0)
            {
                const auto skip = static_cast<std::size_t> (std::min<juce::int64> (
                    static_cast<juce::int64> (pendingFrames()), startSampleInFile + written - bufferStartFrame));
                readIndex += skip * numChannels;
                continue;
            }

            if (pendingFrames() == 0)
            {
                if (! decodeNext())
                    break;
                continue;
            }

            const auto n = std::min<int> (numSamples - written, static_cast<int> (pendingFrames()));
            for (int ch = 0; ch < numDestChannels; ++ch)
            {
                if (destChannels[ch] == nullptr)
                    continue;
                auto* dest = reinterpret_cast<float*> (destChannels[ch]) + startOffsetInDestBuffer + written;
                const auto srcCh = static_cast<std::size_t> (std::min<int> (ch, static_cast<int> (numChannels) - 1));
                for (int i = 0; i < n; ++i)
                    dest[i] = interleaved[readIndex + static_cast<std::size_t> (i) * numChannels + srcCh];
            }
            readIndex += static_cast<std::size_t> (n) * numChannels;
            written += n;
        }

        // Past the end (or decode error): silence.
        for (int ch = 0; ch < numDestChannels; ++ch)
            if (destChannels[ch] != nullptr && written < numSamples)
                std::memset (reinterpret_cast<float*> (destChannels[ch]) + startOffsetInDestBuffer + written, 0,
                             sizeof (float) * static_cast<std::size_t> (numSamples - written));
        return true;
    }

private:
    std::size_t pendingFrames() const noexcept
    {
        return numChannels == 0 ? 0 : (interleaved.size() - readIndex) / numChannels;
    }

    void seekTo (juce::int64 frame)
    {
        PROPVARIANT pos;
        PropVariantInit (&pos);
        pos.vt = VT_I8;
        pos.hVal.QuadPart = static_cast<LONGLONG> (static_cast<double> (frame) * 1.0e7 / sampleRate);
        sourceReader->SetCurrentPosition (GUID_NULL, pos);
        PropVariantClear (&pos);
        interleaved.clear();
        readIndex = 0;
        decodedEnd = -1;   // unknown until the next sample's timestamp arrives
        endOfStream = false;
    }

    bool decodeNext()
    {
        if (endOfStream)
            return false;

        DWORD flags = 0;
        LONGLONG timestamp = 0;
        ComPtr<IMFSample> sample;
        if (FAILED (sourceReader->ReadSample (static_cast<DWORD> (MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr,
                                              &flags, &timestamp, sample.put())))
        {
            endOfStream = true;
            return false;
        }
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0 || ! sample)
        {
            endOfStream = (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0;
            return ! endOfStream;
        }

        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED (sample->ConvertToContiguousBuffer (buffer.put())))
            return false;

        BYTE* data = nullptr;
        DWORD length = 0;
        if (FAILED (buffer->Lock (&data, nullptr, &length)))
            return false;

        const auto frames = static_cast<std::size_t> (length) / (sizeof (float) * numChannels);
        interleaved.assign (reinterpret_cast<const float*> (data),
                            reinterpret_cast<const float*> (data) + frames * numChannels);
        buffer->Unlock();
        readIndex = 0;

        const auto startFrame = static_cast<juce::int64> (static_cast<double> (timestamp) * sampleRate / 1.0e7 + 0.5);
        decodedEnd = startFrame + static_cast<juce::int64> (frames);
        return true;
    }

    ComPtr<IMFSourceReader> sourceReader;
    std::vector<float> interleaved;
    std::size_t readIndex = 0;
    juce::int64 decodedEnd = 0;
    bool endOfStream = false;
    bool valid = false;
};
} // namespace

MediaFoundationAudioFormat::MediaFoundationAudioFormat()
    : juce::AudioFormat ("AAC / M4A (Media Foundation)", extensions())
{
    started = SUCCEEDED (MFStartup (MF_VERSION, MFSTARTUP_LITE));
}

MediaFoundationAudioFormat::~MediaFoundationAudioFormat()
{
    if (started)
        MFShutdown();
}

bool MediaFoundationAudioFormat::isAvailable()
{
    static const bool available = []
    {
        const auto ok = SUCCEEDED (MFStartup (MF_VERSION, MFSTARTUP_LITE));
        if (ok)
            MFShutdown();
        return ok;
    }();
    return available;
}

juce::AudioFormatReader* MediaFoundationAudioFormat::createReaderFor (juce::InputStream* sourceStream,
                                                                     bool deleteStreamIfOpeningFails)
{
    auto* fileStream = dynamic_cast<juce::FileInputStream*> (sourceStream);
    if (started && fileStream != nullptr)
    {
        auto reader = std::make_unique<MediaFoundationReader> (sourceStream, fileStream->getFile());
        if (reader->isValid())
            return reader.release();

        reader->input = nullptr;   // don't let the failed reader delete the stream
    }

    if (deleteStreamIfOpeningFails)
        delete sourceStream;
    return nullptr;
}

} // namespace aidj::audio

#endif // JUCE_WINDOWS
