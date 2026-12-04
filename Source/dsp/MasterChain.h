#pragma once

#include "dsp/BusComp.h"
#include "dsp/ClipLimit.h"
#include "dsp/Inflator.h"
#include "dsp/PultecEq.h"
#include "dsp/InputOutput.h"
#include "dsp/LowEnd.h"
#include "dsp/PreClean.h"
#include "dsp/Multiband.h"
#include "dsp/SatStereo.h"
#include "state/Parameters.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <memory>

namespace mm::dsp
{
/** True if any sample in the buffer is NaN or +-Inf (checked through the bit pattern, so it works
    with fast-math compiler options). */
bool containsNonFinite (const juce::AudioBuffer<float>& buffer) noexcept;

/** The fixed-order processing chain of section 4. Every module has a latency-compensated bypass,
    so the total latency depends only on structural settings, never on module on/off. */
class MasterChain
{
public:
    /** The processing order (D-062): Pre-Clean EQ, Bus Comp, Pultec, Multiband, Saturation,
        Low-End, Stereo, Inflator, Limiter, Output (dither). */
    enum ModuleId
    {
        input, // the Pre-Clean EQ (D-062), on switch in_on
        busComp,
        eq, // the Pultec EQ (D-051)
        multiband,
        saturation,
        lowEnd,
        stereo,
        inflator, // the Inflator replaced the Clipper (D-038)
        limiter,
        output,
        numModules
    };

    explicit MasterChain (juce::AudioProcessorValueTreeState& state);
    ~MasterChain();

    void prepare (double sampleRate, int maxBlockSize, bool offline);
    void reset();

    /** Processes in place. Returns false if the input contained NaN or Inf; the buffer is then
        silenced and the internal state reset. Real-time safe. */
    bool process (juce::AudioBuffer<float>& buffer) noexcept;

    /** Total latency for the current structural settings. */
    int latencySamples() const noexcept;

    /** Rebuilds linear-phase kernels when needed. Worker thread only (allocates). */
    void updateLinearPhase();

    bool isModuleOn (int id) const noexcept { return slots[(size_t) id].on; }
    /** D-056: the Limiter is on but idle (Drive 0 dB, every loudness stage at 0): it passes the audio
        unchanged, so switching it on never changes the sound. */
    bool isLimiterIdle() const noexcept;

    /** D-050 solo listen: true when the last process() call has a soloed band to play; soloOut()
        holds it, aligned with the chain output. The chain output itself stays the whole mix. */
    bool soloActive() const noexcept { return soloOn; }
    const juce::AudioBuffer<float>& soloOut() const noexcept { return soloBuf; }

    const PultecEq& getPultec() const noexcept { return eqModule; }
    const Multiband& getMultiband() const noexcept { return mbModule; }
    const LowEnd& getLowEnd() const noexcept { return lowEndModule; }
    const BusComp& getBusComp() const noexcept { return busModule; }
    const StereoStage& getStereo() const noexcept { return stereoModule; }
    const Saturation& getSaturation() const noexcept { return satModule; }
    const Inflator& getInflator() const noexcept { return inflModule; }
    const Limiter& getLimiter() const noexcept { return limModule; }
    const PreClean& getPreClean() const noexcept { return preModule; }
    /** Any thread: D-062 Auto-Listen of the Pre-Clean (0 none, 1 Mud, 2 Fizz), set while a Freq knob is held. */
    void setPreCleanListen (int band) noexcept { preListen.store (band, std::memory_order_relaxed); }
    /** Any thread: the Auto Trim gain to start from (project restore, D-062). */
    void setAutoTrimStart (float db) noexcept { preModule.setAutoTrimStart (db); }

    double getSampleRate() const noexcept { return fs; }

    /** Sample overs and inter-sample overs before the limiter (spec 5.9), counted on the audio thread. */
    std::atomic<uint64_t> preLimiterSampleOvers { 0 }, preLimiterTpOvers { 0 };
    void resetOvers() noexcept { preLimiterSampleOvers = 0; preLimiterTpOvers = 0; }
    /** D-054: the project tempo (audio thread, before process()); the Sub Synth decay follows it. */
    void setTempo (double bpm) noexcept { lowEndModule.settings.bpm = bpm > 20.0 && bpm < 999.0 ? (float) bpm : 120.0f; }

    /** Inflator clip reduction of the last block and per-sample limiter gain reduction (dB). */
    float clipperReductionDb() const noexcept { return slots[inflator].on ? inflModule.clipReductionDb() : 0.0f; }
    const float* limiterTrace() const noexcept { return slots[limiter].on ? limModule.lastGainReduction() : nullptr; }

    /** Settings snapshots read from the parameters (any thread). */
    PultecEq::Settings pultecSnapshot() const;
    Multiband::Settings multibandSnapshot() const;

private:
    struct Slot
    {
        Module* module = nullptr;
        std::atomic<float>* onParam = nullptr;
        DelayLine bypass;
        bool on = false;
        double fade = 0.0; // 0 = dry (bypassed), 1 = processed
    };

    void readSettings() noexcept;
    float p (const char* id) const noexcept;
    float p (const juce::String& id) const noexcept;

    juce::AudioProcessorValueTreeState& apvts;
    params::Raw raw;
    struct ParamPtrs;
    std::unique_ptr<ParamPtrs> ptrs;

    PreClean preModule;
    std::atomic<int> preListen { 0 };
    PultecEq eqModule; // slot 1 (D-051: the Pultec EQ replaced the Dynamic EQ)
    Multiband mbModule;
    LowEnd lowEndModule;
    BusComp busModule;
    Saturation satModule;
    StereoStage stereoModule;
    Inflator inflModule;
    Limiter limModule;
    OutputStage outputModule;

    std::array<Slot, numModules> slots;
    std::array<TruePeakDetector, 2> preLimTp;
    juce::AudioBuffer<float> dry;
    juce::AudioBuffer<float> soloBuf;
    DelayLine soloDelay;
    bool soloOn = false;
    double fs = 48000.0;
    int maxBlock = 512;
    bool offlineMode = false;
    double fadeStep = 0.001;

    juce::CriticalSection buildLock;
    juce::String lastMbKey;
};
} // namespace mm::dsp
