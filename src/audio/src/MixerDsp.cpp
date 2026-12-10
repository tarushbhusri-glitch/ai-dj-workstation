#include "aidj/audio/MixerDsp.h"

#include "aidj/core/MixerMath.h"

#include <algorithm>
#include <cmath>

namespace aidj::audio
{

//==============================================================================
void ChannelStrip::prepare (double rate, int maxBlockSize)
{
    sampleRate = rate > 0.0 ? rate : 44100.0;
    const juce::dsp::ProcessSpec spec { sampleRate, static_cast<juce::uint32> (std::max (1, maxBlockSize)), 2 };

    lowSplit.prepare (spec);
    lowSplit.setCutoffFrequency (kLowCrossoverHz);
    highSplit.prepare (spec);
    highSplit.setCutoffFrequency (kHighCrossoverHz);
    lowAllpass.prepare (spec);
    lowAllpass.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
    lowAllpass.setCutoffFrequency (kHighCrossoverHz);

    lowPass.prepare (spec);
    lowPass.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    lowPass.setResonance (0.9f);
    highPass.prepare (spec);
    highPass.setType (juce::dsp::StateVariableTPTFilterType::highpass);
    highPass.setResonance (0.9f);

    trim.reset (sampleRate, 0.02);
    for (auto& b : bandGain)
        b.reset (sampleRate, 0.02);
    filterKnob.reset (sampleRate, 0.03);
    reset();
}

void ChannelStrip::reset()
{
    lowSplit.reset();
    highSplit.reset();
    lowAllpass.reset();
    lowPass.reset();
    highPass.reset();
    filterRunning = false;
}

void ChannelStrip::setEqGain (int band, float gain) noexcept
{
    if (band >= 0 && band < 3)
        bandGain[band].setTargetValue (gain);
}

float ChannelStrip::eqGain (int band) const noexcept
{
    return (band >= 0 && band < 3) ? bandGain[band].getTargetValue() : 1.0f;
}

void ChannelStrip::updateFilterCutoffs (float knob) noexcept
{
    const auto s = core::filterKnobToCutoffs (knob, sampleRate);
    lowPass.setCutoffFrequency (static_cast<float> (s.lowPassHz));
    highPass.setCutoffFrequency (static_cast<float> (s.highPassHz));
}

void ChannelStrip::process (float* left, float* right, int numSamples) noexcept
{
    for (int i = 0; i < numSamples; ++i)
    {
        const auto g = trim.getNextValue();
        left[i] *= g;
        right[i] *= g;
    }

    // The isolator always runs (its summed output is an all-pass of the input), so engaging
    // or releasing a band never switches signal paths and never clicks.
    for (int i = 0; i < numSamples; ++i)
    {
        const auto gl = bandGain[0].getNextValue();
        const auto gm = bandGain[1].getNextValue();
        const auto gh = bandGain[2].getNextValue();
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& x = ch == 0 ? left[i] : right[i];
            float low = 0.0f, rest = 0.0f, mid = 0.0f, high = 0.0f;
            lowSplit.processSample (ch, x, low, rest);
            highSplit.processSample (ch, rest, mid, high);
            low = lowAllpass.processSample (ch, low);
            x = gl * low + gm * mid + gh * high;
        }
    }
    lowSplit.snapToZero();
    highSplit.snapToZero();
    lowAllpass.snapToZero();

    const bool filterNeeded = filterKnob.isSmoothing() || std::abs (filterKnob.getTargetValue()) > core::kFilterDeadZone;
    if (! filterNeeded)
    {
        filterKnob.skip (numSamples);
        if (filterRunning)
        {
            lowPass.reset();
            highPass.reset();
            filterRunning = false;
        }
        return;
    }
    filterRunning = true;

    constexpr int sub = 32;
    for (int start = 0; start < numSamples; start += sub)
    {
        const auto n = std::min (sub, numSamples - start);
        updateFilterCutoffs (filterKnob.getNextValue());
        filterKnob.skip (n - 1);
        for (int i = start; i < start + n; ++i)
        {
            left[i] = highPass.processSample (0, lowPass.processSample (0, left[i]));
            right[i] = highPass.processSample (1, lowPass.processSample (1, right[i]));
        }
    }
    lowPass.snapToZero();
    highPass.snapToZero();
}

//==============================================================================
void DeckEffects::prepare (double rate, int)
{
    sampleRate = rate > 0.0 ? rate : 44100.0;
    const auto len = static_cast<std::size_t> (sampleRate * kMaxEchoSeconds) + 4;
    delayL.assign (len, 0.0f);
    delayR.assign (len, 0.0f);
    reverb.setSampleRate (sampleRate);
    juce::Reverb::Parameters p;
    p.roomSize = 0.75f;
    p.damping = 0.4f;
    p.wetLevel = 1.0f;
    p.dryLevel = 0.0f;
    p.width = 1.0f;
    reverb.setParameters (p);
    wet.reset (sampleRate, 0.05);
    delaySamples.reset (sampleRate, 0.08);
    gateGain.reset (sampleRate, 0.004);
    reset();
}

void DeckEffects::reset()
{
    std::fill (delayL.begin(), delayL.end(), 0.0f);
    std::fill (delayR.begin(), delayR.end(), 0.0f);
    writeIndex = 0;
    dampL = dampR = 0.0f;
    reverb.reset();
    tailSamples = 0;
    lfoPhase = 0.0;
}

void DeckEffects::setType (FxType newType) noexcept
{
    if (newType == fxType)
        return;
    fxType = newType;
    reset();
}

double DeckEffects::periodSeconds (double bpm) const noexcept
{
    const auto beatSeconds = bpm > 1.0 ? 60.0 / bpm : 0.5;
    return std::clamp (beatsParam * beatSeconds, 0.01, kMaxEchoSeconds - 0.01);
}

void DeckEffects::process (float* left, float* right, int numSamples, double bpm, double beatPhase) noexcept
{
    if (fxType == FxType::none || delayL.empty())
    {
        wet.skip (numSamples);
        return;
    }

    const auto size = static_cast<int> (delayL.size());

    switch (fxType)
    {
        case FxType::echo:
        {
            delaySamples.setTargetValue (static_cast<float> (periodSeconds (bpm) * sampleRate));
            constexpr float feedback = 0.55f;
            const float damp = 0.35f;
            for (int i = 0; i < numSamples; ++i)
            {
                const auto w = wet.getNextValue();
                const auto d = delaySamples.getNextValue();
                auto readPos = static_cast<float> (writeIndex) - d;
                while (readPos < 0.0f)
                    readPos += static_cast<float> (size);
                const auto i0 = static_cast<int> (readPos);
                const auto frac = readPos - static_cast<float> (i0);
                const auto i1 = (i0 + 1) % size;
                const auto yl = delayL[static_cast<std::size_t> (i0)] + frac * (delayL[static_cast<std::size_t> (i1)] - delayL[static_cast<std::size_t> (i0)]);
                const auto yr = delayR[static_cast<std::size_t> (i0)] + frac * (delayR[static_cast<std::size_t> (i1)] - delayR[static_cast<std::size_t> (i0)]);
                dampL += damp * (yl - dampL);
                dampR += damp * (yr - dampR);
                // Input is sent in proportion to the wet amount, so turning the effect down stops new echoes
                // but lets the existing tail decay naturally.
                delayL[static_cast<std::size_t> (writeIndex)] = w * left[i] + feedback * dampL;
                delayR[static_cast<std::size_t> (writeIndex)] = w * right[i] + feedback * dampR;
                writeIndex = (writeIndex + 1) % size;
                left[i] += yl;
                right[i] += yr;
                if (std::abs (yl) + std::abs (yr) > 1.0e-4f || w > 0.0f)
                    tailSamples = static_cast<int> (sampleRate);
                else if (tailSamples > 0)
                    --tailSamples;
            }
            break;
        }

        case FxType::reverb:
        {
            // Mono-in send, stereo return; buffers processed in-place in small chunks.
            float sendL[256], sendR[256];
            for (int start = 0; start < numSamples; start += 256)
            {
                const auto n = std::min (256, numSamples - start);
                float level = 0.0f;
                for (int i = 0; i < n; ++i)
                {
                    const auto w = wet.getNextValue();
                    sendL[i] = left[start + i] * w * 0.5f;
                    sendR[i] = right[start + i] * w * 0.5f;
                }
                reverb.processStereo (sendL, sendR, n);
                for (int i = 0; i < n; ++i)
                {
                    left[start + i] += sendL[i];
                    right[start + i] += sendR[i];
                    level = std::max (level, std::abs (sendL[i]) + std::abs (sendR[i]));
                }
                tailSamples = level > 1.0e-4f || wet.getTargetValue() > 0.0f ? static_cast<int> (sampleRate * 3.0)
                                                                             : std::max (0, tailSamples - n);
            }
            break;
        }

        case FxType::flanger:
        {
            const auto period = std::max (0.05, periodSeconds (bpm) * 4.0);
            const auto inc = 1.0 / (period * sampleRate);
            const float baseDelay = static_cast<float> (0.001 * sampleRate);
            const float depth = static_cast<float> (0.004 * sampleRate);
            for (int i = 0; i < numSamples; ++i)
            {
                const auto w = wet.getNextValue();
                const auto mod = 0.5f * (1.0f - static_cast<float> (std::cos (lfoPhase * 2.0 * juce::MathConstants<double>::pi)));
                lfoPhase += inc;
                if (lfoPhase >= 1.0)
                    lfoPhase -= 1.0;
                auto readPos = static_cast<float> (writeIndex) - (baseDelay + depth * mod);
                while (readPos < 0.0f)
                    readPos += static_cast<float> (size);
                const auto i0 = static_cast<int> (readPos);
                const auto frac = readPos - static_cast<float> (i0);
                const auto i1 = (i0 + 1) % size;
                const auto yl = delayL[static_cast<std::size_t> (i0)] + frac * (delayL[static_cast<std::size_t> (i1)] - delayL[static_cast<std::size_t> (i0)]);
                const auto yr = delayR[static_cast<std::size_t> (i0)] + frac * (delayR[static_cast<std::size_t> (i1)] - delayR[static_cast<std::size_t> (i0)]);
                delayL[static_cast<std::size_t> (writeIndex)] = left[i] + 0.5f * yl;
                delayR[static_cast<std::size_t> (writeIndex)] = right[i] + 0.5f * yr;
                writeIndex = (writeIndex + 1) % size;
                left[i] = left[i] * (1.0f - 0.5f * w) + 0.5f * w * yl * 1.4f;
                right[i] = right[i] * (1.0f - 0.5f * w) + 0.5f * w * yr * 1.4f;
            }
            break;
        }

        case FxType::gate:
        {
            const auto beatSeconds = bpm > 1.0 ? 60.0 / bpm : 0.5;
            const auto period = std::max (0.02, beatsParam * beatSeconds);
            const auto inc = 1.0 / (period * sampleRate);
            // Align the gate to the beat grid at the block start.
            auto phase = std::fmod (beatPhase * beatSeconds / period, 1.0);
            if (phase < 0.0)
                phase += 1.0;
            for (int i = 0; i < numSamples; ++i)
            {
                const auto w = wet.getNextValue();
                gateGain.setTargetValue (phase < 0.5 ? 1.0f : 1.0f - w);
                const auto g = gateGain.getNextValue();
                left[i] *= g;
                right[i] *= g;
                phase += inc;
                if (phase >= 1.0)
                    phase -= 1.0;
            }
            break;
        }

        case FxType::none:
            break;
    }
}

} // namespace aidj::audio
