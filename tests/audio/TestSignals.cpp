#include "TestSignals.h"

#include <algorithm>
#include <cmath>

namespace aidj::test
{

bool writeSineFile (const juce::File& file, juce::AudioFormat& format, double sampleRate, int numChannels,
                    double seconds, double frequency, float amplitude, int bitsPerSample)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    if (static_cast<juce::FileOutputStream*> (stream.get())->failedToOpen())
        return false;

    const auto options = juce::AudioFormatWriterOptions {}
                             .withSampleRate (sampleRate)
                             .withNumChannels (numChannels)
                             .withBitsPerSample (bitsPerSample);

    auto writer = format.createWriterFor (stream, options);
    if (writer == nullptr)
        return false;

    const auto numSamples = static_cast<int> (seconds * sampleRate);
    juce::AudioBuffer<float> buffer (numChannels, numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        const auto v = amplitude * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * frequency * i / sampleRate));
        for (int ch = 0; ch < numChannels; ++ch)
            buffer.setSample (ch, i, v);
    }

    return writer->writeFromAudioSampleBuffer (buffer, 0, numSamples);
}

std::vector<float> render (audio::AudioEngine& engine, double seconds, double sampleRate, int blockSize,
                           std::vector<float>* rightChannel)
{
    const auto total = static_cast<int> (seconds * sampleRate);
    std::vector<float> left;
    left.reserve (static_cast<size_t> (total));
    if (rightChannel != nullptr)
        rightChannel->clear();

    juce::AudioBuffer<float> buffer (2, blockSize);
    for (int done = 0; done < total; done += blockSize)
    {
        const auto n = std::min (blockSize, total - done);
        engine.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, n));
        left.insert (left.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + n);
        if (rightChannel != nullptr)
            rightChannel->insert (rightChannel->end(), buffer.getReadPointer (1), buffer.getReadPointer (1) + n);
    }
    return left;
}

double rms (const std::vector<float>& s, std::size_t from, std::size_t to)
{
    to = std::min (to, s.size());
    if (from >= to)
        return 0.0;
    double sum = 0.0;
    for (auto i = from; i < to; ++i)
        sum += static_cast<double> (s[i]) * s[i];
    return std::sqrt (sum / static_cast<double> (to - from));
}

float peak (const std::vector<float>& s, std::size_t from, std::size_t to)
{
    to = std::min (to, s.size());
    float p = 0.0f;
    for (auto i = from; i < to; ++i)
        p = std::max (p, std::abs (s[i]));
    return p;
}

double estimateFrequency (const std::vector<float>& s, double sampleRate, std::size_t from, std::size_t to)
{
    to = std::min (to, s.size());
    if (to <= from + 2)
        return 0.0;

    std::size_t first = 0, last = 0;
    int crossings = 0;
    for (auto i = from + 1; i < to; ++i)
    {
        if (s[i - 1] <= 0.0f && s[i] > 0.0f)
        {
            if (crossings == 0)
                first = i;
            last = i;
            ++crossings;
        }
    }
    if (crossings < 2)
        return 0.0;
    return (crossings - 1) * sampleRate / static_cast<double> (last - first);
}

TempDir::TempDir()
    : dir (juce::File::getSpecialLocation (juce::File::tempDirectory)
               .getChildFile ("aidj_test_" + juce::Uuid().toString()))
{
    dir.createDirectory();
}

TempDir::~TempDir() { dir.deleteRecursively(); }

juce::File fixture (const char* name)
{
    return juce::File (AIDJ_FIXTURES_DIR).getChildFile (name);
}

std::shared_ptr<const audio::DecodedTrack> sineTrack (double seconds, double frequency, float amplitude, double sampleRate)
{
    const auto n = static_cast<std::size_t> (seconds * sampleRate);
    std::vector<float> l (n);
    for (std::size_t i = 0; i < n; ++i)
        l[i] = amplitude * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * frequency * static_cast<double> (i) / sampleRate));
    auto r = l;
    return audio::makeDecodedTrack (std::move (l), std::move (r), sampleRate, "sine");
}

std::shared_ptr<const audio::DecodedTrack> clickTrack (double seconds, double bpm, double firstBeat, double sampleRate,
                                                       float amplitude)
{
    const auto n = static_cast<std::size_t> (seconds * sampleRate);
    std::vector<float> l (n, 0.0f);
    const auto beat = 60.0 / bpm;
    const auto burst = static_cast<std::size_t> (0.03 * sampleRate);
    for (double t = firstBeat; t < seconds; t += beat)
    {
        const auto start = static_cast<std::size_t> (t * sampleRate);
        for (std::size_t i = 0; i < burst && start + i < n; ++i)
        {
            const auto env = std::exp (-static_cast<double> (i) / (0.006 * sampleRate));
            l[start + i] = amplitude * static_cast<float> (env * std::sin (juce::MathConstants<double>::twoPi * 1000.0 * static_cast<double> (i) / sampleRate));
        }
    }
    auto r = l;
    return audio::makeDecodedTrack (std::move (l), std::move (r), sampleRate, "clicks");
}

std::vector<double> onsetTimes (const std::vector<float>& samples, double sampleRate, float threshold, double minGapSeconds)
{
    std::vector<double> result;
    const auto gap = static_cast<std::size_t> (minGapSeconds * sampleRate);
    std::size_t last = 0;
    bool any = false;
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        if (std::abs (samples[i]) >= threshold && (! any || i - last >= gap))
        {
            result.push_back (static_cast<double> (i) / sampleRate);
            last = i;
            any = true;
        }
        else if (std::abs (samples[i]) >= threshold)
            last = i;
    }
    return result;
}

} // namespace aidj::test
