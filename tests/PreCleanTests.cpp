// D-062 Pre-Clean EQ: the acceptance criteria of the user's specification.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestHost.h"
#include "dsp/Filters.h"
#include "dsp/PreClean.h"

#include <cmath>
#include <map>

using Catch::Approx;
using mm::dsp::PreClean;
using mmtest::Host;

namespace
{
constexpr double twoPi = 6.283185307179586;
constexpr double fs = 48000.0;

void onlyPreClean (Host& h)
{
    for (auto* id : { "eq_on", "mb_on", "lem_on", "bus_on", "sat_on", "st_on", "clip_on", "lim_on" })
        h.set (id, 0.0f);
    h.set ("in_on", 1.0f);
}

/** Steady-state RMS gain (dB) of the chain for a sine on L and R (sign of R: +1 mid, -1 side). */
double sineGainDb (Host& h, double freq, float rSign = 1.0f)
{
    h.chain.prepare (fs, 512, false);
    const int total = (int) fs * 2;
    juce::AudioBuffer<float> b (2, total);
    for (int i = 0; i < total; ++i)
    {
        const float x = (float) (0.25 * std::sin (twoPi * freq * i / fs));
        b.setSample (0, i, x);
        b.setSample (1, i, rSign * x);
    }
    mmtest::runChain (h, b, 512);
    double e = 0.0;
    for (int i = total / 2; i < total; ++i)
        e += (double) b.getSample (0, i) * b.getSample (0, i);
    return 10.0 * std::log10 (e / (total / 2) / (0.25 * 0.25 / 2.0));
}
} // namespace

TEST_CASE ("Pre-Clean: all cuts at 0 and Sub Freq at 18 Hz is bit-exact (D-062 acceptance 1)", "[dsp][preclean]")
{
    Host h;
    onlyPreClean (h);
    h.set ("pc_sub_freq", 18.0f);
    h.chain.prepare (fs, 512, false);
    juce::Random random (11);
    juce::AudioBuffer<float> in (2, 20000);
    mmtest::fillNoise (in, random);
    auto out = in;
    mmtest::runChain (h, out, 512);
    const int latency = h.chain.latencySamples(); // of the other modules' bypass paths; the Pre-Clean adds none
    for (int ch = 0; ch < 2; ++ch)
        for (int i = latency; i < in.getNumSamples(); ++i)
            REQUIRE (out.getSample (ch, i) == in.getSample (ch, i - latency));
}

TEST_CASE ("Pre-Clean: the bells cut by the set depth at their frequency, Q follows the depth (D-062)", "[dsp][preclean]")
{
    CHECK (PreClean::mudQ (0.0) == Approx (1.2));
    CHECK (PreClean::mudQ (-4.5) == Approx (3.5));
    CHECK (PreClean::mudQ (-9.0) == Approx (3.5));
    CHECK (PreClean::fizzQ (0.0) == Approx (1.5));
    CHECK (PreClean::fizzQ (-4.0) == Approx (4.0));
    CHECK (PreClean::mudQ (-2.25) == Approx (2.35));

    {
        Host h;
        onlyPreClean (h);
        h.set ("pc_mud_freq", 220.0f);
        h.set ("pc_mud_cut", 3.0f);
        CHECK (sineGainDb (h, 220.0) == Approx (-3.0).margin (0.1));
        Host h2;
        onlyPreClean (h2);
        h2.set ("pc_mud_freq", 220.0f);
        h2.set ("pc_mud_cut", 3.0f);
        CHECK (std::abs (sineGainDb (h2, 1500.0)) < 0.15); // the body of the track stays
    }
    {
        Host h;
        onlyPreClean (h);
        h.set ("pc_fizz_freq", 3600.0f);
        h.set ("pc_fizz_cut", 4.0f);
        CHECK (sineGainDb (h, 3600.0) == Approx (-4.0).margin (0.1));
    }
    // the parameter ranges are the hard limits of the specification
    const auto* mudCut = mm::params::find ("pc_mud_cut");
    const auto* fizzCut = mm::params::find ("pc_fizz_cut");
    REQUIRE (mudCut != nullptr);
    REQUIRE (fizzCut != nullptr);
    CHECK (mudCut->minValue == 0.0f);
    CHECK (mudCut->maxValue == 4.5f);
    CHECK (fizzCut->maxValue == 4.0f);
    CHECK (mm::params::find ("pc_mud_freq")->minValue == 130.0f);
    CHECK (mm::params::find ("pc_mud_freq")->maxValue == 450.0f);
    CHECK (mm::params::find ("pc_fizz_freq")->minValue == 2200.0f);
    CHECK (mm::params::find ("pc_fizz_freq")->maxValue == 6500.0f);
    CHECK (mm::params::find ("pc_sub_freq")->defaultValue == 24.0f);
    CHECK (mm::params::formatValue (*mudCut, 2.5f) == juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) + "2.5 dB");
    CHECK (mm::params::formatValue (*mudCut, 0.0f) == "0.0 dB");

    // the response used by the UI matches the filters
    PreClean::Settings s;
    s.mudFreq = 220.0f;
    s.mudCut = -3.0f;
    s.subFreq = 18.0f;
    CHECK (PreClean::responseDb (s, fs, 220.0) == Approx (-3.0).margin (0.02));
}

TEST_CASE ("Pre-Clean: Sub Clean is a 12 dB/oct Butterworth high-pass (D-062)", "[dsp][preclean]")
{
    Host h;
    onlyPreClean (h);
    h.set ("pc_sub_freq", 30.0f);
    CHECK (sineGainDb (h, 30.0) == Approx (-3.01).margin (0.1));
    Host h2;
    onlyPreClean (h2);
    h2.set ("pc_sub_freq", 30.0f);
    CHECK (sineGainDb (h2, 15.0) == Approx (-12.3).margin (0.3)); // one octave below: about -12 dB
}

TEST_CASE ("Pre-Clean: Side Low-Cut removes the low side only, the mid stays (D-062)", "[dsp][preclean]")
{
    for (float sign : { 1.0f, -1.0f })
    {
        Host h;
        onlyPreClean (h);
        h.set ("pc_sub_freq", 18.0f);
        h.set ("pc_side_lc", 1.0f);
        const double db = sineGainDb (h, 42.5, sign); // one octave below 85 Hz
        INFO ((sign > 0 ? "mid" : "side") << " " << db);
        if (sign > 0)
            CHECK (std::abs (db) < 0.2);
        else
            CHECK (db == Approx (-12.3).margin (0.4));
    }
}

TEST_CASE ("Pre-Clean: no pre-ringing; a kick-like transient keeps its attack (D-062 acceptance 3)", "[dsp][preclean]")
{
    Host h;
    onlyPreClean (h);
    h.set ("pc_sub_freq", 35.0f);
    h.set ("pc_mud_cut", 4.5f);
    h.set ("pc_fizz_cut", 4.0f);
    h.set ("pc_side_lc", 1.0f);
    h.chain.prepare (fs, 512, false);
    const int latency = h.chain.latencySamples();
    juce::AudioBuffer<float> b (2, latency + 8192);
    b.clear();
    b.setSample (0, 2000, 1.0f);
    b.setSample (1, 2000, 1.0f);
    mmtest::runChain (h, b, 512);
    const int at = 2000 + latency;
    for (int ch = 0; ch < 2; ++ch)
    {
        for (int i = 0; i < at; ++i)
            REQUIRE (b.getSample (ch, i) == 0.0f); // nothing before the transient
        // the peak of the response is the first sample (minimum phase)
        float peak = 0.0f;
        int where = -1;
        for (int i = at; i < b.getNumSamples(); ++i)
            if (std::abs (b.getSample (ch, i)) > peak)
            {
                peak = std::abs (b.getSample (ch, i));
                where = i;
            }
        CHECK (where == at);
        CHECK (peak > 0.8f);
    }
}

TEST_CASE ("Pre-Clean: turning every knob over its range is smooth (D-062 acceptance 2)", "[dsp][preclean][automation]")
{
    for (auto* id : { "pc_sub_freq", "pc_mud_freq", "pc_mud_cut", "pc_fizz_freq", "pc_fizz_cut" })
    {
        Host h;
        onlyPreClean (h);
        h.set ("pc_mud_cut", 4.5f);
        h.set ("pc_fizz_cut", 4.0f);
        const auto* spec = mm::params::find (id);
        h.set (id, spec->minValue);
        h.chain.prepare (fs, 64, false);
        const int n = 64 * 400;
        juce::AudioBuffer<float> b (2, n);
        for (int i = 0; i < n; ++i)
        {
            const float x = (float) (0.25 * std::sin (twoPi * 220.0 * i / fs) + 0.1 * std::sin (twoPi * 3600.0 * i / fs));
            b.setSample (0, i, x);
            b.setSample (1, i, x);
        }
        double worst = 0.0;
        for (int start = 0; start < n; start += 64)
        {
            // a fast jump every 50 blocks, a slow sweep in between
            const float t = (start / 64) % 50 == 0 ? (float) ((start / 64 / 50) % 2) : (float) start / (float) n;
            h.set (id, spec->minValue + t * (spec->maxValue - spec->minValue));
            float* chans[2] = { b.getWritePointer (0) + start, b.getWritePointer (1) + start };
            juce::AudioBuffer<float> view (chans, 2, 64);
            h.chain.process (view);
        }
        for (int i = 2; i < n; ++i)
            worst = std::max (worst, std::abs ((double) b.getSample (0, i) - 2.0 * b.getSample (0, i - 1) + b.getSample (0, i - 2)));
        INFO (id << " worst second difference " << worst);
        // the dry signal itself has a second difference of up to 0.1 * (2 pi 3600 / fs)^2 = 0.022
        CHECK (worst < 0.06);
    }
}

TEST_CASE ("Pre-Clean: band Solo plays a narrow band to the ears only, off returns (D-063)", "[dsp][preclean]")
{
    juce::Random random (21);
    juce::AudioBuffer<float> mix (2, 48000);
    mmtest::fillNoise (mix, random, 0.3f);
    juce::AudioBuffer<float> outs[2];
    for (int listen = 0; listen < 2; ++listen)
    {
        Host h;
        onlyPreClean (h);
        h.set ("pc_mud_cut", 2.0f);
        h.chain.prepare (fs, 512, false);
        h.set ("pc_solo_mud", (float) listen);
        auto out = mix;
        double tapE = 0.0, mixE = 0.0;
        for (int s = 0; s < out.getNumSamples(); s += 512)
        {
            const int n = std::min (512, out.getNumSamples() - s);
            float* ch[2] = { out.getWritePointer (0) + s, out.getWritePointer (1) + s };
            juce::AudioBuffer<float> view (ch, 2, n);
            h.chain.process (view);
            CHECK (h.chain.soloActive() == (listen == 1));
            if (listen == 1 && s > 4800)
                for (int i = 0; i < n; ++i)
                {
                    tapE += (double) h.chain.soloOut().getSample (0, i) * h.chain.soloOut().getSample (0, i);
                    mixE += (double) out.getSample (0, s + i) * out.getSample (0, s + i);
                }
        }
        outs[listen] = out;
        if (listen == 1)
        {
            INFO ("band energy / mix energy " << tapE / mixE);
            CHECK (tapE < 0.15 * mixE); // a narrow band of white noise
            CHECK (tapE > 0.01 * mixE);
            // released: the solo tap fades out and stops
            h.set ("pc_solo_mud", 0.0f);
            juce::AudioBuffer<float> more (2, 512);
            mmtest::fillNoise (more, random, 0.3f);
            for (int k = 0; k < 4; ++k)
                h.chain.process (more);
            CHECK_FALSE (h.chain.soloActive());
        }
    }
    // the chain output (what the analysis hears) does not change while listening
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < mix.getNumSamples(); ++i)
            REQUIRE (outs[0].getSample (c, i) == outs[1].getSample (c, i));

    // D-063: no solo by itself; the old Auto-Listen switch does nothing now
    Host h;
    onlyPreClean (h);
    h.set ("pc_mud_cut", 2.0f);
    h.set ("pc_listen", 1.0f);
    h.chain.prepare (fs, 512, false);
    auto b = mix;
    mmtest::runChain (h, b, 512);
    CHECK_FALSE (h.chain.soloActive());
    h.set ("pc_solo_fizz", 1.0f);
    mmtest::runChain (h, b, 512);
    CHECK (h.chain.soloActive());
}

TEST_CASE ("Pre-Clean: Auto Trim brings the input to -16 LUFS and then holds (D-062)", "[dsp][preclean]")
{
    for (float amp : { 0.05f, 0.6f })
    {
        Host h;
        onlyPreClean (h);
        h.set ("pc_trim_auto", 1.0f);
        h.chain.prepare (fs, 512, false);
        juce::Random random (31);
        juce::AudioBuffer<float> b (2, (int) fs * 10);
        mmtest::fillNoise (b, random, amp);
        mmtest::runChain (h, b, 512);
        const auto& pc = h.chain.getPreClean();
        const float in = pc.inputLufs();
        const float gain = pc.autoTrimDb();
        INFO ("amp " << amp << " input " << in << " LUFS, gain " << gain << " dB");
        CHECK (in + gain == Approx (-16.0f).margin (0.3f));
        // steady: another 5 s of the same material move the gain by less than 0.2 dB
        juce::AudioBuffer<float> more (2, (int) fs * 5);
        mmtest::fillNoise (more, random, amp);
        mmtest::runChain (h, more, 512);
        CHECK (std::abs (pc.autoTrimDb() - gain) < 0.2f);
        // the output reaches the target
        double e = 0.0;
        for (int i = 0; i < more.getNumSamples(); ++i)
            e += (double) more.getSample (0, i) * more.getSample (0, i);
        const double rmsDb = 10.0 * std::log10 (e / more.getNumSamples());
        const double inRmsDb = 20.0 * std::log10 (amp / std::sqrt (3.0));
        CHECK (rmsDb - inRmsDb == Approx (gain).margin (0.3));
    }
}

TEST_CASE ("Pre-Clean: old projects keep their sound (state version 4, D-062)", "[state][preclean]")
{
    std::map<juce::String, float> on { { "in_on", 1.0f }, { "hpf_on", 1.0f }, { "hpf_freq", 45.0f }, { "in_trim", -2.0f } };
    REQUIRE (mm::params::migratePreClean (on));
    CHECK (on["pc_sub_freq"] == 35.0f);
    CHECK (on["in_trim"] == -2.0f);
    CHECK (on["in_on"] == 1.0f);
    CHECK (on["pc_trim_auto"] == 0.0f);

    std::map<juce::String, float> off { { "in_on", 1.0f }, { "hpf_on", 0.0f } };
    REQUIRE (mm::params::migratePreClean (off));
    CHECK (off["pc_sub_freq"] == 18.0f); // no filter before: the neutral lowest setting

    std::map<juce::String, float> current { { "pc_sub_freq", 24.0f } };
    CHECK_FALSE (mm::params::migratePreClean (current));
}

namespace
{
/** Peak (dBFS) of the output above about 6 kHz for a 60 Hz + 250 Hz input, run in random host
    block sizes; crackle shows here because the clean output has nothing up there. */
double crackleDb (Host& h, int maxBlock, unsigned seed, double seconds = 8.0, bool randomBlocks = true, bool kernels = false)
{
    h.chain.prepare (fs, maxBlock, false);
    const int total = (int) (fs * seconds);
    juce::AudioBuffer<float> b (2, total);
    for (int i = 0; i < total; ++i)
    {
        const double t = i / fs;
        b.setSample (0, i, (float) (0.2 * std::sin (twoPi * 60.0 * t) + 0.1 * std::sin (twoPi * 250.0 * t)));
        b.setSample (1, i, (float) (0.2 * std::sin (twoPi * 60.0 * t + 0.3) + 0.1 * std::sin (twoPi * 250.0 * t + 0.5)));
    }
    juce::Random r ((juce::int64) seed);
    int nextBuild = 0;
    for (int start = 0; start < total;)
    {
        if (kernels && start >= nextBuild)
        {
            h.chain.updateLinearPhase(); // the worker thread of the plugin, every 50 ms
            nextBuild += 2400;
        }
        const int n = std::min (total - start, randomBlocks ? 1 + r.nextInt (maxBlock) : maxBlock);
        float* chans[2] = { b.getWritePointer (0) + start, b.getWritePointer (1) + start };
        juce::AudioBuffer<float> view (chans, 2, n);
        h.chain.process (view);
        start += n;
    }
    const auto hp = mm::dsp::Coeffs::highpass (fs, 6000.0, 0.54);
    const auto hp2 = mm::dsp::Coeffs::highpass (fs, 6000.0, 1.31);
    double peak = 0.0;
    for (int ch = 0; ch < 2; ++ch)
    {
        mm::dsp::Biquad a, c;
        a.setCoeffs (hp);
        c.setCoeffs (hp2);
        for (int i = 0; i < total; ++i)
        {
            const double y = c.process (a.process (b.getSample (ch, i)));
            if (i > total / 4)
                peak = std::max (peak, std::abs (y));
        }
    }
    return 20.0 * std::log10 (std::max (peak, 1.0e-12));
}
} // namespace

TEST_CASE ("Pre-Clean: no crackle with typical settings in random host block sizes", "[dsp][preclean][crackle]")
{
    Host h;
    onlyPreClean (h);
    h.set ("pc_trim_auto", 1.0f);
    h.set ("pc_sub_freq", 24.0f);
    h.set ("pc_mud_freq", 220.0f);
    h.set ("pc_mud_cut", 2.5f);
    h.set ("pc_fizz_freq", 3600.0f);
    h.set ("pc_fizz_cut", 1.8f);
    h.set ("pc_side_lc", 1.0f);
    const double db = crackleDb (h, 512, 3);
    INFO ("HF peak " << db << " dBFS");
    CHECK (db < -90.0);
}
