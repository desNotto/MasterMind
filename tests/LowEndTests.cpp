// The Low-End rework (D-053): Sub Synth (Kick, Follow), Bass Lift, Tighten, Harmonics characters, Delta.
#include "dsp/LowEnd.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using Catch::Approx;
using mm::dsp::LowEnd;

namespace
{
constexpr double fs = 48000.0;
constexpr double twoPi = 6.283185307179586;

struct Stereo
{
    std::vector<float> l, r;
    explicit Stereo (int n) : l ((size_t) n), r ((size_t) n) {}
    int size() const { return (int) l.size(); }
};

/** Runs the module in 512-sample blocks; returns the readouts after each block. */
std::vector<LowEnd::Readout> run (LowEnd& le, Stereo& x, std::vector<float>* tapOut = nullptr)
{
    std::vector<LowEnd::Readout> rs;
    if (tapOut != nullptr)
        tapOut->assign ((size_t) x.size(), 0.0f);
    for (int st = 0; st < x.size(); st += 512)
    {
        const int n = std::min (512, x.size() - st);
        le.process (x.l.data() + st, x.r.data() + st, n);
        rs.push_back (le.readout());
        const float *tl = nullptr, *tr = nullptr;
        if (tapOut != nullptr && le.soloTap (tl, tr))
            std::copy (tl, tl + n, tapOut->begin() + st);
    }
    return rs;
}

/** Kicks: a 55 Hz sine burst with a pitch drop, every 0.5 s. */
Stereo kicks (double seconds, double hz = 55.0)
{
    Stereo x ((int) (fs * seconds));
    double ph = 0.0;
    for (int i = 0; i < x.size(); ++i)
    {
        const double t = std::fmod (i / fs, 0.5);
        ph += twoPi * hz * (1.0 + 2.0 * std::exp (-t * 60.0)) / fs;
        const float v = (float) (0.5 * std::exp (-t * 12.0) * std::sin (ph));
        x.l[(size_t) i] = x.r[(size_t) i] = v;
    }
    return x;
}

Stereo sine (double seconds, double hz, double amp)
{
    Stereo x ((int) (fs * seconds));
    for (int i = 0; i < x.size(); ++i)
        x.l[(size_t) i] = x.r[(size_t) i] = (float) (amp * std::sin (twoPi * hz * i / fs));
    return x;
}

/** Amplitude of one frequency in a mono signal (single-bin DFT) over [from, to). */
double toneLevel (const std::vector<float>& v, double hz, int from, int to)
{
    double re = 0.0, im = 0.0;
    for (int i = from; i < to; ++i)
    {
        re += v[(size_t) i] * std::cos (twoPi * hz * i / fs);
        im += v[(size_t) i] * std::sin (twoPi * hz * i / fs);
    }
    return 2.0 * std::sqrt (re * re + im * im) / (to - from);
}

std::unique_ptr<LowEnd> make()
{
    auto le = std::make_unique<LowEnd>();
    le->prepare ({ fs, 512 });
    return le;
}
} // namespace

TEST_CASE ("Low-End defaults leave the new stages out (D-053)", "[dsp][lowend]")
{
    auto lep = make();
    auto& le = *lep;
    le.settings.monoOn = false;
    le.reset();
    auto x = kicks (1.0);
    const auto in = x;
    const auto rs = run (le, x);
    // the mono maker off: only its Linkwitz-Riley allpass on the mid, no gain change
    double ein = 0.0, eout = 0.0;
    for (int i = 0; i < x.size(); ++i)
    {
        ein += (double) in.l[(size_t) i] * in.l[(size_t) i];
        eout += (double) x.l[(size_t) i] * x.l[(size_t) i];
    }
    CHECK (eout == Approx (ein).epsilon (0.02));
    CHECK (rs.back().subDb < -99.0f);
    CHECK (rs.back().liftNowDb == 0.0f);
    CHECK (rs.back().tightGrDb == 0.0f);
}

TEST_CASE ("Sub Synth Kick fires on kicks at the Tune frequency and measures the kick", "[dsp][lowend]")
{
    auto lep = make();
    auto& le = *lep;
    le.settings.monoOn = false;
    le.settings.subOn = true;
    le.settings.subMode = 0;
    le.settings.subAmount = 1.0f;
    le.settings.subTune = 40.0f;
    le.reset();
    auto x = kicks (4.0);
    const auto in = x;
    const auto rs = run (le, x);
    const int fired = (int) std::count_if (rs.begin(), rs.end(), [] (const auto& r) { return r.kickFired; });
    CHECK (fired >= 7); // 8 kicks in 4 s
    CHECK (fired <= 9);
    // the added signal is a 40 Hz tone
    // the allpass of the mono maker (off) changes the phase: compare the 40 Hz content, not samples
    const double at40 = toneLevel (x.l, 40.0, (int) fs, x.size()), at40in = toneLevel (in.l, 40.0, (int) fs, x.size());
    CHECK (at40 > 1.5 * at40in);
    float loudest = -100.0f;
    for (const auto& r : rs)
        loudest = std::max (loudest, r.subDb);
    CHECK (loudest > -12.0f);
    // the measured kick fundamental: the tail of the kick is 55 Hz
    CHECK (rs.back().kickHz == Approx (55.0f).margin (6.0f));
    for (float v : x.l)
        CHECK_FALSE (std::isnan (v));
}

TEST_CASE ("Sub Synth Follow plays the bass note and the octave below", "[dsp][lowend]")
{
    for (int octave = 0; octave < 2; ++octave)
    {
        auto lep = make();
        auto& le = *lep;
        le.settings.monoOn = false;
        le.settings.subOn = true;
        le.settings.subMode = 1;
        le.settings.subAmount = 1.0f;
        le.settings.subOctave = octave == 1;
        le.reset();
        auto x = sine (3.0, 82.4, 0.3); // E2
        const auto in = x;
        const auto rs = run (le, x);
        CHECK (rs.back().followHz == Approx (82.4f).margin (1.5f));
        CHECK (rs.back().subDb > -20.0f);
        if (octave == 1)
            CHECK (toneLevel (x.l, 41.2, (int) (2.0 * fs), x.size()) > 0.05); // the input has no 41 Hz
        else
            CHECK (toneLevel (x.l, 41.2, (int) (2.0 * fs), x.size()) < 0.01);
        juce::ignoreUnused (in);
    }
}

TEST_CASE ("Sub Synth Follow stays quiet on noise", "[dsp][lowend]")
{
    auto lep = make();
    auto& le = *lep;
    le.settings.monoOn = false;
    le.settings.subOn = true;
    le.settings.subMode = 1;
    le.settings.subAmount = 1.0f;
    le.reset();
    Stereo x ((int) (fs * 2.0));
    juce::Random random (3);
    for (int i = 0; i < x.size(); ++i)
        x.l[(size_t) i] = x.r[(size_t) i] = 0.3f * (random.nextFloat() * 2.0f - 1.0f);
    const auto rs = run (le, x);
    float worst = -100.0f;
    for (size_t k = rs.size() / 2; k < rs.size(); ++k)
        worst = std::max (worst, rs[k].subDb);
    CHECK (worst < -20.0f);
}

TEST_CASE ("Bass Lift raises the low end, less on a loud note", "[dsp][lowend]")
{
    auto lep = make();
    auto& le = *lep;
    le.settings.monoOn = false;
    le.settings.liftDb = 6.0f;
    le.settings.liftFreq = 110.0f;
    le.reset();
    auto x = sine (3.0, 50.0, 0.1);
    const auto rs = run (le, x);
    const double gain = toneLevel (x.l, 50.0, (int) (2.0 * fs), x.size()) / 0.1;
    CHECK (gain > std::pow (10.0, 4.0 / 20.0));
    CHECK (rs.back().liftNowDb == Approx (6.0f).margin (0.2f));
    // a note 12 dB over the 2 s average gets less lift
    auto y = sine (2.25, 50.0, 0.1);
    for (int i = (int) (2.0 * fs); i < y.size(); ++i)
        y.l[(size_t) i] = y.r[(size_t) i] *= 4.0f;
    const auto rs2 = run (le, y);
    CHECK (rs2.back().liftNowDb < 4.0f);
    CHECK (rs2.back().liftNowDb >= 6.0f * 0.35f - 0.1f);
}

TEST_CASE ("Tighten turns the low peaks down, not a steady note", "[dsp][lowend]")
{
    auto lep = make();
    auto& le = *lep;
    le.settings.monoOn = false;
    le.settings.tightAmount = 1.0f;
    le.reset();
    auto steady = sine (3.0, 60.0, 0.3);
    const auto rsSteady = run (le, steady);
    CHECK (rsSteady.back().tightGrDb > -0.5f);
    auto x = kicks (4.0);
    const auto rs = run (le, x);
    float most = 0.0f;
    for (const auto& r : rs)
        most = std::min (most, r.tightGrDb);
    CHECK (most < -2.0f);
    CHECK (most >= -12.0f);
}

TEST_CASE ("Harmonics characters and tone add harmonics and stay finite", "[dsp][lowend]")
{
    for (int ch = 0; ch < LowEnd::numChars; ++ch)
        for (float tone : { -1.0f, 0.0f, 1.0f })
        {
            auto lep = make();
            auto& le = *lep;
            le.settings.monoOn = false;
            le.settings.trOn = true;
            le.settings.trAmount = 1.0f;
            le.settings.harmChar = ch;
            le.settings.harmTone = tone;
            le.reset();
            auto x = sine (1.5, 55.0, 0.25);
            run (le, x);
            const double h2 = toneLevel (x.l, 110.0, (int) fs, x.size());
            const double h3 = toneLevel (x.l, 165.0, (int) fs, x.size());
            CHECK (h2 + h3 > 0.005);
            for (float v : x.l)
                REQUIRE (std::isfinite (v));
        }
}

TEST_CASE ("Low-End Delta plays only what the new stages add", "[dsp][lowend]")
{
    auto lep = make();
    auto& le = *lep;
    le.settings.delta = true;
    le.reset();
    auto x = kicks (1.0);
    std::vector<float> tap;
    run (le, x, &tap);
    double e = 0.0;
    for (float v : tap)
        e += (double) v * v;
    CHECK (e < 1.0e-12); // nothing on: nothing to hear

    le.settings.subOn = true;
    le.settings.subAmount = 1.0f;
    auto y = kicks (2.0);
    run (le, y, &tap);
    e = 0.0;
    for (float v : tap)
        e += (double) v * v;
    CHECK (e > 1.0);
    CHECK (toneLevel (tap, 45.0, (int) fs, (int) tap.size()) > 0.005); // decaying bursts on half the time
}

TEST_CASE ("Low-End spectrum FIFO delivers the low band in and out", "[dsp][lowend]")
{
    auto lep = make();
    auto& le = *lep;
    le.settings.monoOn = false;
    le.settings.liftDb = 6.0f;
    le.reset();
    auto x = sine (2.0, 60.0, 0.2);
    run (le, x);
    std::vector<float> in (8192), out (8192);
    const int n = le.readSpectrumInput (in.data(), out.data(), 8192);
    CHECK (n == Approx (2.0 * fs / 24.0).margin (5.0));
    CHECK (le.spectrumRate() == Approx (2000.0));
    double ei = 0.0, eo = 0.0;
    for (int i = n / 2; i < n; ++i)
    {
        ei += (double) in[(size_t) i] * in[(size_t) i];
        eo += (double) out[(size_t) i] * out[(size_t) i];
    }
    CHECK (eo > 2.0 * ei); // +6 dB shelf at 60 Hz: about +5 dB
}

TEST_CASE ("Sub Synth decay follows the tempo in note values (D-054)", "[dsp][lowend]")
{
    CHECK (LowEnd::decayMsFor (0, 220.0f, 140.0f) == Approx (220.0));
    CHECK (LowEnd::decayMsFor (3, 220.0f, 120.0f) == Approx (500.0 / 3.0)); // a quarter at 120 BPM
    CHECK (LowEnd::decayMsFor (5, 220.0f, 120.0f) == Approx (125.0 / 3.0)); // a sixteenth
    CHECK (LowEnd::decayMsFor (1, 220.0f, 60.0f) == Approx (4000.0 / 3.0)); // a whole note at 60 BPM
    // a shorter note value gives a shorter sub
    double energy[2] {};
    for (int k = 0; k < 2; ++k)
    {
        auto lep = make();
        auto& le = *lep;
        le.settings.monoOn = false;
        le.settings.subOn = true;
        le.settings.subAmount = 1.0f;
        le.settings.subDecaySync = k == 0 ? 2 : 5; // 1/2, 1/16
        le.settings.bpm = 120.0f;
        le.reset();
        auto x = kicks (2.0);
        const auto in = x;
        run (le, x);
        const auto rs = le.readout();
        juce::ignoreUnused (rs);
        energy[k] = std::pow (toneLevel (x.l, 45.0, (int) fs, x.size()), 2.0);
    }
    CHECK (energy[1] < 0.5 * energy[0]);
}

TEST_CASE ("Bass Lift and Tighten switch off with their dots (D-054)", "[dsp][lowend]")
{
    auto lep = make();
    auto& le = *lep;
    le.settings.monoOn = false;
    le.settings.liftDb = 6.0f;
    le.settings.liftOn = false;
    le.settings.tightAmount = 1.0f;
    le.settings.tightOn = false;
    le.reset();
    auto x = kicks (2.0);
    const auto rs = run (le, x);
    CHECK (rs.back().liftNowDb == 0.0f);
    for (const auto& r : rs)
        CHECK (r.tightGrDb == 0.0f);
}
