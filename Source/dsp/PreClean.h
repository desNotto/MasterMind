#pragma once

#include "dsp/Module.h"

#include <array>
#include <atomic>
#include <vector>

namespace mm::dsp
{
/** D-062 Pre-Clean EQ: the first module of the chain (replaces the Input stage, mockup v28).

    Trim (manual or Auto) and polarity, then minimum-phase IIR filters in 64-bit float, zero latency:
    - Sub Clean: 2nd-order Butterworth high-pass, 18..35 Hz.
    - Mud Control: bell, cut only 0..-4.5 dB, 130..450 Hz; Q rises from 1.2 to 3.5 with the cut depth.
    - Fizz Tamer: bell, cut only 0..-4.0 dB, 2.2..6.5 kHz; Q rises from 1.5 to 4.0 with the cut depth.
    - Side Low-Cut: 2nd-order Butterworth high-pass at 85 Hz on the Side signal only.
    Every parameter moves over about 20 ms; the coefficients follow every 32 samples.

    Auto-Listen: while the UI reports a held Mud or Fizz Freq, the module puts a narrow band-pass of
    its input around that frequency on its solo tap (ears only, D-050); the module output stays the
    processed mix. The tap fades in and out over 20 ms.

    Auto Trim: the K-weighted, gated loudness (BS.1770) of the input sets the trim so that the input
    reaches -16 LUFS. The gain moves fast during the first 3 s of measured audio, then slowly; the
    measured loudness itself settles, so the gain stays nearly constant inside a song. */
class PreClean final : public Module
{
public:
    static constexpr float subMin = 18.0f, subMax = 35.0f;
    static constexpr float mudMin = 130.0f, mudMax = 450.0f, mudCutMax = 4.5f;
    static constexpr float fizzMin = 2200.0f, fizzMax = 6500.0f, fizzCutMax = 4.0f;
    static constexpr float sideFreq = 85.0f;
    static constexpr float autoTarget = -16.0f; // LUFS
    static constexpr float trimLimit = 24.0f;

    struct Settings
    {
        float trimDb = 0.0f;
        bool autoTrim = false;
        bool polarityL = false, polarityR = false;
        float subFreq = 24.0f;
        float mudFreq = 250.0f, mudCut = 0.0f;   // cut <= 0 dB
        float fizzFreq = 3500.0f, fizzCut = 0.0f; // cut <= 0 dB
        bool sideLowCut = false;
        int listen = 0; // Auto-Listen: 0 none, 1 Mud band, 2 Fizz band
    } settings;

    void prepare (const Context& ctx) override;
    void reset() override;
    void process (float* left, float* right, int numSamples) noexcept override;
    /** Every setting at its neutral value: the chain passes the audio untouched (bit-exact). */
    bool idle() const noexcept override;
    bool soloTap (const float*& left, const float*& right) const noexcept override;

    /** Q of the Mud and Fizz bells for a cut (dB, <= 0): proportional Q. */
    static double mudQ (double cutDb) noexcept;
    static double fizzQ (double cutDb) noexcept;
    /** Response (dB) of the filters for the given settings at f; side adds the Side Low-Cut. */
    static double responseDb (const Settings& s, double sampleRate, double f, bool side = false);
    /** True for the settings of idle(). */
    static bool neutral (const Settings& s) noexcept;

    /** Auto Trim: the gain it applies now (dB), any thread. */
    float autoTrimDb() const noexcept { return autoGainDb.load (std::memory_order_relaxed); }
    /** Auto Trim: the measured input loudness (LUFS), or -100 before there is enough audio. */
    float inputLufs() const noexcept { return measuredLufs.load (std::memory_order_relaxed); }
    /** Any thread: restart the Auto Trim measurement (the gain stays where it is). */
    void requestAutoTrimReset() noexcept { resetRequested.store (true); }
    /** Any thread: the Auto Trim gain to start from (restored with a project). */
    void setAutoTrimStart (float db) noexcept;

private:
    void updateFilters (double sub, double mudF, double mudC, double fizzF, double fizzC) noexcept;
    void measure (const float* left, const float* right, int n) noexcept;
    void endOfHop() noexcept;
    void clearMeasurement() noexcept;

    double fs = 48000.0;
    int maxBlock = 512;
    Ramp gain, mudCut, fizzCut, sideMix, listenMix;
    FreqRamp subF, mudF, fizzF;
    std::array<Biquad, 2> hpf, mud, fizz;
    Biquad sideHpf;
    std::array<Biquad, 2> listenBp;
    int listenBand = 0;
    double listenFreq = 0.0;
    std::vector<float> tapL, tapR;
    bool tapActive = false;

    // Auto Trim (BS.1770 gating on 400 ms blocks every 100 ms, a histogram of the block loudness)
    std::array<Biquad, 2> kPre, kRlb;
    static constexpr int histBins = 760;                // -70 .. +6 LUFS in 0.1 dB steps
    std::array<double, histBins> histPower {};
    std::array<uint32_t, histBins> histCount {};
    std::array<double, 4> hopPower {};
    double hopSum = 0.0;
    int hopFill = 0, hopLength = 4800, hopIndex = 0, hops = 0, gatedHops = 0;
    double autoGain = 0.0; // dB, applied
    bool autoWasOn = false, settled = false;
    std::atomic<float> autoGainDb { 0.0f }, measuredLufs { -100.0f }, startDb { 0.0f };
    std::atomic<bool> resetRequested { false }, startRequested { false };
};
} // namespace mm::dsp
