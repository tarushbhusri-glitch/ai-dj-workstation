#pragma once
// Small radix-2 FFT for analysis (not real-time). Power-of-two sizes only.

#include <complex>
#include <vector>

namespace aidj::analysis
{

class Fft
{
public:
    explicit Fft (int size);
    [[nodiscard]] int size() const noexcept { return n; }

    /** In-place forward complex FFT. */
    void forward (std::vector<std::complex<float>>& data) const;

    /** Magnitude spectrum (size/2 + 1 bins) of a real frame (length == size). */
    void magnitudes (const float* frame, std::vector<float>& out);

private:
    int n;
    std::vector<int> bitReverse;
    std::vector<std::complex<float>> twiddles;
    std::vector<std::complex<float>> scratch;
};

} // namespace aidj::analysis
