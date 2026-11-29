#pragma once

#include "dsp/Module.h"

#include <array>

namespace mm::dsp
{
/** 4.5 Bus compressor (VCA: feed-forward clean glue; Punch: feedback detector, faster). */
class BusComp final : public Module
{
public:
    struct Settings
    {
        int model = 0;
        float thresholdDb = -12.0f, ratio = 2.0f, attackMs = 25.0f, releaseMs = 200.0f;
        bool releaseAuto = true;
        bool mediumKnee = false; // D-048: soft 6 dB or medium 3 dB
        float scHpf = 90.0f, mix = 1.0f, rmsAmount = 0.5f, link = 1.0f;
        bool autoMakeup = false;
        float makeupDb = 0.0f; // manual makeup, 0 to 4 dB, when auto makeup is off
    } settings;

    void prepare (const Context& ctx) override;
    void reset() override;
    void process (float* left, float* right, int numSamples) noexcept override;

    float gainReductionDb() const noexcept { return grMeter.get(); }
    /** Highest detector level of the last block in dB (the level the threshold acts on). */
    float detectorLevelDb() const noexcept { return levelMeter.get(); }

    /** Static curve output level for an input level (dB), for the UI transfer graph. */
    static double staticCurveDb (const Settings& s, double inDb);
    static double makeupDb (const Settings& s);
    static double kneeDb (const Settings& s) { return s.mediumKnee ? 3.0 : 6.0; }

private:
    double fs = 48000.0;
    std::array<Biquad, 2> sc;
    std::array<LevelDetector, 2> det;
    std::array<GainSmoother, 2> smooth;
    std::array<double, 2> fbOut {};
    FreqRamp scFreq;
    Ramp mix, makeup;
    Meter grMeter, levelMeter;
};
} // namespace mm::dsp
