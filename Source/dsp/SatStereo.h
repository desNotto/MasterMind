#pragma once

#include "dsp/Module.h"
#include "dsp/Oversampler.h"

#include <array>
#include <vector>

namespace mm::dsp
{
/** 4.6 Three-band oversampled saturation. */
class Saturation final : public Module
{
public:
    struct Band
    {
        float driveDb = 0.0f;
        int type = 0; // Tube, Tape, Transformer, Diode
        float bias = 0.0f, mix = 1.0f, outDb = 0.0f;
        bool solo = false, mute = false; // D-032: listen to one band; D-058: mute = the band without saturation
    };
    /** Six bands at the limits of the tonal balance (D-047): Sub, Bass, Low-mid, Mid, Presence, Air. */
    static constexpr int numBands = 6;
    static constexpr std::array<double, numBands - 1> edges { 60.0, 150.0, 500.0, 2000.0, 6000.0 };
    struct Settings
    {
        std::array<Band, numBands> bands;
    } settings;

    void prepare (const Context& ctx) override;
    void reset() override;
    void process (float* left, float* right, int numSamples) noexcept override;
    int latency() const noexcept override { return os.latency(); }

    void setHighQuality (bool high) noexcept
    {
        os.setUseHigh (high);
        osTap.setUseHigh (high);
    }
    bool soloTap (const float*& left, const float*& right) const noexcept override
    {
        left = tap.getReadPointer (0);
        right = tap.getReadPointer (1);
        return tapActive;
    }

    static double shape (int type, double x, double bias) noexcept;
    /** D-049: the part of shape() that depends only on the bias (it is subtracted so that 0 stays 0);
        shapeWith (type, x, bias, shapeOffset (type, bias)) == shape (type, x, bias), bit for bit. */
    static double shapeOffset (int type, double bias) noexcept;
    static double shapeWith (int type, double x, double bias, double offset) noexcept;

    /** Peak of the band signal (linear, before the drive) in the last block, for the transfer curve. */
    float bandPeak (int band) const noexcept { return peakMeters[(size_t) band].get(); }

private:
    void updateSplit (double osRate) noexcept;

    double fs = 48000.0;
    int maxBlock = 512;
    DualOversampler os;
    // D-050 solo listen: the soloed bands at the top rate, brought down by a second oversampler
    DualOversampler osTap;
    juce::AudioBuffer<float> tap;
    std::array<Biquad, 2> tapDc;
    bool tapActive = false;
    double lastRate = 0.0;
    // D-049: both channels side by side (bit-exact with one filter set per channel)
    std::array<StereoLinkwitzRiley, numBands - 1> split;
    // allpass compensation: band k passes the allpass of every later split j > k
    std::array<std::array<StereoCascade, numBands - 1>, numBands - 1> ap;
    std::array<Biquad, 2> dc;
    struct BandRamp
    {
        Ramp drive, mix, out, bias, level, solo; // level: 1 saturated, 0 clean (mute); solo: solo-listen gain; ramped (no clicks)
    };
    std::array<BandRamp, numBands> ramps;
    std::array<Meter, numBands> peakMeters;
};

/** 4.7 Width per band, mid/side balance and the correlation guard (D-059).

    Mid and side go through the same three-band Linkwitz-Riley split (one SIMD lane each), so they
    keep the same phase. The low band (below the mono-maker frequency) passes unchanged. In the mid
    and high bands the width scales the side; the balance tilts mid against side at a constant
    loudness of those bands. The guard reads the correlation the band would have at the output and
    caps its width so the output correlation stays at or above the threshold. At neutral settings
    the module is idle and the chain passes the audio bit-exact. */
class StereoStage final : public Module
{
public:
    struct Settings
    {
        float lowSplit = 120.0f; // follows the mono-maker frequency
        float split = 4000.0f;
        float midWidth = 1.0f, highWidth = 1.0f; // 0..2
        float balanceDb = 0.0f;
        bool guardOn = false;
        float guardThreshold = 0.0f;
        float lrBalanceDb = 0.0f;               // D-060: positive = right louder, mid and high bands only
        bool soloMid = false, soloHigh = false; // D-060: listen to the side of a band (ears only)
    } settings;

    void prepare (const Context& ctx) override;
    void reset() override;
    void process (float* left, float* right, int numSamples) noexcept override;
    bool idle() const noexcept override
    {
        return settings.midWidth == 1.0f && settings.highWidth == 1.0f && settings.balanceDb == 0.0f && ! settings.guardOn
               && settings.lrBalanceDb == 0.0f && ! settings.soloMid && ! settings.soloHigh;
    }
    /** D-050 / D-060: the side of the soloed bands (the same signal in both channels). The module
        output stays the whole mix, so the analysis (tonal balance, meters) never hears the solo. */
    bool soloTap (const float*& left, const float*& right) const noexcept override
    {
        left = tap.data();
        right = tap.data();
        return tapActive;
    }

    /** Width kept by the guard per band (0..1, 1 = no reduction; band 0 is never guarded). */
    float guardFactor (int band) const noexcept { return guardMeters[(size_t) band].get(); }
    /** Output correlation of a band (1 = mid, 2 = high). */
    float bandCorrelation (int band) const noexcept { return corrMeters[(size_t) band].get(); }
    /** Lowest output correlation of the mid and high bands. */
    float guardCorrelation() const noexcept { return std::min (corrMeters[1].get(), corrMeters[2].get()); }

    /** Output correlation of a band with mid energy a, side energy b and mid*side product c when
        the side is scaled by k. */
    static double scaledCorrelation (double a, double b, double c, double k) noexcept;
    /** Largest side scale (0..kMax) that keeps scaledCorrelation at or above the threshold. */
    static double guardLimit (double a, double b, double c, double kMax, double threshold) noexcept;

private:
    void updateSplits (double lo, double hi) noexcept;
    void controlUpdate (int samples) noexcept;

    double fs = 48000.0;
    StereoLinkwitzRiley loSplit, hiSplit; // lane 0 = mid, lane 1 = side
    StereoCascade lowAp;                   // the low band gets the phase of the high split
    FreqRamp lowFreq, highFreq;
    Ramp midW, highW, bal, lrBal;

    // smoothed energies per band (1 = mid, 2 = high): mid, side, mid*side
    std::array<double, 3> eM {}, eS {}, eMS {};
    // slow energies of the upper bands for the balance loudness: mid, side after the width
    double eUpM = 0.0, eUpS = 0.0;
    std::array<double, 3> guard { 1.0, 1.0, 1.0 }, guardTarget { 1.0, 1.0, 1.0 };
    double gainM = 1.0, gainS = 1.0, gainMStep = 0.0, gainSStep = 0.0; // balance with compensation
    double lrA = 1.0, lrB = 0.0, lrAStep = 0.0, lrBStep = 0.0;          // L/R balance in mid/side form
    std::vector<float> tap;
    bool tapActive = false;
    double energyCoeff = 0.0, slowCoeff = 0.0, guardAtt = 0.0, guardRel = 0.0;
    std::array<Meter, 3> guardMeters, corrMeters;
};
} // namespace mm::dsp
