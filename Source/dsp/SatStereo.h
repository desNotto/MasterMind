#pragma once

#include "dsp/Module.h"
#include "dsp/Oversampler.h"

#include <array>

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

/** 4.7 Width per band, mid/side balance and the correlation guard. */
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
    } settings;

    void prepare (const Context& ctx) override;
    void reset() override;
    void process (float* left, float* right, int numSamples) noexcept override;

    /** Width reduction applied by the guard per band (0..1, 1 = no reduction), for the meter. */
    float guardFactor (int band) const noexcept { return guardMeters[(size_t) band].get(); }
    /** Lowest correlation of the guarded bands (mid, high); above 1 when the guard is off. */
    float guardCorrelation() const noexcept { return corrMeter.get(); }

private:
    void updateSplits (double lo, double hi) noexcept;

    double fs = 48000.0;
    struct ThreeWay
    {
        LinkwitzRiley lo, hi;
        Cascade ap; // compensation of the low band for the high split
    };
    std::array<ThreeWay, 2> split; // mid, side
    FreqRamp lowFreq, highFreq;
    Ramp midW, highW, bal;
    std::array<double, 3> corrLR {}, corrLL {}, corrRR {};
    std::array<double, 3> guard { 1.0, 1.0, 1.0 };
    double corrCoeff = 0.0, guardCoeff = 0.0;
    std::array<Meter, 3> guardMeters;
    Meter corrMeter;
};
} // namespace mm::dsp
