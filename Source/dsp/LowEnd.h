#pragma once

#include "dsp/Module.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>

namespace mm::dsp
{
/** 4.4 Low-End Manager: mono maker, phase rotator and Low-End Translator. Works on mid/side. */
class LowEnd final : public Module
{
public:
    struct Settings
    {
        bool monoOn = true;
        float monoFreq = 120.0f;
        int monoSlope = 1; // 12, 24, 48 dB/oct
        float monoAmount = 1.0f;
        bool rotOn = false;
        float rotFreq = 80.0f, rotAngle = 0.0f;
        bool trOn = false;
        float trAmount = 0.0f, trMix = 0.5f; // mix: 0 = 2nd only, 1 = 3rd only
        bool monoSolo = false; // D-052: listen to the band below the Mono frequency (ears only)
    } settings;

    void prepare (const Context& ctx) override;
    void reset() override;
    void process (float* left, float* right, int numSamples) noexcept override;

    /** Translator harmonic level relative to the low band, dB (UI meter). */
    float translatorLevelDb() const noexcept { return trMeter.get(); }

    bool soloTap (const float*& left, const float*& right) const noexcept override
    {
        left = tap.getReadPointer (0);
        right = tap.getReadPointer (1);
        return tapActive;
    }

private:
    void updateMono (double f) noexcept;
    void updateRotator (double f, double angleDeg) noexcept;

    double fs = 48000.0;
    // mono maker: side split, mid gets the matching allpass so phase stays coherent
    LinkwitzRiley sideSplit;
    Cascade midAllpass;
    FreqRamp monoFreq;
    Ramp monoAmount;
    int monoSlope = -1;
    // phase rotator: four first-order allpasses on mid and side
    static constexpr int rotStages = 4;
    /** First-order allpass in direct form I: its states are the signal itself, so a moving angle
        (automation) cannot leave the filter in an inconsistent state (D-051: the transposed form
        clicked with the pole near z = 1). */
    struct Allpass1
    {
        double a = 1.0, x1 = 0.0, y1 = 0.0;
        void setCoeff (double c) noexcept { a = c; }
        void reset() noexcept { x1 = y1 = 0.0; }
        inline double process (double x) noexcept
        {
            const double y = a * x + x1 - a * y1;
            x1 = x;
            y1 = y;
            return y;
        }
    };
    std::array<std::array<Allpass1, rotStages>, 2> rot;
    FreqRamp rotFreq;
    Ramp rotAngle;
    bool rotWasOn = false;
    // translator
    Cascade trBand, trHighpass;
    Envelope trEnv;
    Ramp trAmount;
    Meter trMeter;
    // D-052 Mono solo: the output below the Mono frequency (same slope), heard instead of the chain
    // output while the analysis hears the whole mix (D-050)
    std::array<LinkwitzRiley, 2> soloSplit;
    juce::AudioBuffer<float> tap;
    bool tapActive = false;
};
} // namespace mm::dsp
