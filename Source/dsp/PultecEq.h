#pragma once

#include "dsp/Filters.h"
#include "dsp/Module.h"
#include "dsp/Oversampler.h"

#include <array>
#include <memory>
#include <vector>

/*  D-051 Pultec EQ: the passive program equaliser EQP-1A as a wave digital filter model.

    The circuit model (EQP1A below) follows EQP-WDF-1A by Alberto Barrera, "Modeling the Pultec
    EQP-1A with Wave Digital Filters" (SMC 2024), https://github.com/ABSounds/EQP-WDF-1A, GPL-3.0,
    built on chowdsp_wdf by Jatin Chowdhury (BSD-3-Clause, Source/third_party/chowdsp_wdf). The
    component values, the control mapping and the makeup of the insertion loss are taken from it.
    MasterMind adds the oversampling of the Quality setting, smoothing of the knobs, the output gain
    and a measured response for the UI. */
namespace mm::dsp
{
class PultecModel; // the WDF circuit, one per channel (PultecEq.cpp)

class PultecEq final : public Module
{
public:
    /** Knob scales as on the hardware: 0..10. Choice indices as in the parameter lists. */
    struct Settings
    {
        int loFreq = 2;          // 20, 30, 60, 100 Hz
        float loBoost = 0.0f;    // 0..10
        float loAtten = 0.0f;    // 0..10
        int hiFreq = 4;          // 3, 4, 5, 8, 10, 12, 16 kHz
        float hiBoost = 0.0f;    // 0..10
        float bandwidth = 5.0f;  // 0 sharp .. 10 broad
        int hiAttenFreq = 2;     // 5, 10, 20 kHz
        float hiAtten = 0.0f;    // 0..10
        float outputDb = 0.0f;   // -12..+12
        float lowCutHz = 10.0f;    // D-054: 10 = off, up to 300 Hz, 12 dB/oct after the EQ
        float highCutHz = 22000.0f; // D-054: 22000 = off, down to 3 kHz, 12 dB/oct after the EQ
        bool lowCutOn() const noexcept { return lowCutHz > 10.5f; }
        bool highCutOn() const noexcept { return highCutHz < 21990.0f; }
    } settings;

    PultecEq();
    ~PultecEq() override;

    void prepare (const Context& ctx) override;
    void reset() override;
    void process (float* left, float* right, int numSamples) noexcept override;
    int latency() const noexcept override { return os.latency(); }

    void setHighQuality (bool high) noexcept { os.setUseHigh (high); }

    /** Which part of the curve responseDb() measures. */
    enum class Part
    {
        all,
        lowBoost,
        lowAtten,
        highBoost,
        highAtten
    };

    /** The response of the model with these settings in dB at the given frequencies, measured with
        an impulse at 2 x 48 kHz (as the plugin runs at 48 kHz). A part is measured alone and
        relative to the model with every knob at 0. Allocates: message thread only. */
    static std::vector<float> responseDb (const Settings& s, const std::vector<double>& freqs, Part part = Part::all);

    static constexpr int loFreqs[4] = { 20, 30, 60, 100 };
    static constexpr int hiFreqs[7] = { 3000, 4000, 5000, 8000, 10000, 12000, 16000 };
    static constexpr int hiAttenFreqs[3] = { 5000, 10000, 20000 };

private:
    void applyControls (const Settings& s, bool immediate) noexcept;

    double fs = 48000.0, rate = 0.0;
    int maxBlock = 512;
    DualOversampler os;
    std::array<std::unique_ptr<PultecModel>, 2> model;
    // smoothed knob positions (0..1 as the model takes them)
    std::array<double, 5> now {}, target {};
    Ramp out;
    // D-054: the cuts after the EQ at the host rate, faded in and out so that Off does not click
    std::array<Biquad, 2> lowCut, highCut;
    FreqRamp lowCutFreq, highCutFreq;
    Ramp lowCutMix, highCutMix;
    void processCuts (float* left, float* right, int numSamples) noexcept;
};
} // namespace mm::dsp
