#include "dsp/Convolver.h"

#include <algorithm>
#include <cmath>

namespace mm::dsp
{
void StereoConvolver::prepare (double sampleRate, int maxBlock, int kernelLength, int numKernels)
{
    fs = sampleRate;
    numK = std::clamp (numKernels, 1, maxKernels);
    L = std::max (1, kernelLength);
    B = 64;
    while (B < maxBlock && B < 1024)
        B *= 2;
    N = 2 * B;
    bins = B + 1;
    spec = 2 * bins;
    K = (L + B - 1) / B;
    int order = 0;
    while ((1 << order) < N)
        ++order;
    fft = std::make_unique<FastFFT> (order);
    workerFft = std::make_unique<FastFFT> (order);
    workerTime.assign ((size_t) N, 0.0f);
    for (auto& s : slots)
        s.assign ((size_t) numK * (size_t) K * (size_t) spec, 0.0f);
    for (int ch = 0; ch < 2; ++ch)
    {
        inBuf[(size_t) ch].assign ((size_t) N, 0.0f);
        fdl[(size_t) ch].assign ((size_t) K * (size_t) spec, 0.0f);
        for (auto& t : tails[(size_t) ch])
            t.assign ((size_t) numK * (size_t) spec, 0.0f);
    }
    accum.assign ((size_t) spec, 0.0f);
    timeOut.assign ((size_t) N, 0.0f);
    fadeLength = std::max (1, (int) std::lround (0.05 * fs));

    // the kernels of the last setKernels() when their length still fits, unit impulses otherwise
    // (juce::dsp::Convolution kept its impulse response over prepare() too)
    std::vector<float> kernels ((size_t) numK * (size_t) L, 0.0f);
    if (storedLength == L && storedKernels.size() >= kernels.size())
        std::copy (storedKernels.begin(), storedKernels.begin() + (long) kernels.size(), kernels.begin());
    else
        for (int k = 0; k < numK; ++k)
            kernels[(size_t) k * (size_t) L] = 1.0f;
    const float* ptrs[maxKernels] {};
    for (int k = 0; k < numK; ++k)
        ptrs[k] = kernels.data() + (size_t) k * (size_t) L;
    partition (ptrs, 0, *workerFft, workerTime);
    active = 0;
    fadeFrom = -1;
    fadeLeft = 0;
    pending.store (-1);
    inUse.store (1);
    reset();
}

void StereoConvolver::reset() noexcept
{
    for (int ch = 0; ch < 2; ++ch)
    {
        std::fill (inBuf[(size_t) ch].begin(), inBuf[(size_t) ch].end(), 0.0f);
        std::fill (fdl[(size_t) ch].begin(), fdl[(size_t) ch].end(), 0.0f);
        for (auto& t : tails[(size_t) ch])
            std::fill (t.begin(), t.end(), 0.0f);
    }
    pos = 0;
    fdlPos = 0;
    if (fadeFrom >= 0)
    {
        fadeFrom = -1;
        fadeLeft = 0;
        inUse.store (1 << active);
    }
}

void StereoConvolver::partition (const float* const* kernels, int slot, FastFFT& f, std::vector<float>& time)
{
    for (int k = 0; k < numK; ++k)
        for (int p = 0; p < K; ++p)
        {
            std::fill (time.begin(), time.end(), 0.0f);
            const int from = p * B, to = std::min (L, from + B);
            std::copy (kernels[k] + from, kernels[k] + to, time.begin());
            float* dst = slots[(size_t) slot].data() + ((size_t) k * (size_t) K + (size_t) p) * (size_t) spec;
            f.forwardRealSplit (time.data(), dst, dst + bins);
        }
}

bool StereoConvolver::setKernels (const float* const* kernels)
{
    // read the pending slot first, then the slots in use (the audio thread marks a slot in use
    // before it clears `pending`)
    if (workerFft == nullptr || slots[0].empty())
        return false; // not prepared yet: the kernels come after prepare()
    const int p = pending.load();
    const int mask = inUse.load();
    int s = -1;
    for (int i = 0; i < 3 && s < 0; ++i)
        if ((mask & (1 << i)) == 0 && i != p)
            s = i;
    if (s < 0)
        return false;
    partition (kernels, s, *workerFft, workerTime);
    storedKernels.resize ((size_t) numK * (size_t) L);
    for (int k = 0; k < numK; ++k)
        std::copy (kernels[k], kernels[k] + L, storedKernels.begin() + (long) ((size_t) k * (size_t) L));
    storedLength = L;
    pending.store (s);
    return true;
}

void StereoConvolver::computeTails (int slot, int set) noexcept
{
    for (int ch = 0; ch < 2; ++ch)
        for (int k = 0; k < numK; ++k)
        {
            float* t = tails[(size_t) ch][(size_t) set].data() + (size_t) k * (size_t) spec;
            std::fill (t, t + spec, 0.0f);
            for (int p = 1; p < K; ++p)
            {
                const float* X = fdl[(size_t) ch].data() + (size_t) ((fdlPos - p + K) % K) * (size_t) spec;
                const float* H = slots[(size_t) slot].data() + ((size_t) k * (size_t) K + (size_t) p) * (size_t) spec;
                complexMultiplyAdd (X, X + bins, H, H + bins, t, t + bins, bins);
            }
        }
}

void StereoConvolver::process (const float* const* in, float* const (*out)[maxKernels], int n) noexcept
{
    // new kernels: mark the slot in use, then take it; the old kernels fade out
    if (fadeFrom < 0)
    {
        int p = pending.load();
        if (p >= 0)
        {
            inUse.store ((1 << active) | (1 << p));
            if (pending.compare_exchange_strong (p, -1))
            {
                for (int ch = 0; ch < 2; ++ch)
                    std::copy (tails[(size_t) ch][0].begin(), tails[(size_t) ch][0].end(), tails[(size_t) ch][1].begin());
                fadeFrom = active;
                active = p;
                fadeLeft = fadeLength;
                computeTails (active, 0);
            }
            else
                inUse.store (1 << active); // replaced meanwhile: the newer kernels come next block
        }
    }

    int done = 0;
    while (done < n)
    {
        const int count = std::min (n - done, B - pos);
        const bool fading = fadeFrom >= 0;
        for (int ch = 0; ch < 2; ++ch)
        {
            float* buf = inBuf[(size_t) ch].data();
            std::copy (in[ch] + done, in[ch] + done + count, buf + B + pos);
            // the spectrum of the current (partly filled) partition; complete, it stays in the ring
            float* X = fdl[(size_t) ch].data() + (size_t) fdlPos * (size_t) spec;
            fft->forwardRealSplit (buf, X, X + bins);
            for (int k = 0; k < numK; ++k)
            {
                float* y = out[ch][k] + done;
                for (int pass = fading ? 1 : 0; pass >= 0; --pass)
                {
                    const int slot = pass == 0 ? active : fadeFrom;
                    const float* tail = tails[(size_t) ch][(size_t) pass].data() + (size_t) k * (size_t) spec;
                    std::copy (tail, tail + spec, accum.begin());
                    const float* H = slots[(size_t) slot].data() + (size_t) k * (size_t) K * (size_t) spec;
                    complexMultiplyAdd (X, X + bins, H, H + bins, accum.data(), accum.data() + bins, bins);
                    fft->inverseRealSplit (accum.data(), accum.data() + bins, timeOut.data());
                    const float* src = timeOut.data() + B + pos;
                    if (pass == 1)
                        std::copy (src, src + count, y);
                    else if (! fading)
                        std::copy (src, src + count, y);
                    else
                    {
                        // linear crossfade from the old kernels (in y) to the new ones
                        const int start = fadeLength - fadeLeft;
                        for (int i = 0; i < count; ++i)
                        {
                            const float t = std::min (1.0f, (float) (start + i + 1) / (float) fadeLength);
                            y[i] += (src[i] - y[i]) * t;
                        }
                    }
                }
            }
        }
        if (fading)
        {
            fadeLeft -= count;
            if (fadeLeft <= 0)
            {
                fadeFrom = -1;
                fadeLeft = 0;
                inUse.store (1 << active);
            }
        }
        pos += count;
        done += count;
        if (pos == B)
        {
            pos = 0;
            fdlPos = (fdlPos + 1) % K;
            for (int ch = 0; ch < 2; ++ch)
            {
                float* buf = inBuf[(size_t) ch].data();
                std::copy (buf + B, buf + N, buf);
                std::fill (buf + B, buf + N, 0.0f);
            }
            computeTails (active, 0);
            if (fadeFrom >= 0)
                computeTails (fadeFrom, 1);
        }
    }
}
} // namespace mm::dsp
