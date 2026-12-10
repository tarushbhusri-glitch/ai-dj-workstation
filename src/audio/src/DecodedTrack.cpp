#include "aidj/audio/DecodedTrack.h"

#include <algorithm>
#include <cmath>

namespace aidj::audio
{

WaveformData WaveformData::compute (const float* left, const float* right, std::size_t numFrames, double sampleRate)
{
    WaveformData w;
    if (numFrames == 0 || sampleRate <= 0.0)
        return w;

    const auto binFrames = std::max<std::size_t> (1, static_cast<std::size_t> (sampleRate / kBinsPerSecond));
    const auto bins = (numFrames + binFrames - 1) / binFrames;
    w.peak.resize (bins);
    w.low.resize (bins);
    w.mid.resize (bins);
    w.high.resize (bins);

    // One-pole band splitting: cheap and good enough for colouring a display.
    const auto coeff = [sampleRate] (double hz) { return static_cast<float> (1.0 - std::exp (-2.0 * 3.14159265358979 * hz / sampleRate)); };
    const auto aLow = coeff (200.0);
    const auto aHigh = coeff (2500.0);
    float lpLow = 0.0f, lpHigh = 0.0f;

    for (std::size_t b = 0; b < bins; ++b)
    {
        const auto start = b * binFrames;
        const auto end = std::min (numFrames, start + binFrames);
        float pk = 0.0f;
        double eLow = 0.0, eMid = 0.0, eHigh = 0.0;
        for (auto i = start; i < end; ++i)
        {
            const float x = 0.5f * (left[i] + right[i]);
            pk = std::max (pk, std::abs (x));
            lpLow += aLow * (x - lpLow);
            lpHigh += aHigh * (x - lpHigh);
            const float lo = lpLow;
            const float hi = x - lpHigh;
            const float md = lpHigh - lpLow;
            eLow += double (lo) * lo;
            eMid += double (md) * md;
            eHigh += double (hi) * hi;
        }
        const auto n = static_cast<double> (std::max<std::size_t> (1, end - start));
        w.peak[b] = std::min (1.0f, pk);
        w.low[b] = static_cast<float> (std::sqrt (eLow / n));
        w.mid[b] = static_cast<float> (std::sqrt (eMid / n));
        w.high[b] = static_cast<float> (std::sqrt (eHigh / n));
    }
    return w;
}

DecodeResult decodeFile (TrackLoader& loader, const juce::File& file, const std::atomic<bool>* cancel, double maxSeconds)
{
    DecodeResult result;
    auto opened = loader.open (file);
    if (! opened.ok())
    {
        result.error = opened.error;
        return result;
    }

    auto& reader = *opened.reader;
    if (opened.info.lengthSeconds() > maxSeconds)
    {
        result.error = file.getFileName() + " is longer than "
                     + juce::String (static_cast<int> (maxSeconds / 60.0)) + " minutes and cannot be loaded onto a deck";
        return result;
    }

    auto track = std::make_shared<DecodedTrack>();
    track->info = opened.info;
    track->sampleRate = opened.info.sampleRate;

    const auto total = static_cast<std::size_t> (opened.info.lengthInSamples);
    track->left.resize (total);
    track->right.resize (total);

    constexpr int chunk = 65536;
    juce::AudioBuffer<float> buffer (2, chunk);
    std::size_t done = 0;
    while (done < total)
    {
        if (cancel != nullptr && cancel->load (std::memory_order_relaxed))
        {
            result.error = "Cancelled";
            return result;
        }
        const auto n = static_cast<int> (std::min<std::size_t> (chunk, total - done));
        buffer.clear();
        if (! reader.read (&buffer, 0, n, static_cast<juce::int64> (done), true, true))
        {
            // Truncated / corrupt tail: keep what decoded so far.
            break;
        }
        std::copy_n (buffer.getReadPointer (0), n, track->left.data() + done);
        std::copy_n (buffer.getReadPointer (reader.numChannels > 1 ? 1 : 0), n, track->right.data() + done);
        done += static_cast<std::size_t> (n);
    }

    if (done == 0)
    {
        result.error = "Could not decode any audio from " + file.getFileName();
        return result;
    }

    track->left.resize (done);
    track->right.resize (done);
    track->numFrames = done;
    track->info.lengthInSamples = static_cast<juce::int64> (done);
    track->waveform = WaveformData::compute (track->left.data(), track->right.data(), done, track->sampleRate);
    result.track = std::move (track);
    return result;
}

std::shared_ptr<const DecodedTrack> makeDecodedTrack (std::vector<float> left, std::vector<float> right,
                                                      double sampleRate, const juce::String& name)
{
    auto t = std::make_shared<DecodedTrack>();
    const auto n = std::min (left.size(), right.size());
    left.resize (n);
    right.resize (n);
    t->sampleRate = sampleRate;
    t->numFrames = n;
    t->info.file = juce::File::getCurrentWorkingDirectory().getChildFile (name + ".wav");
    t->info.formatName = "generated";
    t->info.sampleRate = sampleRate;
    t->info.lengthInSamples = static_cast<juce::int64> (n);
    t->info.numChannels = 2;
    t->info.bitsPerSample = 32;
    t->left = std::move (left);
    t->right = std::move (right);
    t->waveform = WaveformData::compute (t->left.data(), t->right.data(), n, sampleRate);
    return t;
}

} // namespace aidj::audio
