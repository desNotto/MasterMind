#include "state/Parameters.h"

#include <unordered_map>

namespace mm::params
{
namespace
{
Spec f (juce::String id, juce::String name, float lo, float hi, float def, Unit unit, float centre = 0.0f, float step = 0.0f)
{
    Spec s;
    s.id = std::move (id);
    s.name = std::move (name);
    s.kind = Kind::floating;
    s.minValue = lo;
    s.maxValue = hi;
    s.defaultValue = def;
    s.centre = centre;
    s.step = step;
    s.unit = unit;
    return s;
}

Spec b (juce::String id, juce::String name, bool def)
{
    Spec s;
    s.id = std::move (id);
    s.name = std::move (name);
    s.kind = Kind::toggle;
    s.maxValue = 1.0f;
    s.defaultValue = def ? 1.0f : 0.0f;
    return s;
}

Spec c (juce::String id, juce::String name, const juce::StringArray& choices, int def, bool automatable = true)
{
    Spec s;
    s.id = std::move (id);
    s.name = std::move (name);
    s.kind = Kind::choice;
    s.choices = choices;
    s.maxValue = (float) (choices.size() - 1);
    s.defaultValue = (float) def;
    s.automatable = automatable;
    return s;
}

std::vector<Spec> build()
{
    std::vector<Spec> v;
    v.reserve (420);

    // ---- Global ----------------------------------------------------------------------------
    v.push_back (c ("quality", "Quality", choice::quality, 0, false));

    // ---- 4.1 Input and subsonic filter -----------------------------------------------------
    // D-062: the Input module became the Pre-Clean EQ (pc_*, appended); in_on, the trim and the
    // polarity stay, the Subsonic IDs (hpf_*) are unused. Off by default like the other modules.
    v.push_back (b ("in_on", "Pre-Clean On", false));
    v.push_back (f ("in_trim", "Pre-Clean Trim", -24.0f, 24.0f, 0.0f, Unit::dB));
    v.push_back (b ("in_pol_l", "Pre-Clean Polarity L (unused)", false)); // D-064: no polarity buttons, the DSP ignores them
    v.push_back (b ("in_pol_r", "Pre-Clean Polarity R (unused)", false));
    v.push_back (b ("hpf_on", "Subsonic On (unused)", false));
    v.push_back (f ("hpf_freq", "Subsonic Freq (unused)", 15.0f, 60.0f, 25.0f, Unit::hz, 30.0f));
    v.push_back (c ("hpf_slope", "Subsonic Slope (unused)", choice::slopeHpf, 1));

    // ---- 4.2 EQ: D-051 the Pultec EQ (pq_*, appended) replaced the Dynamic EQ; eq_on switches the
    // module, the eq_b*, eq_phase and rs_* IDs stay unused ("(unused)" in their names)
    static constexpr float eqFreqs[eqBands] = { 30.0f, 60.0f, 120.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4800.0f, 8000.0f, 16000.0f };
    v.push_back (b ("eq_on", "Pultec EQ On", false));
    v.push_back (c ("eq_phase", "EQ Phase Mode (unused)", choice::phaseMode, 0, false));
    for (int band = 1; band <= eqBands; ++band)
    {
        const auto n = "EQ " + juce::String (band) + " (unused) ";
        v.push_back (b (eq (band, "on"), n + "On", false));
        if (band == 1)
            v.push_back (c (eq (band, "type"), n + "Type", choice::eqTypeLow, 0));
        else if (band == eqBands)
            v.push_back (c (eq (band, "type"), n + "Type", choice::eqTypeHigh, 0));
        else
            v.push_back (c (eq (band, "type"), n + "Type", choice::eqTypeMid, 0));
        if (band == 1 || band == eqBands)
            v.push_back (c (eq (band, "slope"), n + "Slope", choice::eqCutSlope, 3));
        v.push_back (f (eq (band, "freq"), n + "Freq", 20.0f, 20000.0f, eqFreqs[band - 1], Unit::hz, 640.0f));
        v.push_back (f (eq (band, "gain"), n + "Gain", -18.0f, 18.0f, 0.0f, Unit::dB));
        v.push_back (f (eq (band, "q"), n + "Q", 0.1f, 18.0f, 0.71f, Unit::none, 1.4f));
        v.push_back (c (eq (band, "place"), n + "Placement", choice::placement, 0));
        v.push_back (b (eq (band, "dyn"), n + "Dynamic", false));
        v.push_back (f (eq (band, "thr"), n + "Threshold", -60.0f, 0.0f, -24.0f, Unit::dB));
        v.push_back (f (eq (band, "range"), n + "Range", 0.0f, 18.0f, 6.0f, Unit::dB));
        v.push_back (c (eq (band, "mode"), n + "Dyn Mode", choice::dynMode, 0));
        v.push_back (f (eq (band, "att"), n + "Attack", 0.1f, 100.0f, 10.0f, Unit::ms, 10.0f));
        v.push_back (f (eq (band, "rel"), n + "Release", 5.0f, 1000.0f, 100.0f, Unit::ms, 100.0f));
    }

    // Resonance suppressor (part of 4.2; added in M7, new IDs only)
    v.push_back (b ("rs_on", "Resonance Suppressor On (unused)", false));
    v.back().automatable = false;
    v.push_back (f ("rs_low", "Resonance Low (unused)", 150.0f, 12000.0f, 150.0f, Unit::hz, 1300.0f));
    v.push_back (f ("rs_high", "Resonance High (unused)", 150.0f, 12000.0f, 12000.0f, Unit::hz, 1300.0f));
    v.push_back (f ("rs_depth", "Resonance Depth (unused)", 0.0f, 20.0f, 6.0f, Unit::dB));
    v.push_back (f ("rs_sharp", "Resonance Sharpness (unused)", 0.0f, 100.0f, 50.0f, Unit::percent));
    v.push_back (f ("rs_speed", "Resonance Speed (unused)", 0.0f, 100.0f, 50.0f, Unit::percent));
    v.push_back (f ("rs_mix", "Resonance Mix (unused)", 0.0f, 100.0f, 100.0f, Unit::percent));
    v.push_back (b ("rs_delta", "Resonance Delta Listen (unused)", false));

    // ---- 4.3 Multiband dynamics ------------------------------------------------------------
    // D-048: four bands with the ranges of the mastering table (Sub, Low-mid, High-mid, Air);
    // crossover 4 and band 5 keep their IDs and are unused
    static constexpr float xoDefaults[4] = { 120.0f, 650.0f, 5500.0f, 5500.0f };
    struct MbRanges { float rLo, rHi, rDef, aLo, aHi, aDef, lLo, lHi, lDef; bool relAuto; };
    static constexpr MbRanges mbRanges[mbBandsV1] = {
        { 1.5f, 2.0f, 1.8f, 30.0f, 70.0f, 50.0f, 150.0f, 300.0f, 200.0f, true },  // Sub 20-120 Hz
        { 1.3f, 1.8f, 1.5f, 20.0f, 50.0f, 35.0f, 100.0f, 200.0f, 150.0f, false }, // Low-mid to 650 Hz
        { 1.2f, 1.5f, 1.4f, 10.0f, 30.0f, 20.0f, 50.0f, 150.0f, 100.0f, false },  // High-mid to 5.5 kHz
        { 1.1f, 1.5f, 1.3f, 1.0f, 10.0f, 5.0f, 20.0f, 80.0f, 50.0f, false },      // Air
        { 1.0f, 10.0f, 1.5f, 0.5f, 200.0f, 20.0f, 10.0f, 1000.0f, 200.0f, false }, // unused (old band 5)
    };
    v.push_back (b ("mb_on", "Multiband On", false));
    v.push_back (c ("mb_xover_type", "Multiband Crossover", choice::xoverType, 1, false));
    for (int i = 1; i <= 4; ++i)
        v.push_back (f (mbXo (i), "Crossover " + juce::String (i) + (i > mbBands - 1 ? " (unused)" : ""), 30.0f, 16000.0f, xoDefaults[i - 1], Unit::hz, 700.0f));
    for (int band = 1; band <= mbBandsV1; ++band)
    {
        const auto n = "MB " + juce::String (band) + " " + (band > mbBands ? "(unused) " : "");
        const auto& r = mbRanges[band - 1];
        const bool old = band > mbBands;
        v.push_back (f (mb (band, "thr"), n + "Threshold", -60.0f, 0.0f, -20.0f, Unit::dB));
        v.push_back (f (mb (band, "ratio"), n + "Ratio", r.rLo, r.rHi, r.rDef, Unit::ratio, old ? 2.5f : 0.0f));
        v.push_back (f (mb (band, "att"), n + "Attack", r.aLo, r.aHi, r.aDef, Unit::ms, old ? 20.0f : 0.0f));
        v.push_back (f (mb (band, "rel"), n + "Release", r.lLo, r.lHi, r.lDef, Unit::ms, old ? 150.0f : 0.0f));
        v.push_back (b (mb (band, "rel_auto"), n + "Release Auto", r.relAuto));
        v.push_back (f (mb (band, "knee"), n + "Knee", 0.0f, 12.0f, 6.0f, Unit::dB));
        v.push_back (f (mb (band, "makeup"), n + "Makeup", -12.0f, 12.0f, 0.0f, Unit::dB));
        v.push_back (f (mb (band, "mix"), n + "Mix", 0.0f, 100.0f, 100.0f, Unit::percent));
        v.push_back (f (mb (band, "link"), n + "Stereo Link", 0.0f, 100.0f, 100.0f, Unit::percent));
        v.push_back (c (mb (band, "mode"), n + "Mode", choice::stereoMode, 0));
        v.push_back (b (mb (band, "solo"), n + "Solo", false));
        v.push_back (b (mb (band, "bypass"), n + "Bypass", false));
        v.push_back (f (mb (band, "trim"), n + "Gain Trim", -12.0f, 12.0f, 0.0f, Unit::dB));
    }

    // ---- 4.4 Low-End Manager ---------------------------------------------------------------
    v.push_back (b ("lem_on", "Low-End On", false));
    v.push_back (b ("lem_mono_on", "Mono Maker On", true));
    v.push_back (f ("lem_mono_freq", "Mono Freq", 40.0f, 300.0f, 120.0f, Unit::hz, 120.0f));
    v.push_back (c ("lem_mono_slope", "Mono Slope", choice::slopeHpf, 1));
    v.push_back (f ("lem_mono_amount", "Mono Amount", 0.0f, 100.0f, 100.0f, Unit::percent));
    v.push_back (b ("lem_rot_on", "Phase Rotator On", false));
    v.push_back (f ("lem_rot_freq", "Rotator Freq", 30.0f, 200.0f, 80.0f, Unit::hz, 80.0f));
    v.push_back (f ("lem_rot_angle", "Rotation", 0.0f, 360.0f, 0.0f, Unit::degrees));
    v.push_back (b ("lem_tr_on", "Translator On", false));
    v.push_back (f ("lem_tr_amount", "Translator Amount", 0.0f, 100.0f, 0.0f, Unit::percent));
    v.push_back (f ("lem_tr_mix", "Translator 2nd/3rd", 0.0f, 100.0f, 50.0f, Unit::percent));

    // ---- 4.5 Bus compressor ----------------------------------------------------------------
    v.push_back (b ("bus_on", "Bus Comp On", false));
    v.push_back (c ("bus_model", "Bus Comp Model", choice::busModel, 0));
    v.push_back (f ("bus_thr", "Bus Comp Threshold", -40.0f, 0.0f, -12.0f, Unit::dB));
    // D-048: the ranges of the mastering table; the ratio moved to bus_ratio_v (appended)
    v.push_back (c ("bus_ratio", "Bus Comp Ratio (unused)", choice::busRatio, 1));
    v.push_back (f ("bus_att", "Bus Comp Attack", 10.0f, 50.0f, 25.0f, Unit::ms));
    v.push_back (f ("bus_rel", "Bus Comp Release", 100.0f, 400.0f, 200.0f, Unit::ms));
    v.push_back (b ("bus_rel_auto", "Bus Comp Release Auto", true));
    v.push_back (c ("bus_knee", "Bus Comp Knee", choice::knee, 0));
    v.push_back (f ("bus_sc_hpf", "Bus Comp SC HPF", 40.0f, 150.0f, 90.0f, Unit::hz));
    v.push_back (f ("bus_mix", "Bus Comp Mix", 70.0f, 100.0f, 100.0f, Unit::percent));
    v.push_back (f ("bus_detect", "Bus Comp Peak/RMS", 0.0f, 100.0f, 50.0f, Unit::percent));
    v.push_back (f ("bus_link", "Bus Comp Stereo Link", 70.0f, 100.0f, 100.0f, Unit::percent));
    v.push_back (b ("bus_makeup_auto", "Bus Comp Auto Makeup", false));

    // ---- 4.6 Saturation --------------------------------------------------------------------
    v.push_back (b ("sat_on", "Saturation On", false));
    // the crossovers of the three-band Saturation; fixed bands since D-047, kept for old projects
    v.push_back (f ("sat_xo1_freq", "Saturation Old Low/Mid", 60.0f, 500.0f, 150.0f, Unit::hz, 160.0f));
    v.push_back (f ("sat_xo2_freq", "Saturation Old Mid/High", 1000.0f, 10000.0f, 3000.0f, Unit::hz, 3000.0f));
    for (int band = 1; band <= satBandsV1; ++band)
    {
        const auto n = juce::String ("Saturation ") + satBandNames[band - 1] + " ";
        v.push_back (f (sat (band, "drive"), n + "Drive", 0.0f, 24.0f, 0.0f, Unit::dB));
        v.push_back (c (sat (band, "type"), n + "Type", choice::satType, 0));
        v.push_back (f (sat (band, "bias"), n + "Asymmetry", 0.0f, 100.0f, 0.0f, Unit::percent));
        v.push_back (f (sat (band, "mix"), n + "Mix", 0.0f, 100.0f, 100.0f, Unit::percent));
        v.push_back (f (sat (band, "out"), n + "Output", -12.0f, 12.0f, 0.0f, Unit::dB));
    }

    // ---- 4.7 Stereo ------------------------------------------------------------------------
    v.push_back (b ("st_on", "Stereo On", false));
    v.push_back (f ("st_split_freq", "Stereo Mid/High Split", 1000.0f, 10000.0f, 4000.0f, Unit::hz, 3500.0f));
    v.push_back (f ("st_mid_width", "Mid Width", 0.0f, 200.0f, 100.0f, Unit::percent));
    v.push_back (f ("st_high_width", "High Width", 0.0f, 200.0f, 100.0f, Unit::percent));
    v.push_back (f ("st_ms_balance", "Mid/Side Balance", -6.0f, 6.0f, 0.0f, Unit::dB));
    v.push_back (b ("st_guard_on", "Correlation Guard", false));
    v.push_back (f ("st_guard_thr", "Guard Threshold", -1.0f, 1.0f, 0.0f, Unit::none));

    // ---- 4.8 Clipper -----------------------------------------------------------------------
    // the Clipper was replaced by the Inflator (D-038): clip_on is the Inflator switch, the other
    // clip_* parameters stay so that older projects load, but they no longer act
    v.push_back (b ("clip_on", "Inflator On", false));
    v.push_back (c ("clip_type", "Clipper Type", choice::clipType, 1));
    v.push_back (f ("clip_thr", "Clipper Threshold", -12.0f, 0.0f, -1.0f, Unit::dBFS));
    v.push_back (f ("clip_shape", "Clipper Shape", 0.0f, 100.0f, 50.0f, Unit::percent));
    v.push_back (f ("clip_mix", "Clipper Mix", 0.0f, 100.0f, 100.0f, Unit::percent));
    v.push_back (b ("clip_lowprot", "Clipper Low Protect", true));

    // ---- 4.9 Limiter -----------------------------------------------------------------------
    v.push_back (b ("lim_on", "Limiter On", false));
    v.push_back (f ("lim_lookahead", "Limiter Lookahead", 0.5f, 10.0f, 2.0f, Unit::ms, 0.0f, 0.1f));
    v.back().automatable = false;
    v.push_back (f ("lim_rel", "Limiter Release", 10.0f, 500.0f, 100.0f, Unit::ms, 80.0f));
    v.push_back (b ("lim_rel_auto", "Limiter Release Auto", true));
    v.push_back (c ("lim_mode", "Limiter Mode", choice::limMode, 1));
    v.push_back (f ("lim_drive", "Limiter Drive", 0.0f, 24.0f, 0.0f, Unit::dB));
    v.push_back (f ("lim_ceiling", "Limiter Ceiling", -3.0f, 0.0f, -1.0f, Unit::dBTP));
    v.push_back (f ("lim_link", "Limiter Stereo Link", 0.0f, 100.0f, 100.0f, Unit::percent));
    v.push_back (f ("lim_transient", "Limiter Transients", 0.0f, 100.0f, 0.0f, Unit::percent));

    // ---- 4.10 Output -----------------------------------------------------------------------
    // D-050: the Output card is gone; out_gain is the Last Stand of the Limiter (gain before the
    // final Ceiling stage), the dither stays at the end of the chain and is always on
    v.push_back (b ("out_on", "Output On (unused)", true));
    v.push_back (f ("out_gain", "Limiter Last Stand", -12.0f, 12.0f, 0.0f, Unit::dB));
    v.push_back (c ("out_dither", "Dither", choice::dither, 0));
    v.push_back (c ("out_bits", "Dither Bits", choice::ditherBits, 1));

    // ---- added in 0.7 (mockup v12, D-032): appended so that older projects keep their order --
    for (int band = 1; band <= satBandsV1; ++band)
    {
        const auto n = juce::String ("Saturation ") + satBandNames[band - 1] + " ";
        v.push_back (b (sat (band, "solo"), n + "Solo", false));
        v.push_back (b (sat (band, "mute"), n + "Mute", false));
    }
    // mockup v15 (D-035)
    v.push_back (f ("clip_drive", "Clipper Drive", 0.0f, 24.0f, 0.0f, Unit::dB));
    {
        auto target = f ("out_target", "Output Target Loudness (unused)", -30.0f, -3.0f, -9.0f, Unit::lufs, 0.0f, 0.1f);
        target.automatable = false; // a setting for Reach target, not a sound parameter
        v.push_back (target);
    }
    // Inflator (mockup v17, D-038)
    v.push_back (f ("infl_input", "Inflator Input", -6.0f, 12.0f, 0.0f, Unit::dB));
    v.push_back (f ("infl_effect", "Inflator Effect", 0.0f, 100.0f, 30.0f, Unit::percent, 0.0f, 1.0f));
    v.push_back (f ("infl_curve", "Inflator Curve", -50.0f, 50.0f, 0.0f, Unit::none, 0.0f, 1.0f));
    v.push_back (f ("infl_output", "Inflator Output", -12.0f, 0.0f, 0.0f, Unit::dB));
    v.push_back (b ("infl_clip", "Inflator Clip 0 dB", true));
    v.push_back (b ("infl_split", "Inflator Band Split", false));
    // spectral Limiter (mockup v16, D-037); the band count changes the latency, so it is not automatable
    v.push_back (c ("lim_bands", "Limiter Bands", choice::limBands, 3, false));
    v.push_back (f ("lim_adapt_gain", "Limiter Adaptive Gain", 0.0f, 12.0f, 3.0f, Unit::dB, 0.0f, 0.1f)); // D-052: default 3 (was 6)
    v.push_back (f ("lim_adapt_speed", "Limiter Adaptive Speed", 0.0f, 100.0f, 70.0f, Unit::percent, 0.0f, 1.0f));
    v.push_back (f ("lim_adapt_trans", "Limiter Adaptive Transients", 0.0f, 100.0f, 50.0f, Unit::percent, 0.0f, 1.0f));
    // D-042: spectral clipper, slow first stage (leveler), transient softening
    v.push_back (f ("lim_clip", "Limiter Clip", 0.0f, 9.0f, 0.0f, Unit::dB, 0.0f, 0.1f));
    v.push_back (f ("lim_leveler", "Limiter Leveler", 0.0f, 100.0f, 0.0f, Unit::percent, 0.0f, 1.0f));
    v.push_back (f ("lim_soften", "Limiter Soften", 0.0f, 100.0f, 0.0f, Unit::percent, 0.0f, 1.0f));
    v.push_back (f ("lim_density", "Limiter Density", 0.0f, 100.0f, 0.0f, Unit::percent, 0.0f, 1.0f));
    v.push_back (f ("lim_out_clip", "Limiter Output Clip", 0.0f, 6.0f, 0.0f, Unit::dB, 0.0f, 0.1f));

    // D-047: Saturation bands 4-6 (Mid, Presence, Air), appended
    for (int band = satBandsV1 + 1; band <= satBands; ++band)
    {
        const auto n = juce::String ("Saturation ") + satBandNames[band - 1] + " ";
        v.push_back (f (sat (band, "drive"), n + "Drive", 0.0f, 24.0f, 0.0f, Unit::dB));
        v.push_back (c (sat (band, "type"), n + "Type", choice::satType, 0));
        v.push_back (f (sat (band, "bias"), n + "Asymmetry", 0.0f, 100.0f, 0.0f, Unit::percent));
        v.push_back (f (sat (band, "mix"), n + "Mix", 0.0f, 100.0f, 100.0f, Unit::percent));
        v.push_back (f (sat (band, "out"), n + "Output", -12.0f, 12.0f, 0.0f, Unit::dB));
        v.push_back (b (sat (band, "solo"), n + "Solo", false));
        v.push_back (b (sat (band, "mute"), n + "Mute", false));
    }

    // D-048: Bus Comp continuous ratio and manual makeup, appended
    v.push_back (f ("bus_ratio_v", "Bus Comp Ratio", 1.2f, 4.0f, 2.0f, Unit::ratio));
    v.back().snapValues = { 1.2f, 1.5f, 2.0f, 3.0f, 4.0f }; // D-052: only the glue ratios
    v.push_back (f ("bus_makeup", "Bus Comp Makeup", 0.0f, 4.0f, 0.0f, Unit::dB));

    // D-050: Multiband auto gain per band (the band gets back its average gain reduction), appended
    for (int band = 1; band <= mbBands; ++band)
        v.push_back (b (mb (band, "auto_gain"), "MB " + juce::String (band) + " Auto Gain", false));

    // D-051: the Pultec EQ (EQP-1A model), knobs 0..10 like the hardware, appended
    v.push_back (c ("pq_lo_freq", "Pultec Low Freq", choice::pqLoFreq, 2));
    v.push_back (f ("pq_lo_boost", "Pultec Low Boost", 0.0f, 10.0f, 0.0f, Unit::none));
    v.push_back (f ("pq_lo_atten", "Pultec Low Atten", 0.0f, 10.0f, 0.0f, Unit::none));
    v.push_back (c ("pq_hi_freq", "Pultec High Boost Freq", choice::pqHiFreq, 4));
    v.push_back (f ("pq_hi_boost", "Pultec High Boost", 0.0f, 10.0f, 0.0f, Unit::none));
    v.push_back (f ("pq_hi_bw", "Pultec Bandwidth", 0.0f, 10.0f, 5.0f, Unit::none));
    v.push_back (c ("pq_hi_atten_freq", "Pultec High Atten Freq", choice::pqHiAttenFreq, 2));
    v.push_back (f ("pq_hi_atten", "Pultec High Atten", 0.0f, 10.0f, 0.0f, Unit::none));
    v.push_back (f ("pq_out", "Pultec Output", -12.0f, 12.0f, 0.0f, Unit::dB));

    // D-052: listen to the band below the Mono frequency of the Low-End (ears only), appended
    v.push_back (b ("lem_mono_solo", "Low-End Mono Solo", false));
    v.back().automatable = false;

    // D-053: the Low-End rework (Sub Synth, Bass Lift, Harmonics characters, Tighten, Delta), appended
    v.push_back (b ("lem_sub_on", "Sub Synth On", false));
    v.push_back (c ("lem_sub_mode", "Sub Synth Mode", choice::subMode, 0));
    v.push_back (f ("lem_sub_amount", "Sub Synth Amount", 0.0f, 100.0f, 0.0f, Unit::percent));
    v.push_back (f ("lem_sub_tune", "Sub Synth Tune", 30.0f, 90.0f, 45.0f, Unit::hz));
    v.push_back (f ("lem_sub_decay", "Sub Synth Decay", 40.0f, 600.0f, 220.0f, Unit::ms, 200.0f));
    v.push_back (b ("lem_sub_octave", "Sub Synth Octave Down", false));
    v.push_back (f ("lem_lift_db", "Bass Lift", 0.0f, 6.0f, 0.0f, Unit::dB, 0.0f, 0.1f));
    v.push_back (f ("lem_lift_freq", "Bass Lift Freq", 60.0f, 200.0f, 110.0f, Unit::hz, 110.0f));
    v.push_back (c ("lem_harm_char", "Harmonics Character", choice::harmChar, 0));
    v.push_back (f ("lem_harm_tone", "Harmonics Tone", -100.0f, 100.0f, 0.0f, Unit::percent));
    v.push_back (f ("lem_tight_amount", "Tighten Amount", 0.0f, 100.0f, 0.0f, Unit::percent));
    v.push_back (f ("lem_tight_speed", "Tighten Speed", 0.0f, 100.0f, 50.0f, Unit::percent));
    v.push_back (b ("lem_delta", "Low-End Delta", false));
    v.back().automatable = false;

    // D-054: low cut and high cut after the Pultec, on switches of Bass Lift and Tighten, the Sub
    // Synth decay in note values of the project tempo, appended
    v.push_back (f ("pq_lowcut", "Pultec Low Cut", 10.0f, 300.0f, 10.0f, Unit::hz, 50.0f));
    v.back().offEnd = -1;
    v.push_back (f ("pq_highcut", "Pultec High Cut", 3000.0f, 22000.0f, 22000.0f, Unit::hz, 10000.0f));
    v.back().offEnd = 1;
    v.push_back (b ("lem_lift_on", "Bass Lift On", true));
    v.push_back (b ("lem_tight_on", "Tighten On", true));
    v.push_back (c ("lem_sub_decay_sync", "Sub Synth Decay Sync", choice::decaySync, 0));

    // D-060: Stereo L/R balance and Side solo per band (mockup v27), appended
    v.push_back (f ("st_lr_balance", "Stereo L/R Balance", -3.0f, 3.0f, 0.0f, Unit::dB, 0.0f, 0.1f));
    v.push_back (b ("st_solo_mid", "Stereo Mid Side Solo", false));
    v.back().automatable = false;
    v.push_back (b ("st_solo_high", "Stereo High Side Solo", false));
    v.back().automatable = false;

    // D-062: the Pre-Clean EQ (mockup v28), appended
    v.push_back (f ("pc_sub_freq", "Pre-Clean Sub Freq", 18.0f, 35.0f, 24.0f, Unit::hz));
    v.push_back (f ("pc_mud_freq", "Pre-Clean Mud Freq", 130.0f, 450.0f, 250.0f, Unit::hz, 242.0f));
    v.push_back (f ("pc_mud_cut", "Pre-Clean Mud Cut", 0.0f, 4.5f, 0.0f, Unit::dBCut, 0.0f, 0.1f));
    v.push_back (f ("pc_fizz_freq", "Pre-Clean Fizz Freq", 2200.0f, 6500.0f, 3500.0f, Unit::hz, 3782.0f));
    v.push_back (f ("pc_fizz_cut", "Pre-Clean Fizz Cut", 0.0f, 4.0f, 0.0f, Unit::dBCut, 0.0f, 0.1f));
    v.push_back (b ("pc_side_lc", "Pre-Clean Side Low-Cut", false));
    v.push_back (b ("pc_listen", "Pre-Clean Auto-Listen (unused)", true)); // D-063: replaced by pc_solo_mud / pc_solo_fizz
    v.back().automatable = false;
    v.push_back (b ("pc_trim_auto", "Pre-Clean Auto Trim", false));
    v.back().automatable = false;
    // D-063: manual band solo of the Pre-Clean, and the processing mode for small host buffers
    v.push_back (b ("pc_solo_mud", "Pre-Clean Mud Solo", false));
    v.back().automatable = false;
    v.push_back (b ("pc_solo_fizz", "Pre-Clean Fizz Solo", false));
    v.back().automatable = false;
    v.push_back (c ("proc_mode", "Processing Mode", choice::procMode, 0, false));
    // D-064: Solo of each Low-End section (ears only), appended
    for (auto [id, name] : { std::pair { "lem_sub_solo", "Sub Synth Solo" }, { "lem_lift_solo", "Bass Lift Solo" }, { "lem_harm_solo", "Harmonics Solo" },
                             { "lem_tight_solo", "Tighten Solo" }, { "lem_rot_solo", "Phase Solo" } })
    {
        v.push_back (b (id, name, false));
        v.back().automatable = false;
    }
    return v;
}
} // namespace

const std::vector<Spec>& all()
{
    static const std::vector<Spec> specs = build();
    return specs;
}

const Spec* find (const juce::String& id)
{
    static const auto index = []
    {
        std::unordered_map<std::string, size_t> m;
        const auto& specs = all();
        for (size_t i = 0; i < specs.size(); ++i)
            m.emplace (specs[i].id.toStdString(), i);
        return m;
    }();

    const auto it = index.find (id.toStdString());
    return it == index.end() ? nullptr : &all()[it->second];
}

namespace
{
juce::String formatWith (const Spec& spec, float value, int decimals)
{
    if (spec.kind == Kind::toggle)
        return value >= 0.5f ? "On" : "Off";
    if (spec.kind == Kind::choice)
        return spec.choices[juce::jlimit (0, spec.choices.size() - 1, juce::roundToInt (value))];
    if ((spec.offEnd < 0 && value <= spec.minValue + 1.0e-3f * (spec.maxValue - spec.minValue))
        || (spec.offEnd > 0 && value >= spec.maxValue - 1.0e-3f * (spec.maxValue - spec.minValue)))
        return "Off";

    const auto signedDb = [] (float x, int decimals)
    {
        const auto s = juce::String (std::abs (x), decimals);
        return (x < -0.00049f ? juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) : juce::String()) + s;
    };

    switch (spec.unit)
    {
        case Unit::dB: return signedDb (value, decimals < 0 ? 1 : decimals) + " dB";
        case Unit::dBTP: return signedDb (value, decimals < 0 ? 1 : decimals) + " dBTP";
        case Unit::dBFS: return signedDb (value, decimals < 0 ? 1 : decimals) + " dBFS";
        case Unit::lufs: return signedDb (value, decimals < 0 ? 1 : decimals) + " LUFS";
        case Unit::dBCut: return signedDb (-value, decimals < 0 ? 1 : decimals) + " dB";
        case Unit::hz:
            if (value >= 1000.0f)
                return juce::String (value / 1000.0f, value >= 10000.0f ? 1 : 2) + " kHz";
            return juce::String (juce::roundToInt (value)) + " Hz";
        case Unit::ms:
            if (value >= 1000.0f)
                return juce::String (value / 1000.0f, 2) + " s";
            return juce::String (value, decimals >= 0 ? decimals : (value < 10.0f ? 1 : 0)) + " ms";
        case Unit::percent: return juce::String (juce::roundToInt (value)) + "%";
        case Unit::ratio:
            if (decimals < 0 && std::abs (value - std::round (value)) < 0.01f)
                return juce::String (juce::roundToInt (value)) + ":1"; // 2:1, not 2.0:1
            return juce::String (value, decimals >= 0 ? decimals : (value < 10.0f ? 1 : 0)) + ":1";
        case Unit::degrees: return juce::String (juce::roundToInt (value)) + juce::String (juce::CharPointer_UTF8 ("\xc2\xb0"));
        case Unit::none: break;
    }

    return juce::String (value, decimals >= 0 ? decimals : (std::abs (value) < 10.0f ? 2 : 1));
}
} // namespace

juce::String formatValue (const Spec& spec, float value) { return formatWith (spec, value, -1); }

float knobStep (const Spec& spec)
{
    if (spec.kind != Kind::floating || ! spec.snapValues.empty())
        return 0.0f; // a parameter with its own values steps through them (D-052)
    switch (spec.unit)
    {
        case Unit::ratio:
        case Unit::dBCut:
        case Unit::dBTP: return 0.1f;
        case Unit::none: return spec.maxValue - spec.minValue <= 20.0f ? 0.1f : 1.0f;
        default: return 1.0f;
    }
}

juce::String formatStepped (const Spec& spec, float value, float step)
{
    if (spec.kind != Kind::floating || step <= 0.0f)
        return formatValue (spec, value);
    const int decimals = step >= 0.999f ? 0 : (step >= 0.0999f ? 1 : 2);
    if (value > spec.minValue && value < spec.maxValue) // the range ends print as they are
        value = std::round (value / step) * step;
    else if (decimals == 0 && std::abs (value - std::round (value)) > 1.0e-3f)
        return formatValue (spec, value); // e.g. a 0.5 ms minimum
    return formatWith (spec, value, decimals);
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    for (const auto& s : all())
    {
        const juce::ParameterID pid { s.id, idVersion };
        const auto attributes = juce::AudioProcessorParameter::Category::genericParameter;
        juce::ignoreUnused (attributes);

        switch (s.kind)
        {
            case Kind::toggle:
                layout.add (std::make_unique<juce::AudioParameterBool> (
                    pid, s.name, s.defaultValue >= 0.5f,
                    juce::AudioParameterBoolAttributes().withAutomatable (s.automatable)));
                break;

            case Kind::choice:
                layout.add (std::make_unique<juce::AudioParameterChoice> (
                    pid, s.name, s.choices, juce::roundToInt (s.defaultValue),
                    juce::AudioParameterChoiceAttributes().withAutomatable (s.automatable)));
                break;

            case Kind::floating:
            {
                juce::NormalisableRange<float> range (s.minValue, s.maxValue, s.step);
                if (s.centre > 0.0f)
                    range.setSkewForCentre (s.centre);
                if (! s.snapValues.empty())
                {
                    // the travel steps evenly through the allowed values (D-052)
                    const auto vals = s.snapValues;
                    const auto nearest = [vals] (float v)
                    {
                        size_t best = 0;
                        for (size_t i = 1; i < vals.size(); ++i)
                            if (std::abs (vals[i] - v) < std::abs (vals[best] - v))
                                best = i;
                        return best;
                    };
                    const float last = (float) std::max<size_t> (1, vals.size() - 1);
                    range = juce::NormalisableRange<float> (
                        s.minValue, s.maxValue,
                        [vals, last] (float, float, float n) { return vals[(size_t) juce::jlimit (0, (int) vals.size() - 1, juce::roundToInt (n * last))]; },
                        [nearest, last] (float, float, float v) { return (float) nearest (v) / last; },
                        [vals, nearest] (float, float, float v) { return vals[nearest (v)]; });
                }

                const Spec* specPtr = &s;
                layout.add (std::make_unique<juce::AudioParameterFloat> (
                    pid, s.name, range, s.defaultValue,
                    juce::AudioParameterFloatAttributes()
                        .withAutomatable (s.automatable)
                        .withStringFromValueFunction ([specPtr] (float x, int) { return formatValue (*specPtr, x); })));
                break;
            }
        }
    }

    return layout;
}

Raw::Raw (juce::AudioProcessorValueTreeState& state) : apvts (state) {}

std::atomic<float>* Raw::get (const juce::String& id) const
{
    auto* p = apvts.getRawParameterValue (id);
    jassert (p != nullptr);
    return p;
}

bool migrateSaturation (std::map<juce::String, float>& values)
{
    if (values.count (sat (1, "drive")) == 0 || values.count (sat (4, "drive")) > 0)
        return false;
    const auto get = [&values] (const juce::String& id, float fallback) { const auto it = values.find (id); return it != values.end() ? it->second : fallback; };
    const float x1 = get ("sat_xo1_freq", 150.0f), x2 = get ("sat_xo2_freq", 3000.0f);
    static const char* const fields[] = { "drive", "type", "bias", "mix", "out", "solo", "mute" };
    static const float defaults[] = { 0.0f, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, 0.0f };
    // the old three bands, read before anything is overwritten
    float old[3][7];
    for (int b = 0; b < 3; ++b)
        for (int f = 0; f < 7; ++f)
            old[b][f] = get (sat (b + 1, fields[f]), defaults[f]);
    static const double centres[satBands] = { 35.0, 95.0, 274.0, 1000.0, 3464.0, 9798.0 };
    for (int b = 0; b < satBands; ++b)
    {
        const int src = centres[b] < x1 ? 0 : (centres[b] < x2 ? 1 : 2);
        for (int f = 0; f < 7; ++f)
            values[sat (b + 1, fields[f])] = old[src][f];
    }
    return true;
}

bool migrateCompressors (std::map<juce::String, float>& values)
{
    if (values.count ("bus_ratio") == 0 || values.count ("bus_ratio_v") > 0)
        return false;
    const auto get = [&values] (const juce::String& id, float fallback) { const auto it = values.find (id); return it != values.end() ? it->second : fallback; };
    const auto clampTo = [&values] (const juce::String& id)
    {
        if (const auto* s = find (id); s != nullptr && s->kind == Kind::floating)
            if (auto it = values.find (id); it != values.end())
                it->second = juce::jlimit (s->minValue, s->maxValue, it->second);
    };

    // Bus Comp
    values["bus_ratio_v"] = juce::jlimit (1.2f, 4.0f, busRatioValues[juce::jlimit (0, 5, juce::roundToInt (get ("bus_ratio", 1.0f)))]);
    for (const auto* id : { "bus_att", "bus_rel", "bus_sc_hpf", "bus_mix", "bus_link" })
        clampTo (id);

    // Multiband: five old bands to four
    static const char* const fields[] = { "thr", "ratio", "att", "rel", "rel_auto", "knee", "makeup", "mix", "link", "mode", "solo", "bypass", "trim" };
    constexpr int numFields = (int) std::size (fields);
    const bool wasOn = get ("mb_on", 0.0f) >= 0.5f;
    float oldXo[4];
    static const float oldXoDefaults[4] = { 80.0f, 250.0f, 1500.0f, 5500.0f };
    for (int i = 0; i < 4; ++i)
        oldXo[i] = get (mbXo (i + 1), oldXoDefaults[i]);
    float old[mbBandsV1][numFields];
    for (int b = 0; b < mbBandsV1; ++b)
        for (int f = 0; f < numFields; ++f)
        {
            const auto* s = find (mb (b + 1, fields[f]));
            old[b][f] = get (mb (b + 1, fields[f]), s != nullptr ? s->defaultValue : 0.0f);
        }
    static const double centres[mbBands] = { 49.0, 279.0, 1891.0, 10488.0 }; // geometric centres of the new bands
    for (int b = 0; b < mbBands; ++b)
    {
        int src = 0;
        while (src < 4 && centres[b] >= oldXo[src])
            ++src;
        for (int f = 0; f < numFields; ++f)
        {
            const auto id = mb (b + 1, fields[f]);
            const auto* s = find (id);
            values[id] = wasOn ? old[src][f] : (s != nullptr ? s->defaultValue : old[src][f]);
            clampTo (id);
        }
    }
    for (int i = 1; i < mbBands; ++i)
        values[mbXo (i)] = find (mbXo (i))->defaultValue;
    return true;
}
bool migratePreClean (std::map<juce::String, float>& values)
{
    if (values.count ("pc_sub_freq") > 0)
        return false;
    const auto get = [&values] (const juce::String& id, float fallback) { const auto it = values.find (id); return it != values.end() ? it->second : fallback; };
    const bool hpf = get ("hpf_on", 0.0f) >= 0.5f;
    values["pc_sub_freq"] = hpf ? juce::jlimit (18.0f, 35.0f, get ("hpf_freq", 25.0f)) : 18.0f;
    values["in_on"] = get ("in_on", 1.0f); // the Input was on by default
    values["pc_mud_cut"] = 0.0f;
    values["pc_fizz_cut"] = 0.0f;
    values["pc_side_lc"] = 0.0f;
    values["pc_trim_auto"] = 0.0f;
    return true;
}
} // namespace mm::params
