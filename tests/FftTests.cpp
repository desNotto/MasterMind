// FastFFT against juce::dsp::FFT (D-061).
#include "dsp/FastFFT.h"

#include <juce_dsp/juce_dsp.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace
{
double maxAbs (const std::vector<float>& v, size_t count)
{
    double m = 0.0;
    for (size_t i = 0; i < count; ++i)
        m = std::max (m, (double) std::abs (v[i]));
    return m;
}

double maxDiff (const std::vector<float>& a, const std::vector<float>& b, size_t count)
{
    double m = 0.0;
    for (size_t i = 0; i < count; ++i)
        m = std::max (m, (double) std::abs (a[i] - b[i]));
    return m;
}
} // namespace

TEST_CASE ("FastFFT matches juce::dsp::FFT to float rounding (D-061)", "[dsp][fft]")
{
    juce::Random random (7);
    for (int order = 2; order <= 15; ++order)
    {
        const int n = 1 << order;
        juce::dsp::FFT ref (order);
        mm::dsp::FastFFT fast (order);
        CAPTURE (n);

        // complex forward and inverse
        std::vector<std::complex<float>> x ((size_t) n), a ((size_t) n), b ((size_t) n);
        for (auto& v : x)
            v = { random.nextFloat() * 2.0f - 1.0f, random.nextFloat() * 2.0f - 1.0f };
        for (bool inverse : { false, true })
        {
            ref.perform (x.data(), a.data(), inverse);
            fast.perform (x.data(), b.data(), inverse);
            double m = 0.0, d = 0.0;
            for (int i = 0; i < n; ++i)
            {
                m = std::max (m, (double) std::abs (a[(size_t) i]));
                d = std::max (d, (double) std::abs (a[(size_t) i] - b[(size_t) i]));
            }
            REQUIRE (d <= 2.0e-6 * m * order);
        }
        // in place
        auto y = x;
        fast.perform (y.data(), y.data(), false);
        ref.perform (x.data(), a.data(), false);
        for (int i = 0; i < n; ++i)
            REQUIRE (std::abs (y[(size_t) i] - a[(size_t) i]) <= 2.0e-6 * std::sqrt ((double) n) * order + 1.0e-6);

        // real forward, interleaved and split
        std::vector<float> r ((size_t) (2 * n), 0.0f), f ((size_t) (2 * n), 0.0f);
        for (int i = 0; i < n; ++i)
            r[(size_t) i] = f[(size_t) i] = random.nextFloat() * 2.0f - 1.0f;
        const std::vector<float> signal (r.begin(), r.begin() + n);
        ref.performRealOnlyForwardTransform (r.data(), true);
        fast.forwardReal (f.data());
        const double scale = maxAbs (r, (size_t) n + 2);
        REQUIRE (maxDiff (r, f, (size_t) n + 2) <= 2.0e-6 * scale * order);
        std::vector<float> re ((size_t) n / 2 + 1), im ((size_t) n / 2 + 1);
        fast.forwardRealSplit (signal.data(), re.data(), im.data());
        for (int k = 0; k <= n / 2; ++k)
        {
            REQUIRE (std::abs (re[(size_t) k] - f[(size_t) (2 * k)]) <= 1.0e-6 * scale);
            REQUIRE (std::abs (im[(size_t) k] - f[(size_t) (2 * k + 1)]) <= 1.0e-6 * scale);
        }

        // real inverse: back to the signal, and the same as JUCE on an arbitrary spectrum
        fast.inverseReal (f.data());
        REQUIRE (maxDiff (f, std::vector<float> (signal.begin(), signal.end()), (size_t) n) <= 4.0e-6 * order);
        std::vector<float> back ((size_t) n);
        fast.inverseRealSplit (re.data(), im.data(), back.data());
        REQUIRE (maxDiff (back, signal, (size_t) n) <= 4.0e-6 * order);

        std::vector<float> s1 ((size_t) (2 * n), 0.0f);
        for (int k = 0; k < n + 2; ++k)
            s1[(size_t) k] = random.nextFloat() * 2.0f - 1.0f;
        auto s2 = s1;
        ref.performRealOnlyInverseTransform (s1.data());
        fast.inverseReal (s2.data());
        REQUIRE (maxDiff (s1, s2, (size_t) n) <= 4.0e-6 * order);
    }
}

#include "dsp/Convolver.h"

namespace
{
std::vector<double> directConvolution (const std::vector<float>& x, const std::vector<float>& h)
{
    std::vector<double> y (x.size(), 0.0);
    for (size_t i = 0; i < x.size(); ++i)
    {
        double acc = 0.0;
        for (size_t j = 0; j < h.size() && j <= i; ++j)
            acc += (double) h[j] * x[i - j];
        y[i] = acc;
    }
    return y;
}
} // namespace

TEST_CASE ("StereoConvolver: zero latency, any block size, kernels change with a crossfade (D-061)", "[dsp][fft]")
{
    juce::Random random (3);
    const int L = 4096, total = 24000;
    for (int maxBlock : { 64, 512, 2048 })
    {
        CAPTURE (maxBlock);
        mm::dsp::StereoConvolver conv;
        conv.prepare (48000.0, maxBlock, L, 3);
        std::array<std::vector<float>, 3> h;
        for (auto& k : h)
        {
            k.resize ((size_t) L);
            for (auto& v : k)
                v = (random.nextFloat() * 2.0f - 1.0f) * 0.02f;
        }
        std::array<std::vector<float>, 2> x;
        for (auto& c : x)
        {
            c.resize ((size_t) total);
            for (auto& v : c)
                v = random.nextFloat() * 2.0f - 1.0f;
        }

        // the unit impulses first: the output is the input
        std::vector<float> outs[2][3];
        for (auto& c : outs)
            for (auto& o : c)
                o.assign ((size_t) total, 0.0f);
        auto run = [&] (int from, int to)
        {
            for (int s = from; s < to;)
            {
                const int len = std::min (to - s, 1 + random.nextInt (maxBlock));
                const float* in[2] = { x[0].data() + s, x[1].data() + s };
                float* o[2][3] = { { outs[0][0].data() + s, outs[0][1].data() + s, outs[0][2].data() + s },
                                   { outs[1][0].data() + s, outs[1][1].data() + s, outs[1][2].data() + s } };
                conv.process (in, o, len);
                s += len;
            }
        };
        run (0, 4000);
        for (int ch = 0; ch < 2; ++ch)
            for (int k = 0; k < 3; ++k)
                for (int i = 0; i < 4000; ++i)
                    REQUIRE (std::abs (outs[ch][k][(size_t) i] - x[(size_t) ch][(size_t) i]) < 1.0e-5f);

        // new kernels: after the 50 ms crossfade the output is the convolution with them
        const float* ptrs[3] = { h[0].data(), h[1].data(), h[2].data() };
        REQUIRE (conv.setKernels (ptrs));
        run (4000, total);
        const int settled = 4000 + 2400 + maxBlock;
        for (int ch = 0; ch < 2; ++ch)
            for (int k = 0; k < 3; ++k)
            {
                const auto ref = directConvolution (x[(size_t) ch], h[(size_t) k]);
                double peak = 0.0, err = 0.0;
                for (int i = settled; i < total; ++i)
                {
                    peak = std::max (peak, std::abs (ref[(size_t) i]));
                    err = std::max (err, std::abs (ref[(size_t) i] - outs[ch][k][(size_t) i]));
                }
                CAPTURE (ch, k, peak, err);
                REQUIRE (err < 2.0e-6 * peak * 10.0);
            }
    }
}

#include "dsp/Multiband.h"

TEST_CASE ("Linear-phase Multiband with its kernels: the Trim of the Air band acts on its band only (D-061)", "[dsp][fft]")
{
    const double fs = 48000.0;
    for (double freq : { 50.0, 400.0, 3000.0, 10000.0, 16000.0 })
    {
        CAPTURE (freq);
        mm::dsp::Multiband mb;
        mb.settings.linearPhase = true;
        for (auto& b : mb.settings.bands)
        {
            b.thresholdDb = 0.0f;
            b.ratio = 1.0f;
        }
        mb.settings.bands[3].trimDb = -20.0f;
        mm::dsp::Context ctx { fs, 512 };
        mb.prepare (ctx);
        REQUIRE (mb.buildLinearPhase (mb.settings));
        const int total = (int) (1.5 * fs);
        std::vector<float> l ((size_t) total), r ((size_t) total);
        for (int i = 0; i < total; ++i)
            l[(size_t) i] = r[(size_t) i] = 0.25f * (float) std::sin (2.0 * 3.141592653589793 * freq * i / fs);
        for (int s = 0; s < total; s += 512)
            mb.process (l.data() + s, r.data() + s, std::min (512, total - s));
        double sum = 0.0;
        const int from = (int) fs;
        for (int i = from; i < total; ++i)
            sum += (double) l[(size_t) i] * l[(size_t) i];
        const double db = 10.0 * std::log10 (sum / (total - from) / (0.25 * 0.25 / 2.0));
        // the bands below the Air band sum to the low-pass of the top crossover (zero phase), the Air
        // band is the rest: out = lp3 + 0.1 (1 - lp3)
        mm::dsp::LinkwitzRiley lr;
        lr.setup (4, fs, mb.settings.crossovers[2]);
        const double lp3 = std::abs (lr.lowResponse (fs, freq));
        const double expected = 20.0 * std::log10 (lp3 + 0.1 * (1.0 - lp3));
        CAPTURE (db, expected);
        REQUIRE (std::abs (db - expected) < 0.1);
    }
}

#include "dsp/TruePeak.h"

TEST_CASE ("The AVX path of the 8x true-peak detector agrees with the SSE path to float rounding (D-061)", "[dsp][truepeak]")
{
    mm::dsp::TruePeakDetector8 a, b;
    b.disableAvx();
    juce::Random random (5);
    for (int i = 0; i < 200000; ++i)
    {
        const float x = (random.nextFloat() * 2.0f - 1.0f) * (i % 1000 < 500 ? 1.0f : 0.01f);
        const float pa = a.process (x), pb = b.process (x);
        REQUIRE (std::abs (pa - pb) <= 2.0e-6f); // float rounding of 96 products of samples up to 1
    }
    INFO ("AVX on this CPU: " << (mm::dsp::cpuHasAvx() ? "yes" : "no"));
    SUCCEED();
}
