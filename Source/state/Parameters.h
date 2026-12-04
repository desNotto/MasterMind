#pragma once

#include <map>

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <vector>

/*  Every host-visible parameter of MasterMind.

    The IDs are FROZEN since M1 (spec section 9, CLAUDE.md). Never rename or remove an ID and never
    change the meaning of a choice index. A breaking change needs a migration in
    MasterMindProcessor::setStateInformation and the user's approval. The full table with ranges and
    defaults is generated into docs/PARAMETERS.md by the test suite. */
namespace mm::params
{
inline constexpr int idVersion = 1; // juce::ParameterID version hint

enum class Kind
{
    floating,
    toggle,
    choice
};

enum class Unit
{
    none,
    dB,
    hz,
    ms,
    percent,
    ratio,
    degrees,
    dBTP,
    dBFS,
    lufs,
    dBCut // D-062: a positive cut amount, printed as a negative gain ("-2.5 dB")
};

struct Spec
{
    juce::String id;
    juce::String name;
    Kind kind = Kind::floating;
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float defaultValue = 0.0f;
    float centre = 0.0f; // skew centre for log-like ranges, 0 = linear
    float step = 0.0f;
    Unit unit = Unit::none;
    juce::StringArray choices;
    /** D-052: when not empty, the parameter takes only these values (sorted), the whole travel
        steps through them evenly; for the host, the knobs and saved states alike. */
    std::vector<float> snapValues;
    bool automatable = true;
    /** D-054: -1 = the lowest value means Off, +1 = the highest value means Off (printed "Off"). */
    int offEnd = 0;
};

/** All parameter specs in a fixed order. Built once, thread-safe after the first call. */
const std::vector<Spec>& all();

/** Looks up a spec by ID, nullptr if unknown. */
const Spec* find (const juce::String& id);

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

/** D-047: a project or preset from the three-band Saturation (no sat_b4_* values) gets six bands:
    each new band takes the settings of the old band that contains its centre (old crossovers
    sat_xo1_freq and sat_xo2_freq). Returns true when something was migrated. */
bool migrateSaturation (std::map<juce::String, float>& values);

/** D-048: a project or preset from before the four-band Multiband and the new Bus Comp (no
    bus_ratio_v value). Bus Comp: the ratio moves from the old choice to bus_ratio_v. Multiband:
    with the module on, each new band takes the settings of the old band that contains its centre;
    with it off, the bands take the new defaults. The crossovers take the new defaults (120, 650,
    5500 Hz). Every value is clamped to the new ranges. Returns true when something was migrated. */
bool migrateCompressors (std::map<juce::String, float>& values);

/** D-062 state version 4: the Input module became the Pre-Clean EQ. The old Subsonic filter maps to
    Sub Clean (hpf_freq clamped to 18..35 Hz when hpf_on, the lowest 18 Hz otherwise), the trim,
    polarity and on switch stay. Returns true when something was migrated. */
bool migratePreClean (std::map<juce::String, float>& values);

/** Text for a parameter value with its unit, as shown in the UI ("4.80 kHz", "-2.5 dB"). */
juce::String formatValue (const Spec& spec, float value);

/** D-048: the step a knob moves in, in the parameter's own units. Whole numbers, except where a
    fraction is the point: ratios and the true peak ceiling (0.1), Q and other small unitless
    ranges (0.1). 0 for toggles and choices. The parameter ranges stay continuous (automation and
    Auto match are not quantised). */
float knobStep (const Spec& spec);

/** The value rounded to `step`, printed with as many decimals as the step has ("25 ms", "-12 dB",
    "1.8:1"). */
juce::String formatStepped (const Spec& spec, float value, float step);

// ---- ID helpers --------------------------------------------------------------------------------
inline juce::String eq (int band, const char* field) { return "eq_b" + juce::String (band) + "_" + field; }
inline juce::String mb (int band, const char* field) { return "mb_b" + juce::String (band) + "_" + field; }
inline juce::String mbXo (int index) { return "mb_xo" + juce::String (index) + "_freq"; }
inline juce::String sat (int band, const char* field) { return "sat_b" + juce::String (band) + "_" + field; }

inline constexpr int eqBands = 10;
inline constexpr int mbBands = 4;   // D-048: Sub, Low-mid, High-mid, Air
inline constexpr int mbBandsV1 = 5; // the original five band IDs (band 5 and crossover 4 unused)
inline const char* const mbBandNames[mbBands] = { "Sub", "Low-mid", "High-mid", "Air" };
inline constexpr int satBands = 6;   // D-047: Sub, Bass, Low-mid, Mid, Presence, Air
inline constexpr int satBandsV1 = 3; // the first three IDs, in their original place in the list
inline const char* const satBandNames[satBands] = { "Sub", "Bass", "Low-mid", "Mid", "Presence", "Air" };

// Choice lists (indices are part of the frozen format)
namespace choice
{
inline const juce::StringArray slopeHpf { "12 dB/oct", "24 dB/oct", "48 dB/oct" };
inline const juce::StringArray subMode { "Kick", "Follow" }; // D-053
inline const juce::StringArray harmChar { "Clean", "Warm", "Growl", "Tape" }; // D-053
inline const juce::StringArray decaySync { "Free", "1/1", "1/2", "1/4", "1/8", "1/16" }; // D-054
inline const juce::StringArray eqTypeLow { "Low shelf", "Low cut" };
inline const juce::StringArray eqTypeHigh { "High shelf", "High cut" };
inline const juce::StringArray eqTypeMid { "Bell", "Low shelf", "High shelf", "Notch" };
inline const juce::StringArray eqCutSlope { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" };
inline const juce::StringArray placement { "Stereo", "Mid", "Side", "Left", "Right" };
inline const juce::StringArray dynMode { "Compress", "Expand" };
inline const juce::StringArray phaseMode { "Minimum phase", "Linear phase" };
inline const juce::StringArray xoverType { "Linkwitz-Riley", "Linear phase" };
inline const juce::StringArray stereoMode { "Stereo", "Mid/Side" };
inline const juce::StringArray busModel { "VCA", "Punch" };
inline const juce::StringArray busRatio { "1.5:1", "2:1", "3:1", "4:1", "6:1", "10:1" };
inline const juce::StringArray knee { "Soft", "Medium" }; // D-048: index 1 was "Hard"
inline const juce::StringArray satType { "Tube", "Tape", "Transformer", "Diode" };
inline const juce::StringArray clipType { "Hard", "Soft", "Soft knee", "Diode" };
inline const juce::StringArray limMode { "Transparent", "Balanced", "Aggressive" };
inline const juce::StringArray limBands { "Classic", "8", "16", "26" };
inline const juce::StringArray dither { "Off", "TPDF", "Noise-shaped" };
inline const juce::StringArray ditherBits { "16 bit", "24 bit" };
inline const juce::StringArray quality { "Auto", "Normal", "High" };
inline const juce::StringArray procMode { "Normal", "Low buffer" }; // D-063
inline const juce::StringArray pqLoFreq { "20 Hz", "30 Hz", "60 Hz", "100 Hz" };
inline const juce::StringArray pqHiFreq { "3 kHz", "4 kHz", "5 kHz", "8 kHz", "10 kHz", "12 kHz", "16 kHz" };
inline const juce::StringArray pqHiAttenFreq { "5 kHz", "10 kHz", "20 kHz" };
} // namespace choice

inline constexpr float busRatioValues[] = { 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 10.0f };

/** Cached raw parameter pointers for lock-free reads on the audio thread. */
class Raw
{
public:
    explicit Raw (juce::AudioProcessorValueTreeState& state);

    std::atomic<float>* get (const juce::String& id) const;

    float value (const juce::String& id) const { return get (id)->load (std::memory_order_relaxed); }

private:
    juce::AudioProcessorValueTreeState& apvts;
};
} // namespace mm::params
