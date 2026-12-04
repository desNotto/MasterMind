#include "dsp/MasterChain.h"

#include <bit>
#include <cstdint>

namespace mm::dsp
{
bool containsNonFinite (const juce::AudioBuffer<float>& buffer) noexcept
{
    constexpr std::uint32_t exponentMask = 0x7f800000u;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        const float* d = buffer.getReadPointer (ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            if ((std::bit_cast<std::uint32_t> (d[i]) & exponentMask) == exponentMask)
                return true;
    }
    return false;
}

namespace
{
/** Pre-resolved parameter pointers (lookups by string are not real-time safe). */
struct ParamPtrsImpl
{
    using A = std::atomic<float>*;
    A quality, procMode, inTrim, polL, polR, pcSub, pcMudF, pcMudC, pcFizzF, pcFizzC, pcSide, pcSoloMud, pcSoloFizz, pcAuto;
    A pqLoFreq, pqLoBoost, pqLoAtten, pqHiFreq, pqHiBoost, pqHiBw, pqHiAttenFreq, pqHiAtten, pqOut, pqLowCut, pqHighCut;
    A mbType;
    std::array<A, Multiband::numXo> mbXo {};
    struct MbBand { A thr, ratio, att, rel, relAuto, knee, makeup, mix, link, mode, solo, bypass, trim, autoGain; };
    std::array<MbBand, Multiband::numBands> mbb {};
    A monoOn, monoFreq, monoSlope, monoAmount, monoSolo, subSolo, liftSolo, harmSolo, tightSolo, rotSolo, rotOn, rotFreq, rotAngle, trOn, trAmount, trMix;
    A subOn, subMode, subAmount, subTune, subDecay, subOctave, liftDb, liftFreq, harmChar, harmTone, tightAmount, tightSpeed, leDelta;
    A liftOn, tightOn, subDecaySync;
    A busModel, busThr, busRatio, busAtt, busRel, busRelAuto, busKnee, busSc, busMix, busDetect, busLink, busMakeup, busMakeupDb;
    struct SatBand { A drive, type, bias, mix, out, solo, mute; };
    std::array<SatBand, params::satBands> satb {};
    A stSplit, stMid, stHigh, stBal, stGuard, stGuardThr, stLr, stSoloMid, stSoloHigh;
    A inflInput, inflEffect, inflCurve, inflOutput, inflClip, inflSplit;
    A limLook, limRel, limRelAuto, limMode, limDrive, limCeil, limLink, limTrans, limBands, limAGain, limASpeed, limATrans, limClip, limLevel, limSoft, limDens, limOutClip;
    A outGain, outDither, outBits;
};

ParamPtrsImpl resolve (const params::Raw& r)
{
    using namespace params;
    ParamPtrsImpl p {};
    p.quality = r.get ("quality");
    p.procMode = r.get ("proc_mode");
    p.inTrim = r.get ("in_trim");
    p.polL = r.get ("in_pol_l");
    p.polR = r.get ("in_pol_r");
    p.pcSub = r.get ("pc_sub_freq");
    p.pcMudF = r.get ("pc_mud_freq");
    p.pcMudC = r.get ("pc_mud_cut");
    p.pcFizzF = r.get ("pc_fizz_freq");
    p.pcFizzC = r.get ("pc_fizz_cut");
    p.pcSide = r.get ("pc_side_lc");
    p.pcSoloMud = r.get ("pc_solo_mud");
    p.pcSoloFizz = r.get ("pc_solo_fizz");
    p.pcAuto = r.get ("pc_trim_auto");
    p.pqLoFreq = r.get ("pq_lo_freq");
    p.pqLoBoost = r.get ("pq_lo_boost");
    p.pqLoAtten = r.get ("pq_lo_atten");
    p.pqHiFreq = r.get ("pq_hi_freq");
    p.pqHiBoost = r.get ("pq_hi_boost");
    p.pqHiBw = r.get ("pq_hi_bw");
    p.pqHiAttenFreq = r.get ("pq_hi_atten_freq");
    p.pqHiAtten = r.get ("pq_hi_atten");
    p.pqOut = r.get ("pq_out");
    p.pqLowCut = r.get ("pq_lowcut");
    p.pqHighCut = r.get ("pq_highcut");
    p.mbType = r.get ("mb_xover_type");
    for (int i = 1; i <= Multiband::numXo; ++i)
        p.mbXo[(size_t) i - 1] = r.get (mbXo (i));
    for (int b = 1; b <= Multiband::numBands; ++b)
    {
        auto& m = p.mbb[(size_t) b - 1];
        m.thr = r.get (mb (b, "thr"));
        m.ratio = r.get (mb (b, "ratio"));
        m.att = r.get (mb (b, "att"));
        m.rel = r.get (mb (b, "rel"));
        m.relAuto = r.get (mb (b, "rel_auto"));
        m.knee = r.get (mb (b, "knee"));
        m.makeup = r.get (mb (b, "makeup"));
        m.mix = r.get (mb (b, "mix"));
        m.link = r.get (mb (b, "link"));
        m.mode = r.get (mb (b, "mode"));
        m.solo = r.get (mb (b, "solo"));
        m.bypass = r.get (mb (b, "bypass"));
        m.trim = r.get (mb (b, "trim"));
        m.autoGain = r.get (mb (b, "auto_gain"));
    }
    p.monoOn = r.get ("lem_mono_on");
    p.monoFreq = r.get ("lem_mono_freq");
    p.monoSlope = r.get ("lem_mono_slope");
    p.monoAmount = r.get ("lem_mono_amount");
    p.monoSolo = r.get ("lem_mono_solo");
    p.subSolo = r.get ("lem_sub_solo");
    p.liftSolo = r.get ("lem_lift_solo");
    p.harmSolo = r.get ("lem_harm_solo");
    p.tightSolo = r.get ("lem_tight_solo");
    p.rotSolo = r.get ("lem_rot_solo");
    p.rotOn = r.get ("lem_rot_on");
    p.rotFreq = r.get ("lem_rot_freq");
    p.rotAngle = r.get ("lem_rot_angle");
    p.trOn = r.get ("lem_tr_on");
    p.trAmount = r.get ("lem_tr_amount");
    p.trMix = r.get ("lem_tr_mix");
    p.subOn = r.get ("lem_sub_on");
    p.subMode = r.get ("lem_sub_mode");
    p.subAmount = r.get ("lem_sub_amount");
    p.subTune = r.get ("lem_sub_tune");
    p.subDecay = r.get ("lem_sub_decay");
    p.subOctave = r.get ("lem_sub_octave");
    p.liftDb = r.get ("lem_lift_db");
    p.liftFreq = r.get ("lem_lift_freq");
    p.harmChar = r.get ("lem_harm_char");
    p.harmTone = r.get ("lem_harm_tone");
    p.tightAmount = r.get ("lem_tight_amount");
    p.tightSpeed = r.get ("lem_tight_speed");
    p.leDelta = r.get ("lem_delta");
    p.liftOn = r.get ("lem_lift_on");
    p.tightOn = r.get ("lem_tight_on");
    p.subDecaySync = r.get ("lem_sub_decay_sync");
    p.busModel = r.get ("bus_model");
    p.busThr = r.get ("bus_thr");
    p.busRatio = r.get ("bus_ratio_v");
    p.busAtt = r.get ("bus_att");
    p.busRel = r.get ("bus_rel");
    p.busRelAuto = r.get ("bus_rel_auto");
    p.busKnee = r.get ("bus_knee");
    p.busSc = r.get ("bus_sc_hpf");
    p.busMix = r.get ("bus_mix");
    p.busDetect = r.get ("bus_detect");
    p.busLink = r.get ("bus_link");
    p.busMakeup = r.get ("bus_makeup_auto");
    p.busMakeupDb = r.get ("bus_makeup");
    for (int b = 1; b <= params::satBands; ++b)
    {
        auto& s = p.satb[(size_t) b - 1];
        s.drive = r.get (sat (b, "drive"));
        s.type = r.get (sat (b, "type"));
        s.bias = r.get (sat (b, "bias"));
        s.mix = r.get (sat (b, "mix"));
        s.out = r.get (sat (b, "out"));
        s.solo = r.get (sat (b, "solo"));
        s.mute = r.get (sat (b, "mute"));
    }
    p.stSplit = r.get ("st_split_freq");
    p.stMid = r.get ("st_mid_width");
    p.stHigh = r.get ("st_high_width");
    p.stBal = r.get ("st_ms_balance");
    p.stGuard = r.get ("st_guard_on");
    p.stGuardThr = r.get ("st_guard_thr");
    p.stLr = r.get ("st_lr_balance");
    p.stSoloMid = r.get ("st_solo_mid");
    p.stSoloHigh = r.get ("st_solo_high");
    p.inflInput = r.get ("infl_input");
    p.inflEffect = r.get ("infl_effect");
    p.inflCurve = r.get ("infl_curve");
    p.inflOutput = r.get ("infl_output");
    p.inflClip = r.get ("infl_clip");
    p.inflSplit = r.get ("infl_split");
    p.limLook = r.get ("lim_lookahead");
    p.limRel = r.get ("lim_rel");
    p.limRelAuto = r.get ("lim_rel_auto");
    p.limMode = r.get ("lim_mode");
    p.limDrive = r.get ("lim_drive");
    p.limCeil = r.get ("lim_ceiling");
    p.limLink = r.get ("lim_link");
    p.limTrans = r.get ("lim_transient");
    p.limBands = r.get ("lim_bands");
    p.limAGain = r.get ("lim_adapt_gain");
    p.limASpeed = r.get ("lim_adapt_speed");
    p.limATrans = r.get ("lim_adapt_trans");
    p.limClip = r.get ("lim_clip");
    p.limLevel = r.get ("lim_leveler");
    p.limSoft = r.get ("lim_soften");
    p.limDens = r.get ("lim_density");
    p.limOutClip = r.get ("lim_out_clip");
    p.outGain = r.get ("out_gain");
    p.outDither = r.get ("out_dither");
    p.outBits = r.get ("out_bits");
    return p;
}

float v (std::atomic<float>* a) noexcept { return a == nullptr ? 0.0f : a->load (std::memory_order_relaxed); }
int iv (std::atomic<float>* a) noexcept { return juce::roundToInt (v (a)); }
bool bv (std::atomic<float>* a) noexcept { return v (a) >= 0.5f; }

PultecEq::Settings pqFrom (const ParamPtrsImpl& p)
{
    PultecEq::Settings s;
    s.loFreq = iv (p.pqLoFreq);
    s.loBoost = v (p.pqLoBoost);
    s.loAtten = v (p.pqLoAtten);
    s.hiFreq = iv (p.pqHiFreq);
    s.hiBoost = v (p.pqHiBoost);
    s.bandwidth = v (p.pqHiBw);
    s.hiAttenFreq = iv (p.pqHiAttenFreq);
    s.hiAtten = v (p.pqHiAtten);
    s.outputDb = v (p.pqOut);
    s.lowCutHz = v (p.pqLowCut);
    s.highCutHz = v (p.pqHighCut);
    return s;
}

Multiband::Settings mbFrom (const ParamPtrsImpl& p)
{
    Multiband::Settings s;
    s.linearPhase = iv (p.mbType) == 1;
    for (int i = 0; i < Multiband::numXo; ++i)
        s.crossovers[(size_t) i] = v (p.mbXo[(size_t) i]);
    for (int b = 0; b < Multiband::numBands; ++b)
    {
        const auto& m = p.mbb[(size_t) b];
        auto& d = s.bands[(size_t) b];
        d.thresholdDb = v (m.thr);
        d.ratio = v (m.ratio);
        d.attackMs = v (m.att);
        d.releaseMs = v (m.rel);
        d.releaseAuto = bv (m.relAuto);
        d.kneeDb = v (m.knee);
        d.makeupDb = v (m.makeup);
        d.mix = v (m.mix) * 0.01f;
        // D-056: no Link knob and no MS button any more: every band is stereo and fully linked
        d.link = 1.0f;
        d.mode = 0;
        juce::ignoreUnused (m.link, m.mode);
        d.solo = bv (m.solo);
        d.bypass = bv (m.bypass);
        d.trimDb = v (m.trim);
        d.autoGain = bv (m.autoGain);
    }
    return s;
}

juce::String keyOf (const Multiband::Settings& s)
{
    juce::String k;
    for (auto x : s.crossovers)
        k << x << ',';
    return k;
}
} // namespace

struct MasterChain::ParamPtrs : ParamPtrsImpl
{
};

MasterChain::MasterChain (juce::AudioProcessorValueTreeState& state) : apvts (state), raw (state)
{
    Module* mods[numModules] = { &preModule, &busModule, &eqModule, &mbModule, &satModule,
                                 &lowEndModule, &stereoModule, &inflModule, &limModule, &outputModule };
    const char* onIds[numModules] = { "in_on", "bus_on", "eq_on", "mb_on", "sat_on",
                                      "lem_on", "st_on", "clip_on", "lim_on", "out_on" };
    for (int i = 0; i < numModules; ++i)
    {
        slots[(size_t) i].module = mods[i];
        // D-050: the Output stage (dither only) has no card any more and is always on
        slots[(size_t) i].onParam = i == output ? nullptr : raw.get (onIds[i]);
    }
    ptrs = std::make_unique<ParamPtrs>();
    static_cast<ParamPtrsImpl&> (*ptrs) = resolve (raw);
}

MasterChain::~MasterChain() = default;

float MasterChain::p (const char* id) const noexcept { return raw.value (id); }
float MasterChain::p (const juce::String& id) const noexcept { return raw.value (id); }

PultecEq::Settings MasterChain::pultecSnapshot() const { return pqFrom (*ptrs); }
Multiband::Settings MasterChain::multibandSnapshot() const
{
    auto s = mbFrom (*ptrs);
    if (lowBufferMode())
        s.linearPhase = false; // D-063: no convolution in the Low buffer mode
    return s;
}

bool MasterChain::lowBufferMode() const noexcept { return ! offlineMode && iv (ptrs->procMode) == 1; }

void MasterChain::readSettings() noexcept
{
    const ParamPtrsImpl& q = *ptrs;

    auto& in = preModule.settings;
    in.trimDb = v (q.inTrim);
    in.autoTrim = bv (q.pcAuto);
    in.polarityL = false; // D-064: the polarity buttons are removed (in_pol_l / in_pol_r unused)
    in.polarityR = false;
    in.subFreq = v (q.pcSub);
    in.mudFreq = v (q.pcMudF);
    in.mudCut = -v (q.pcMudC);
    in.fizzFreq = v (q.pcFizzF);
    in.fizzCut = -v (q.pcFizzC);
    in.sideLowCut = bv (q.pcSide);
    in.listen = bv (q.pcSoloMud) ? 1 : (bv (q.pcSoloFizz) ? 2 : 0); // D-063: manual solo only

    eqModule.settings = pqFrom (q);
    mbModule.settings = mbFrom (q);
    if (lowBufferMode())
        mbModule.settings.linearPhase = false;

    auto& le = lowEndModule.settings;
    le.monoOn = bv (q.monoOn);
    le.monoFreq = v (q.monoFreq);
    le.monoSlope = iv (q.monoSlope);
    le.monoAmount = v (q.monoAmount) * 0.01f;
    le.monoSolo = bv (q.monoSolo);
    // D-064: one section solo at a time (the editor keeps it so; the first one wins)
    le.soloPart = bv (q.subSolo) ? 1 : bv (q.liftSolo) ? 2 : bv (q.harmSolo) ? 3 : bv (q.tightSolo) ? 4 : bv (q.rotSolo) ? 5 : 0;
    if (le.soloPart > 0)
        le.monoSolo = false;
    le.rotOn = bv (q.rotOn);
    le.rotFreq = v (q.rotFreq);
    le.rotAngle = v (q.rotAngle);
    le.trOn = bv (q.trOn);
    le.trAmount = v (q.trAmount) * 0.01f;
    le.trMix = v (q.trMix) * 0.01f;
    le.subOn = bv (q.subOn);
    le.subMode = iv (q.subMode);
    le.subAmount = v (q.subAmount) * 0.01f;
    le.subTune = v (q.subTune);
    le.subDecayMs = v (q.subDecay);
    le.subOctave = bv (q.subOctave);
    le.liftDb = v (q.liftDb);
    le.liftFreq = v (q.liftFreq);
    le.harmChar = iv (q.harmChar);
    le.harmTone = v (q.harmTone) * 0.01f;
    le.tightAmount = v (q.tightAmount) * 0.01f;
    le.tightSpeed = v (q.tightSpeed) * 0.01f;
    le.delta = bv (q.leDelta);
    le.liftOn = bv (q.liftOn);
    le.tightOn = bv (q.tightOn);
    le.subDecaySync = iv (q.subDecaySync);

    auto& bc = busModule.settings;
    bc.model = iv (q.busModel);
    bc.thresholdDb = v (q.busThr);
    bc.ratio = v (q.busRatio);
    bc.attackMs = v (q.busAtt);
    bc.releaseMs = v (q.busRel);
    bc.releaseAuto = bv (q.busRelAuto);
    bc.mediumKnee = iv (q.busKnee) == 1;
    bc.scHpf = v (q.busSc);
    bc.mix = v (q.busMix) * 0.01f;
    bc.rmsAmount = v (q.busDetect) * 0.01f;
    bc.link = v (q.busLink) * 0.01f;
    bc.autoMakeup = bv (q.busMakeup);
    bc.makeupDb = v (q.busMakeupDb);

    auto& sa = satModule.settings;
    for (int b = 0; b < params::satBands; ++b)
    {
        const auto& s = q.satb[(size_t) b];
        auto& d = sa.bands[(size_t) b];
        d.driveDb = v (s.drive);
        d.type = iv (s.type);
        d.bias = v (s.bias) * 0.01f;
        d.mix = v (s.mix) * 0.01f;
        d.outDb = v (s.out);
        d.solo = v (s.solo) >= 0.5f;
        d.mute = v (s.mute) >= 0.5f;
    }

    auto& st = stereoModule.settings;
    st.lowSplit = (slots[lowEnd].on && le.monoOn) ? le.monoFreq : 120.0f;
    st.split = v (q.stSplit);
    st.midWidth = v (q.stMid) * 0.01f;
    st.highWidth = v (q.stHigh) * 0.01f;
    st.balanceDb = v (q.stBal);
    st.guardOn = bv (q.stGuard);
    st.guardThreshold = v (q.stGuardThr);
    st.lrBalanceDb = v (q.stLr);
    st.soloMid = bv (q.stSoloMid);
    st.soloHigh = bv (q.stSoloHigh);

    auto& inf = inflModule.settings;
    inf.inputDb = v (q.inflInput);
    inf.effect = v (q.inflEffect) * 0.01f;
    inf.curve = v (q.inflCurve);
    inf.outputDb = v (q.inflOutput);
    inf.clip = bv (q.inflClip);
    inf.split = bv (q.inflSplit);

    auto& li = limModule.settings;
    li.lookaheadMs = v (q.limLook);
    li.releaseMs = v (q.limRel);
    li.releaseAuto = bv (q.limRelAuto);
    li.mode = iv (q.limMode);
    li.driveDb = v (q.limDrive);
    li.ceilingDb = v (q.limCeil);
    li.link = v (q.limLink) * 0.01f;
    li.transient = v (q.limTrans) * 0.01f;
    li.bands = iv (q.limBands);
    li.adaptGainDb = v (q.limAGain);
    li.adaptSpeed = v (q.limASpeed) * 0.01f;
    li.adaptTrans = v (q.limATrans) * 0.01f;
    li.clipDb = v (q.limClip);
    li.leveler = v (q.limLevel) * 0.01f;
    li.soften = v (q.limSoft) * 0.01f;
    li.density = v (q.limDens) * 0.01f;
    li.outClipDb = v (q.limOutClip);
    li.lastStandDb = v (q.outGain); // D-050: the Output Gain is the Last Stand of the Limiter

    auto& out = outputModule.settings;
    out.gainDb = 0.0f;
    out.dither = iv (q.outDither);
    out.bits = iv (q.outBits);

    const int quality = iv (q.quality);
    // D-063: the Low buffer mode keeps 2x oversampling whatever the Quality (real time only)
    const bool high = ! lowBufferMode() && (quality == 2 || (quality == 0 && offlineMode));
    satModule.setHighQuality (high);
    inflModule.setHighQuality (high);
    eqModule.setHighQuality (high);
}

void MasterChain::prepare (double sampleRate, int maxBlockSize, bool offline)
{
    const juce::ScopedLock sl (buildLock);
    fs = sampleRate;
    maxBlock = std::max (1, maxBlockSize);
    offlineMode = offline;
    fadeStep = 1.0 / (0.02 * fs);
    dry.setSize (2, maxBlock, false, true, false);
    soloBuf.setSize (2, maxBlock, false, true, false);
    soloDelay.prepare (2, (int) (0.5 * fs) + 1);
    soloOn = false;

    for (auto& s : slots)
        s.on = s.onParam == nullptr || s.onParam->load() >= 0.5f;
    readSettings();
    // D-062: an idle module starts on its bypass path (no fade from the processed signal)
    for (size_t si = 0; si < slots.size(); ++si)
        if (slots[si].on && ((si == limiter && isLimiterIdle()) || slots[si].module->idle()))
            slots[si].on = false;

    const Context ctx { fs, maxBlock };
    for (auto& s : slots)
    {
        s.module->prepare (ctx);
        s.bypass.prepare (2, 40000);
        s.fade = s.on ? 1.0 : 0.0;
    }
    lastMbKey.clear();
}

void MasterChain::reset()
{
    for (auto& s : slots)
    {
        s.module->reset();
        s.bypass.reset();
    }
    soloDelay.reset();
    soloOn = false;
}

bool MasterChain::isLimiterIdle() const noexcept
{
    const auto& li = limModule.settings;
    return li.driveDb < 0.05f && li.clipDb < 0.05f && li.leveler < 0.005f && li.soften < 0.005f && li.density < 0.005f
           && li.outClipDb < 0.05f && li.transient < 0.005f && std::abs (li.lastStandDb) < 0.05f;
}

int MasterChain::latencySamples() const noexcept
{
    int total = 0;
    for (const auto& s : slots)
        total += s.module->latency();
    return total;
}

void MasterChain::updateLinearPhase()
{
    const juce::ScopedLock sl (buildLock);
    const auto mbs = multibandSnapshot();
    if (mbs.linearPhase)
    {
        const auto key = keyOf (mbs);
        if (key != lastMbKey && mbModule.buildLinearPhase (mbs)) // false: the audio thread has not taken the last kernels yet
            lastMbKey = key;
    }
    else
    {
        lastMbKey.clear();
    }
}

bool MasterChain::process (juce::AudioBuffer<float>& buffer) noexcept
{
    if (containsNonFinite (buffer))
    {
        buffer.clear();
        reset();
        return false;
    }

    readSettings();
    const int total = buffer.getNumSamples();
    float* l = buffer.getWritePointer (0);
    float* r = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : buffer.getWritePointer (0);

    int soloFrom = -1;
    for (int start = 0; start < total; start += maxBlock)
    {
        const int n = std::min (maxBlock, total - start);
        float* bl = l + start;
        float* br = r + start;
        soloFrom = -1;

        for (size_t si = 0; si < slots.size(); ++si)
        {
            auto& s = slots[si];
            if (si == limiter)
            {
                uint64_t sampleOvers = 0, tpOvers = 0;
                for (int i = 0; i < n; ++i)
                {
                    sampleOvers += (std::abs (bl[i]) > 1.0f) + (std::abs (br[i]) > 1.0f);
                    tpOvers += (preLimTp[0].process (bl[i]) > 1.0f) + (preLimTp[1].process (br[i]) > 1.0f);
                }
                preLimiterSampleOvers.fetch_add (sampleOvers, std::memory_order_relaxed);
                preLimiterTpOvers.fetch_add (tpOvers, std::memory_order_relaxed);
            }
            bool want = s.onParam == nullptr || s.onParam->load (std::memory_order_relaxed) >= 0.5f;
            if (want && ((si == limiter && isLimiterIdle()) || s.module->idle()))
                want = false; // D-056, D-059: idle, the bypass path (same latency) passes the audio
            if (want && ! s.on && s.fade <= 0.0)
                s.module->reset(); // start clean, fade in from the delayed dry signal
            s.on = want;
            s.bypass.setDelay (s.module->latency());

            const bool fading = s.on ? s.fade < 1.0 : s.fade > 0.0;
            if (! s.on && ! fading)
            {
                float* io[2] = { bl, br };
                s.bypass.process (io, 2, n);
                continue;
            }

            // the bypass path always runs, so a fade in either direction has the delayed dry signal
            float* d[2] = { dry.getWritePointer (0), dry.getWritePointer (1) };
            std::copy (bl, bl + n, d[0]);
            std::copy (br, br + n, d[1]);
            s.bypass.process (d, 2, n);

            s.module->process (bl, br, n);
            // D-050: a module with a soloed band hands the solo signal over; the last one wins
            if (const float* tl = nullptr; total <= maxBlock)
            {
                const float* tr = nullptr;
                if (s.module->soloTap (tl, tr))
                {
                    std::copy (tl, tl + n, soloBuf.getWritePointer (0));
                    std::copy (tr, tr + n, soloBuf.getWritePointer (1));
                    soloFrom = (int) si;
                }
            }

            if (fading)
            {
                const double step = s.on ? fadeStep : -fadeStep;
                for (int i = 0; i < n; ++i)
                {
                    s.fade = std::clamp (s.fade + step, 0.0, 1.0);
                    const double w = s.fade;
                    bl[i] = (float) (d[0][i] + w * (bl[i] - d[0][i]));
                    br[i] = (float) (d[1][i] + w * (br[i] - d[1][i]));
                }
            }
        }
    }

    // the solo signal is delayed by the latency of the modules after its source, so it lines up
    // with the chain output
    if (soloFrom >= 0)
    {
        int later = 0;
        for (size_t si = (size_t) soloFrom + 1; si < slots.size(); ++si)
            later += slots[si].module->latency();
        if (! soloOn)
            soloDelay.reset();
        soloDelay.setDelay (std::min (later, (int) (0.5 * fs)));
        float* io[2] = { soloBuf.getWritePointer (0), soloBuf.getWritePointer (1) };
        soloDelay.process (io, 2, total);
    }
    soloOn = soloFrom >= 0;

    return true;
}
} // namespace mm::dsp
