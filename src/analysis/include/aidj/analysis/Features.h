#pragma once
// Frame-level audio features shared by the rhythm, key, energy, vocal and structure analysers.
// Audio is mixed to mono and resampled to 22050 Hz; frames of 2048 samples, hop 512
// (~43 frames per second).

#include <array>
#include <atomic>
#include <cstddef>
#include <functional>
#include <vector>

namespace aidj::analysis
{

struct FeatureOptions
{
    double targetRate = 22050.0;
    int frameSize = 2048;
    int hopSize = 512;
};

struct Features
{
    double sampleRate = 22050.0;    // of the analysed (resampled) signal
    int hopSize = 512;
    double frameRate = 0.0;         // frames per second
    double durationSeconds = 0.0;

    std::vector<float> onset;       // spectral-flux onset strength (all bands), normalised to max 1
    std::vector<float> onsetLow;    // onset strength below ~150 Hz (kick drums)
    std::vector<float> rms;         // frame RMS (linear)
    std::vector<float> bandLow;     // energy share below 150 Hz
    std::vector<float> bandMid;     // 150 .. 2500 Hz
    std::vector<float> bandHigh;    // above 2500 Hz
    std::vector<float> centroid;    // spectral centroid in Hz
    std::vector<float> vocalBand;   // harmonic peakiness in 250..3500 Hz (tonal content cue)
    std::vector<float> vocalMotion; // spectral change in 250..3500 Hz over ~90 ms (moving melody cue)
    std::vector<std::array<float, 12>> chroma;   // pitch-class energy, C = 0, per frame (normalised)

    [[nodiscard]] std::size_t numFrames() const noexcept { return onset.size(); }
    [[nodiscard]] double frameTime (std::size_t frame) const noexcept { return static_cast<double> (frame) / frameRate; }
    [[nodiscard]] std::size_t frameAt (double seconds) const noexcept;
};

/** Mono mix-down and resampling (linear interpolation after a box low-pass). */
[[nodiscard]] std::vector<float> toMono (const float* left, const float* right, std::size_t frames, double sourceRate,
                                         double targetRate);

/** Computes all features. Returns false if cancelled. `progress` receives 0..1. */
bool computeFeatures (const std::vector<float>& mono, const FeatureOptions& options, Features& out,
                      const std::atomic<bool>* cancel = nullptr, const std::function<void (double)>& progress = {});

} // namespace aidj::analysis
