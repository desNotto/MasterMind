#pragma once

#include "dsp/Convolver.h"
#include "dsp/Module.h"

#include <juce_dsp/juce_dsp.h>

#include <array>

namespace mm::dsp
{
/** 4.3 Four-band dynamics (D-048: Sub, Low-mid, High-mid, Air) with Linkwitz-Riley or
    linear-phase crossovers. */
class Multiband final : public Module
{
public:
    static constexpr int numBands = 4;
    static constexpr int numXo = numBands - 1;

    struct Band
    {
        float thresholdDb = -20.0f, ratio = 1.5f, attackMs = 20.0f, releaseMs = 200.0f;
        bool releaseAuto = false;
        float kneeDb = 6.0f, makeupDb = 0.0f, mix = 1.0f, link = 1.0f;
        int mode = 0; // stereo, mid/side
        bool solo = false, bypass = false;
        float trimDb = 0.0f;
        bool autoGain = false; // D-050: the average reduction (about 1 s) is given back; Makeup adds on top
    };

    struct Settings
    {
        bool linearPhase = false;
        std::array<float, numXo> crossovers { 120.0f, 650.0f, 5500.0f };
        std::array<Band, numBands> bands;
    } settings;

    void prepare (const Context& ctx) override;
    void reset() override;
    void process (float* left, float* right, int numSamples) noexcept override;
    int latency() const noexcept override { return settings.linearPhase ? firLength / 2 : 0; }
    bool soloTap (const float*& left, const float*& right) const noexcept override
    {
        left = tap.getReadPointer (0);
        right = tap.getReadPointer (1);
        return tapActive;
    }

    float gainReductionDb (int band) const noexcept { return grMeters[(size_t) band].get(); }
    /** Highest detector level of the last block in dB (the level the threshold acts on); -100 when bypassed. */
    float bandLevelDb (int band) const noexcept { return levelMeters[(size_t) band].get(); }
    /** The auto gain of a band in dB (>= 0; 0 when Auto Gain is off). */
    float autoGainDb (int band) const noexcept { return autoMeters[(size_t) band].get(); }

    /** Builds linear-phase crossover kernels (allocates; worker thread only). Returns false when the
        audio thread has not taken the previous kernels yet (try again later). */
    bool buildLinearPhase (const Settings& snapshot);

    /** Sorted crossover frequencies with a minimum spacing. */
    static std::array<double, numXo> sanitise (const std::array<float, numXo>& xo, double fs);

private:
    void updateCrossovers (const std::array<double, numXo>& xo) noexcept;
    void splitMinimumPhase (int ch, float* x, int len, int offset) noexcept;
    void splitLinearPhase (float* inL, float* inR, int len) noexcept;
    void compressBands (int offset, int len) noexcept;

    double fs = 48000.0;
    int maxBlock = 512, firLength = 4096;

    struct Channel
    {
        std::array<LinkwitzRiley, numXo> xo;
        std::array<Cascade, 3> ap; // b1: ap2, ap3 (0..1), b2: ap3 (2)
    };
    std::array<Channel, 2> chans;
    std::array<FreqRamp, numXo> xoRamp;

    struct BandDyn
    {
        std::array<GainSmoother, 2> smooth;
        Ramp makeup, trim, mix;
    };
    std::array<BandDyn, numBands> dyn;
    std::array<Meter, numBands> grMeters, levelMeters, autoMeters;

    juce::AudioBuffer<float> bandBuf; // [ch * numBands + band]
    juce::AudioBuffer<float> scratch;
    juce::AudioBuffer<float> tap; // D-050: the soloed bands of the last block
    bool tapActive = false;
    StereoConvolver conv; // D-061: the three low-pass kernels, both channels (was 6 x juce::dsp::Convolution)
    DelayLine linDelay;
};
} // namespace mm::dsp
