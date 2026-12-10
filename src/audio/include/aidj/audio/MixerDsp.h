#pragma once
// Per-channel DSP blocks used by the audio engine (spec MIX-10/11/16).
//
// ChannelStrip: trim -> 3-band isolator EQ (Linkwitz-Riley 4th-order crossovers at 250 Hz
//               and 2.5 kHz, phase-compensated, full kill per band) -> single-knob DJ filter
//               (low-pass for negative values, high-pass for positive).
// DeckEffects:  echo (tempo-synced, feedback with damping), reverb, flanger, beat gate.
//
// prepare() allocates and must run while the audio callback is stopped. All other methods
// are real-time safe.

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <vector>

namespace aidj::audio
{

class ChannelStrip
{
public:
    void prepare (double sampleRate, int maxBlockSize);
    void reset();

    void setTrim (float gain) noexcept { trim.setTargetValue (gain); }
    void setEqGain (int band, float gain) noexcept;   // band 0 low, 1 mid, 2 high; 0 = kill
    void setFilter (float knob) noexcept { filterKnob.setTargetValue (knob); }

    [[nodiscard]] float eqGain (int band) const noexcept;
    [[nodiscard]] float filterTarget() const noexcept { return filterKnob.getTargetValue(); }

    void process (float* left, float* right, int numSamples) noexcept;

    static constexpr float kLowCrossoverHz = 250.0f;
    static constexpr float kHighCrossoverHz = 2500.0f;

private:
    void updateFilterCutoffs (float knob) noexcept;

    double sampleRate = 44100.0;
    juce::SmoothedValue<float> trim { 1.0f };
    juce::SmoothedValue<float> bandGain[3] { juce::SmoothedValue<float> (1.0f), juce::SmoothedValue<float> (1.0f),
                                             juce::SmoothedValue<float> (1.0f) };
    juce::SmoothedValue<float> filterKnob { 0.0f };

    juce::dsp::LinkwitzRileyFilter<float> lowSplit, highSplit, lowAllpass;
    juce::dsp::StateVariableTPTFilter<float> lowPass, highPass;
    bool filterRunning = false;
};

enum class FxType : int
{
    none = 0,
    echo = 1,
    reverb = 2,
    flanger = 3,
    gate = 4
};

class DeckEffects
{
public:
    void prepare (double sampleRate, int maxBlockSize);
    void reset();

    void setType (FxType newType) noexcept;
    void setAmount (float amount) noexcept { wet.setTargetValue (amount); }
    void setBeats (double beats) noexcept { beatsParam = beats; }

    [[nodiscard]] FxType type() const noexcept { return fxType; }
    [[nodiscard]] float amount() const noexcept { return wet.getTargetValue(); }
    [[nodiscard]] double beats() const noexcept { return beatsParam; }

    /** `bpm` = current effective tempo (0 if unknown); `beatPhase` = position within the beat (0..1) at block start. */
    void process (float* left, float* right, int numSamples, double bpm, double beatPhase) noexcept;

    /** True while an echo / reverb tail is still audible after the input stopped. */
    [[nodiscard]] bool hasTail() const noexcept { return tailSamples > 0; }

    static constexpr double kMaxEchoSeconds = 4.0;

private:
    double periodSeconds (double bpm) const noexcept;

    double sampleRate = 44100.0;
    FxType fxType = FxType::none;
    double beatsParam = 0.5;
    juce::SmoothedValue<float> wet { 0.0f };

    // echo / flanger delay lines
    std::vector<float> delayL, delayR;
    int writeIndex = 0;
    float dampL = 0.0f, dampR = 0.0f;
    juce::SmoothedValue<float> delaySamples { 0.0f };
    double lfoPhase = 0.0;
    juce::SmoothedValue<float> gateGain { 1.0f };

    juce::Reverb reverb;
    int tailSamples = 0;
};

} // namespace aidj::audio
