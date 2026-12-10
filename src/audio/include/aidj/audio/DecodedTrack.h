#pragma once
// A track decoded fully into memory, plus its display waveform.
//
// Decoding happens on a background thread (never the audio thread). The result is
// immutable and shared (std::shared_ptr<const DecodedTrack>) between the audio engine,
// the waveform views and the analysis pipeline. The audio thread only reads it.

#include "aidj/audio/TrackLoader.h"

#include <atomic>
#include <memory>
#include <vector>

namespace aidj::audio
{

/** Multi-band waveform summary at a fixed resolution (WaveformData::kBinsPerSecond). */
struct WaveformData
{
    static constexpr double kBinsPerSecond = 150.0;

    std::vector<float> peak;   // 0..1 absolute peak of the mono sum in each bin
    std::vector<float> low;    // RMS of the band below ~200 Hz
    std::vector<float> mid;    // RMS of ~200 Hz .. 2.5 kHz
    std::vector<float> high;   // RMS above ~2.5 kHz

    [[nodiscard]] std::size_t size() const noexcept { return peak.size(); }
    [[nodiscard]] bool empty() const noexcept { return peak.empty(); }

    /** Builds the summary from (non-interleaved) stereo audio. */
    static WaveformData compute (const float* left, const float* right, std::size_t numFrames, double sampleRate);
};

struct DecodedTrack
{
    TrackInfo info;            // file, format and original sample rate
    double sampleRate = 0.0;   // == info.sampleRate
    std::size_t numFrames = 0;
    std::vector<float> left;   // always two channels; mono files are duplicated
    std::vector<float> right;
    WaveformData waveform;

    [[nodiscard]] double lengthSeconds() const noexcept
    {
        return sampleRate > 0.0 ? static_cast<double> (numFrames) / sampleRate : 0.0;
    }
};

struct DecodeResult
{
    std::shared_ptr<const DecodedTrack> track;   // null on failure
    juce::String error;
    [[nodiscard]] bool ok() const noexcept { return track != nullptr; }
};

/** Longest track the decoder accepts (memory guard: 30 min of float stereo is ~640 MB at 44.1 kHz). */
inline constexpr double kMaxDecodeSeconds = 30.0 * 60.0;

/** Decodes a whole file. `cancel` (optional) aborts early. Safe on any non-audio thread.
    Each thread should use its own TrackLoader. */
[[nodiscard]] DecodeResult decodeFile (TrackLoader& loader, const juce::File& file,
                                       const std::atomic<bool>* cancel = nullptr,
                                       double maxSeconds = kMaxDecodeSeconds);

/** Builds a DecodedTrack from raw buffers (tests and generated material). */
[[nodiscard]] std::shared_ptr<const DecodedTrack> makeDecodedTrack (std::vector<float> left, std::vector<float> right,
                                                                     double sampleRate, const juce::String& name = "generated");

} // namespace aidj::audio
