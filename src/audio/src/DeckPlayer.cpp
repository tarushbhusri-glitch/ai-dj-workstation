#include "aidj/audio/DeckPlayer.h"

#if defined(_MSC_VER)
 #pragma warning(push, 0)
#elif defined(__GNUC__)
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wshadow"
 #pragma GCC diagnostic ignored "-Wsign-compare"
 #pragma GCC diagnostic ignored "-Wpedantic"
 #pragma GCC diagnostic ignored "-Wunused-parameter"
 #pragma GCC diagnostic ignored "-Wfloat-conversion"
#endif
#include <signalsmith-stretch/signalsmith-stretch.h>
#if defined(_MSC_VER)
 #pragma warning(pop)
#elif defined(__GNUC__)
 #pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <cmath>

namespace aidj::audio
{

struct DeckPlayer::Impl
{
    signalsmith::stretch::SignalsmithStretch<float> stretch { 0x5eed };
    std::vector<float> inLeft, inRight;
};

namespace
{
struct ChannelPtrs
{
    float* ch[2];
    float* operator[] (int c) const noexcept { return ch[c]; }
};
} // namespace

DeckPlayer::DeckPlayer() : impl (std::make_unique<Impl>()) {}
DeckPlayer::~DeckPlayer() = default;

void DeckPlayer::prepare (double deviceSampleRate, int maxBlockSize)
{
    deviceRate = deviceSampleRate > 0.0 ? deviceSampleRate : 44100.0;
    maxBlock = std::max (1, maxBlockSize);
    impl->stretch.presetCheaper (2, static_cast<float> (deviceRate));
    impl->stretch.setTransposeSemitones (static_cast<float> (keyShiftSemitones));

    const auto seekLen = impl->stretch.outputSeekLength (static_cast<float> (kMaxSupportedRate));
    const auto size = static_cast<std::size_t> (std::max<double> (maxBlock * kMaxSupportedRate + 8.0, seekLen + 8.0));
    impl->inLeft.assign (size, 0.0f);
    impl->inRight.assign (size, 0.0f);

    if (stretchActive)
    {
        const auto heard = positionSeconds() * (current != nullptr ? current->sampleRate : 0.0);
        stretchActive = false;
        pos = heard;
    }
}

void DeckPlayer::setTrack (const DecodedTrack* track) noexcept
{
    current = track;
    pos = 0.0;
    inputCarry = 0.0;
    loopActive = false;
    stretchActive = false;
}

void DeckPlayer::setKeyShift (double semitones) noexcept
{
    keyShiftSemitones = semitones;
    impl->stretch.setTransposeSemitones (static_cast<float> (semitones));
}

double DeckPlayer::lengthSeconds() const noexcept
{
    return current != nullptr ? current->lengthSeconds() : 0.0;
}

double DeckPlayer::loopStartSeconds() const noexcept
{
    return current != nullptr ? loopStart / current->sampleRate : 0.0;
}

double DeckPlayer::loopEndSeconds() const noexcept
{
    return current != nullptr ? loopEnd / current->sampleRate : 0.0;
}

double DeckPlayer::wrap (double p) const noexcept
{
    if (loopActive && p >= loopEnd)
    {
        const auto len = loopEnd - loopStart;
        p = loopStart + std::fmod (p - loopStart, len);
    }
    return p;
}

double DeckPlayer::readFrames (double from, double step, float* left, float* right, int n) const noexcept
{
    const auto& t = *current;
    const auto* L = t.left.data();
    const auto* R = t.right.data();
    const auto size = static_cast<std::ptrdiff_t> (t.numFrames);
    auto p = from;

    const auto sampleAt = [size] (const float* data, std::ptrdiff_t i) noexcept
    {
        return (i >= 0 && i < size) ? data[i] : 0.0f;
    };

    for (int k = 0; k < n; ++k)
    {
        p = wrap (p);
        const auto base = static_cast<std::ptrdiff_t> (std::floor (p));
        const auto f = static_cast<float> (p - static_cast<double> (base));

        if (base >= 1 && base + 2 < size)
        {
            // 4-point, 3rd-order Hermite
            for (int c = 0; c < 2; ++c)
            {
                const auto* d = c == 0 ? L : R;
                const float xm1 = d[base - 1], x0 = d[base], x1 = d[base + 1], x2 = d[base + 2];
                const float c1 = 0.5f * (x1 - xm1);
                const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
                const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
                (c == 0 ? left : right)[k] = ((c3 * f + c2) * f + c1) * f + x0;
            }
        }
        else
        {
            const auto a = sampleAt (L, base), b = sampleAt (L, base + 1);
            const auto c = sampleAt (R, base), d = sampleAt (R, base + 1);
            left[k] = a + f * (b - a);
            right[k] = c + f * (d - c);
        }
        p += step;
    }
    return wrap (p);
}

double DeckPlayer::stretchLatencyFrames (double rate) const noexcept
{
    // Device-rate input frames between what we have fed the stretcher and what it outputs now.
    return static_cast<double> (impl->stretch.outputSeekLength (static_cast<float> (rate)));
}

void DeckPlayer::enterStretch (double heardFrame) noexcept
{
    const auto rate = std::clamp (effectiveRate(), 0.05, kMaxSupportedRate);
    const auto srcPerDev = current->sampleRate / deviceRate;
    const auto len = std::min<int> (static_cast<int> (stretchLatencyFrames (rate)),
                                    static_cast<int> (impl->inLeft.size()));
    pos = readFrames (heardFrame, srcPerDev, impl->inLeft.data(), impl->inRight.data(), len);
    ChannelPtrs in { { impl->inLeft.data(), impl->inRight.data() } };
    impl->stretch.outputSeek (in, len);
    inputCarry = 0.0;
    stretchActive = true;
}

void DeckPlayer::render (float* left, float* right, int numSamples) noexcept
{
    if (current == nullptr || current->numFrames == 0)
    {
        std::fill_n (left, numSamples, 0.0f);
        std::fill_n (right, numSamples, 0.0f);
        return;
    }

    const auto rate = std::clamp (effectiveRate(), 0.05, kMaxSupportedRate);
    const auto srcPerDev = current->sampleRate / deviceRate;
    const bool wantStretch = maxBlock > 0 && (keyShiftSemitones != 0.0 || (keyLock && std::abs (rate - 1.0) > 5.0e-4));

    if (wantStretch && ! stretchActive)
        enterStretch (pos);
    else if (! wantStretch && stretchActive)
    {
        pos = positionSeconds() * current->sampleRate;
        stretchActive = false;
    }

    if (! stretchActive)
    {
        pos = readFrames (pos, rate * srcPerDev, left, right, numSamples);
        return;
    }

    int done = 0;
    while (done < numSamples)
    {
        const auto n = std::min (numSamples - done, maxBlock);
        const auto wanted = static_cast<double> (n) * rate + inputCarry;
        auto inFrames = static_cast<int> (std::floor (wanted));
        inFrames = std::clamp (inFrames, 0, static_cast<int> (impl->inLeft.size()));
        inputCarry = wanted - static_cast<double> (inFrames);

        pos = readFrames (pos, srcPerDev, impl->inLeft.data(), impl->inRight.data(), inFrames);
        ChannelPtrs in { { impl->inLeft.data(), impl->inRight.data() } };
        ChannelPtrs out { { left + done, right + done } };
        impl->stretch.process (in, inFrames, out, n);
        done += n;
    }
}

void DeckPlayer::seek (double seconds) noexcept
{
    if (current == nullptr)
        return;
    const auto target = std::clamp (seconds * current->sampleRate, 0.0, static_cast<double> (current->numFrames));
    if (stretchActive)
        enterStretch (target);
    else
        pos = target;
}

double DeckPlayer::positionSeconds() const noexcept
{
    if (current == nullptr || current->sampleRate <= 0.0)
        return 0.0;

    auto heard = pos;
    if (stretchActive)
    {
        const auto rate = std::clamp (effectiveRate(), 0.05, kMaxSupportedRate);
        heard -= stretchLatencyFrames (rate) * current->sampleRate / deviceRate;
        if (loopActive && heard < loopStart && pos >= loopStart)
            heard += loopEnd - loopStart;
    }
    heard = std::clamp (heard, 0.0, static_cast<double> (current->numFrames));
    return heard / current->sampleRate;
}

bool DeckPlayer::atEnd() const noexcept
{
    if (current == nullptr)
        return true;
    if (loopActive)
        return false;
    return positionSeconds() * current->sampleRate >= static_cast<double> (current->numFrames) - 0.5;
}

void DeckPlayer::setLoop (double startSeconds, double endSeconds) noexcept
{
    if (current == nullptr)
        return;
    const auto sr = current->sampleRate;
    const auto s = std::clamp (startSeconds * sr, 0.0, static_cast<double> (current->numFrames));
    const auto e = std::clamp (endSeconds * sr, 0.0, static_cast<double> (current->numFrames));
    if (e - s < 16.0)
        return;
    loopStart = s;
    loopEnd = e;
    loopActive = true;
    const auto heard = positionSeconds() * sr;
    if (heard >= loopEnd)
        seek (startSeconds);
}

} // namespace aidj::audio
