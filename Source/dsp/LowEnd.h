#pragma once

#include "dsp/Module.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <vector>

namespace mm::dsp
{
/** 4.4 Low-End (D-053): a companion for mixes without sub and bass. Works on mid/side.

    Mono maker -> phase rotator -> Tighten -> Bass Lift -> Harmonics -> Sub Synth.
    - Mono maker: the side below the Mono frequency is removed (Linkwitz-Riley), the mid gets the
      matching allpass.
    - Tighten: the low band (below 150 Hz) of the mid and the side, peaks above their own 1 s average
      are compressed 4:1, linked; level independent.
    - Bass Lift: a low shelf at the Lift frequency, up to +6 dB, less on loud bass notes (dynamic).
    - Phase rotator: four first-order allpasses on mid and side.
    - Harmonics (the former Translator): 2nd to 7th harmonics of the 30-90 Hz band by Chebyshev
      polynomials of the envelope-normalised band (finite order, so no aliasing), four characters
      and a tone tilt; less on loud passages.
    - Sub Synth: a clean sine in the mid. Kick: triggered by the kicks, tuned (glides from 1.5 x
      down), decays. Follow: the pitch of the bass (YIN on the decimated low band), the same note or
      an octave down, faded out where the pitch is not sure.
    Default settings are the D-052 module: the new stages are off and skipped (bit-exact). */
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
        float trAmount = 0.0f, trMix = 0.5f; // mix: 0 = 2nd only, 1 = 3rd only (Clean)
        bool monoSolo = false; // D-052: listen to the band below the Mono frequency (ears only)
        // D-053
        bool subOn = false;
        int subMode = 0; // 0 Kick, 1 Follow
        float subAmount = 0.0f, subTune = 45.0f, subDecayMs = 220.0f;
        bool subOctave = false;
        float liftDb = 0.0f, liftFreq = 110.0f;
        int harmChar = 0; // Clean, Warm, Growl, Tape
        float harmTone = 0.0f; // -1 darker .. +1 brighter
        float tightAmount = 0.0f, tightSpeed = 0.5f;
        bool delta = false; // listen to what the module adds or takes away (ears only)
        /** D-064: Solo of one section (ears only): 0 none, 1 Sub Synth (the sine), 2 Bass Lift (what it
            adds), 3 Harmonics (the harmonics), 4 Tighten (what it takes away), 5 Phase (the low band
            after the rotator). Mono Solo is monoSolo. */
        int soloPart = 0;
        // D-054
        bool liftOn = true, tightOn = true;
        int subDecaySync = 0; // 0 free (Decay ms), 1..5: 1/1, 1/2, 1/4, 1/8, 1/16 of the tempo
        float bpm = 120.0f;   // written by the chain from the host
    } settings;

    void prepare (const Context& ctx) override;
    void reset() override;
    void process (float* left, float* right, int numSamples) noexcept override;

    /** Translator harmonic level relative to the low band, dB (UI meter). */
    float translatorLevelDb() const noexcept { return trMeter.get(); }

    /** D-053 meters for the editor. */
    /** D-054: the decay time constant of the Sub Synth in ms: the Decay knob, or a note value of the
        tempo / 3 (the sub is about 26 dB down at the end of the note). */
    static double decayMsFor (int sync, float knobMs, float bpm) noexcept
    {
        static constexpr double beats[] = { 0.0, 4.0, 2.0, 1.0, 0.5, 0.25 };
        if (sync <= 0 || sync > 5)
            return knobMs;
        return 60000.0 / std::max (20.0f, bpm) * beats[sync] / 3.0;
    }
    double subDecayMs() const noexcept { return decayMsFor (settings.subDecaySync, settings.subDecayMs, settings.bpm); }

    struct Readout
    {
        float subDb = -100.0f;      // peak of the synthesised sub, dBFS
        float liftNowDb = 0.0f;     // the lift applied now (dynamic)
        float tightGrDb = 0.0f;     // reduction of the low band by Tighten (<= 0)
        float addedDb = 0.0f;       // low band energy out / in, dB
        float peakGrowthDb = 0.0f;  // output peak / input peak, dB (what a limiter has to absorb)
        float kickHz = 0.0f;        // the kick fundamental measured at the onsets (0 = none yet)
        float followHz = 0.0f;      // the detected bass pitch (0 = not sure)
        float followConf = 0.0f;    // 0..1
        bool kickFired = false;     // a kick triggered the sub in the last block
        float bpm = 120.0f;         // D-054: the tempo the decay follows
    };
    Readout readout() const noexcept;

    /** The low band of the module input and output (mid, decimated to about 2 kHz) for the editor's
        spectrum. Single producer (audio thread), single consumer (message thread). */
    int readSpectrumInput (float* in, float* out, int maxSamples) const noexcept;
    double spectrumRate() const noexcept { return fs / (double) decim; }

    bool soloTap (const float*& left, const float*& right) const noexcept override
    {
        left = tap.getReadPointer (0);
        right = tap.getReadPointer (1);
        return tapActive;
    }

    static constexpr int numChars = 4;

private:
    void updateMono (double f) noexcept;
    void updateRotator (double f, double angleDeg) noexcept;
    void runPitch() noexcept;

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
        (automation) cannot leave the filter in an inconsistent state (D-051). */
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
    // harmonics (translator)
    Cascade trBand, trHighpass;
    Envelope trEnv;
    Ramp trAmount;
    Meter trMeter;
    Biquad toneLow; // the tone tilt of the harmonics
    float shownTone = -2.0f;
    // tighten
    std::array<Cascade, 2> tightLp; // the low band of mid and side
    double tightFast = 0.0, tightSlow = 0.0, tightGain = 1.0;
    Ramp tightAmt;
    // bass lift
    Biquad liftShelf;
    Cascade liftBand;
    double liftEnv = 0.0, liftAvgDb = -200.0, liftNow = 0.0, liftShown = -1.0, liftFreqShown = -1.0;
    // sub synth
    Cascade kickBand;
    double kickFast = 0.0, kickSlow = 0.0, subPhase = 0.0, subEnv = 0.0, subFreq = 45.0, subFreqTarget = 45.0;
    int refractory = 0, sinceOnset = 1 << 20, zcCount = 0, zcFirst = -1, zcLast = -1;
    double prevKick = 0.0;
    bool kickArmed = true;
    double kickHoldLevel = 0.0; // the loudest kick band level in the first 35 ms after the onset
    std::array<float, 8> kickHzHistory {};
    int kickHzCount = 0;
    float kickHzMedian = 0.0f;
    // follow: decimated low band, YIN
    Cascade followLp;
    int decimFollow = 12, decimCount = 0;
    static constexpr int pitchRing = 1024, pitchWin = 256;
    std::array<float, pitchRing> pitchBuf {};
    int pitchPos = 0, pitchHop = 0;
    std::array<float, 160> yinDiff {};
    double followFreq = 0.0, followAmp = 0.0, followConf = 0.0, followEnv = 0.0;
    // the solo / delta tap
    std::array<LinkwitzRiley, 2> soloSplit;
    juce::AudioBuffer<float> tap;
    bool tapActive = false;
    // editor spectrum: mid in and out, low-passed and decimated
    int decim = 24, specCount = 0;
    std::array<Cascade, 2> specLp;
    mutable juce::AbstractFifo specFifo { 8192 };
    std::vector<float> specIn, specOut;
    // meters
    Meter bpmMeter;
    Meter subMeter, liftMeter, tightMeter, addedMeter, growthMeter, kickHzMeter, followHzMeter, followConfMeter;
    mutable std::atomic<bool> kickFlag { false };
    double addedIn = 0.0, addedOut = 0.0;
};
} // namespace mm::dsp
