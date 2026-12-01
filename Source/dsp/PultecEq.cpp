#include "dsp/PultecEq.h"

#include <juce_dsp/juce_dsp.h>

#if defined(_MSC_VER)
    #pragma warning(push)
    #pragma warning(disable : 4100 4127 4244 4267 4305 4324 4458 4459 4456 4457 4702 4996)
#endif
#include "third_party/chowdsp_wdf/chowdsp_wdf.h"
#if defined(_MSC_VER)
    #pragma warning(pop)
#endif

#include <cmath>
#include <tuple>

namespace mm::dsp
{
namespace wdft = chowdsp::wdft;

// ---- The EQP-1A circuit (after EQP1A.h / EQP1A.cpp of EQP-WDF-1A by Alberto Barrera, GPL-3.0) ----------
class PultecModel
{
public:
    /** Controls 0..1 (the model clamps them away from 0 and 1); frequencies by index. */
    void setLoBoost (double v)
    {
        v = clampControl (v);
        if (loBoost != v)
        {
            RBoostLo.setResistanceValue (v * RBOOSTLO_MAX);
            loBoost = v;
        }
    }
    void setLoCut (double v)
    {
        v = clampControl (v);
        if (loCut != v)
        {
            RCutLo.setResistanceValue (v * RCUTLO_MAX);
            loCut = v;
        }
    }
    void setHiBoost (double v)
    {
        v = clampControl (v);
        if (hiBoost != v)
        {
            RBoostHi1.setResistanceValue ((1.0 - v) * RBOOSTHI_MAX);
            RBoostHi2.setResistanceValue (v * RBOOSTHI_MAX);
            hiBoost = v;
        }
    }
    void setHiCut (double v)
    {
        v = clampControl (v);
        if (hiCut != v)
        {
            RCutHi1.setResistanceValue ((1.0 - v) * RCUTHI_MAX);
            RCutHi2.setResistanceValue (v * RCUTHI_MAX);
            hiCut = v;
        }
    }
    void setHiBQ (double v)
    {
        v = clampControl (v);
        if (hiBQ != v)
        {
            RQ.setResistanceValue (v * RQ_MAX);
            hiBQ = v;
        }
    }
    void setLoFreq (int index)
    {
        if (loFreq != index)
        {
            const auto [c1, c2] = capValuesLoFreq (PultecEq::loFreqs[(size_t) std::clamp (index, 0, 3)]);
            LoFreqC1.setCapacitanceValue (c1);
            LoFreqC2.setCapacitanceValue (c2);
            loFreq = index;
        }
    }
    void setHiBoostFreq (int index)
    {
        if (hiBoostFreq != index)
        {
            const auto [c, l] = compValuesHiBoost (PultecEq::hiFreqs[(size_t) std::clamp (index, 0, 6)]);
            C1.setCapacitanceValue (c);
            L1.setInductanceValue (l);
            hiBoostFreq = index;
        }
    }
    void setHiCutFreq (int index)
    {
        if (hiCutFreq != index)
        {
            CHiCut.setCapacitanceValue (capValueHiCut (PultecEq::hiAttenFreqs[(size_t) std::clamp (index, 0, 2)] / 1000));
            hiCutFreq = index;
        }
    }

    void prepare (double sampleRate)
    {
        C1.prepare (sampleRate);
        L1.prepare (sampleRate);
        LoFreqC1.prepare (sampleRate);
        LoFreqC2.prepare (sampleRate);
        CHiCut.prepare (sampleRate);
    }

    void reset()
    {
        C1.reset();
        L1.reset();
        LoFreqC1.reset();
        LoFreqC2.reset();
        CHiCut.reset();
    }

    inline double processSample (double x) noexcept
    {
        Vin.setVoltage (x);
        Vin.incident (S3.reflected());
        S3.incident (Vin.reflected());
        // makeup for the insertion loss of the passive network
        return (-wdft::voltage<double> (J) + wdft::voltage<double> (R3)) * 15.4882;
    }

private:
    static double clampControl (double v) { return std::clamp (v, 0.00001, 0.99999); }

    static constexpr double RBOOSTHI_MAX = 12e3;
    static constexpr double RQ_MAX = 3.9e3;
    static constexpr double RCUTHI_MAX = 1e3;
    static constexpr double RBOOSTLO_MAX = 8.2e3;
    static constexpr double RCUTLO_MAX = 110e3;
    static constexpr double RATIO_L1_C1 = 12e6;
    static constexpr double R1_VALUE = 91.0;
    static constexpr double R2_VALUE = 1e3;
    static constexpr double R3_VALUE = 10e3;
    static constexpr double RQ_OFFSET_VALUE = 390;
    static constexpr double INI = 0.00001;

    static std::tuple<double, double> capValuesLoFreq (int f)
    {
        double c2;
        switch (f)
        {
            case 20: c2 = 2.2e-6; break;
            case 30: c2 = 1.1e-6; break;
            case 60: c2 = 560e-9; break;
            default: c2 = 330e-9; break;
        }
        return { c2 / 30.0, c2 };
    }
    static std::tuple<double, double> compValuesHiBoost (int fc)
    {
        // the original computes in float; kept for the same component values
        const double c = std::sqrt (1.0f / (float (RATIO_L1_C1) * std::pow (juce::MathConstants<float>::twoPi * (float) fc, 2.0f)));
        return { c, RATIO_L1_C1 * c };
    }
    static double capValueHiCut (int kHz)
    {
        switch (kHz)
        {
            case 5: return 270e-9;
            case 10: return 135e-9;
            default: return 68e-9;
        }
    }

    double loBoost = INI, loCut = INI, hiBoost = INI, hiCut = INI, hiBQ = 0.5;
    int loFreq = 0, hiBoostFreq = 2, hiCutFreq = 2; // 20 Hz, 5 kHz, 20 kHz as constructed

    // Port B
    wdft::ResistorT<double> RBoostHi1 { (1 - INI) * RBOOSTHI_MAX };
    // Port C
    wdft::CapacitorT<double> C1 { std::get<0> (compValuesHiBoost (5000)) };
    wdft::InductorT<double> L1 { std::get<1> (compValuesHiBoost (5000)) };
    wdft::ResistorT<double> RQ { 0.5 * RQ_MAX };
    wdft::ResistorT<double> RQ_offset { RQ_OFFSET_VALUE };
    wdft::WDFSeriesT<double, decltype (RQ), decltype (RQ_offset)> SRQ { RQ, RQ_offset };
    wdft::WDFSeriesT<double, decltype (C1), decltype (L1)> SCLc { C1, L1 };
    wdft::WDFSeriesT<double, decltype (SCLc), decltype (SRQ)> C { SCLc, SRQ };
    // Port D
    wdft::ResistorT<double> RBoostHi2 { INI * RBOOSTHI_MAX };
    // Port E
    wdft::ResistorT<double> RCutHi1 { (1 - INI) * RCUTHI_MAX };
    // Port F
    wdft::ResistorT<double> RCutHi2 { INI * RCUTHI_MAX };
    // Port G
    wdft::CapacitorT<double> CHiCut { capValueHiCut (20) };
    wdft::ResistorT<double> R1 { R1_VALUE };
    // Port H
    wdft::CapacitorT<double> LoFreqC1 { std::get<0> (capValuesLoFreq (20)) };
    wdft::ResistorT<double> RCutLo { INI * RCUTLO_MAX };
    wdft::WDFParallelT<double, decltype (LoFreqC1), decltype (RCutLo)> H { LoFreqC1, RCutLo };
    // Port I
    wdft::ResistorT<double> R2 { R2_VALUE };
    wdft::ResistorT<double> R3 { R3_VALUE };
    wdft::WDFSeriesT<double, decltype (R2), decltype (R3)> I { R2, R3 };
    // Port J
    wdft::ResistorT<double> RBoostLo { INI * RBOOSTLO_MAX };
    wdft::CapacitorT<double> LoFreqC2 { std::get<1> (capValuesLoFreq (20)) };
    wdft::WDFParallelT<double, decltype (RBoostLo), decltype (LoFreqC2)> J { RBoostLo, LoFreqC2 };
    // series and parallel adaptors between the ports
    wdft::WDFParallelT<double, decltype (C), decltype (RBoostHi2)> pCD { C, RBoostHi2 };
    wdft::WDFParallelT<double, decltype (RCutHi2), decltype (CHiCut)> pFG { RCutHi2, CHiCut };
    wdft::WDFSeriesT<double, decltype (RCutHi1), decltype (pFG)> sEFG { RCutHi1, pFG };
    wdft::WDFSeriesT<double, decltype (H), decltype (I)> sHI { H, I };
    wdft::WDFParallelT<double, decltype (sEFG), decltype (sHI)> pEFGHI { sEFG, sHI };
    wdft::WDFSeriesT<double, decltype (RBoostHi1), decltype (pCD)> S1 { RBoostHi1, pCD };
    wdft::WDFSeriesT<double, decltype (S1), decltype (pEFGHI)> S2 { S1, pEFGHI };
    wdft::WDFSeriesT<double, decltype (S2), decltype (J)> S3 { S2, J };
    // the ideal voltage source drives the circuit
    wdft::IdealVoltageSourceT<double, decltype (S3)> Vin { S3 };
};

// ---- Module ------------------------------------------------------------------------------------------
namespace
{
/** Knob positions (0..10, the marks of the hardware) as the model takes them (0..1). The low knobs
    follow the skew 0.3 of the EQP-WDF-1A knobs (their marks 0..10 sit evenly on the knob travel). */
std::array<double, 5> controlsOf (const PultecEq::Settings& s)
{
    const auto skewed = [] (float k) { return std::pow (std::clamp (k / 10.0, 0.0, 1.0), 1.0 / 0.3); };
    return { skewed (s.loBoost), skewed (s.loAtten), s.hiBoost / 10.0, s.hiAtten / 10.0, s.bandwidth / 10.0 };
}

void setControls (PultecModel& m, const std::array<double, 5>& c)
{
    m.setLoBoost (c[0]);
    m.setLoCut (c[1]);
    m.setHiBoost (c[2]);
    m.setHiCut (c[3]);
    m.setHiBQ (c[4]);
}
} // namespace

PultecEq::PultecEq()
{
    for (auto& m : model)
        m = std::make_unique<PultecModel>();
}

PultecEq::~PultecEq() = default;

void PultecEq::prepare (const Context& ctx)
{
    fs = ctx.sampleRate;
    maxBlock = ctx.maxBlock;
    os.prepare (1, 2, maxBlock); // 2x normal (as EQP-WDF-1A), 4x high
    rate = 0.0;
    reset();
}

void PultecEq::reset()
{
    os.reset();
    target = now = controlsOf (settings);
    for (auto& m : model)
    {
        m->setLoFreq (settings.loFreq);
        m->setHiBoostFreq (settings.hiFreq);
        m->setHiCutFreq (settings.hiAttenFreq);
        setControls (*m, now);
        m->reset();
    }
    out.reset (dbToGain (settings.outputDb));
    for (auto& b : lowCut)
        b.reset();
    for (auto& b : highCut)
        b.reset();
    lowCutFreq.reset (std::max (10.0f, settings.lowCutHz));
    highCutFreq.reset (std::min (22000.0f, settings.highCutHz));
    lowCutMix.reset (settings.lowCutOn() ? 1.0 : 0.0);
    highCutMix.reset (settings.highCutOn() ? 1.0 : 0.0);
    for (auto& b : lowCut)
        b.setCoeffs (Coeffs::highpass (fs, lowCutFreq.value(), 0.7071));
    for (auto& b : highCut)
        b.setCoeffs (Coeffs::lowpass (fs, std::min (highCutFreq.value(), 0.45 * fs), 0.7071));
}

void PultecEq::processCuts (float* left, float* right, int numSamples) noexcept
{
    const int ramp = (int) (0.05 * fs);
    if (settings.lowCutOn())
        lowCutFreq.setTarget (settings.lowCutHz, ramp);
    if (settings.highCutOn())
        highCutFreq.setTarget (settings.highCutHz, ramp);
    lowCutMix.setTarget (settings.lowCutOn() ? 1.0 : 0.0, (int) (0.02 * fs));
    highCutMix.setTarget (settings.highCutOn() ? 1.0 : 0.0, (int) (0.02 * fs));
    const bool doLow = lowCutMix.isRamping() || lowCutMix.value() > 0.0;
    const bool doHigh = highCutMix.isRamping() || highCutMix.value() > 0.0;
    if (! doLow && ! doHigh)
        return;
    float* ch[2] = { left, right };
    for (int start = 0; start < numSamples; start += controlBlock)
    {
        const int end = std::min (numSamples, start + controlBlock);
        if (lowCutFreq.isRamping())
        {
            const auto c = Coeffs::highpass (fs, lowCutFreq.next(), 0.7071);
            for (auto& b : lowCut)
                b.setCoeffs (c);
        }
        if (highCutFreq.isRamping())
        {
            const auto c = Coeffs::lowpass (fs, std::min (highCutFreq.next(), 0.45 * fs), 0.7071);
            for (auto& b : highCut)
                b.setCoeffs (c);
        }
        for (int i = start; i < end; ++i)
        {
            const double ml = doLow ? lowCutMix.next() : 0.0, mh = doHigh ? highCutMix.next() : 0.0;
            for (int c = 0; c < 2; ++c)
            {
                double x = ch[c][i];
                if (doLow)
                    x += ml * (lowCut[(size_t) c].process (x) - x);
                if (doHigh)
                    x += mh * (highCut[(size_t) c].process (x) - x);
                ch[c][i] = (float) x;
            }
        }
    }
}

void PultecEq::process (float* left, float* right, int numSamples) noexcept
{
    float* chans[2] = { left, right };
    juce::dsp::AudioBlock<float> block (chans, 2, (size_t) numSamples);
    auto up = os.up (block);
    const double r = fs * os.factor();
    if (r != rate)
    {
        for (auto& m : model)
        {
            m->prepare (r);
            m->reset();
        }
        rate = r;
    }
    // switches act at once (like the hardware); the knobs glide over about 20 ms in steps of 16
    // samples, so turning a knob does not click
    for (auto& m : model)
    {
        m->setLoFreq (settings.loFreq);
        m->setHiBoostFreq (settings.hiFreq);
        m->setHiCutFreq (settings.hiAttenFreq);
    }
    target = controlsOf (settings);
    const int n = (int) up.getNumSamples();
    constexpr int step = 16;
    const double k = 1.0 - std::exp (-step / (0.02 * r / 3.0));
    float* d[2] = { up.getChannelPointer (0), up.getChannelPointer (1) };
    for (int start = 0; start < n; start += step)
    {
        bool moved = false;
        for (size_t i = 0; i < now.size(); ++i)
            if (now[i] != target[i])
            {
                now[i] += k * (target[i] - now[i]);
                if (std::abs (target[i] - now[i]) < 1.0e-4)
                    now[i] = target[i];
                moved = true;
            }
        if (moved)
            for (auto& m : model)
                setControls (*m, now);
        const int end = std::min (n, start + step);
        for (int c = 0; c < 2; ++c)
        {
            auto& m = *model[(size_t) c];
            for (int i = start; i < end; ++i)
                d[c][i] = (float) m.processSample (d[c][i]);
        }
    }
    os.down (block);
    out.setTarget (dbToGain (settings.outputDb), 960);
    if (out.isRamping() || out.value() != 1.0)
        for (int i = 0; i < numSamples; ++i)
        {
            const double g = out.next();
            left[i] = (float) (left[i] * g);
            right[i] = (float) (right[i] * g);
        }
    processCuts (left, right, numSamples);
}

std::vector<float> PultecEq::responseDb (const Settings& s, const std::vector<double>& freqs, Part part)
{
    constexpr double rateUi = 96000.0;
    constexpr int order = 15, n = 1 << order;
    const auto measure = [&] (const Settings& t)
    {
        PultecModel m;
        m.prepare (rateUi);
        m.setLoFreq (t.loFreq);
        m.setHiBoostFreq (t.hiFreq);
        m.setHiCutFreq (t.hiAttenFreq);
        setControls (m, controlsOf (t));
        m.reset();
        std::vector<float> buf ((size_t) (2 * n), 0.0f);
        for (int i = 0; i < n; ++i)
            buf[(size_t) i] = (float) m.processSample (i == 0 ? 1.0 : 0.0);
        juce::dsp::FFT fft (order);
        fft.performFrequencyOnlyForwardTransform (buf.data());
        std::vector<float> db (freqs.size());
        for (size_t k = 0; k < freqs.size(); ++k)
        {
            const double bin = freqs[k] / rateUi * n;
            const int b0 = std::clamp ((int) bin, 0, n / 2 - 1);
            const double t2 = std::clamp (bin - b0, 0.0, 1.0);
            const double mag = buf[(size_t) b0] * (1.0 - t2) + buf[(size_t) b0 + 1] * t2;
            db[k] = (float) (20.0 * std::log10 (std::max (1.0e-9, mag)) + t.outputDb);
            // D-054: the cuts after the EQ (as at 48 kHz)
            if (t.lowCutOn())
                db[k] += (float) Coeffs::highpass (48000.0, t.lowCutHz, 0.7071).magnitudeDb (48000.0, freqs[k]);
            if (t.highCutOn())
                db[k] += (float) Coeffs::lowpass (48000.0, std::min (21600.0f, t.highCutHz), 0.7071).magnitudeDb (48000.0, std::min (23900.0, freqs[k]));
        }
        return db;
    };
    if (part == Part::all)
        return measure (s);
    Settings flat = s, only = s;
    flat.loBoost = flat.loAtten = flat.hiBoost = flat.hiAtten = 0.0f;
    flat.outputDb = 0.0f;
    flat.lowCutHz = 10.0f;
    flat.highCutHz = 22000.0f;
    only = flat;
    switch (part)
    {
        case Part::lowBoost: only.loBoost = s.loBoost; break;
        case Part::lowAtten: only.loAtten = s.loAtten; break;
        case Part::highBoost: only.hiBoost = s.hiBoost; break;
        case Part::highAtten: only.hiAtten = s.hiAtten; break;
        case Part::all: break;
    }
    auto a = measure (only);
    const auto b = measure (flat);
    for (size_t k = 0; k < a.size(); ++k)
        a[k] -= b[k];
    return a;
}
} // namespace mm::dsp
