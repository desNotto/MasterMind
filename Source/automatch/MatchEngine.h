#pragma once

#include "state/Parameters.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <random>
#include <vector>

namespace mm::automatch
{
/** Auto match engine (D-040; one mode since D-050). A recording of the user's song (about 12 s of
    the plugin input; the loudest 8 s are used, so the user plays the part that matches the
    reference region, for example chorus to chorus) is played through private copies of the whole
    processing chain (the "twins") on background threads, and the result is measured with the same
    analysis the plugin shows. The steps:

    1. Analyse: a neutral pass and a pass with the user's current settings.
    2. Start point from the measured distributions: EQ from the tonal difference, Multiband and Bus
       Comp thresholds from the crest factors per band, width from the side share, Drive from the
       loudness; three correction passes on the twin.
    3. Search (separable CMA-ES, after ST-ITO by Steinmetz et al., ISMIR 2024) around the start
       point. The distance to the reference is measured in 1/3-octave bands (close to the ear's
       bands) with the corridor of the reference set as a dead band, plus the crest factor per band,
       loudness and width; artefacts cost extra: pumping, heavy limiting, clipping, low boosts and
       a boomy low end.
    4. Verify: the result is measured once more with the user's limiter and loudness-corrected; if
       it is not clearly closer to the reference than the current settings, nothing is changed.

    Everything here runs off the audio thread. The twins are created and destroyed on the message
    thread (their parameter tree owns a timer), the search runs on a juce::Thread and its workers. */

using ParamMap = std::map<juce::String, float>; // parameter ID -> plain value

/** What the analysis measures on a processed excerpt. */
struct Features
{
    std::array<double, 6> tonal {}, crest {};
    std::array<double, 4> width {};
    double lufs = -100.0, truePeak = -100.0, harshness = 0.0, lowCorr = 1.0;
    // module meters averaged over the excerpt (for the formulas)
    std::array<double, params::mbBands> mbLevel {}, mbGr {};
    double busLevel = -100.0, busGr = 0.0;
    std::array<double, 2> eqLevel { -100.0, -100.0 }; // detector level of the dynamic EQ bands 1 and 2
    double grStd = 0.0; // pumping: standard deviation of the limiter gain reduction (10 ms means), dB
    double grMean = 0.0; // average limiter gain reduction, dB (>= 0)
    double clipDb = 0.0; // average peak reduction of the spectral clipper, dB
    std::vector<float> spectrum; // normalised band power at reference::spectrumFreqs() (D-050)
};

/** The reference the match aims at (reference set or the selected reference). */
struct Target
{
    std::array<double, 6> tonal {}, corridor {}, crest {};
    std::array<double, 4> width {};
    double lufs = -9.0, harshness = 0.0, ceiling = -1.0;
    bool hasCrest = false, hasWidth = false, hasHarshness = false;
    // D-050: the fine spectrum of the reference set with its corridor (spectrumFreqs()); empty = unused
    std::vector<float> spectrum, low, high;
};

/** The knobs the search moves, with their ranges (plain values). */
struct Dim
{
    juce::String id;
    float lo, hi, neutral;
};
const std::vector<Dim>& dims();

/** Distance between measured features and the target (lower is better). The prior term keeps the
    knobs near `prior` (normalised coordinates 0..1) with the given weight. */
double cost (const Features& f, const Target& t, const std::vector<double>& x, const std::vector<double>& prior, double priorWeight);

/** Normalised coordinates <-> plain values of dims(). */
std::vector<double> toUnit (const ParamMap& p);
void fromUnit (const std::vector<double>& x, ParamMap& p);

/** Private copy of the chain with its own parameter tree. */
class Twin
{
public:
    Twin (double sampleRate, const ParamMap& base);
    ~Twin();
    /** Sets the knobs, resets the chain, runs the excerpt (the first `preroll` samples only settle
        the chain) and measures the rest. Thread-safe per instance. */
    Features run (const ParamMap& knobs, const juce::AudioBuffer<float>& audio, int preroll);

private:
    struct Host;
    std::unique_ptr<Host> host;
    double fs;
    juce::AudioBuffer<float> work;
    std::vector<double> grMeans;
};

/** Stages for the strip: 0 listen (outside), 1 analyse and start point, 2 search, 3 verify, 4 apply. */
class Matcher final : public juce::Thread
{
public:
    /** `current`: the user's settings (the verification compares with them). `fixed`: the setup the
        match always applies (input, EQ band layout, module switches). `generations`: the length of
        the search (18 in the plugin). Must be constructed on the message thread. */
    Matcher (double sampleRate, const ParamMap& current, const ParamMap& fixed, juce::AudioBuffer<float> excerpt, int preroll, Target target, int threads,
             int generations = 18);
    ~Matcher() override;

    void run() override;

    std::atomic<int> stage { 1 }, evals { 0 }, plannedEvals { 1 };
    std::atomic<float> bestCost { -1.0f }, startCost { -1.0f };
    std::atomic<bool> done { false };

    /** After done: every parameter to set (empty when the verification kept the current settings). */
    ParamMap result;
    Features finalFeatures, neutralFeatures, userFeatures;
    double userCost = 0.0, finalCost = 0.0;
    bool keptCurrent = false; // the verification found the current settings as close or closer

    static int plannedEvaluations (int gens);

private:
    Features eval (int worker, const ParamMap& p);
    void evalBatch (std::vector<ParamMap>& ps, std::vector<Features>& out);
    ParamMap formula (const ParamMap& start, const Features& neutral);
    void correct (ParamMap& p, const Features& f, const std::array<double, params::mbBands>& mbTargetGr);
    std::vector<double> search (const std::vector<double>& start, double sigma, int lambda, int generations, const std::vector<double>& prior, double priorWeight, ParamMap& base,
                                double& bestOut);

    double fs;
    ParamMap base, user;
    juce::AudioBuffer<float> audio;
    int preroll, searchGenerations;
    Target target;
    std::vector<std::unique_ptr<Twin>> twins;
    std::array<double, params::mbBands> mbTargetGr {};
};

/** The fixed part of every match: subsonic filter, EQ band layout, neutral dynamics, gentle
    saturation, stereo guard, Inflator neutral, Limiter on with a ceiling of at most -1 dBTP. */
ParamMap fixedSetup (const ParamMap& current, double inputLufs);
} // namespace mm::automatch
