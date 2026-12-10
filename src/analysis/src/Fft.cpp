#include "aidj/analysis/Fft.h"

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace aidj::analysis
{

Fft::Fft (int size) : n (size)
{
    if (size < 2 || (size & (size - 1)) != 0)
        throw std::invalid_argument ("FFT size must be a power of two");
    int bits = 0;
    while ((1 << bits) < n)
        ++bits;
    bitReverse.resize (static_cast<std::size_t> (n));
    for (int i = 0; i < n; ++i)
    {
        int r = 0;
        for (int b = 0; b < bits; ++b)
            if ((i >> b) & 1)
                r |= 1 << (bits - 1 - b);
        bitReverse[static_cast<std::size_t> (i)] = r;
    }
    twiddles.resize (static_cast<std::size_t> (n / 2));
    for (int i = 0; i < n / 2; ++i)
    {
        const auto angle = -2.0 * std::numbers::pi * i / n;
        twiddles[static_cast<std::size_t> (i)] = { static_cast<float> (std::cos (angle)), static_cast<float> (std::sin (angle)) };
    }
    scratch.resize (static_cast<std::size_t> (n));
}

void Fft::forward (std::vector<std::complex<float>>& data) const
{
    const auto un = static_cast<std::size_t> (n);
    for (std::size_t i = 0; i < un; ++i)
    {
        const auto j = static_cast<std::size_t> (bitReverse[i]);
        if (j > i)
            std::swap (data[i], data[j]);
    }
    for (std::size_t len = 2; len <= un; len <<= 1)
    {
        const auto step = un / len;
        for (std::size_t start = 0; start < un; start += len)
        {
            for (std::size_t k = 0; k < len / 2; ++k)
            {
                const auto w = twiddles[k * step];
                const auto a = data[start + k];
                const auto b = data[start + k + len / 2] * w;
                data[start + k] = a + b;
                data[start + k + len / 2] = a - b;
            }
        }
    }
}

void Fft::magnitudes (const float* frame, std::vector<float>& out)
{
    const auto un = static_cast<std::size_t> (n);
    for (std::size_t i = 0; i < un; ++i)
        scratch[i] = { frame[i], 0.0f };
    forward (scratch);
    out.resize (un / 2 + 1);
    for (std::size_t i = 0; i <= un / 2; ++i)
        out[i] = std::abs (scratch[i]);
}

} // namespace aidj::analysis
