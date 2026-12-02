// CPU benchmarks per module and a golden-output check for the performance work (D-049).
//
// [.bench] tests are hidden: run them with
//   MasterMindTests.exe "[.bench]"
// The golden test writes the chain output of several configurations to MM_GOLDEN_DIR when
// MM_GOLDEN_WRITE=1, and otherwise compares the output with the files in MM_GOLDEN_DIR.
#include "TestHost.h"

#include "analysis/TapAnalyzer.h"
#include "dsp/Oversampler.h"
#include "dsp/PultecEq.h"
#include "dsp/SatStereo.h"
#include "dsp/TruePeak.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

using Catch::Approx;
using mmtest::Host;

namespace
{
constexpr double twoPiD = 6.283185307179586;

/** A dense metal-like mix: kick and bass on the beat, a noisy guitar wall, cymbals; deterministic. */
juce::AudioBuffer<float> metalMix (double fs, double seconds)
{
    const int n = (int) (fs * seconds);
    juce::AudioBuffer<float> b (2, n);
    juce::Random random (11);
    double lp1 = 0.0, lp2 = 0.0, hp = 0.0, prev = 0.0, phase = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / fs, beat = std::fmod (t, 0.25);
        const double kick = 0.9 * std::exp (-beat * 18.0) * std::sin (twoPiD * (50.0 + 80.0 * std::exp (-beat * 40.0)) * beat);
        phase += twoPiD * 41.2 / fs;
        const double bass = 0.25 * std::tanh (3.0 * std::sin (phase));
        const double w = random.nextDouble() * 2.0 - 1.0;
        lp1 += 0.08 * (w - lp1);
        lp2 += 0.3 * (w - lp2);
        const double guitar = 0.35 * std::tanh (4.0 * (lp1 * 2.0 + 0.5 * std::sin (phase * 2.0)));
        hp = 0.7 * (hp + w - prev);
        prev = w;
        const double cym = 0.08 * hp * (std::fmod (t, 0.5) < 0.25 ? 1.0 : 0.5);
        const double side = 0.15 * lp2;
        b.setSample (0, i, (float) (kick + bass + guitar + cym + side));
        b.setSample (1, i, (float) (kick + bass + 0.9 * guitar + cym - side));
    }
    return b;
}

using Setup = std::function<void (Host&)>;

void typicalSettings (Host& h)
{
    // Pultec EQ (D-051): the low-end trick and a little air
    h.set ("pq_lo_boost", 4.0f);
    h.set ("pq_lo_atten", 2.0f);
    h.set ("pq_hi_boost", 3.0f);
    h.set ("pq_hi_atten", 2.0f);
    // Multiband: thresholds that act
    for (int b = 1; b <= mm::params::mbBands; ++b)
        h.set (mm::params::mb (b, "thr"), -24.0f);
    h.set ("lem_rot_on", 1.0f);
    h.set ("lem_tr_on", 1.0f);
    h.set ("bus_thr", -18.0f);
    for (int b = 1; b <= mm::params::satBands; ++b)
        h.set (mm::params::sat (b, "drive"), 3.0f);
    h.set ("infl_effect", 40.0f);
    h.set ("lim_drive", 8.0f);
}

double runSeconds (Host& h, juce::AudioBuffer<float> signal, double fs, int block)
{
    h.chain.prepare (fs, block, false);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    mmtest::runChain (h, signal, block);
    return juce::Time::getMillisecondCounterHiRes() - t0;
}
} // namespace

TEST_CASE ("CPU per module of the chain", "[.bench]")
{
    const double fs = 48000.0, seconds = 20.0;
    const auto mix = metalMix (fs, seconds);
    const char* onIds[] = { "in_on", "eq_on", "mb_on", "lem_on", "bus_on", "sat_on", "st_on", "clip_on", "lim_on", "out_on" };
    double sum = 0.0;
    {
        Host h;
        for (auto* id : onIds)
            h.set (id, 0.0f);
        const double ms = runSeconds (h, mix, fs, 512);
        std::printf ("%-8s %6.2f %% of real time\n", "none", ms / (seconds * 10.0));
    }
    for (auto* on : onIds)
    {
        Host h;
        typicalSettings (h);
        for (auto* id : onIds)
            h.set (id, juce::String (id) == on ? 1.0f : 0.0f);
        const double ms = runSeconds (h, mix, fs, 512);
        sum += ms;
        std::printf ("%-8s %6.2f %% of real time\n", on, ms / (seconds * 10.0));
    }
    Host h;
    typicalSettings (h);
    for (auto* id : onIds)
        h.set (id, 1.0f);
    const double ms = runSeconds (h, mix, fs, 512);
    std::printf ("%-8s %6.2f %% of real time (sum of single modules %.2f %%)\n", "all", ms / (seconds * 10.0), sum / (seconds * 10.0));
    h.set ("quality", 2.0f);
    const double msHigh = runSeconds (h, mix, fs, 512);
    std::printf ("%-8s %6.2f %% of real time\n", "all high", msHigh / (seconds * 10.0));
    h.set ("quality", 0.0f);
    const double ms64 = runSeconds (h, mix, fs, 64);
    std::printf ("%-8s %6.2f %% of real time (64-sample blocks)\n", "all", ms64 / (seconds * 10.0));
}

TEST_CASE ("CPU of the analysis (one tap)", "[.bench]")
{
    const double fs = 48000.0, seconds = 20.0;
    const auto mix = metalMix (fs, seconds);
    mm::analysis::TapAnalyzer a;
    a.prepare (fs, 13);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    for (int s = 0; s + 512 <= mix.getNumSamples(); s += 512)
        a.process (mix.getReadPointer (0) + s, mix.getReadPointer (1) + s, 512);
    const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
    std::printf ("tap analyzer: %.2f %% of real time (two taps run on the analysis thread)\n", ms / (seconds * 10.0));
}

TEST_CASE ("Golden output of the chain (performance work must not change the sound)", "[.bench][golden]")
{
    const auto dirEnv = juce::SystemStats::getEnvironmentVariable ("MM_GOLDEN_DIR", {});
    if (dirEnv.isEmpty())
    {
        WARN ("MM_GOLDEN_DIR is not set");
        return;
    }
    const juce::File dir (dirEnv);
    const bool write = juce::SystemStats::getEnvironmentVariable ("MM_GOLDEN_WRITE", {}).isNotEmpty();
    dir.createDirectory();
    const double fs = 48000.0;
    const auto mix = metalMix (fs, 8.0);
    const char* onIds[] = { "in_on", "eq_on", "mb_on", "lem_on", "bus_on", "sat_on", "st_on", "clip_on", "lim_on", "out_on" };

    struct Config
    {
        const char* name;
        Setup setup;
        int block;
    };
    const std::vector<Config> configs {
        { "typical", [] (Host&) {}, 512 },
        { "typical-odd-blocks", [] (Host&) {}, 333 },
        { "high-quality", [] (Host& h) { h.set ("quality", 2.0f); }, 512 },
        { "linear-phase", [] (Host& h) { h.set ("mb_xover_type", 1.0f); }, 512 },
        { "loud-limiter", [] (Host& h)
          {
              h.set ("lim_bands", 3.0f);
              h.set ("lim_drive", 12.0f);
              h.set ("lim_clip", 4.0f);
              h.set ("lim_leveler", 50.0f);
              h.set ("lim_soften", 40.0f);
              h.set ("lim_density", 60.0f);
              h.set ("lim_out_clip", 2.0f);
              h.set ("lim_mode", 2.0f);
          }, 512 },
        { "mid-side", [] (Host& h)
          {
              for (int b = 1; b <= mm::params::mbBands; ++b)
                  h.set (mm::params::mb (b, "mode"), 1.0f);
              h.set ("bus_model", 1.0f);
              h.set ("bus_knee", 1.0f);
              h.set ("bus_makeup_auto", 1.0f);
              h.set ("st_mid_width", 130.0f);
          }, 256 },
    };
    for (const auto& c : configs)
    {
        Host h;
        typicalSettings (h);
        for (auto* id : onIds)
            h.set (id, 1.0f);
        c.setup (h);
        auto out = mix;
        h.chain.prepare (fs, 512, false);
        mmtest::runChain (h, out, c.block);
        const auto file = dir.getChildFile (juce::String (c.name) + ".f32");
        const size_t bytes = sizeof (float) * (size_t) out.getNumSamples();
        if (write)
        {
            juce::MemoryBlock m;
            m.append (out.getReadPointer (0), bytes);
            m.append (out.getReadPointer (1), bytes);
            REQUIRE (file.replaceWithData (m.getData(), m.getSize()));
            continue;
        }
        juce::MemoryBlock m;
        REQUIRE (file.loadFileAsData (m));
        REQUIRE (m.getSize() == 2 * bytes);
        const auto* ref = static_cast<const float*> (m.getData());
        double maxDiff = 0.0, peak = 0.0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < out.getNumSamples(); ++i)
            {
                const double x = out.getSample (ch, i), y = ref[(size_t) ch * (size_t) out.getNumSamples() + (size_t) i];
                maxDiff = std::max (maxDiff, std::abs (x - y));
                peak = std::max (peak, std::abs (y));
            }
        const double diffDb = maxDiff > 0.0 ? 20.0 * std::log10 (maxDiff) : -400.0;
        std::printf ("%-20s max difference %.1f dBFS (peak %.3f)\n", c.name, diffDb, peak);
        CHECK (diffDb < -100.0);
    }
}

TEST_CASE ("CPU of the JUCE oversampler", "[.bench]")
{
    const double fs = 48000.0, seconds = 20.0;
    auto mix = metalMix (fs, seconds);
    for (int log2 = 1; log2 <= 3; ++log2)
    {
        juce::dsp::Oversampling<float> os (2, (size_t) log2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        os.initProcessing (512);
        mm::dsp::FastOversampling fast (2, log2);
        fast.initProcessing (512);
        {
            auto m2 = mix;
            const auto f0 = juce::Time::getMillisecondCounterHiRes();
            for (int s = 0; s + 512 <= m2.getNumSamples(); s += 512)
            {
                float* ch[2] = { m2.getWritePointer (0) + s, m2.getWritePointer (1) + s };
                juce::dsp::AudioBlock<float> block (ch, 2, 512);
                fast.processSamplesUp (block);
                fast.processSamplesDown (block);
            }
            std::printf ("fast oversampling %dx: %.2f %% of real time\n", 1 << log2, (juce::Time::getMillisecondCounterHiRes() - f0) / (seconds * 10.0));
        }
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int s = 0; s + 512 <= mix.getNumSamples(); s += 512)
        {
            float* ch[2] = { mix.getWritePointer (0) + s, mix.getWritePointer (1) + s };
            juce::dsp::AudioBlock<float> block (ch, 2, 512);
            os.processSamplesUp (block);
            os.processSamplesDown (block);
        }
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::printf ("oversampling %dx: %.2f %% of real time\n", 1 << log2, ms / (seconds * 10.0));
    }
}

TEST_CASE ("The fast oversampler is bit-exact with juce::dsp::Oversampling", "[dsp][oversampling]")
{
    const double fs = 48000.0;
    const auto mix = metalMix (fs, 1.0);
    for (int log2 = 1; log2 <= 3; ++log2)
    {
        juce::dsp::Oversampling<float> ref (2, (size_t) log2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        mm::dsp::FastOversampling fast (2, log2);
        ref.initProcessing (512);
        fast.initProcessing (512);
        CHECK (fast.getLatencyInSamples() == ref.getLatencyInSamples());
        auto a = mix, b = mix;
        int s = 0, blockIndex = 0;
        bool sameUp = true, sameDown = true;
        while (s < mix.getNumSamples())
        {
            static const int sizes[] = { 512, 333, 7, 1, 64, 511 };
            const int n = std::min (sizes[blockIndex++ % 6], mix.getNumSamples() - s);
            float* ca[2] = { a.getWritePointer (0) + s, a.getWritePointer (1) + s };
            float* cb[2] = { b.getWritePointer (0) + s, b.getWritePointer (1) + s };
            juce::dsp::AudioBlock<float> ba (ca, 2, (size_t) n), bb (cb, 2, (size_t) n);
            auto ua = ref.processSamplesUp (ba);
            auto ub = fast.processSamplesUp (bb);
            for (size_t ch = 0; ch < 2; ++ch)
                for (size_t i = 0; i < ua.getNumSamples(); ++i)
                {
                    sameUp = sameUp && ua.getSample ((int) ch, (int) i) == ub.getSample ((int) ch, (int) i);
                    // a nonlinearity, so the down path sees new data
                    const float v = std::tanh (2.0f * ua.getSample ((int) ch, (int) i));
                    ua.setSample ((int) ch, (int) i, v);
                    ub.setSample ((int) ch, (int) i, v);
                }
            ref.processSamplesDown (ba);
            fast.processSamplesDown (bb);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                    sameDown = sameDown && ca[ch][i] == cb[ch][i];
            s += n;
        }
        CHECK (sameUp);
        CHECK (sameDown);
    }
}

TEST_CASE ("Saturation shape with a cached offset is bit-exact with the D-047 formula", "[dsp][saturation]")
{
    using mm::dsp::pi;
    const auto old = [] (int type, double x, double bias)
    {
        switch (type)
        {
            case 0: return std::tanh (x + bias) - std::tanh (bias);
            case 1: return (2.0 / pi) * std::atan ((pi / 2.0) * (x + bias * 0.5)) - (2.0 / pi) * std::atan ((pi / 2.0) * bias * 0.5);
            case 2:
            {
                const double v = std::clamp (x + bias * 0.5, -1.5, 1.5);
                const double b0 = std::clamp (bias * 0.5, -1.5, 1.5);
                return (v - v * v * v * (4.0 / 27.0)) - (b0 - b0 * b0 * b0 * (4.0 / 27.0));
            }
            default:
            {
                const double v = x + bias;
                const double y = v >= 0.0 ? (1.0 - std::exp (-v)) : -(1.0 - std::exp (v * 0.6)) / 0.6;
                const double y0 = bias >= 0.0 ? (1.0 - std::exp (-bias)) : -(1.0 - std::exp (bias * 0.6)) / 0.6;
                return y - y0;
            }
        }
    };
    bool same = true;
    for (int type = 0; type < 4; ++type)
        for (double bias = -0.5; bias <= 0.5; bias += 0.0625)
            for (double x = -4.0; x <= 4.0; x += 0.0137)
                same = same && mm::dsp::Saturation::shape (type, x, bias) == old (type, x, bias);
    CHECK (same);
}

TEST_CASE ("Last Stand: a gain after the limiter never lifts the true peak over the Ceiling (D-050)", "[dsp][limiter]")
{
    const double fs = 48000.0;
    for (float lastStand : { 0.0f, 3.0f, 6.0f, 12.0f })
    {
        Host h;
        for (auto* id : { "in_on", "eq_on", "mb_on", "lem_on", "bus_on", "sat_on", "st_on", "clip_on" })
            h.set (id, 0.0f);
        h.set ("lim_on", 1.0f);
        h.set ("lim_drive", 6.0f);
        h.set ("lim_ceiling", -1.0f);
        h.set ("out_gain", lastStand);
        auto out = metalMix (fs, 6.0);
        h.chain.prepare (fs, 512, false);
        mmtest::runChain (h, out, 512);
        mm::dsp::TruePeakDetector tp[2];
        float peak = 0.0f;
        for (int i = (int) fs; i < out.getNumSamples(); ++i) // after the stage has faded in
            for (int c = 0; c < 2; ++c)
                peak = std::max (peak, tp[c].process (out.getSample (c, i)));
        const double peakDb = 20.0 * std::log10 (peak);
        std::printf ("Last Stand %+.0f dB: true peak %.2f dBTP\n", lastStand, peakDb);
        CHECK (peakDb <= -1.0 + 0.1);
    }
}

TEST_CASE ("Multiband Auto Gain gives a band back its average reduction (D-050)", "[dsp][multiband]")
{
    const double fs = 48000.0;
    double level[2] {};
    for (int autoGain = 0; autoGain < 2; ++autoGain)
    {
        Host h;
        for (auto* id : { "in_on", "eq_on", "lem_on", "bus_on", "sat_on", "st_on", "clip_on", "lim_on" })
            h.set (id, 0.0f);
        h.set ("mb_on", 1.0f);
        h.set ("mb_xover_type", 0.0f); // the minimum-phase split (the linear-phase FIR is built by the processor)
        for (int b = 1; b <= mm::params::mbBands; ++b)
            h.set (mm::params::mb (b, "thr"), 0.0f);
        h.set (mm::params::mb (3, "thr"), -30.0f);
        h.set (mm::params::mb (3, "auto_gain"), (float) autoGain);
        juce::AudioBuffer<float> x (2, (int) (fs * 6.0));
        for (int i = 0; i < x.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                x.setSample (c, i, (float) (0.5 * std::sin (twoPiD * 1000.0 * i / fs)));
        h.chain.prepare (fs, 512, false);
        mmtest::runChain (h, x, 512);
        double sum = 0.0;
        const int from = (int) (fs * 4.0);
        for (int i = from; i < x.getNumSamples(); ++i)
            sum += (double) x.getSample (0, i) * x.getSample (0, i);
        level[autoGain] = 10.0 * std::log10 (sum / (x.getNumSamples() - from)) - 10.0 * std::log10 (0.125); // vs the input RMS
    }
    std::printf ("band level change: %.2f dB without auto gain, %.2f dB with\n", level[0], level[1]);
    CHECK (level[0] < -3.0);
    CHECK (std::abs (level[1]) < 1.0);
}

TEST_CASE ("Multiband B keeps the band and switches off only its compression (D-056)", "[dsp][multiband]")
{
    const double fs = 48000.0;
    double level[2] {};
    for (int bypass = 0; bypass < 2; ++bypass)
    {
        Host h;
        for (auto* id : { "in_on", "eq_on", "lem_on", "bus_on", "sat_on", "st_on", "clip_on", "lim_on" })
            h.set (id, 0.0f);
        h.set ("mb_on", 1.0f);
        h.set ("mb_xover_type", 0.0f);
        h.set (mm::params::mb (3, "thr"), -40.0f);
        h.set (mm::params::mb (3, "bypass"), (float) bypass);
        juce::AudioBuffer<float> x (2, (int) (fs * 4.0));
        for (int i = 0; i < x.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                x.setSample (c, i, (float) (0.5 * std::sin (twoPiD * 1000.0 * i / fs)));
        h.chain.prepare (fs, 512, false);
        mmtest::runChain (h, x, 512);
        double sum = 0.0;
        for (int i = (int) (fs * 2.0); i < x.getNumSamples(); ++i)
            sum += (double) x.getSample (0, i) * x.getSample (0, i);
        level[bypass] = 10.0 * std::log10 (sum / (fs * 2.0)) - 10.0 * std::log10 (0.125);
    }
    CHECK (level[0] < -3.0);                    // the band compresses
    CHECK (std::abs (level[1]) < 0.3);          // B: the band plays at its own level
}

TEST_CASE ("Solo in Multiband and Saturation is heard but the chain output (the analysis) stays the mix (D-050)", "[dsp][solo]")
{
    const double fs = 48000.0;
    const auto mix = metalMix (fs, 3.0);
    for (const char* soloId : { "mb_b1_solo", "sat_b4_solo" })
    {
        juce::AudioBuffer<float> outs[2];
        double soloEnergy = 0.0, soloLow = 0.0;
        for (int withSolo = 0; withSolo < 2; ++withSolo)
        {
            Host h;
            typicalSettings (h);
            h.set ("mb_on", 1.0f);
            h.set ("sat_on", 1.0f);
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
            juce::ignoreUnused (soloLow);
        }
        bool same = true;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < mix.getNumSamples(); ++i)
                same = same && outs[0].getSample (c, i) == outs[1].getSample (c, i);
        INFO (soloId);
        CHECK (same);              // the chain output (what the analysis hears) does not change
        CHECK (soloEnergy > 1.0); // the solo signal is there
    }
}

namespace
{
double pqToneGainDb (Host& h, double fs, double f)
{
    juce::AudioBuffer<float> x (2, (int) (fs * 0.6));
    for (int i = 0; i < x.getNumSamples(); ++i)
        for (int c = 0; c < 2; ++c)
            x.setSample (c, i, (float) (0.1 * std::sin (twoPiD * f * i / fs)));
    h.chain.prepare (fs, 512, false);
    mmtest::runChain (h, x, 512);
    double sum = 0.0;
    const int from = (int) (fs * 0.3);
    for (int i = from; i < x.getNumSamples(); ++i)
        sum += (double) x.getSample (0, i) * x.getSample (0, i);
    return 10.0 * std::log10 (sum / (x.getNumSamples() - from) / 0.005);
}

Host& pultecOnly (Host& h)
{
    for (auto* id : { "in_on", "mb_on", "lem_on", "bus_on", "sat_on", "st_on", "clip_on", "lim_on" })
        h.set (id, 0.0f);
    h.set ("eq_on", 1.0f);
    return h;
}
} // namespace

TEST_CASE ("Pultec EQ: flat with every knob at 0, boosts and cuts like the EQP-1A (D-051)", "[dsp][pultec]")
{
    const double fs = 48000.0;
    {
        Host h;
        pultecOnly (h);
        for (double f : { 40.0, 100.0, 1000.0, 5000.0, 12000.0 })
        {
            const double g = pqToneGainDb (h, fs, f);
            INFO ("flat at " << f << " Hz: " << g << " dB");
            CHECK (std::abs (g) < 1.0);
        }
    }
    {
        // full low boost at 60 Hz: a large shelf boost at the bottom, nothing at 1 kHz
        Host h;
        pultecOnly (h);
        h.set ("pq_lo_freq", 2.0f);
        h.set ("pq_lo_boost", 10.0f);
        const double lo = pqToneGainDb (h, fs, 30.0), mid = pqToneGainDb (h, fs, 1000.0);
        INFO ("low boost: " << lo << " dB at 30 Hz, " << mid << " dB at 1 kHz");
        CHECK (lo > 8.0);
        CHECK (std::abs (mid) < 1.0);
    }
    {
        // low-end trick at 30 Hz: boost and atten together, a bump at the bottom and a dip above
        Host h;
        pultecOnly (h);
        h.set ("pq_lo_freq", 1.0f);
        h.set ("pq_lo_boost", 10.0f);
        h.set ("pq_lo_atten", 10.0f);
        const double bump = pqToneGainDb (h, fs, 40.0), dip = pqToneGainDb (h, fs, 200.0);
        INFO ("trick: " << bump << " dB at 40 Hz, " << dip << " dB at 200 Hz");
        CHECK (bump > dip + 2.0);
    }
    {
        // high boost at 10 kHz and high atten at 5 kHz
        Host h;
        pultecOnly (h);
        h.set ("pq_hi_freq", 4.0f);
        h.set ("pq_hi_boost", 10.0f);
        CHECK (pqToneGainDb (h, fs, 10000.0) > 8.0);
        Host h2;
        pultecOnly (h2);
        h2.set ("pq_hi_atten_freq", 0.0f);
        h2.set ("pq_hi_atten", 10.0f);
        CHECK (pqToneGainDb (h2, fs, 12000.0) < -6.0);
    }
    // the measured response for the UI agrees with the processed tone
    mm::dsp::PultecEq::Settings s;
    s.loFreq = 2;
    s.loBoost = 10.0f;
    const auto r = mm::dsp::PultecEq::responseDb (s, { 30.0, 1000.0 });
    CHECK (r[0] > 8.0f);
    CHECK (std::abs (r[1]) < 1.0f);
}

TEST_CASE ("Pultec EQ: dB per knob position (table)", "[.bench]")
{
    using P = mm::dsp::PultecEq::Part;
    std::vector<double> fr;
    for (int i = 0; i <= 400; ++i)
        fr.push_back (20.0 * std::pow (1000.0, i / 400.0));
    for (int k = 1; k <= 10; ++k)
    {
        mm::dsp::PultecEq::Settings s;
        s.loFreq = 2;
        s.hiFreq = 4;
        s.hiAttenFreq = 2;
        s.loBoost = s.loAtten = s.hiBoost = s.hiAtten = (float) k;
        const auto lb = mm::dsp::PultecEq::responseDb (s, fr, P::lowBoost), la = mm::dsp::PultecEq::responseDb (s, fr, P::lowAtten);
        const auto hb = mm::dsp::PultecEq::responseDb (s, fr, P::highBoost), ha = mm::dsp::PultecEq::responseDb (s, fr, P::highAtten);
        std::printf ("%2d: low boost %+5.1f  low atten %+5.1f  high boost %+5.1f  high atten %+5.1f dB\n", k, *std::max_element (lb.begin(), lb.end()),
                     *std::min_element (la.begin(), la.end()), *std::max_element (hb.begin(), hb.end()), *std::min_element (ha.begin(), ha.end()));
    }
}

TEST_CASE ("Bus Comp ratio takes only 1.2, 1.5, 2, 3 and 4 (D-052)", "[state][buscomp]")
{
    Host h;
    auto* prm = h.apvts.getParameter ("bus_ratio_v");
    REQUIRE (prm != nullptr);
    const float allowed[] = { 1.2f, 1.5f, 2.0f, 3.0f, 4.0f };
    for (int i = 0; i <= 100; ++i)
    {
        prm->setValueNotifyingHost ((float) i / 100.0f);
        const float v = h.get ("bus_ratio_v");
        bool ok = false;
        for (float a : allowed)
            ok = ok || std::abs (v - a) < 1.0e-4f;
        INFO ("normalised " << i / 100.0 << " gives " << v);
        CHECK (ok);
    }
    h.set ("bus_ratio_v", 1.8f);
    CHECK (h.get ("bus_ratio_v") == Approx (2.0f));
    h.set ("bus_ratio_v", 3.4f);
    CHECK (h.get ("bus_ratio_v") == Approx (3.0f));
    CHECK (prm->getText (prm->convertTo0to1 (2.0f), 20) == "2:1");
    CHECK (prm->getText (prm->convertTo0to1 (1.2f), 20) == "1.2:1");
}

TEST_CASE ("Low-End Mono solo is heard, the chain output stays the mix (D-052)", "[dsp][solo]")
{
    const double fs = 48000.0;
    const auto mix = metalMix (fs, 3.0);
    juce::AudioBuffer<float> outs[2];
    double lowTap = 0.0, highTap = 0.0;
    for (int withSolo = 0; withSolo < 2; ++withSolo)
    {
        Host h;
        h.set ("lem_on", 1.0f);
        h.set ("lem_mono_freq", 120.0f);
        h.set ("lem_mono_solo", (float) withSolo);
        auto out = mix;
        h.chain.prepare (fs, 512, false);
        for (int st = 0; st < out.getNumSamples(); st += 512)
        {
            const int n = std::min (512, out.getNumSamples() - st);
            float* ch[2] = { out.getWritePointer (0) + st, out.getWritePointer (1) + st };
            juce::AudioBuffer<float> view (ch, 2, n);
            h.chain.process (view);
            CHECK (h.chain.soloActive() == (withSolo == 1));
            if (withSolo == 1 && st > (int) fs)
            {
                // the solo has the low end, not the cymbals: compare energy of the tap with its own
                // first difference (high frequencies make the difference large)
                const float* t = h.chain.soloOut().getReadPointer (0);
                for (int i = 1; i < n; ++i)
                {
                    lowTap += (double) t[i] * t[i];
                    highTap += (double) (t[i] - t[i - 1]) * (t[i] - t[i - 1]);
                }
            }
        }
        outs[withSolo] = out;
    }
    bool same = true;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < mix.getNumSamples(); ++i)
            same = same && outs[0].getSample (c, i) == outs[1].getSample (c, i);
    CHECK (same);
    CHECK (lowTap > 1.0);
    CHECK (highTap < 0.01 * lowTap); // mostly below 120 Hz
}

TEST_CASE ("Pultec low cut and high cut after the EQ (D-054)", "[dsp][pultec]")
{
    const double fs = 48000.0;
    const auto tone = [&] (double hz)
    {
        juce::AudioBuffer<float> b (2, (int) fs);
        for (int i = 0; i < b.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                b.setSample (c, i, (float) (0.25 * std::sin (twoPiD * hz * i / fs)));
        return b;
    };
    const auto levelAfter = [&] (double hz, float lowCut, float highCut)
    {
        mm::dsp::PultecEq eq;
        eq.settings.lowCutHz = lowCut;
        eq.settings.highCutHz = highCut;
        eq.prepare ({ fs, 512 });
        auto b = tone (hz);
        for (int st = 0; st < b.getNumSamples(); st += 512)
            eq.process (b.getWritePointer (0) + st, b.getWritePointer (1) + st, std::min (512, b.getNumSamples() - st));
        float peak = 0.0f;
        for (int i = b.getNumSamples() / 2; i < b.getNumSamples(); ++i)
            peak = std::max (peak, std::abs (b.getSample (0, i)));
        return 20.0 * std::log10 (peak / 0.25);
    };
    CHECK (levelAfter (30.0, 10.0f, 22000.0f) == Approx (0.0).margin (0.3));  // both Off
    CHECK (levelAfter (30.0, 120.0f, 22000.0f) < -20.0);                      // 12 dB/oct, two octaves
    CHECK (levelAfter (1000.0, 120.0f, 22000.0f) == Approx (0.0).margin (0.3));
    CHECK (levelAfter (16000.0, 10.0f, 4000.0f) < -20.0);
    CHECK (levelAfter (1000.0, 10.0f, 4000.0f) == Approx (0.0).margin (0.5));
    const auto* lc = mm::params::find ("pq_lowcut");
    REQUIRE (lc != nullptr);
    CHECK (mm::params::formatValue (*lc, 10.0f) == "Off");
    CHECK (mm::params::formatValue (*mm::params::find ("pq_highcut"), 22000.0f) == "Off");
    CHECK (mm::params::formatValue (*lc, 30.0f) == "30 Hz");
}

// ---- Audit of the tonal balance measurement and the tooltip numbers (hidden: "[.audit]") ----------
namespace
{
/** Noise with a power slope of -4.5 dB/oct (the default target), shaped in the frequency domain. */
juce::AudioBuffer<float> slopedNoise (double fs, double loHz, int seed)
{
    constexpr int order = 20, n = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> buf ((size_t) (2 * n), 0.0f);
    juce::Random random (seed);
    const double a = 4.5 / (10.0 * std::log10 (2.0));
    for (int k = 1; k < n / 2; ++k)
    {
        const double f = k * fs / n;
        if (f < loHz || f > 0.45 * fs)
            continue;
        const double mag = std::pow (f, -a / 2.0), ph = random.nextDouble() * twoPiD;
        buf[(size_t) (2 * k)] = (float) (mag * std::cos (ph));
        buf[(size_t) (2 * k + 1)] = (float) (mag * std::sin (ph));
    }
    fft.performRealOnlyInverseTransform (buf.data());
    double rms = 0.0;
    for (int i = 0; i < n; ++i)
        rms += (double) buf[(size_t) i] * buf[(size_t) i];
    rms = std::sqrt (rms / n);
    juce::AudioBuffer<float> b (2, n);
    for (int i = 0; i < n; ++i)
    {
        const float v = (float) (0.1 * buf[(size_t) i] / rms);
        b.setSample (0, i, v);
        b.setSample (1, i, v);
    }
    return b;
}

std::array<double, 6> tonalOf (const juce::AudioBuffer<float>& b, double fs, int order)
{
    mm::analysis::TapAnalyzer t;
    t.setLightweight (true);
    t.prepare (fs, order);
    for (int st = 0; st < b.getNumSamples(); st += 4096)
    {
        const int n = std::min (4096, b.getNumSamples() - st);
        t.process (b.getReadPointer (0) + st, b.getReadPointer (1) + st, n);
    }
    return t.tonalIntegrated();
}
} // namespace

TEST_CASE ("Audit: tonal balance measurement", "[.audit]")
{
    const char* names[] = { "Sub", "Bass", "Low-mid", "Mid", "Presence", "Air" };
    std::printf ("\nA. Noise with a -4.5 dB/oct slope: reading at 44.1 / 96 kHz minus 48 kHz, and with the display FFT 4096 / 16384 minus 8192, dB\n");
    for (double lo : { 10.0, 20.0 })
    {
        const auto ref = tonalOf (slopedNoise (48000.0, lo, 3), 48000.0, 13);
        std::printf ("  content from %2.0f Hz, 48 kHz absolute:", lo);
        for (int b = 0; b < 6; ++b)
            std::printf (" %s %+6.2f", names[b], ref[(size_t) b]);
        std::printf ("\n");
        for (double fs : { 44100.0, 96000.0 })
        {
            const auto t = tonalOf (slopedNoise (fs, lo, 3), fs, 13);
            std::printf ("  fs %6.0f:", fs);
            for (int b = 0; b < 6; ++b)
                std::printf (" %s %+5.2f", names[b], t[(size_t) b] - ref[(size_t) b]);
            std::printf ("\n");
        }
        for (int order : { 12, 14 })
        {
            const auto t = tonalOf (slopedNoise (48000.0, lo, 3), 48000.0, order);
            std::printf ("  FFT %5d:", 1 << order);
            for (int b = 0; b < 6; ++b)
                std::printf (" %s %+5.2f", names[b], t[(size_t) b] - ref[(size_t) b]);
            std::printf ("\n");
        }
    }

    std::printf ("\nC. One note (sine), 48 kHz: share of its power counted in its own band (percent)\n");
    for (double hz : { 22.0, 41.2, 55.0, 58.0, 61.7, 65.4, 140.0, 146.8, 155.0, 245.0, 255.0, 470.0, 523.0, 1950.0, 2050.0 })
    {
        int own = 0;
        while (own < 5 && hz >= mm::analysis::tonalEdges[own + 1])
            ++own;
        juce::AudioBuffer<float> sn (2, (int) (48000.0 * 8.0));
        for (int i = 0; i < sn.getNumSamples(); ++i)
        {
            const float v = (float) (0.3 * std::sin (twoPiD * hz * i / 48000.0));
            sn.setSample (0, i, v);
            sn.setSample (1, i, v);
        }
        const auto t = tonalOf (sn, 48000.0, 13);
        double sum = 0.0;
        for (double v : t)
            sum += std::pow (10.0, v / 10.0);
        std::printf ("  %6.1f Hz (%-8s): %5.1f%%\n", hz, names[own], 100.0 * std::pow (10.0, t[(size_t) own] / 10.0) / sum);
    }

    std::printf ("\nD. Rumble: a 15 Hz sine added to the noise: change, dB\n");
    {
        auto noise = slopedNoise (48000.0, 20.0, 5);
        const auto clean = tonalOf (noise, 48000.0, 13);
        for (int i = 0; i < noise.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                noise.setSample (c, i, noise.getSample (c, i) + (float) (0.1 * std::sin (twoPiD * 15.0 * i / 48000.0)));
        const auto t = tonalOf (noise, 48000.0, 13);
        std::printf ("  ");
        for (int b = 0; b < 6; ++b)
            std::printf (" %s %+5.2f", names[b], t[(size_t) b] - clean[(size_t) b]);
        std::printf ("\n");
    }

    std::printf ("\nF. Coupling: a 45 Hz sine added to the metal-like mix (Sub up): change of every band, dB\n");
    {
        auto mix = metalMix (48000.0, 20.0);
        const auto before = tonalOf (mix, 48000.0, 13);
        for (int i = 0; i < mix.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                mix.setSample (c, i, mix.getSample (c, i) + (float) (0.25 * std::sin (twoPiD * 45.0 * i / 48000.0)));
        const auto after = tonalOf (mix, 48000.0, 13);
        std::printf ("  ");
        for (int b = 0; b < 6; ++b)
            std::printf (" %s %+5.2f", names[b], after[(size_t) b] - before[(size_t) b]);
        std::printf ("\n");
    }
}

TEST_CASE ("Audit: Pultec numbers in the tooltips", "[.audit]")
{
    using P = mm::dsp::PultecEq;
    const std::vector<double> freqs { 20, 30, 40, 60, 100, 150, 200, 300, 1000, 3000, 5000, 8000, 10000, 12000, 16000, 20000 };
    const auto line = [&] (const char* what, const P::Settings& s, P::Part part)
    {
        const auto r = P::responseDb (s, freqs, part);
        std::printf ("  %-28s", what);
        for (size_t k = 0; k < freqs.size(); ++k)
            std::printf (" %5.0f:%+5.1f", freqs[k], r[k]);
        std::printf ("\n");
    };
    std::printf ("\nPultec response, dB at Hz\n");
    for (float v : { 2.0f, 3.0f, 4.0f, 10.0f })
    {
        P::Settings s;
        s.loFreq = 2;
        s.loBoost = v;
        line (("Low boost 60 Hz " + juce::String (v, 0)).toRawUTF8(), s, P::Part::lowBoost);
    }
    for (float v : { 2.0f, 4.0f })
    {
        P::Settings s;
        s.loFreq = 2;
        s.loAtten = v;
        line (("Low atten 60 Hz " + juce::String (v, 0)).toRawUTF8(), s, P::Part::lowAtten);
    }
    for (auto [b, at] : { std::pair { 4.0f, 2.0f }, std::pair { 4.0f, 4.0f }, std::pair { 6.0f, 4.0f } })
    {
        P::Settings s;
        s.loFreq = 2;
        s.loBoost = b;
        s.loAtten = at;
        line (("Low trick 60 Hz B" + juce::String (b, 0) + " A" + juce::String (at, 0)).toRawUTF8(), s, P::Part::all);
    }
    for (float v : { 2.0f, 3.0f, 4.0f })
    {
        P::Settings s;
        s.hiFreq = 4;
        s.hiBoost = v;
        line (("High boost 10k bw 5, " + juce::String (v, 0)).toRawUTF8(), s, P::Part::highBoost);
    }
    for (float v : { 2.0f, 3.0f, 10.0f })
        for (int af : { 0, 2 })
        {
            P::Settings s;
            s.hiAttenFreq = af;
            s.hiAtten = v;
            line (("High atten " + juce::String (af == 0 ? "5k " : "20k ") + juce::String (v, 0)).toRawUTF8(), s, P::Part::highAtten);
        }
}

TEST_CASE ("Audit: the Limiter switched on with its defaults", "[.audit]")
{
    const double fs = 48000.0;
    for (double peakDb : { -12.0, -3.0, 0.0 })
    {
        juce::AudioBuffer<float> outs[2];
        auto mix = metalMix (fs, 6.0);
        mix.applyGain ((float) std::pow (10.0, peakDb / 20.0) / std::max (1.0e-6f, mix.getMagnitude (0, mix.getNumSamples())));
        for (int on = 0; on < 2; ++on)
        {
            Host h;
            for (auto* id : { "in_on", "eq_on", "mb_on", "lem_on", "bus_on", "sat_on", "st_on", "clip_on" })
                h.set (id, 0.0f);
            h.set ("lim_on", (float) on);
            auto x = mix;
            h.chain.prepare (fs, 512, false);
            mmtest::runChain (h, x, 512);
            outs[on] = x;
        }
        double diff = 0.0, ref = 0.0;
        for (int c = 0; c < 2; ++c)
            for (int i = (int) fs; i < mix.getNumSamples(); ++i)
            {
                const double d = outs[1].getSample (c, i) - outs[0].getSample (c, i);
                diff += d * d;
                ref += (double) outs[0].getSample (c, i) * outs[0].getSample (c, i);
            }
        std::printf ("input peak %+5.1f dBFS: limiter on vs off, difference %.1f dB below the signal\n", peakDb, 10.0 * std::log10 (ref / std::max (1.0e-30, diff)));
    }
}
