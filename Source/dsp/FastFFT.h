#pragma once

#include <complex>
#include <vector>

namespace mm::dsp
{
/** Power-of-two FFT for the audio and analysis paths (D-061).

    juce::dsp::FFT without an external library runs its fallback engine: a recursive complex FFT
    behind a spin lock, and a real transform of N points as a complex transform of N points. This
    class runs an iterative radix-2 transform on split real and imaginary arrays (four butterflies
    per SSE instruction) and the real transforms through a complex transform of N/2 points.

    The conventions are those of juce::dsp::FFT: the forward transform is not scaled, the inverse
    is scaled by 1/N. The results agree with juce::dsp::FFT to float rounding.

    All memory is allocated in the constructor. One instance is not thread-safe: it has scratch
    memory, so every thread uses its own instance. */
class FastFFT
{
public:
    explicit FastFFT (int order);

    int getSize() const noexcept { return n; }

    /** Complex transform of N points (as juce::dsp::FFT::perform). in and out may be the same. */
    void perform (const std::complex<float>* in, std::complex<float>* out, bool inverse) const noexcept;

    /** Real forward transform in place: N real samples in d[0..N-1]; out: bins 0..N/2 as (re, im)
        pairs in d[0..N+1] (as juce::dsp::FFT::performRealOnlyForwardTransform (d, true)). */
    void forwardReal (float* d) const noexcept;
    /** Real inverse transform in place: bins 0..N/2 as (re, im) pairs in d[0..N+1]; out: N real
        samples in d[0..N-1], scaled by 1/N. The imaginary parts of bins 0 and N/2 are ignored. */
    void inverseReal (float* d) const noexcept;

    /** Real forward transform into split arrays: re[0..N/2] and im[0..N/2]. */
    void forwardRealSplit (const float* x, float* re, float* im) const noexcept;
    /** Real inverse transform from split arrays (bins 0..N/2) to N samples in x, scaled by 1/N. */
    void inverseRealSplit (const float* re, const float* im, float* x) const noexcept;

private:
    /** In-place complex transform of `size` points; the input is in bit-reversed order. */
    void core (float* re, float* im, int size, bool inverse) const noexcept;

    int n = 0, half = 0;
    std::vector<int> revN, revHalf;         // bit-reversal permutations of N and N/2 points
    std::vector<float> twRe, twIm;          // stage twiddles: stage h (1, 2, 4 ...) at [h - 1 + j], exp(-i pi j / h)
    std::vector<float> rtRe, rtIm;          // real-transform twiddles exp(-2 pi i k / N), k = 0..N/2
    mutable std::vector<float> sre, sim;    // scratch, N each
};

/** y += x * h on split complex arrays of n bins (SSE). */
void complexMultiplyAdd (const float* xr, const float* xi, const float* hr, const float* hi, float* yr, float* yi, int n) noexcept;
} // namespace mm::dsp
