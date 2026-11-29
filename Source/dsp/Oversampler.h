#pragma once

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <cstring>
#include <memory>
#include <vector>

#if defined(_M_X64) || defined(__SSE2__)
    #include <emmintrin.h>
    #define MM_OVERSAMPLER_SSE 1
#else
    #define MM_OVERSAMPLER_SSE 0
#endif

namespace mm::dsp
{
/** D-049: the same stereo oversampler as juce::dsp::Oversampling<float> with half-band equiripple
    FIR stages at maximum quality and integer latency, with the same coefficients and the same
    arithmetic in the same order, so the output is bit-exact. JUCE shifts the whole filter state by
    two samples for every sample; here the state is a linear history that moves once per block, and
    four output samples are computed side by side in SIMD lanes (each lane adds its taps in the JUCE
    order: (a + b) * c, then the sum, no fused multiply-add). */
class FastOversampling
{
public:
    FastOversampling (int numChannels, int factorLog2) : channels (numChannels)
    {
        for (int n = 0; n < factorLog2; ++n)
        {
            // juce::dsp::Oversampling, filterHalfBandFIREquiripple, isMaximumQuality = true
            const float twUp = 0.10f * (n == 0 ? 0.5f : 1.0f);
            const float twDown = 0.12f * (n == 0 ? 0.5f : 1.0f);
            const float dbUp = -90.0f + 10.0f * (float) n;
            const float dbDown = -75.0f + 10.0f * (float) n;
            auto st = std::make_unique<Stage>();
            const auto up = juce::dsp::FilterDesign<float>::designFIRLowpassHalfBandEquirippleMethod (twUp, dbUp);
            const auto down = juce::dsp::FilterDesign<float>::designFIRLowpassHalfBandEquirippleMethod (twDown, dbDown);
            st->firUp.assign (up->getRawCoefficients(), up->getRawCoefficients() + up->getFilterOrder() + 1);
            st->firDown.assign (down->getRawCoefficients(), down->getRawCoefficients() + down->getFilterOrder() + 1);
            st->latency = static_cast<float> (up->getFilterOrder() + down->getFilterOrder()) * 0.5f;
            stages.push_back (std::move (st));
        }
        factorOversampling = 1 << factorLog2;
    }

    void initProcessing (size_t maxSamplesBefore)
    {
        size_t n = maxSamplesBefore;
        for (auto& st : stages)
        {
            st->buffer.setSize (channels, (int) (n * 2), false, false, true);
            st->maxIn = (int) n;
            const int mu = ((int) st->firUp.size() + 1) / 2, md = ((int) st->firDown.size() + 1) / 2;
            st->histUp.assign ((size_t) channels, std::vector<float> ((size_t) (mu - 1 + (int) n + 4), 0.0f));
            st->histDown.assign ((size_t) channels, std::vector<float> ((size_t) (md - 1 + (int) n + 4), 0.0f));
            const int ndiv4 = ((int) st->firDown.size() / 2) / 2;
            st->buf2.assign ((size_t) channels, std::vector<float> ((size_t) (ndiv4 + 1), 0.0f));
            st->pos.assign ((size_t) channels, 0);
            n *= 2;
        }
        // the fractional delay of juce::dsp::Oversampling::updateDelayLine
        float latency = 0.0f;
        size_t order = 1;
        for (auto& st : stages)
        {
            order *= 2;
            latency += st->latency / static_cast<float> (order);
        }
        uncompensated = latency;
        fractionalDelay = 1.0f - (latency - std::floor (latency));
        if (juce::approximatelyEqual (fractionalDelay, 1.0f))
            fractionalDelay = 0.0f;
        else if (fractionalDelay < 0.618f)
            fractionalDelay += 1.0f;
        delay.prepare ({ 0.0, (juce::uint32) maxSamplesBefore, (juce::uint32) channels });
        delay.setDelay (fractionalDelay);
        reset();
    }

    void reset() noexcept
    {
        for (auto& st : stages)
        {
            st->buffer.clear();
            for (auto& h : st->histUp)
                std::fill (h.begin(), h.end(), 0.0f);
            for (auto& h : st->histDown)
                std::fill (h.begin(), h.end(), 0.0f);
            for (auto& b : st->buf2)
                std::fill (b.begin(), b.end(), 0.0f);
            std::fill (st->pos.begin(), st->pos.end(), 0);
        }
        delay.reset();
    }

    float getLatencyInSamples() const noexcept { return uncompensated + fractionalDelay; }

    /** The buffer at the top rate, to be filled before processSamplesDown() without an up pass. */
    juce::dsp::AudioBlock<float> topBuffer (size_t numSamplesBefore) noexcept
    {
        return juce::dsp::AudioBlock<float> (stages.back()->buffer).getSubBlock (0, numSamplesBefore * (size_t) factorOversampling);
    }
    size_t getOversamplingFactor() const noexcept { return (size_t) factorOversampling; }

    juce::dsp::AudioBlock<float> processSamplesUp (const juce::dsp::AudioBlock<float>& input) noexcept
    {
        size_t n = input.getNumSamples();
        const float* const* src = nullptr;
        std::array<const float*, 8> inPtrs {};
        for (int c = 0; c < channels; ++c)
            inPtrs[(size_t) c] = input.getChannelPointer ((size_t) c);
        src = inPtrs.data();
        for (auto& st : stages)
        {
            for (int c = 0; c < channels; ++c)
                upChannel (*st, c, src[c], st->buffer.getWritePointer (c), (int) n);
            for (int c = 0; c < channels; ++c)
                inPtrs[(size_t) c] = st->buffer.getReadPointer (c);
            src = inPtrs.data();
            n *= 2;
        }
        return juce::dsp::AudioBlock<float> (stages.back()->buffer).getSubBlock (0, n);
    }

    void processSamplesDown (juce::dsp::AudioBlock<float>& output) noexcept
    {
        const size_t outN = output.getNumSamples();
        for (int si = (int) stages.size() - 1; si >= 0; --si)
        {
            auto& st = *stages[(size_t) si];
            const size_t lowN = outN << si; // samples at the rate below this stage
            for (int c = 0; c < channels; ++c)
            {
                float* dest = si > 0 ? stages[(size_t) si - 1]->buffer.getWritePointer (c) : output.getChannelPointer ((size_t) c);
                downChannel (st, c, st.buffer.getReadPointer (c), dest, (int) lowN);
            }
        }
        if (fractionalDelay > 0.0f)
        {
            auto context = juce::dsp::ProcessContextReplacing<float> (output);
            delay.process (context);
        }
    }

private:
    struct Stage
    {
        std::vector<float> firUp, firDown;
        float latency = 0.0f;
        int maxIn = 0;
        juce::AudioBuffer<float> buffer;
        std::vector<std::vector<float>> histUp, histDown, buf2;
        std::vector<int> pos;
    };

    /** JUCE Oversampling2TimesEquirippleFIR::processSamplesUp for one channel. The even slots of the
        JUCE state are hist[i + slot / 2]; the odd slots are always zero. */
    static void upChannel (Stage& st, int c, const float* x, float* y, int n) noexcept
    {
        const float* fir = st.firUp.data();
        const int N = (int) st.firUp.size(), ndiv2 = N / 2, m = (N + 1) / 2;
        auto& hv = st.histUp[(size_t) c];
        float* h = hv.data();
        for (int i = 0; i < n; ++i)
            h[m - 1 + i] = 2 * x[i];
        const bool centreEven = ((ndiv2 + 1) & 1) == 0 && (N & 1) == 1;
        const float centreFir = fir[ndiv2];
        int i = 0;
#if MM_OVERSAMPLER_SSE
        if ((N & 1) == 1)
            for (; i + 4 <= n; i += 4)
            {
                __m128 acc = _mm_setzero_ps();
                for (int k = 0; k < ndiv2; k += 2)
                    acc = _mm_add_ps (acc, _mm_mul_ps (_mm_add_ps (_mm_loadu_ps (h + i + k / 2), _mm_loadu_ps (h + i + (N - k - 1) / 2)), _mm_set1_ps (fir[k])));
                alignas (16) float lanes[4];
                _mm_store_ps (lanes, acc);
                for (int j = 0; j < 4; ++j)
                {
                    y[(i + j) << 1] = lanes[j];
                    y[((i + j) << 1) + 1] = (centreEven ? h[i + j + (ndiv2 + 1) / 2] : 0.0f) * centreFir;
                }
            }
#endif
        for (; i < n; ++i)
        {
            float out = 0.0f;
            if ((N & 1) == 1)
            {
                for (int k = 0; k < ndiv2; k += 2)
                    out += (h[i + k / 2] + h[i + (N - k - 1) / 2]) * fir[k];
            }
            y[i << 1] = out;
            y[(i << 1) + 1] = (centreEven ? h[i + (ndiv2 + 1) / 2] : 0.0f) * centreFir;
        }
        std::memmove (h, h + n, sizeof (float) * (size_t) (m - 1));
    }

    /** JUCE Oversampling2TimesEquirippleFIR::processSamplesDown for one channel (u holds 2 n samples). */
    static void downChannel (Stage& st, int c, const float* u, float* y, int n) noexcept
    {
        const float* fir = st.firDown.data();
        const int N = (int) st.firDown.size(), ndiv2 = N / 2, ndiv4 = ndiv2 / 2, m = (N + 1) / 2;
        auto& hv = st.histDown[(size_t) c];
        float* h = hv.data();
        for (int i = 0; i < n; ++i)
            h[m - 1 + i] = u[i << 1];
        float* b2 = st.buf2[(size_t) c].data();
        int pos = st.pos[(size_t) c];
        const float centreFir = fir[ndiv2];
        int i = 0;
#if MM_OVERSAMPLER_SSE
        if ((N & 1) == 1)
            for (; i + 4 <= n; i += 4)
            {
                __m128 acc = _mm_setzero_ps();
                for (int k = 0; k < ndiv2; k += 2)
                    acc = _mm_add_ps (acc, _mm_mul_ps (_mm_add_ps (_mm_loadu_ps (h + i + k / 2), _mm_loadu_ps (h + i + (N - k - 1) / 2)), _mm_set1_ps (fir[k])));
                alignas (16) float lanes[4];
                _mm_store_ps (lanes, acc);
                for (int j = 0; j < 4; ++j)
                {
                    float out = lanes[j];
                    out += b2[pos] * centreFir;
                    b2[pos] = u[((i + j) << 1) + 1];
                    y[i + j] = out;
                    pos = (pos == 0 ? ndiv4 : pos - 1);
                }
            }
#endif
        for (; i < n; ++i)
        {
            float out = 0.0f;
            if ((N & 1) == 1)
            {
                for (int k = 0; k < ndiv2; k += 2)
                    out += (h[i + k / 2] + h[i + (N - k - 1) / 2]) * fir[k];
            }
            out += b2[pos] * centreFir;
            b2[pos] = u[(i << 1) + 1];
            y[i] = out;
            pos = (pos == 0 ? ndiv4 : pos - 1);
        }
        st.pos[(size_t) c] = pos;
        std::memmove (h, h + n, sizeof (float) * (size_t) (m - 1));
    }

    int channels = 2, factorOversampling = 1;
    std::vector<std::unique_ptr<Stage>> stages;
    float uncompensated = 0.0f, fractionalDelay = 0.0f;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Thiran> delay { 8 };
};

/** Two prepared oversamplers (low and high factor) with integer latency. Switching factor is
    allocation free; the shorter one is padded so the reported latency never changes. */
class DualOversampler
{
public:
    /** factorsLog2: e.g. 1 and 2 for 2x / 4x. */
    void prepare (int lowLog2, int highLog2, int maxBlock)
    {
        for (int i = 0; i < 2; ++i)
        {
            const int f = i == 0 ? lowLog2 : highLog2;
            os[(size_t) i] = std::make_unique<FastOversampling> (2, f);
            os[(size_t) i]->initProcessing ((size_t) maxBlock);
            lat[(size_t) i] = juce::roundToInt (os[(size_t) i]->getLatencyInSamples());
        }
        maxLatency = std::max (lat[0], lat[1]);
        pad.setSize (2, maxLatency + maxBlock + 1);
        reset();
    }

    void reset()
    {
        for (auto& o : os)
            if (o)
                o->reset();
        pad.clear();
        padPos = 0;
    }

    void setUseHigh (bool high) noexcept { current = high ? 1 : 0; }
    int factor() const noexcept { return (int) os[(size_t) current]->getOversamplingFactor(); }
    int latency() const noexcept { return maxLatency; }

    juce::dsp::AudioBlock<float> up (juce::dsp::AudioBlock<float>& block) noexcept
    {
        return os[(size_t) current]->processSamplesUp (block);
    }

    /** The top-rate buffer of the current factor, to fill before down() without up(). */
    juce::dsp::AudioBlock<float> topBuffer (size_t numSamplesBefore) noexcept { return os[(size_t) current]->topBuffer (numSamplesBefore); }

    void down (juce::dsp::AudioBlock<float>& block) noexcept
    {
        os[(size_t) current]->processSamplesDown (block);
        const int extra = maxLatency - lat[(size_t) current];
        if (extra > 0)
            delayBy (block, extra);
    }

private:
    void delayBy (juce::dsp::AudioBlock<float>& block, int extra) noexcept
    {
        const int cap = pad.getNumSamples();
        const int n = (int) block.getNumSamples();
        for (int i = 0; i < n; ++i)
        {
            int r = padPos - extra;
            if (r < 0)
                r += cap;
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* line = pad.getWritePointer (ch);
                auto* d = block.getChannelPointer ((size_t) ch);
                line[padPos] = d[i];
                d[i] = line[r];
            }
            if (++padPos == cap)
                padPos = 0;
        }
    }

    std::array<std::unique_ptr<FastOversampling>, 2> os;
    std::array<int, 2> lat {};
    int maxLatency = 0, current = 0, padPos = 0;
    juce::AudioBuffer<float> pad;
};
} // namespace mm::dsp
