#pragma once
// Helpers for audio tests: synthesise test files and analyse rendered output.

#include "aidj/audio/AudioEngine.h"
#include "aidj/audio/DecodedTrack.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <vector>

namespace aidj::test
{

/** Writes a sine wave file using the given JUCE format. Returns false if the format can't write. */
bool writeSineFile (const juce::File& file, juce::AudioFormat& format, double sampleRate, int numChannels,
                    double seconds, double frequency, float amplitude, int bitsPerSample = 16);

/** Renders `seconds` of engine output (stereo) at `sampleRate` in blocks of `blockSize`. Returns the left channel. */
std::vector<float> render (audio::AudioEngine& engine, double seconds, double sampleRate, int blockSize = 512,
                           std::vector<float>* rightChannel = nullptr);

double rms (const std::vector<float>& samples, std::size_t from = 0, std::size_t to = SIZE_MAX);
float peak (const std::vector<float>& samples, std::size_t from = 0, std::size_t to = SIZE_MAX);

/** Frequency estimate from positive-going zero crossings. */
double estimateFrequency (const std::vector<float>& samples, double sampleRate, std::size_t from = 0,
                          std::size_t to = SIZE_MAX);

/** A temporary directory removed on destruction. */
struct TempDir
{
    TempDir();
    ~TempDir();
    juce::File dir;
};

juce::File fixture (const char* name);

/** In-memory sine track (stereo). */
std::shared_ptr<const audio::DecodedTrack> sineTrack (double seconds, double frequency, float amplitude,
                                                      double sampleRate = 44100.0);

/** In-memory click track: a short decaying 1 kHz burst on every beat, starting at `firstBeat` seconds. */
std::shared_ptr<const audio::DecodedTrack> clickTrack (double seconds, double bpm, double firstBeat = 0.0,
                                                       double sampleRate = 44100.0, float amplitude = 0.8f);

/** Times (seconds) where the rendered signal's envelope rises above `threshold` after silence. */
std::vector<double> onsetTimes (const std::vector<float>& samples, double sampleRate, float threshold = 0.2f,
                                double minGapSeconds = 0.1);

} // namespace aidj::test
