#include "dsp/PreClean.h"

#include "analysis/Loudness.h"

#include <algorithm>
#include <cmath>

namespace mm::dsp
{
namespace
{
constexpr double butterworthQ = 0.70710678118654752;
constexpr double listenQ = 3.0;
constexpr double smoothSeconds = 0.02;

double clampD (double v, double lo, double hi) noexcept { return std::min (hi, std::max (lo, v)); }
/** Ramp::setTarget() restarts a running ramp; an unchanged target here keeps it. */
void retarget (Ramp& r, double v, int steps) noexcept
{
    if (v != r.targetValue())
        r.setTarget (v, steps);
}
} // namespace

double PreClean::mudQ (double cutDb) noexcept { return 1.2 + (3.5 - 1.2) * clampD (-cutDb / mudCutMax, 0.0, 1.0); }
double PreClean::fizzQ (double cutDb) noexcept { return 1.5 + (4.0 - 1.5) * clampD (-cutDb / fizzCutMax, 0.0, 1.0); }

bool PreClean::neutral (const Settings& s) noexcept
{
    return ! s.autoTrim && std::abs (s.trimDb) < 1.0e-6f && ! s.polarityL && ! s.polarityR && s.subFreq <= subMin + 1.0e-3f
           && s.mudCut > -1.0e-3f && s.fizzCut > -1.0e-3f && ! s.sideLowCut && s.listen == 0;
}

bool PreClean::idle() const noexcept { return neutral (settings); }

double PreClean::responseDb (const Settings& s, double sampleRate, double f, bool side)
{
    double db = Coeffs::highpass (sampleRate, clampD (s.subFreq, subMin, subMax), butterworthQ).magnitudeDb (sampleRate, f);
    const double mc = clampD (s.mudCut, -mudCutMax, 0.0), fc = clampD (s.fizzCut, -fizzCutMax, 0.0);
    db += Coeffs::peak (sampleRate, clampD (s.mudFreq, mudMin, mudMax), mudQ (mc), mc).magnitudeDb (sampleRate, f);
    db += Coeffs::peak (sampleRate, clampD (s.fizzFreq, fizzMin, fizzMax), fizzQ (fc), fc).magnitudeDb (sampleRate, f);
    if (side && s.sideLowCut)
        db += Coeffs::highpass (sampleRate, sideFreq, butterworthQ).magnitudeDb (sampleRate, f);
    return db;
}

void PreClean::prepare (const Context& ctx)
{
    fs = ctx.sampleRate;
    maxBlock = std::max (1, ctx.maxBlock);
    tapL.assign ((size_t) maxBlock, 0.0f);
    tapR.assign ((size_t) maxBlock, 0.0f);
    for (int ch = 0; ch < 2; ++ch)
    {
        kPre[(size_t) ch].setCoeffs (analysis::kWeightingShelf (fs));
        kRlb[(size_t) ch].setCoeffs (analysis::kWeightingHighpass (fs));
    }
    sideHpf.setCoeffs (Coeffs::highpass (fs, sideFreq, butterworthQ));
    hopLength = std::max (1, (int) std::lround (0.1 * fs));
    clearMeasurement();
    reset();
}

void PreClean::clearMeasurement() noexcept
{
    histPower.fill (0.0);
    histCount.fill (0);
    hopPower.fill (0.0);
    hopSum = 0.0;
    hopFill = hopIndex = hops = gatedHops = 0;
    for (int ch = 0; ch < 2; ++ch)
    {
        kPre[(size_t) ch].reset();
        kRlb[(size_t) ch].reset();
    }
    measuredLufs.store (-100.0f);
}

void PreClean::setAutoTrimStart (float db) noexcept
{
    startDb.store (std::clamp (db, -trimLimit, trimLimit));
    startRequested.store (true);
}

void PreClean::reset()
{
    const auto& s = settings;
    gain.reset (dbToGain (s.autoTrim ? autoGain : s.trimDb));
    subF.reset (clampD (s.subFreq, subMin, subMax));
    mudF.reset (clampD (s.mudFreq, mudMin, mudMax));
    fizzF.reset (clampD (s.fizzFreq, fizzMin, fizzMax));
    mudCut.reset (clampD (s.mudCut, -mudCutMax, 0.0));
    fizzCut.reset (clampD (s.fizzCut, -fizzCutMax, 0.0));
    sideMix.reset (s.sideLowCut ? 1.0 : 0.0);
    listenMix.reset (0.0);
    listenBand = 0;
    tapActive = false;
    updateFilters (subF.value(), mudF.value(), mudCut.value(), fizzF.value(), fizzCut.value());
    for (int ch = 0; ch < 2; ++ch)
    {
        hpf[(size_t) ch].reset();
        mud[(size_t) ch].reset();
        fizz[(size_t) ch].reset();
        listenBp[(size_t) ch].reset();
    }
    sideHpf.reset();
}

void PreClean::updateFilters (double sub, double mf, double mc, double ff, double fc) noexcept
{
    const auto h = Coeffs::highpass (fs, sub, butterworthQ);
    const auto m = Coeffs::peak (fs, mf, mudQ (mc), mc);
    const auto z = Coeffs::peak (fs, ff, fizzQ (fc), fc);
    for (int ch = 0; ch < 2; ++ch)
    {
        hpf[(size_t) ch].setCoeffs (h);
        mud[(size_t) ch].setCoeffs (m);
        fizz[(size_t) ch].setCoeffs (z);
    }
}

void PreClean::endOfHop() noexcept
{
    hopPower[(size_t) hopIndex] = hopSum / (double) hopLength;
    hopIndex = (hopIndex + 1) % 4;
    hopSum = 0.0;
    hopFill = 0;
    if (++hops < 4)
        return;

    // a 400 ms block (75 % overlap), absolute gate -70 LUFS
    const double power = (hopPower[0] + hopPower[1] + hopPower[2] + hopPower[3]) * 0.25;
    const double lufs = -0.691 + 10.0 * std::log10 (std::max (power, 1.0e-20));
    if (lufs <= -70.0)
        return;
    const int bin = std::clamp ((int) ((lufs + 70.0) * 10.0), 0, histBins - 1);
    histPower[(size_t) bin] += power;
    ++histCount[(size_t) bin];
    ++gatedHops;

    // relative gate: 10 LU below the loudness of the blocks above the absolute gate
    double sum = 0.0;
    uint64_t count = 0;
    for (int i = 0; i < histBins; ++i)
    {
        sum += histPower[(size_t) i];
        count += histCount[(size_t) i];
    }
    const double relative = -0.691 + 10.0 * std::log10 (sum / (double) count) - 10.0;
    const int from = std::clamp ((int) std::ceil ((relative + 70.0) * 10.0), 0, histBins - 1);
    double gsum = 0.0;
    uint64_t gcount = 0;
    for (int i = from; i < histBins; ++i)
    {
        gsum += histPower[(size_t) i];
        gcount += histCount[(size_t) i];
    }
    if (gcount == 0)
        return;
    const double integrated = -0.691 + 10.0 * std::log10 (gsum / (double) gcount);
    measuredLufs.store ((float) integrated);

    if (gatedHops < 10)
        return; // one second of audio before the gain moves
    const double target = clampD (autoTarget - integrated, -trimLimit, trimLimit);
    if (! settled && gatedHops >= 30)
        settled = true; // the fast phase lasts the first 3 s of measured audio
    const double tau = settled ? 8.0 : 0.3;
    autoGain += (1.0 - std::exp (-0.1 / tau)) * (target - autoGain);
    autoGainDb.store ((float) autoGain);
}

void PreClean::measure (const float* left, const float* right, int n) noexcept
{
    auto& pl = kPre[0];
    auto& pr = kPre[1];
    auto& rl = kRlb[0];
    auto& rr = kRlb[1];
    for (int i = 0; i < n; ++i)
    {
        const double a = rl.process (pl.process (left[i]));
        const double b = rr.process (pr.process (right[i]));
        hopSum += a * a + b * b;
        if (++hopFill == hopLength)
            endOfHop();
    }
}

void PreClean::process (float* left, float* right, int numSamples) noexcept
{
    const auto& s = settings;

    // ---- Auto Trim -----------------------------------------------------------------------------
    if (s.autoTrim && ! autoWasOn)
    {
        autoGain = s.trimDb; // start from the manual trim, then measure
        settled = false;
        clearMeasurement();
        autoGainDb.store ((float) autoGain);
    }
    autoWasOn = s.autoTrim;
    if (startRequested.exchange (false))
    {
        autoGain = startDb.load(); // restored with the project: no fast phase
        settled = true;
        autoGainDb.store ((float) autoGain);
    }
    if (resetRequested.exchange (false))
    {
        clearMeasurement();
        settled = false;
    }
    if (s.autoTrim)
        measure (left, right, numSamples);

    const int smooth = (int) (smoothSeconds * fs);
    retarget (gain, dbToGain (s.autoTrim ? autoGain : s.trimDb), smooth);
    subF.retarget (clampD (s.subFreq, subMin, subMax), smooth);
    mudF.retarget (clampD (s.mudFreq, mudMin, mudMax), smooth);
    fizzF.retarget (clampD (s.fizzFreq, fizzMin, fizzMax), smooth);
    retarget (mudCut, clampD (s.mudCut, -mudCutMax, 0.0), smooth / controlBlock + 1);
    retarget (fizzCut, clampD (s.fizzCut, -fizzCutMax, 0.0), smooth / controlBlock + 1);

    if (s.sideLowCut && sideMix.value() <= 0.0 && ! sideMix.isRamping())
        sideHpf.reset(); // starts clean, fades in
    retarget (sideMix, s.sideLowCut ? 1.0 : 0.0, smooth);

    // Auto-Listen: the band follows the held knob; a new band starts its band-pass clean
    const int want = std::clamp (s.listen, 0, 2);
    if (want != 0 && want != listenBand)
    {
        listenBand = want;
        listenFreq = 0.0; // new coefficients below
        for (auto& b : listenBp)
            b.reset();
    }
    retarget (listenMix, want != 0 ? 1.0 : 0.0, smooth);
    const bool listening = listenBand != 0 && (want != 0 || listenMix.value() > 0.0 || listenMix.isRamping());
    tapActive = listening && numSamples <= maxBlock;
    if (! listening)
        listenBand = 0;

    const double pl = s.polarityL ? -1.0 : 1.0, pr = s.polarityR ? -1.0 : 1.0;
    const bool sideActive = sideMix.isRamping() || sideMix.value() > 0.0;

    for (int start = 0; start < numSamples; start += controlBlock)
    {
        const int end = std::min (numSamples, start + controlBlock);
        if (subF.isRamping() || mudF.isRamping() || fizzF.isRamping() || mudCut.isRamping() || fizzCut.isRamping())
            updateFilters (subF.next(), mudF.next(), mudCut.next(), fizzF.next(), fizzCut.next());
        if (tapActive)
        {
            const double f = listenBand == 1 ? mudF.value() : fizzF.value();
            if (std::abs (f - listenFreq) > 1.0e-9)
            {
                listenFreq = f;
                const auto c = Coeffs::bandpass (fs, f, listenQ);
                for (auto& b : listenBp)
                    b.setCoeffs (c);
            }
        }

        for (int i = start; i < end; ++i)
        {
            const double g = gain.next();
            double l = left[i] * g * pl;
            double r = right[i] * g * pr;
            double bl = 0.0, br = 0.0;
            if (tapActive)
            {
                bl = listenBp[0].process (l);
                br = listenBp[1].process (r);
            }
            l = fizz[0].process (mud[0].process (hpf[0].process (l)));
            r = fizz[1].process (mud[1].process (hpf[1].process (r)));
            if (sideActive)
            {
                const double w = sideMix.next();
                const double m = 0.5 * (l + r), sd = 0.5 * (l - r);
                const double sh = sd + w * (sideHpf.process (sd) - sd);
                l = m + sh;
                r = m - sh;
            }
            left[i] = (float) l;
            right[i] = (float) r;
            if (tapActive)
            {
                const double w = listenMix.next();
                tapL[(size_t) i] = (float) (l + w * (bl - l));
                tapR[(size_t) i] = (float) (r + w * (br - r));
            }
        }
    }
    if (! sideActive)
        sideHpf.reset();
}

bool PreClean::soloTap (const float*& left, const float*& right) const noexcept
{
    if (! tapActive)
        return false;
    left = tapL.data();
    right = tapR.data();
    return true;
}
} // namespace mm::dsp
