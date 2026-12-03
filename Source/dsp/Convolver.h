#pragma once

#include "dsp/FastFFT.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace mm::dsp
{
/** Zero-latency FFT convolution of a stereo signal with up to three kernels (D-061).

    Replaces the six juce::dsp::Convolution instances of the linear-phase Multiband: the three
    crossover kernels share one forward FFT per channel and block, and the transforms use FastFFT.
    Uniformly partitioned (partition B, FFT 2B, overlap-save): every call transforms the input of the
    current partition, so the output has no latency, like juce::dsp::Convolution.

    The kernels start as unit impulses (as juce::dsp::Convolution). A worker thread hands over new
    kernels with setKernels(); the audio thread takes them at the start of a block and crossfades
    from the old kernels over 50 ms. Real-time safe: all memory is allocated in prepare(). */
class StereoConvolver
{
public:
    static constexpr int maxKernels = 3;

    /** Allocates. Not concurrent with process() or setKernels(). Keeps kernels of the same length. */
    void prepare (double sampleRate, int maxBlock, int kernelLength, int numKernels);
    /** Clears the signal history (the kernels stay). */
    void reset() noexcept;
    /** Worker thread: new kernels (kernelLength samples each). Returns false before prepare() and when
        the audio thread has not taken the previous ones yet; try again later. Not concurrent with prepare(). */
    bool setKernels (const float* const* kernels);

    /** out[ch][k] = in[ch] convolved with kernel k, n samples (any n). */
    void process (const float* const* in, float* const (*out)[maxKernels], int n) noexcept;

private:
    void partition (const float* const* kernels, int slot, FastFFT& fft, std::vector<float>& time);
    void computeTails (int slot, int set) noexcept;

    double fs = 48000.0;
    int B = 512, N = 1024, bins = 513, spec = 1026, K = 8, L = 4096, numK = 3;
    std::unique_ptr<FastFFT> fft;       // audio thread
    std::unique_ptr<FastFFT> workerFft; // worker thread
    std::vector<float> workerTime;

    // kernel spectra: three slots of [kernel][partition][re | im]
    std::array<std::vector<float>, 3> slots;
    std::atomic<int> pending { -1 };
    std::atomic<int> inUse { 1 }; // bit mask of the slots the audio thread reads
    int active = 0, fadeFrom = -1, fadeLeft = 0, fadeLength = 2400;

    // per channel: input of the last two partitions, the ring of input spectra, the tails
    std::array<std::vector<float>, 2> inBuf, fdl;
    std::array<std::array<std::vector<float>, 2>, 2> tails; // [ch][set: active, fading] [kernel][re | im]
    int pos = 0, fdlPos = 0;
    std::vector<float> accum, timeOut;

    std::vector<float> storedKernels; // the time-domain kernels of the last setKernels(), for prepare()
    int storedLength = 0;
};
} // namespace mm::dsp
