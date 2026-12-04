// Processing chain acceptance tests (spec section 10).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestHost.h"
#include "analysis/Loudness.h"
#include "dsp/Filters.h"
#include "dsp/SatStereo.h"

#include <juce_dsp/juce_dsp.h>

#include <cmath>
#include <thread>

using Catch::Approx;
using mmtest::Host;

namespace
{
constexpr double twoPi = 6.283185307179586;

/** Output equals input delayed by `delay` samples, bit for bit. */
bool delayedIdentical (const juce::AudioBuffer<float>& in, const juce::AudioBuffer<float>& out, int delay)
{
    for (int ch = 0; ch < 2; ++ch)
        for (int i = delay; i < in.getNumSamples(); ++i)
            if (std::memcmp (out.getReadPointer (ch) + i, in.getReadPointer (ch) + i - delay, sizeof (float)) != 0)
                return false;
    return true;
}

double sineGainDb (Host& h, double fs, double freq, double amp = 0.1)
{
    const int n = (int) fs; // 1 s
    juce::AudioBuffer<float> b (2, n);
    for (int i = 0; i < n; ++i)
        b.setSample (0, i, (float) (amp * std::sin (twoPi * freq * i / fs))), b.setSample (1, i, b.getSample (0, i));
    mmtest::runChain (h, b, 512);
    double sum = 0.0;
    for (int i = n / 2; i < n; ++i)
        sum += (double) b.getSample (0, i) * b.getSample (0, i);
    const double rms = std::sqrt (sum / (n / 2));
    return 20.0 * std::log10 (rms / (amp / std::sqrt (2.0)));
}

/** Independent 8x true-peak meter for the acceptance test: a much longer interpolator (256 taps per
    phase, Kaiser beta 10) than the limiter's own detector. Checked against ideal FFT interpolation. */
double independentTruePeakDb (const juce::AudioBuffer<float>& b, int* where = nullptr)
{
    double peak = 0.0;
    for (int ch = 0; ch < 2; ++ch)
    {
        mm::dsp::TruePeakDetectorT<8, 256, 100> meter;
        const float* d = b.getReadPointer (ch);
        // no zero padding after the end: an artificial step to silence is not part of the output
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double v = meter.process (d[i]);
            if (v > peak)
            {
                peak = v;
                if (where != nullptr)
                    *where = i - 128;
            }
        }
    }
    return 20.0 * std::log10 (std::max (peak, 1e-12));
}
} // namespace

TEST_CASE ("Default state is a bit-exact delay of the reported latency", "[dsp][transparency]")
{
    juce::Random random (1234);
    for (double fs : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        for (int bs : { 1, 32, 64, 512, 2048, 8192 })
        {
            Host h;
            h.chain.prepare (fs, bs, false);
            const int latency = h.chain.latencySamples();
            juce::AudioBuffer<float> in (2, std::max (4 * bs, latency + 2048));
            mmtest::fillNoise (in, random);
            juce::AudioBuffer<float> out;
            out.makeCopyOf (in);
            mmtest::runChain (h, out, bs);
            INFO ("fs " << fs << " block " << bs << " latency " << latency);
            REQUIRE (delayedIdentical (in, out, latency));
        }
}

TEST_CASE ("Bit-exact with randomly varying block sizes and all modules bypassed", "[dsp][transparency]")
{
    Host h;
    h.set ("in_on", 0.0f);
    h.set ("out_on", 0.0f);
    h.chain.prepare (48000.0, 1024, false);
    const int latency = h.chain.latencySamples();
    juce::Random random (99);
    juce::AudioBuffer<float> in (2, 48000);
    mmtest::fillNoise (in, random);
    juce::AudioBuffer<float> out;
    out.makeCopyOf (in);
    for (int start = 0; start < out.getNumSamples();)
    {
        const int n = std::min (1 + random.nextInt (1024), out.getNumSamples() - start);
        float* chans[2] = { out.getWritePointer (0) + start, out.getWritePointer (1) + start };
        juce::AudioBuffer<float> view (chans, 2, n);
        h.chain.process (view);
        start += n;
    }
    REQUIRE (delayedIdentical (in, out, latency));
}

TEST_CASE ("NaN and Inf input produce silence without a crash", "[dsp][robustness]")
{
    Host h;
    h.set ("lim_on", 1.0f);
    h.set ("bus_on", 1.0f);
    h.chain.prepare (48000.0, 512, false);
    juce::AudioBuffer<float> b (2, 512);
    for (float bad : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity() })
    {
        b.clear();
        b.setSample (1, 100, bad);
        REQUIRE_FALSE (h.chain.process (b));
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                REQUIRE (b.getSample (ch, i) == 0.0f);
    }
    juce::Random r (5);
    mmtest::fillNoise (b, r, 0.5f);
    REQUIRE (h.chain.process (b));
    for (int i = 0; i < 512; ++i)
        REQUIRE (std::isfinite (b.getSample (0, i)));
}

TEST_CASE ("An impulse comes out exactly at the reported latency", "[dsp][latency]")
{
    for (int quality : { 1, 2 })
        for (float lookahead : { 0.5f, 2.0f, 5.0f })
        {
            Host h;
            // modules with latency (clipper and limiter oversampling/look-ahead) plus EQ and bus comp.
            // Multiband, Low-End, Saturation and Stereo split the signal with minimum-phase allpass
            // crossovers, which move the peak of an impulse by design; their latency is covered by the
            // bit-exact bypass test.
            for (auto id : { "eq_on", "bus_on", "clip_on", "lim_on" })
                h.set (id, 1.0f);
            h.set ("quality", (float) quality);
            h.set ("lim_lookahead", lookahead);
            h.set ("lim_ceiling", 0.0f);
            h.set ("clip_thr", 0.0f);
            h.set ("lem_mono_on", 0.0f);
            for (int b = 1; b <= mm::params::mbBands; ++b)
                h.set (mm::params::mb (b, "bypass"), 1.0f);
            h.set ("bus_thr", 0.0f);
            h.chain.prepare (48000.0, 512, false);
            const int latency = h.chain.latencySamples();
            juce::AudioBuffer<float> b (2, 8192);
            b.clear();
            mmtest::runChain (h, b, 512); // let module fades settle
            b.clear();
            b.setSample (0, 0, 0.25f);
            b.setSample (1, 0, 0.25f);
            mmtest::runChain (h, b, 512);
            int peakPos = 0;
            for (int i = 0; i < b.getNumSamples(); ++i)
                if (std::abs (b.getSample (0, i)) > std::abs (b.getSample (0, peakPos)))
                    peakPos = i;
            INFO ("quality " << quality << " lookahead " << lookahead);
            CHECK (peakPos == latency);
        }
}

TEST_CASE ("Linkwitz-Riley crossover bands sum flat within 0.01 dB", "[dsp][crossover]")
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        Host h;
        h.set ("mb_on", 1.0f);
        for (int b = 1; b <= mm::params::mbBands; ++b)
            h.set (mm::params::mb (b, "bypass"), 1.0f); // the bands still split and sum
        h.chain.prepare (fs, 512, false);
        juce::AudioBuffer<float> b (2, 1 << 15);
        b.clear();
        mmtest::runChain (h, b, 512);
        b.clear();
        b.setSample (0, 0, 1.0f);
        b.setSample (1, 0, 1.0f);
        mmtest::runChain (h, b, 512);
        const int order = 15;
        juce::dsp::FFT fft (order);
        std::vector<float> data ((size_t) 2 << order, 0.0f);
        std::copy (b.getReadPointer (0), b.getReadPointer (0) + (1 << order), data.begin());
        fft.performFrequencyOnlyForwardTransform (data.data());
        double worst = 0.0;
        for (int k = 1; k < (1 << order) / 2; ++k)
        {
            const double f = k * fs / (1 << order);
            if (f < 20.0 || f > 20000.0)
                continue;
            worst = std::max (worst, std::abs (20.0 * std::log10 (data[(size_t) k])));
        }
        INFO ("fs " << fs);
        CHECK (worst < 0.01);
    }
}

TEST_CASE ("Mono maker leaves signals above its frequency unchanged", "[dsp][lowend]")
{
    const double fs = 48000.0;
    Host h;
    h.set ("lem_on", 1.0f);
    h.set ("lem_mono_freq", 120.0f);
    h.chain.prepare (fs, 512, false);
    const int n = 48000;
    juce::AudioBuffer<float> b (2, n);
    for (int i = 0; i < n; ++i)
    {
        b.setSample (0, i, (float) (0.5 * std::sin (twoPi * 1000.0 * i / fs)));
        b.setSample (1, i, 0.0f); // fully one-sided signal: pure side component above the crossover
    }
    mmtest::runChain (h, b, 512);
    double l = 0.0, r = 0.0;
    for (int i = n / 2; i < n; ++i)
    {
        l = std::max (l, (double) std::abs (b.getSample (0, i)));
        r = std::max (r, (double) std::abs (b.getSample (1, i)));
    }
    CHECK (20.0 * std::log10 (l / 0.5) == Approx (0.0).margin (0.05));
    CHECK (r < 0.5 * 0.01); // the other channel stays below -40 dB

    // below the frequency the side signal is removed
    for (int i = 0; i < n; ++i)
    {
        b.setSample (0, i, (float) (0.5 * std::sin (twoPi * 40.0 * i / fs)));
        b.setSample (1, i, (float) (-0.5 * std::sin (twoPi * 40.0 * i / fs)));
    }
    mmtest::runChain (h, b, 512);
    double peak = 0.0;
    for (int i = n / 2; i < n; ++i)
        peak = std::max (peak, (double) std::abs (b.getSample (0, i)));
    CHECK (peak < 0.5 * 0.1); // at least 20 dB of side reduction at 40 Hz
}

TEST_CASE ("Limiter true peak stays at or below the ceiling + 0.05 dB with +24 dB drive", "[dsp][limiter]")
{
    const double fs = 48000.0;
    const int n = (int) (fs * 6.0);
    juce::Random random (7);

    // pink noise (Paul Kellet filter), a sine sweep and a synthetic kick
    juce::AudioBuffer<float> pink (2, n), sweep (2, n), kick (2, n);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    for (int i = 0; i < n; ++i)
    {
        const double w = random.nextDouble() * 2.0 - 1.0;
        b0 = 0.99886 * b0 + w * 0.0555179;
        b1 = 0.99332 * b1 + w * 0.0750759;
        b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856;
        b4 = 0.55000 * b4 + w * 0.5329522;
        b5 = -0.7616 * b5 - w * 0.0168980;
        const double pk = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.11;
        b6 = w * 0.115926;
        pink.setSample (0, i, (float) pk);
        pink.setSample (1, i, (float) (pk * 0.9));
        const double t = (double) i / fs;
        const double fsw = 20.0 * std::pow (1000.0, t / 6.0);
        const double ph = twoPi * 20.0 * 6.0 / std::log (1000.0) * (std::pow (1000.0, t / 6.0) - 1.0);
        juce::ignoreUnused (fsw);
        sweep.setSample (0, i, (float) (0.5 * std::sin (ph)));
        sweep.setSample (1, i, (float) (0.5 * std::sin (ph + 0.3)));
        const double tk = std::fmod (t, 0.5);
        const double kk = std::exp (-tk * 30.0) * std::sin (twoPi * (50.0 + 150.0 * std::exp (-tk * 40.0)) * tk) * 0.7
                          + std::exp (-tk * 300.0) * (random.nextDouble() - 0.5) * 0.6;
        kick.setSample (0, i, (float) kk);
        kick.setSample (1, i, (float) kk);
    }

    // Classic and 26 bands, 26 bands with full attack emphasis (the clipper and the safety stage), and
    // Classic and 26 bands with the D-042 stages at their maximum (Clip, Leveler, Soften, 10 ms lookahead)
    for (auto* sig : { &pink, &sweep, &kick })
        for (int variant = 0; variant < 9; ++variant)
        {
            const int mode = variant % 3, bands = (variant < 3 || variant == 7) ? 0 : 3;
            Host h;
            h.set ("lim_on", 1.0f);
            h.set ("lim_drive", 24.0f);
            h.set ("lim_ceiling", -1.0f);
            h.set ("lim_mode", (float) mode);
            h.set ("lim_bands", (float) bands);
            h.set ("lim_transient", variant == 6 ? 100.0f : 0.0f);
            if (variant >= 7)
            {
                h.set ("lim_clip", 6.0f);
                h.set ("lim_leveler", 100.0f);
                h.set ("lim_soften", variant == 8 ? 100.0f : 0.0f);
                h.set ("lim_out_clip", variant == 8 ? 6.0f : 0.0f);
                h.set ("lim_density", variant == 8 ? 100.0f : 0.0f);
                h.set ("lim_lookahead", 10.0f);
            }
            h.chain.prepare (fs, 512, false);
            juce::AudioBuffer<float> b;
            b.makeCopyOf (*sig);
            mmtest::runChain (h, b, 512);
            int where = 0;
            const double tp = independentTruePeakDb (b, &where);
            double sp = 0.0;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < b.getNumSamples(); ++i)
                    sp = std::max (sp, (double) std::abs (b.getSample (ch, i)));
            INFO ("signal " << (sig == &pink ? "pink" : sig == &sweep ? "sweep" : "kick") << " variant " << variant << " mode " << mode
                            << " true peak " << tp << " at " << where << " sample peak " << 20.0 * std::log10 (sp));
            CHECK (tp <= -1.0 + 0.05);
        }
}

namespace
{
/** Amplitude of `freq` in channel 0 over [from, from + len) (Goertzel, Hann window). */
double toneAmp (const juce::AudioBuffer<float>& b, double fs, double freq, int from, int len)
{
    double re = 0.0, im = 0.0, wsum = 0.0;
    for (int i = 0; i < len; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (twoPi * i / (len - 1));
        const double x = b.getSample (0, from + i) * w;
        re += x * std::cos (twoPi * freq * i / fs);
        im -= x * std::sin (twoPi * freq * i / fs);
        wsum += w;
    }
    return 2.0 * std::sqrt (re * re + im * im) / wsum;
}

juce::AudioBuffer<float> limitSine (int mode, double freq, double amp, float driveDb, double fs, int n)
{
    Host h;
    h.set ("lim_on", 1.0f);
    h.set ("lim_drive", driveDb);
    h.set ("lim_ceiling", -1.0f);
    h.set ("lim_mode", (float) mode);
    h.chain.prepare (fs, 512, false);
    juce::AudioBuffer<float> b (2, n);
    for (int i = 0; i < n; ++i)
    {
        const float v = (float) (amp * std::sin (twoPi * freq * i / fs));
        b.setSample (0, i, v);
        b.setSample (1, i, v);
    }
    mmtest::runChain (h, b, 512);
    return b;
}
} // namespace

TEST_CASE ("Limiter keeps low distortion on a bass sine with deep gain reduction", "[dsp][limiter]")
{
    // A 55 Hz sine at -6 dBFS with +12 dB drive needs about 7 dB of gain reduction. A limiter whose
    // gain follows the waveform modulates the bass and produces harmonics ("crackle"); the hold
    // stage keeps the gain steady over the bass period (D-036).
    const double fs = 48000.0;
    const int n = (int) fs * 4;
    for (int mode : { 0, 1, 2 })
    {
        const auto b = limitSine (mode, 55.0, 0.5, 12.0f, fs, n);
        const int from = n / 2, len = n / 2;
        const double fund = toneAmp (b, fs, 55.0, from, len);
        double harm = 0.0;
        for (int k = 2; k <= 12; ++k)
            harm += std::pow (toneAmp (b, fs, 55.0 * k, from, len), 2.0);
        const double thd = std::sqrt (harm) / fund;
        INFO ("mode " << mode << " THD " << 100.0 * thd << " % fundamental " << 20.0 * std::log10 (fund));
        CHECK (thd < 0.003); // below 0.3 %
        CHECK (20.0 * std::log10 (fund) > -1.6); // the sine is limited to the ceiling, not below it
    }
}

TEST_CASE ("Limiter does not modulate a guitar tone with the bass", "[dsp][limiter]")
{
    // 50 Hz bass plus a 1 kHz tone, 6 dB of gain reduction: gain that follows the bass waveform
    // puts sidebands at 1 kHz +- 100 Hz on the tone (intermodulation, heard as crackle on guitars)
    const double fs = 48000.0;
    const int n = (int) fs * 4;
    for (int mode : { 0, 1, 2 })
    {
        Host h;
        h.set ("lim_on", 1.0f);
        h.set ("lim_drive", 10.0f);
        h.set ("lim_ceiling", -1.0f);
        h.set ("lim_mode", (float) mode);
        h.chain.prepare (fs, 512, false);
        juce::AudioBuffer<float> b (2, n);
        for (int i = 0; i < n; ++i)
        {
            const float v = (float) (0.45 * std::sin (twoPi * 50.0 * i / fs) + 0.15 * std::sin (twoPi * 1000.0 * i / fs));
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
        mmtest::runChain (h, b, 512);
        const int from = n / 2, len = n / 2;
        const double tone = toneAmp (b, fs, 1000.0, from, len);
        double side = 0.0;
        for (double f : { 900.0, 1100.0, 800.0, 1200.0 })
            side += std::pow (toneAmp (b, fs, f, from, len), 2.0);
        const double imd = std::sqrt (side) / tone;
        INFO ("mode " << mode << " IMD " << 100.0 * imd << " %");
        CHECK (imd < 0.003);
    }
}

TEST_CASE ("Limiter recovers from a single short peak without a long hole", "[dsp][limiter]")
{
    // a quiet 1 kHz tone with one 3 ms burst 12 dB over the ceiling: the slow stage must not hold
    // the reduction long after a single drum hit
    const double fs = 48000.0;
    const int n = (int) fs * 2;
    for (int mode : { 0, 1, 2 })
    {
        Host h;
        h.set ("lim_on", 1.0f);
        h.set ("lim_ceiling", -1.0f);
        h.set ("lim_mode", (float) mode);
        h.chain.prepare (fs, 512, false);
        juce::AudioBuffer<float> b (2, n);
        for (int i = 0; i < n; ++i)
        {
            double v = 0.1 * std::sin (twoPi * 1000.0 * i / fs);
            if (i >= (int) fs / 2 && i < (int) fs / 2 + 144)
                v *= 36.0;
            b.setSample (0, i, (float) v);
            b.setSample (1, i, (float) v);
        }
        mmtest::runChain (h, b, 512);
        const double before = toneAmp (b, fs, 1000.0, (int) (0.2 * fs), 4800);
        const double after = toneAmp (b, fs, 1000.0, (int) (1.2 * fs), 4800); // 700 ms after the peak
        INFO ("mode " << mode << " level after the peak " << 20.0 * std::log10 (after / before) << " dB");
        CHECK (after / before > std::pow (10.0, -1.0 / 20.0));
    }
}

TEST_CASE ("Spectral limiter bands reconstruct the input exactly", "[dsp][limiter][spectral]")
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (int set : { 0, 1, 2 })
        {
            mm::dsp::SpectralBank bank;
            bank.settings.bandSet = set;
            bank.settings.ceiling = 1.0;
            bank.prepare (fs);
            const int n = (int) fs;
            juce::Random random (11);
            std::vector<float> l ((size_t) n), r ((size_t) n), sl ((size_t) n), sr ((size_t) n), fl ((size_t) n), fr ((size_t) n);
            for (int i = 0; i < n; ++i)
            {
                l[(size_t) i] = 0.2f * (random.nextFloat() * 2.0f - 1.0f);
                r[(size_t) i] = 0.2f * (random.nextFloat() * 2.0f - 1.0f);
            }
            for (int start = 0; start < n; start += 384) // a block size that is not a multiple of the frame
            {
                const int m = std::min (384, n - start);
                bank.process (l.data() + start, r.data() + start, sl.data() + start, sr.data() + start, fl.data() + start, fr.data() + start, m);
            }
            const int lat = bank.latency();
            double err = 0.0;
            for (int i = lat; i < n; ++i)
            {
                err = std::max (err, (double) std::abs (sl[(size_t) i] - l[(size_t) (i - lat)]));
                err = std::max (err, (double) std::abs (fr[(size_t) i] - r[(size_t) (i - lat)]));
            }
            INFO ("fs " << fs << " set " << set << " max error " << err);
            CHECK (err < 2.0e-5); // -80 dB below the 0.2 signal, float rounding only
        }
}

TEST_CASE ("Spectral limiter limits the kick band and pumps a steady tone less", "[dsp][limiter][spectral]")
{
    // a kick (55 Hz bursts every 0.5 s) plus a steady 1 kHz tone, 10 dB of drive: the band limiter
    // should take the kick down in the low bands and leave the tone more stable than a wideband limiter
    const double fs = 48000.0;
    const int n = (int) fs * 6;
    juce::AudioBuffer<float> sig (2, n);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / fs, tk = std::fmod (t, 0.5);
        const double kick = 0.8 * std::exp (-tk * 9.0) * std::sin (twoPi * 55.0 * tk);
        const double v = kick + 0.12 * std::sin (twoPi * 1000.0 * t);
        sig.setSample (0, i, (float) v);
        sig.setSample (1, i, (float) v);
    }
    double pumping[2] = {};
    for (int k = 0; k < 2; ++k)
    {
        Host h;
        h.set ("lim_on", 1.0f);
        h.set ("lim_drive", 10.0f);
        h.set ("lim_ceiling", -1.0f);
        h.set ("lim_bands", 3.0f);
        h.set ("lim_adapt_gain", k == 0 ? 0.0f : 9.0f);
        h.chain.prepare (fs, 512, false);
        juce::AudioBuffer<float> b;
        b.makeCopyOf (sig);
        mmtest::runChain (h, b, 512);
        // level of the 1 kHz tone in 10 ms windows over the last 3 s: max minus min in dB
        double lo = 1e9, hi = -1e9;
        for (int w = 3 * (int) fs; w + 480 < n; w += 480)
        {
            const double a = toneAmp (b, fs, 1000.0, w, 480);
            lo = std::min (lo, a);
            hi = std::max (hi, a);
        }
        pumping[k] = 20.0 * std::log10 (hi / std::max (1e-9, lo));
    }
    INFO ("1 kHz pumping: wideband " << pumping[0] << " dB, adaptive " << pumping[1] << " dB");
    CHECK (pumping[1] < pumping[0] - 2.0);
}

TEST_CASE ("Inflator curve keeps 0 and full scale and rises in between", "[dsp][inflator]")
{
    for (double curve : { -50.0, -25.0, 0.0, 25.0, 50.0 })
    {
        CHECK (mm::dsp::Inflator::shape (0.0, curve) == Approx (0.0).margin (1e-12));
        CHECK (mm::dsp::Inflator::shape (1.0, curve) == Approx (1.0).margin (1e-12));
        CHECK (mm::dsp::Inflator::shape (-1.0, curve) == Approx (-1.0).margin (1e-12));
        double last = 0.0;
        for (int k = 1; k <= 100; ++k)
        {
            const double x = k / 100.0, y = mm::dsp::Inflator::shape (x, curve);
            CHECK (y >= x - 1e-12); // quiet parts never get quieter
            CHECK (y >= last - 1e-12); // monotonic
            last = y;
        }
    }
    // the JS Inflator values at Curve 0: 0.5 -> 0.6875 - 0.0625 * (0.25 - 0.25 + 0.0625)
    CHECK (mm::dsp::Inflator::shape (0.5, 0.0) == Approx (0.75 - 0.0625 - 0.0625 * 0.0625).margin (1e-12));
}

TEST_CASE ("Inflator with Effect 0 is a pure delay and adds loudness with Effect", "[dsp][inflator]")
{
    const double fs = 48000.0;
    const int n = 48000;
    juce::AudioBuffer<float> in (2, n);
    for (int i = 0; i < n; ++i)
    {
        // tones only: the oversampling filters have a fractional delay that broadband noise would show
        const float v = (float) (0.25 * std::sin (twoPi * 110.0 * i / fs) + 0.1 * std::sin (twoPi * 330.0 * i / fs + 0.4));
        in.setSample (0, i, v);
        in.setSample (1, i, v * 0.8f);
    }
    double rmsByEffect[2] = {};
    for (int k = 0; k < 2; ++k)
    {
        Host h;
        h.set ("clip_on", 1.0f);
        h.set ("infl_effect", k == 0 ? 0.0f : 100.0f);
        h.set ("infl_clip", 0.0f);
        h.chain.prepare (fs, 512, false);
        const int latency = h.chain.latencySamples();
        juce::AudioBuffer<float> b;
        b.makeCopyOf (in);
        mmtest::runChain (h, b, 512);
        double sum = 0.0, err = 0.0;
        for (int i = n / 2; i < n; ++i)
        {
            sum += (double) b.getSample (0, i) * b.getSample (0, i);
            err = std::max (err, (double) std::abs (b.getSample (0, i) - in.getSample (0, i - latency)));
        }
        rmsByEffect[k] = std::sqrt (sum / (n / 2));
        if (k == 0)
            CHECK (err < 6.0e-3); // only the oversampling filters remain (sub-sample delay)
    }
    const double gainDb = 20.0 * std::log10 (rmsByEffect[1] / rmsByEffect[0]);
    INFO ("Inflator gain at Effect 100 %: " << gainDb << " dB");
    CHECK (gainDb > 1.0);
}

TEST_CASE ("Automating every continuous parameter causes no clicks", "[dsp][automation]")
{
    const double fs = 48000.0;
    const int n = 256 * 94;
    for (const auto& spec : mm::params::all())
    {
        if (spec.kind != mm::params::Kind::floating || ! spec.automatable)
            continue;
        std::fprintf (stderr, "automation %s\n", spec.id.toRawUTF8());
        std::fflush (stderr);
        Host h;
        // enable the module that owns the parameter
        const auto prefix = spec.id.upToFirstOccurrenceOf ("_", false, false);
        static const std::map<juce::String, juce::String> onIds { { "in", "in_on" }, { "pc", "in_on" }, { "pq", "eq_on" },
                                                                 { "mb", "mb_on" }, { "lem", "lem_on" }, { "bus", "bus_on" },
                                                                 { "sat", "sat_on" }, { "st", "st_on" }, { "clip", "clip_on" },
                                                                 { "lim", "lim_on" }, { "out", "out_on" } };
        if (auto it = onIds.find (prefix); it != onIds.end())
            h.set (it->second, 1.0f);
        if (prefix == "pc")
        {
            // the Pre-Clean (D-062) with both bells cutting
            h.set ("pc_mud_cut", 3.0f);
            h.set ("pc_fizz_cut", 3.0f);
        }
        if (prefix == "pq")
        {
            // the Pultec (D-051) with every section working
            h.set ("eq_on", 1.0f);
            for (auto* id : { "pq_lo_boost", "pq_lo_atten", "pq_hi_boost", "pq_hi_atten" })
                h.set (id, 5.0f);
        }
        if (prefix == "lem")
        {
            h.set ("lem_rot_on", 1.0f);
            h.set ("lem_tr_on", 1.0f);
        }
        h.set (spec.id, spec.minValue);
        h.chain.prepare (fs, 256, false);

        juce::AudioBuffer<float> b (2, n);
        for (int i = 0; i < n; ++i)
        {
            const float x = (float) (0.25 * std::sin (twoPi * 220.0 * i / fs));
            b.setSample (0, i, x);
            b.setSample (1, i, x * 0.8f);
        }
        for (int start = 0; start < n; start += 256)
        {
            const float t = (float) start / (float) n;
            h.set (spec.id, spec.minValue + t * (spec.maxValue - spec.minValue));
            float* chans[2] = { b.getWritePointer (0) + start, b.getWritePointer (1) + start };
            juce::AudioBuffer<float> view (chans, 2, 256);
            h.chain.process (view);
        }
        double worst = 0.0;
        int worstAt = 0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 2; i < n; ++i)
            {
                const double d2 = b.getSample (ch, i) - 2.0 * b.getSample (ch, i - 1) + b.getSample (ch, i - 2);
                if (std::abs (d2) > worst)
                {
                    worst = std::abs (d2);
                    worstAt = i;
                }
            }
        INFO (spec.id << " worst second difference " << worst << " at sample " << worstAt << " value " << b.getSample (0, worstAt));
        CHECK (worst < 0.1);
    }
}

namespace
{
/** A dense metal-like mix: kick and snare on a grid, a distorted guitar chord, a bass note. */
juce::AudioBuffer<float> metalMix (double fs, double seconds)
{
    const int n = (int) (fs * seconds);
    juce::AudioBuffer<float> b (2, n);
    juce::Random r (5);
    for (int i = 0; i < n; ++i)
    {
        const double t = (double) i / fs;
        const double beat = std::fmod (t, 0.25), bar = std::fmod (t, 1.0);
        const double kick = std::exp (-beat * 25.0) * std::sin (twoPi * (48.0 + 120.0 * std::exp (-beat * 40.0)) * beat) * 0.8;
        const double sn = (bar > 0.5 && bar < 0.6) ? std::exp (-(bar - 0.5) * 35.0) * ((r.nextDouble() - 0.5) * 0.9 + 0.3 * std::sin (twoPi * 190.0 * t)) : 0.0;
        double gtr = 0.0;
        for (double f : { 73.4, 110.0, 146.8 })
            gtr += std::tanh (3.0 * std::sin (twoPi * f * t + 0.3 * std::sin (twoPi * 5.0 * t)));
        gtr *= 0.16;
        const double bass = 0.25 * std::sin (twoPi * 36.7 * t);
        const double l = kick + sn + gtr * 1.05 + bass, rr = kick + sn + gtr * 0.95 + bass;
        b.setSample (0, i, (float) (0.5 * l));
        b.setSample (1, i, (float) (0.5 * rr));
    }
    return b;
}

double integratedLufs (const juce::AudioBuffer<float>& b, double fs)
{
    mm::analysis::LoudnessMeter m;
    m.prepare (fs);
    m.process (b.getReadPointer (0), b.getReadPointer (1), b.getNumSamples());
    return m.integrated();
}

double runLimiter (const juce::AudioBuffer<float>& src, double fs, float drive, int bands, float clip, float leveler, float soften, float look, juce::AudioBuffer<float>& out,
                   int mode = 1, float adaptGain = 6.0f, float density = 0.0f, float relMs = 0.0f)
{
    Host h;
    h.set ("lim_on", 1.0f);
    if (relMs > 0.0f)
    {
        h.set ("lim_rel_auto", 0.0f);
        h.set ("lim_rel", relMs);
    }
    h.set ("lim_density", density);
    h.set ("lim_mode", (float) mode);
    h.set ("lim_adapt_gain", adaptGain);
    h.set ("lim_drive", drive);
    h.set ("lim_ceiling", -1.0f);
    h.set ("lim_bands", (float) bands);
    h.set ("lim_clip", clip);
    h.set ("lim_leveler", leveler);
    h.set ("lim_soften", soften);
    h.set ("lim_lookahead", look);
    h.chain.prepare (fs, 512, false);
    out.makeCopyOf (src);
    mmtest::runChain (h, out, 512);
    return integratedLufs (out, fs);
}
} // namespace

namespace
{
/** Pumping: the standard deviation (dB) of a quiet steady 2 kHz pilot tone, measured in 20 ms
    windows (Goertzel), after the first second. */
double pilotPumpingDb (const juce::AudioBuffer<float>& b, double fs)
{
    const int win = (int) (0.02 * fs);
    std::vector<double> lv;
    for (int from = (int) fs; from + win < b.getNumSamples(); from += win)
    {
        double re = 0.0, im = 0.0;
        for (int i = 0; i < win; ++i)
        {
            const double x = b.getSample (0, from + i);
            re += x * std::cos (twoPi * 2000.0 * (from + i) / fs);
            im -= x * std::sin (twoPi * 2000.0 * (from + i) / fs);
        }
        lv.push_back (20.0 * std::log10 (std::sqrt (re * re + im * im) + 1.0e-12));
    }
    double m = 0.0;
    for (auto v : lv)
        m += v;
    m /= (double) lv.size();
    double var = 0.0;
    for (auto v : lv)
        var += (v - m) * (v - m);
    return std::sqrt (var / (double) lv.size());
}
} // namespace

TEST_CASE ("Limiter Clip, Soften and Density make a dense mix louder with less pumping", "[dsp][limiter]")
{
    // at full Drive the D-042 stages give more loudness and less pumping of a steady pilot tone
    const double fs = 48000.0;
    auto mix = metalMix (fs, 6.0);
    for (int i = 0; i < mix.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            mix.setSample (ch, i, mix.getSample (ch, i) + (float) (0.03 * std::sin (twoPi * 2000.0 * i / fs)));
    juce::AudioBuffer<float> a, b;
    for (int bands : { 0, 3 })
    {
        const double plain = runLimiter (mix, fs, 24.0f, bands, 0.0f, 0.0f, 0.0f, 2.0f, a);
        const double more = runLimiter (mix, fs, 24.0f, bands, 6.0f, 0.0f, bands > 0 ? 60.0f : 0.0f, 2.0f, b, 1, 6.0f, 100.0f);
        const double pumpPlain = pilotPumpingDb (a, fs), pumpMore = pilotPumpingDb (b, fs);
        INFO ("bands " << bands << ": plain " << plain << " LUFS (pumping " << pumpPlain << " dB), with the stages " << more << " LUFS (pumping " << pumpMore << " dB)");
        CHECK (more > plain + 0.7);
        CHECK (pumpMore < pumpPlain);
        CHECK (independentTruePeakDb (b, nullptr) <= -1.0 + 0.05);
    }
}

TEST_CASE ("Limiter loudness benchmark (D-042 stages)", "[.bench]")
{
    // every variant is driven to -7 LUFS (bisection on Drive); then the pumping of a quiet steady
    // pilot tone shows what the loudness costs, and the drive shows how hard the limiter works
    const double fs = 48000.0;
    auto mix = metalMix (fs, 8.0);
    for (int i = 0; i < mix.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            mix.setSample (ch, i, mix.getSample (ch, i) + (float) (0.03 * std::sin (twoPi * 2000.0 * i / fs)));
    juce::AudioBuffer<float> o;
    struct V
    {
        const char* name;
        int bands;
        float clip, lev, soft, look;
        int mode;
        float ag, dens, rel;
    };
    const V vs[] = { { "Classic Balanced", 0, 0, 0, 0, 2, 1, 6, 0, 0 },     { "26 Balanced", 3, 0, 0, 0, 2, 1, 6, 0, 0 },
                     { "26 Aggressive AG 12", 3, 0, 0, 0, 2, 2, 12, 0, 0 }, { "26 Aggr AG 12 Clip 6 Dens 100", 3, 6, 0, 0, 2, 2, 12, 100, 0 },
                     { "26 Aggr AG 12 Clip 9 all", 3, 9, 60, 40, 6, 2, 12, 100, 0 } };
    // upper bound: +24 dB and a hard clip at -1 dBFS (the loudest anything can be, with heavy distortion)
    {
        juce::AudioBuffer<float> c;
        c.makeCopyOf (mix);
        const float g = std::pow (10.0f, 24.0f / 20.0f), t = std::pow (10.0f, -1.0f / 20.0f);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < c.getNumSamples(); ++i)
                c.setSample (ch, i, std::clamp (c.getSample (ch, i) * g, -t, t));
        WARN ("hard clip bound: " << integratedLufs (c, fs) << " LUFS");
    }
    for (const auto& v : vs)
    {
        double lo = 0.0, hi = 24.0, l = 0.0;
        for (int it = 0; it < 9; ++it)
        {
            const double d = 0.5 * (lo + hi);
            l = runLimiter (mix, fs, (float) d, v.bands, v.clip, v.lev, v.soft, v.look, o, v.mode, v.ag, v.dens, v.rel);
            (l < -7.0 ? lo : hi) = d;
        }
        WARN (v.name << ": Drive " << juce::String (0.5 * (lo + hi), 1) << " dB for " << juce::String (l, 2) << " LUFS, pilot pumping "
                     << juce::String (pilotPumpingDb (o, fs), 2) << " dB");
    }
}

TEST_CASE ("Limiter CPU benchmark", "[.bench]")
{
    const double fs = 48000.0;
    const int n = (int) fs * 20;
    juce::Random random (5);
    std::vector<float> l ((size_t) n), r ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / fs, tk = std::fmod (t, 0.5);
        l[(size_t) i] = (float) (0.8 * std::exp (-tk * 9.0) * std::sin (twoPi * 55.0 * tk) + 0.2 * (random.nextDouble() - 0.5));
        r[(size_t) i] = l[(size_t) i] * 0.9f;
    }
    for (int variant = 0; variant < 4; ++variant)
    {
        mm::dsp::Limiter lim;
        lim.settings.bands = variant == 0 ? 0 : 3;
        lim.settings.driveDb = 8.0f;
        lim.settings.transient = variant == 2 ? 0.5f : 0.0f;
        if (variant == 3) // the D-042 stages
        {
            lim.settings.clipDb = 6.0f;
            lim.settings.leveler = 0.6f;
            lim.settings.soften = 0.4f;
            lim.settings.density = 1.0f;
        }
        mm::dsp::Context ctx { fs, 512 };
        lim.prepare (ctx);
        auto a = l, b = r;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int s = 0; s + 512 <= n; s += 512)
            lim.process (a.data() + s, b.data() + s, 512);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::printf ("variant %d: %.1f ms for 20 s = %.2f %% of real time\n", variant, ms, ms / 200.0);
    }
    mm::dsp::SpectralBank bank;
    bank.prepare (fs);
    std::vector<float> o1 ((size_t) n), o2 ((size_t) n), o3 ((size_t) n), o4 ((size_t) n);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    for (int s = 0; s + 512 <= n; s += 512)
        bank.process (l.data() + s, r.data() + s, o1.data() + s, o2.data() + s, o3.data() + s, o4.data() + s, 512);
    const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
    std::printf ("bank only: %.2f %% of real time\n", ms / 200.0);
}


TEST_CASE ("Saturation: six bands sum to an allpass of the input at Drive 0", "[dsp][saturation]")
{
    // D-047: the band split at 60, 150, 500, 2000 and 6000 Hz keeps the level of a sweep of tones
    const double fs = 48000.0;
    Host h;
    h.set ("sat_on", 1.0f);
    for (int b = 1; b <= mm::params::satBands; ++b)
        h.set (mm::params::sat (b, "drive"), 0.0f);
    h.chain.prepare (fs, 512, false);
    for (double f : { 40.0, 60.0, 100.0, 150.0, 300.0, 500.0, 1000.0, 2000.0, 4000.0, 6000.0, 12000.0 })
    {
        const int n = (int) fs;
        juce::AudioBuffer<float> b (2, n);
        for (int i = 0; i < n; ++i)
        {
            const float v = (float) (0.25 * std::sin (twoPi * f * i / fs));
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
        mmtest::runChain (h, b, 512);
        const double a = toneAmp (b, fs, f, n / 2, n / 4);
        INFO ("tone " << f << " Hz: " << 20.0 * std::log10 (a / 0.25) << " dB");
        CHECK (std::abs (20.0 * std::log10 (a / 0.25)) < 0.25); // DC filter and oversampling: about 0.15 dB at the ends
    }
}

TEST_CASE ("Saturation Mute removes the saturation of the band, the band stays (D-058)", "[dsp][saturation]")
{
    // a loud 100 Hz tone in the Bass band, Drive 18 dB, Out -6 dB: Mute must give the clean tone back
    const double fs = 48000.0;
    const auto run = [&] (bool mute, double& fundamental, double& third)
    {
        Host h;
        h.set ("sat_on", 1.0f);
        h.set (mm::params::sat (2, "drive"), 18.0f);
        h.set (mm::params::sat (2, "out"), -6.0f);
        h.set (mm::params::sat (2, "mute"), mute ? 1.0f : 0.0f);
        h.chain.prepare (fs, 512, false);
        const int n = (int) fs;
        juce::AudioBuffer<float> b (2, n);
        for (int i = 0; i < n; ++i)
        {
            const float v = (float) (0.5 * std::sin (twoPi * 100.0 * i / fs));
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
        mmtest::runChain (h, b, 512);
        fundamental = toneAmp (b, fs, 100.0, n / 2, n / 4);
        third = toneAmp (b, fs, 300.0, n / 2, n / 4);
    };
    double f0 = 0, h0 = 0, f1 = 0, h1 = 0;
    run (false, f0, h0);
    run (true, f1, h1);
    INFO ("saturated: " << 20 * std::log10 (f0 / 0.5) << " dB, 3rd " << 20 * std::log10 (h0 / 0.5) << " dB; muted: "
                        << 20 * std::log10 (f1 / 0.5) << " dB, 3rd " << 20 * std::log10 (h1 / 0.5) << " dB");
    CHECK (std::abs (20.0 * std::log10 (f1 / 0.5)) < 0.25); // the band is there, at its own level (not silent)
    CHECK (20.0 * std::log10 (h1 / 0.5) < -80.0);           // and clean
    CHECK (20.0 * std::log10 (h0 / 0.5) > -40.0);           // while the saturated band has harmonics
}

TEST_CASE ("Saturation: a three-band project gets six bands with the old settings", "[state][saturation]")
{
    // D-047: Low (below 150 Hz) -> Sub and Bass, Mid -> Low-mid and Mid, High (above 3 kHz) -> Presence and Air
    std::map<juce::String, float> v;
    v["sat_xo1_freq"] = 150.0f;
    v["sat_xo2_freq"] = 3000.0f;
    for (int b = 1; b <= 3; ++b)
    {
        v[mm::params::sat (b, "drive")] = 2.0f * (float) b;
        v[mm::params::sat (b, "type")] = (float) b;
        v[mm::params::sat (b, "mute")] = b == 3 ? 1.0f : 0.0f;
    }
    REQUIRE (mm::params::migrateSaturation (v));
    const float want[6] = { 2.0f, 2.0f, 4.0f, 4.0f, 6.0f, 6.0f };
    for (int b = 1; b <= 6; ++b)
    {
        CHECK (v[mm::params::sat (b, "drive")] == want[b - 1]);
        CHECK (v[mm::params::sat (b, "type")] == want[b - 1] / 2.0f);
        CHECK (v[mm::params::sat (b, "mute")] == (b >= 5 ? 1.0f : 0.0f));
    }
    // a six-band state is left alone
    CHECK_FALSE (mm::params::migrateSaturation (v));
    // moved crossovers move the mapping: xo1 at 300 Hz puts Low-mid (274 Hz) into the old Low band
    std::map<juce::String, float> w { { "sat_xo1_freq", 300.0f }, { "sat_xo2_freq", 3000.0f }, { "sat_b1_drive", 5.0f }, { "sat_b2_drive", 1.0f } };
    REQUIRE (mm::params::migrateSaturation (w));
    CHECK (w[mm::params::sat (3, "drive")] == 5.0f);
    CHECK (w[mm::params::sat (4, "drive")] == 1.0f);
}

TEST_CASE ("Compressors: a five-band Multiband and the old Bus Comp ratio migrate (D-048)", "[state][compressors]")
{
    // Multiband on: Sub <- old Low, Low-mid <- old Mid (250-1500 Hz), High-mid <- old Hi-mid, Air <- old High
    std::map<juce::String, float> v { { "bus_ratio", 3.0f }, { "bus_att", 5.0f }, { "bus_mix", 50.0f }, { "mb_on", 1.0f } };
    for (int b = 1; b <= 5; ++b)
    {
        v[mm::params::mb (b, "thr")] = -10.0f * (float) b;
        v[mm::params::mb (b, "ratio")] = 4.0f;
        v[mm::params::mb (b, "att")] = 100.0f;
    }
    REQUIRE (mm::params::migrateCompressors (v));
    CHECK (v["bus_ratio_v"] == 4.0f); // 4:1 is the top of the new range
    CHECK (v["bus_att"] == 10.0f);
    CHECK (v["bus_mix"] == 70.0f);
    const float wantThr[4] = { -10.0f, -30.0f, -40.0f, -50.0f };
    for (int b = 1; b <= mm::params::mbBands; ++b)
    {
        CHECK (v[mm::params::mb (b, "thr")] == wantThr[b - 1]);
        CHECK (v[mm::params::mb (b, "ratio")] == mm::params::find (mm::params::mb (b, "ratio"))->maxValue);
        CHECK (v[mm::params::mb (b, "att")] == mm::params::find (mm::params::mb (b, "att"))->maxValue);
    }
    CHECK (v[mm::params::mbXo (1)] == 120.0f);
    CHECK (v[mm::params::mbXo (2)] == 650.0f);
    CHECK (v[mm::params::mbXo (3)] == 5500.0f);
    // a new state is left alone
    CHECK_FALSE (mm::params::migrateCompressors (v));
    // Multiband off: the bands take the new defaults
    std::map<juce::String, float> w { { "bus_ratio", 0.0f }, { "mb_on", 0.0f }, { "mb_b1_ratio", 6.0f } };
    REQUIRE (mm::params::migrateCompressors (w));
    CHECK (w["bus_ratio_v"] == 1.5f);
    CHECK (w["mb_b1_ratio"] == Approx (1.8f));
    CHECK (w["mb_b4_att"] == Approx (5.0f));
}

TEST_CASE ("Knob steps: whole numbers except ratios, the true peak ceiling and small unitless ranges", "[state][knobs]")
{
    using namespace mm::params;
    CHECK (knobStep (*find ("bus_att")) == 1.0f);
    CHECK (knobStep (*find ("lim_lookahead")) == 1.0f);
    CHECK (knobStep (*find ("mb_b1_ratio")) == Approx (0.1f));
    CHECK (knobStep (*find ("bus_ratio_v")) == 0.0f); // D-052: steps through its own five values
    CHECK (knobStep (*find ("lim_ceiling")) == Approx (0.1f));
    CHECK (knobStep (*find ("eq_b3_q")) == Approx (0.1f));
    CHECK (knobStep (*find ("bus_on")) == 0.0f);
    CHECK (formatStepped (*find ("bus_att"), 23.456789f, 1.0f) == "23 ms");
    CHECK (formatStepped (*find ("bus_thr"), -12.4f, 1.0f) == juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) + "12 dB");
    CHECK (formatStepped (*find ("bus_ratio_v"), 1.8399f, 0.1f) == "1.8:1");
    CHECK (formatStepped (*find ("lim_lookahead"), 0.5f, 1.0f) == "0.5 ms"); // the range end keeps its decimals
}

// ---- D-059 Stereo ---------------------------------------------------------------------------------
namespace
{
struct StereoStats { double corrIn, corrOut, levelDb, monoDb; };

/** White noise with mid and side at a ratio that gives the input correlation `corrIn`, through a
    StereoStage. Statistics over the last two seconds. */
StereoStats runStereoNoise (mm::dsp::StereoStage::Settings st, double corrIn, std::vector<float>* outL = nullptr)
{
    mm::dsp::StereoStage stage;
    stage.settings = st;
    stage.prepare ({ 48000.0, 512 });
    const double ratio = std::sqrt ((1.0 - corrIn) / (1.0 + corrIn));
    juce::Random rnd (11);
    const int n = 3 * 48000, skip = 48000;
    std::vector<float> l ((size_t) n), r ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const double m = rnd.nextFloat() - 0.5, s = (rnd.nextFloat() - 0.5) * ratio;
        l[(size_t) i] = (float) (0.5 * (m + s));
        r[(size_t) i] = (float) (0.5 * (m - s));
    }
    const auto l0 = l, r0 = r;
    for (int i = 0; i < n; i += 512)
        stage.process (l.data() + i, r.data() + i, std::min (512, n - i));
    auto stats = [&] (const std::vector<float>& a, const std::vector<float>& b, double& corr, double& level, double& mono)
    {
        double ab = 0, aa = 0, bb = 0, mm = 0;
        for (int i = skip; i < n; ++i)
        {
            const double x = a[(size_t) i], y = b[(size_t) i];
            ab += x * y, aa += x * x, bb += y * y, mm += 0.25 * (x + y) * (x + y);
        }
        corr = ab / std::sqrt (aa * bb);
        level = 10.0 * std::log10 (0.5 * (aa + bb));
        mono = 10.0 * std::log10 (mm);
    };
    StereoStats in {}, out {};
    stats (l0, r0, in.corrIn, in.levelDb, in.monoDb);
    stats (l, r, out.corrOut, out.levelDb, out.monoDb);
    if (outL != nullptr)
        *outL = l;
    return { in.corrIn, out.corrOut, out.levelDb - in.levelDb, out.monoDb - in.monoDb };
}
} // namespace

TEST_CASE ("Stereo: width keeps the mono sum, neutral settings are idle (D-059)", "[dsp][stereo]")
{
    mm::dsp::StereoStage::Settings st;
    mm::dsp::StereoStage idleCheck;
    idleCheck.settings = st;
    CHECK (idleCheck.idle());
    idleCheck.settings.guardOn = true;
    CHECK_FALSE (idleCheck.idle());

    st.midWidth = st.highWidth = 2.0f;
    const auto wide = runStereoNoise (st, 0.3);
    CHECK (wide.monoDb == Approx (0.0).margin (0.05));
    CHECK (wide.corrOut < -0.3);
    st.midWidth = st.highWidth = 0.0f;
    const auto mono = runStereoNoise (st, 0.3);
    CHECK (mono.monoDb == Approx (0.0).margin (0.05));
    CHECK (mono.corrOut > 0.98);
}

TEST_CASE ("Stereo: the guard holds the output correlation at the threshold (D-059)", "[dsp][stereo]")
{
    mm::dsp::StereoStage::Settings st;
    st.guardOn = true;
    st.guardThreshold = 0.0f;
    st.midWidth = st.highWidth = 2.0f;
    const auto wide = runStereoNoise (st, 0.3); // 200 % alone would give -0.36
    CHECK (wide.corrOut == Approx (0.0).margin (0.05));

    st.midWidth = st.highWidth = 1.0f;
    const auto below = runStereoNoise (st, -0.2); // narrows to the threshold, not past it
    CHECK (below.corrOut == Approx (0.0).margin (0.05));

    st.guardThreshold = 0.5f;
    const auto above = runStereoNoise (st, 0.3);
    CHECK (above.corrOut == Approx (0.5).margin (0.05));

    st.guardThreshold = 0.0f;
    const auto untouched = runStereoNoise (st, 0.3); // above the threshold: the guard does nothing
    CHECK (untouched.corrOut == Approx (0.3).margin (0.02));
    CHECK (untouched.levelDb == Approx (0.0).margin (0.05));

    // the closed-form check of the limit, with a panned source (mid*side product not zero)
    const double a = 1.0, b = 0.8, c = 0.3;
    const double k = mm::dsp::StereoStage::guardLimit (a, b, c, 2.0, 0.2);
    CHECK (mm::dsp::StereoStage::scaledCorrelation (a, b, c, k) == Approx (0.2).margin (1.0e-4));
}

TEST_CASE ("Stereo: balance keeps the loudness and leaves the low band alone (D-059)", "[dsp][stereo]")
{
    mm::dsp::StereoStage::Settings st;
    for (const float balance : { -6.0f, 6.0f })
    {
        st.balanceDb = balance;
        const auto r = runStereoNoise (st, 0.3);
        CHECK (r.levelDb == Approx (0.0).margin (0.3));
        CHECK ((balance > 0.0f ? r.corrOut < 0.2 : r.corrOut > 0.4));
    }

    // a 50 Hz side tone below the 120 Hz split keeps its level at 200 % width and +6 dB balance
    mm::dsp::StereoStage stage;
    stage.settings.midWidth = stage.settings.highWidth = 2.0f;
    stage.settings.balanceDb = 6.0f;
    stage.prepare ({ 48000.0, 512 });
    const int n = 96000;
    std::vector<float> l ((size_t) n), r ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const float s = 0.25f * (float) std::sin (twoPi * 50.0 * i / 48000.0);
        l[(size_t) i] = s;
        r[(size_t) i] = -s;
    }
    for (int i = 0; i < n; i += 512)
        stage.process (l.data() + i, r.data() + i, std::min (512, n - i));
    double peak = 0.0;
    for (int i = n / 2; i < n; ++i)
        peak = std::max (peak, (double) std::abs (l[(size_t) i]));
    CHECK (20.0 * std::log10 (peak / 0.25) == Approx (0.0).margin (0.3));
}

TEST_CASE ("Stereo Side solo is heard, the chain output (the analysis) stays the same (D-060)", "[dsp][stereo][solo]")
{
    const double fs = 48000.0;
    juce::AudioBuffer<float> mix (2, (int) (fs * 2.0));
    juce::Random rnd (5);
    for (int i = 0; i < mix.getNumSamples(); ++i)
    {
        const float m = rnd.nextFloat() - 0.5f, s = 0.4f * (rnd.nextFloat() - 0.5f);
        mix.setSample (0, i, m + s);
        mix.setSample (1, i, m - s);
    }
    for (const float width : { 100.0f, 150.0f })
        for (const char* soloId : { "st_solo_mid", "st_solo_high" })
        {
            juce::AudioBuffer<float> outs[2];
            double soloEnergy = 0.0;
            for (int withSolo = 0; withSolo < 2; ++withSolo)
            {
                Host h;
                for (auto* id : { "in_on", "eq_on", "mb_on", "lem_on", "bus_on", "sat_on", "clip_on", "lim_on" })
                    h.set (id, 0.0f);
                h.set ("st_on", 1.0f);
                h.set ("st_high_width", width);
                h.set (soloId, (float) withSolo);
                auto out = mix;
                h.chain.prepare (fs, 512, false);
                for (int s = 0; s < out.getNumSamples(); s += 512)
                {
                    const int n = std::min (512, out.getNumSamples() - s);
                    float* ch[2] = { out.getWritePointer (0) + s, out.getWritePointer (1) + s };
                    juce::AudioBuffer<float> view (ch, 2, n);
                    h.chain.process (view);
                    CHECK (h.chain.soloActive() == (withSolo == 1));
                    if (withSolo == 1)
                        for (int i = 0; i < n; ++i)
                            soloEnergy += (double) h.chain.soloOut().getSample (0, i) * h.chain.soloOut().getSample (0, i);
                }
                outs[withSolo] = out;
            }
            bool same = true;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < mix.getNumSamples(); ++i)
                    same = same && outs[0].getSample (c, i) == outs[1].getSample (c, i);
            INFO (soloId << " at width " << width);
            CHECK (same);
            CHECK (soloEnergy > 1.0);
        }
}

TEST_CASE ("Stereo L/R balance moves the mid and high bands, not the low band (D-060)", "[dsp][stereo]")
{
    const auto levels = [] (double freq, float lr)
    {
        mm::dsp::StereoStage stage;
        stage.settings.lrBalanceDb = lr;
        stage.prepare ({ 48000.0, 512 });
        const int n = 48000;
        std::vector<float> l ((size_t) n), r ((size_t) n);
        for (int i = 0; i < n; ++i)
            l[(size_t) i] = r[(size_t) i] = 0.25f * (float) std::sin (twoPi * freq * i / 48000.0);
        for (int i = 0; i < n; i += 512)
            stage.process (l.data() + i, r.data() + i, std::min (512, n - i));
        double pl = 0.0, pr = 0.0;
        for (int i = n / 2; i < n; ++i)
            pl = std::max (pl, (double) std::abs (l[(size_t) i])), pr = std::max (pr, (double) std::abs (r[(size_t) i]));
        return std::pair<double, double> { 20.0 * std::log10 (pl / 0.25), 20.0 * std::log10 (pr / 0.25) };
    };
    const auto mid = levels (1000.0, 3.0f);
    CHECK (mid.first == Approx (-1.5).margin (0.1));
    CHECK (mid.second == Approx (1.5).margin (0.1));
    const auto low = levels (40.0, 3.0f);
    CHECK (low.first == Approx (0.0).margin (0.2));
    CHECK (low.second == Approx (0.0).margin (0.2));
}
