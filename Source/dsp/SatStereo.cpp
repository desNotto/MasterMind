#include "dsp/SatStereo.h"

namespace mm::dsp
{
#if MM_FILTERS_SSE
namespace
{
/** e^x for two doubles (Cephes exp: range reduction by ln 2, Pade approximant, scale by 2^n);
    within 2e-16 of std::exp (D-061). */
inline __m128d expPd (__m128d x) noexcept
{
    x = _mm_min_pd (_mm_max_pd (x, _mm_set1_pd (-700.0)), _mm_set1_pd (700.0));
    const __m128i ni = _mm_cvtpd_epi32 (_mm_mul_pd (x, _mm_set1_pd (1.4426950408889634073599)));
    const __m128d n = _mm_cvtepi32_pd (ni);
    __m128d r = _mm_sub_pd (x, _mm_mul_pd (n, _mm_set1_pd (6.93145751953125e-1)));
    r = _mm_sub_pd (r, _mm_mul_pd (n, _mm_set1_pd (1.42860682030941723212e-6)));
    const __m128d xx = _mm_mul_pd (r, r);
    __m128d p = _mm_add_pd (_mm_mul_pd (_mm_set1_pd (1.26177193074810590878e-4), xx), _mm_set1_pd (3.02994407707441961300e-2));
    p = _mm_mul_pd (r, _mm_add_pd (_mm_mul_pd (p, xx), _mm_set1_pd (9.99999999999999999910e-1)));
    __m128d q = _mm_add_pd (_mm_mul_pd (_mm_set1_pd (3.00198505138664455042e-6), xx), _mm_set1_pd (2.52448340349684104192e-3));
    q = _mm_add_pd (_mm_mul_pd (q, xx), _mm_set1_pd (2.27265548208155028766e-1));
    q = _mm_add_pd (_mm_mul_pd (q, xx), _mm_set1_pd (2.00000000000000000009e0));
    const __m128d e = _mm_add_pd (_mm_set1_pd (1.0), _mm_div_pd (_mm_mul_pd (_mm_set1_pd (2.0), p), _mm_sub_pd (q, p)));
    const __m128i m = _mm_add_epi32 (ni, _mm_set1_epi32 (1023));
    const __m128i bits = _mm_slli_epi64 (_mm_unpacklo_epi32 (m, _mm_setzero_si128()), 52);
    return _mm_mul_pd (e, _mm_castsi128_pd (bits));
}

/** tanh for two doubles: sign (u) * (1 - 2 / (e^2|u| + 1)). */
inline __m128d tanhPd (__m128d u) noexcept
{
    const __m128d signMask = _mm_set1_pd (-0.0);
    const __m128d a = _mm_andnot_pd (signMask, u);
    const __m128d e = expPd (_mm_add_pd (a, a));
    const __m128d t = _mm_sub_pd (_mm_set1_pd (1.0), _mm_div_pd (_mm_set1_pd (2.0), _mm_add_pd (e, _mm_set1_pd (1.0))));
    return _mm_or_pd (t, _mm_and_pd (signMask, u));
}
} // namespace
#endif

// ---- Saturation --------------------------------------------------------------------------------------
double Saturation::shapeOffset (int type, double bias) noexcept
{
    switch (type)
    {
        case 0: return std::tanh (bias);
        case 1: return (2.0 / pi) * std::atan ((pi / 2.0) * bias * 0.5);
        case 2:
        {
            const double b0 = std::clamp (bias * 0.5, -1.5, 1.5);
            return b0 - b0 * b0 * b0 * (4.0 / 27.0);
        }
        default: return bias >= 0.0 ? (1.0 - std::exp (-bias)) : -(1.0 - std::exp (bias * 0.6)) / 0.6;
    }
}

double Saturation::shapeWith (int type, double x, double bias, double offset) noexcept
{
    switch (type)
    {
        case 0: // Tube: asymmetric tanh, offset removed
            return std::tanh (x + bias) - offset;
        case 1: // Tape: arctangent, softer knee
            return (2.0 / pi) * std::atan ((pi / 2.0) * (x + bias * 0.5)) - offset;
        case 2: // Transformer: cubic soft clip with gentle even harmonics from bias
        {
            const double v = std::clamp (x + bias * 0.5, -1.5, 1.5);
            return (v - v * v * v * (4.0 / 27.0)) - offset;
        }
        default: // Diode: hard-ish positive, soft negative
        {
            const double v = x + bias;
            const double y = v >= 0.0 ? (1.0 - std::exp (-v)) : -(1.0 - std::exp (v * 0.6)) / 0.6;
            return y - offset;
        }
    }
}

double Saturation::shape (int type, double x, double bias) noexcept { return shapeWith (type, x, bias, shapeOffset (type, bias)); }

void Saturation::prepare (const Context& ctx)
{
    fs = ctx.sampleRate;
    maxBlock = ctx.maxBlock;
    os.prepare (1, 2, maxBlock); // 2x normal, 4x high
    osTap.prepare (1, 2, maxBlock);
    tap.setSize (2, maxBlock, false, true, false);
    reset();
}

void Saturation::reset()
{
    os.reset();
    osTap.reset();
    tapActive = false;
    for (auto& d : tapDc)
        d.reset();
    lastRate = 0.0;
    for (auto& x : split)
        x.reset();
    for (auto& row : ap)
        for (auto& x : row)
            x.reset();
    for (auto& d : dc)
        d.reset();
    bool anySolo = false;
    for (const auto& o : settings.bands)
        anySolo = anySolo || o.solo;
    for (int b = 0; b < numBands; ++b)
    {
        const auto& s = settings.bands[(size_t) b];
        ramps[(size_t) b].drive.reset (dbToGain (s.driveDb));
        ramps[(size_t) b].mix.reset (s.mix);
        ramps[(size_t) b].out.reset (dbToGain (s.outDb));
        ramps[(size_t) b].bias.reset (s.bias);
        ramps[(size_t) b].level.reset (s.mute ? 0.0 : 1.0);
        ramps[(size_t) b].solo.reset (s.solo ? 1.0 : 0.0);
    }
}

void Saturation::updateSplit (double rate) noexcept
{
    for (int k = 0; k < numBands - 1; ++k)
        split[(size_t) k].setup (4, rate, std::min (edges[(size_t) k], rate * 0.45));
    for (int k = 0; k < numBands - 1; ++k)
        for (int j = k + 1; j < numBands - 1; ++j)
            split[(size_t) j].makeAllpass (ap[(size_t) k][(size_t) j]);
    for (auto& d : dc)
        d.setCoeffs (Coeffs::highpass1 (rate, 5.0));
    for (auto& d : tapDc)
        d.setCoeffs (Coeffs::highpass1 (rate, 5.0));
    lastRate = rate;
}

void Saturation::process (float* left, float* right, int numSamples) noexcept
{
    float* chans[2] = { left, right };
    juce::dsp::AudioBlock<float> block (chans, 2, (size_t) numSamples);
    auto upBlock = os.up (block);
    const double rate = fs * os.factor();
    if (rate != lastRate)
        updateSplit (rate);

    const int n = (int) upBlock.getNumSamples();
    std::array<double, numBands> peaks {};
    bool anySolo = false;
    for (const auto& s : settings.bands)
        anySolo = anySolo || s.solo;
    for (int b = 0; b < numBands; ++b)
    {
        const auto& s = settings.bands[(size_t) b];
        // drive and output are compensated so that a low-level signal keeps unity gain at mix 100 %
        ramps[(size_t) b].drive.setTarget (dbToGain (s.driveDb), n);
        ramps[(size_t) b].mix.setTarget (s.mix, n);
        ramps[(size_t) b].out.setTarget (dbToGain (s.outDb), n);
        ramps[(size_t) b].bias.setTarget (s.bias * 0.5, n);
        // D-050: solo does not change the output (the analysis hears the mix); it feeds the solo tap.
        // D-058: mute removes the saturation of the band, the band itself stays (level = how much is processed)
        ramps[(size_t) b].level.setTarget (s.mute ? 0.0 : 1.0, n);
        ramps[(size_t) b].solo.setTarget (s.solo ? 1.0 : 0.0, n);
    }

    // D-050 solo listen: the soloed bands are summed into the top-rate buffer of the tap oversampler
    float* tapUp[2] = { nullptr, nullptr };
    float** tapUpPtr = nullptr;
    const bool wantTap = anySolo && numSamples <= tap.getNumSamples();
    if (wantTap && ! tapActive)
    {
        osTap.reset();
        for (auto& d : tapDc)
            d.reset();
    }
    juce::dsp::AudioBlock<float> tapTop;
    if (wantTap)
    {
        tapTop = osTap.topBuffer ((size_t) numSamples);
        tapUp[0] = tapTop.getChannelPointer (0);
        tapUp[1] = tapTop.getChannelPointer (1);
        tapUpPtr = tapUp;
    }
    // D-049: the bias offset of each band is computed once per sample for both channels, and only
    // when the bias or the type changed (bit-exact with shape())
    std::array<double, numBands> offset {}, offsetBias {};
    std::array<int, numBands> offsetType {};
    offsetType.fill (-1);
    for (int i = 0; i < n; ++i)
    {
        std::array<double, numBands> drive {}, mixv {}, out {}, bias {}, level {}, soloLv {};
        for (int b = 0; b < numBands; ++b)
        {
            drive[(size_t) b] = ramps[(size_t) b].drive.next();
            mixv[(size_t) b] = ramps[(size_t) b].mix.next();
            out[(size_t) b] = ramps[(size_t) b].out.next();
            bias[(size_t) b] = ramps[(size_t) b].bias.next();
            level[(size_t) b] = ramps[(size_t) b].level.next();
            soloLv[(size_t) b] = ramps[(size_t) b].solo.next();
            const int type = settings.bands[(size_t) b].type;
            if (type != offsetType[(size_t) b] || bias[(size_t) b] != offsetBias[(size_t) b])
            {
                offset[(size_t) b] = shapeOffset (type, bias[(size_t) b]);
                offsetBias[(size_t) b] = bias[(size_t) b];
                offsetType[(size_t) b] = type;
            }
        }
        // split cascade: band k is the low output of split k, the last band the rest; every band
        // passes the allpasses of the later splits, so the bands sum to an allpass of the input.
        // Both channels run side by side (D-049).
        std::array<std::array<double, numBands>, 2> bandsLR {};
        {
            float* dl = upBlock.getChannelPointer (0);
            float* dr = upBlock.getChannelPointer (1);
#if MM_FILTERS_SSE
            std::array<__m128d, numBands> v {};
            __m128d rest = _mm_set_pd ((double) dr[i], (double) dl[i]);
            for (int k = 0; k < numBands - 1; ++k)
            {
                __m128d lo, hi;
                split[(size_t) k].process (rest, lo, hi);
                v[(size_t) k] = lo;
                rest = hi;
            }
            v[numBands - 1] = rest;
            for (int k = 0; k < numBands - 2; ++k)
                for (int j = k + 1; j < numBands - 1; ++j)
                    v[(size_t) k] = ap[(size_t) k][(size_t) j].process (v[(size_t) k]);
            for (int b = 0; b < numBands; ++b)
            {
                bandsLR[0][(size_t) b] = _mm_cvtsd_f64 (v[(size_t) b]);
                bandsLR[1][(size_t) b] = _mm_cvtsd_f64 (_mm_unpackhi_pd (v[(size_t) b], v[(size_t) b]));
            }
#else
            double restL = dl[i], restR = dr[i];
            for (int k = 0; k < numBands - 1; ++k)
            {
                double loL, loR, hiL, hiR;
                split[(size_t) k].process (restL, restR, loL, loR, hiL, hiR);
                bandsLR[0][(size_t) k] = loL;
                bandsLR[1][(size_t) k] = loR;
                restL = hiL;
                restR = hiR;
            }
            bandsLR[0][numBands - 1] = restL;
            bandsLR[1][numBands - 1] = restR;
            for (int k = 0; k < numBands - 2; ++k)
                for (int j = k + 1; j < numBands - 1; ++j)
                    ap[(size_t) k][(size_t) j].process (bandsLR[0][(size_t) k], bandsLR[1][(size_t) k]);
#endif
        }
        // drive into the shaper, then divide by the drive so the level stays comparable. D-061: Tube
        // and Diode shape both channels at once (SIMD exp); the others as before
        std::array<std::array<double, numBands>, 2> wetLR {};
        for (int b = 0; b < numBands; ++b)
        {
            const int type = settings.bands[(size_t) b].type;
            const double xl = bandsLR[0][(size_t) b] * drive[(size_t) b], xr = bandsLR[1][(size_t) b] * drive[(size_t) b];
#if MM_FILTERS_SSE
            if (type == 0 || type == 3)
            {
                const __m128d x = _mm_set_pd (xr, xl);
                __m128d y;
                if (type == 0)
                    y = tanhPd (_mm_add_pd (x, _mm_set1_pd (bias[(size_t) b])));
                else
                {
                    // Diode: v >= 0: 1 - e^-v; v < 0: -(1 - e^0.6v) / 0.6
                    const __m128d v = _mm_add_pd (x, _mm_set1_pd (bias[(size_t) b]));
                    const __m128d pos = _mm_cmpge_pd (v, _mm_setzero_pd());
                    const __m128d arg = _mm_or_pd (_mm_and_pd (pos, _mm_sub_pd (_mm_setzero_pd(), v)), _mm_andnot_pd (pos, _mm_mul_pd (v, _mm_set1_pd (0.6))));
                    const __m128d oneMinus = _mm_sub_pd (_mm_set1_pd (1.0), expPd (arg));
                    const __m128d neg = _mm_div_pd (_mm_sub_pd (_mm_setzero_pd(), oneMinus), _mm_set1_pd (0.6));
                    y = _mm_or_pd (_mm_and_pd (pos, oneMinus), _mm_andnot_pd (pos, neg));
                }
                y = _mm_div_pd (_mm_sub_pd (y, _mm_set1_pd (offset[(size_t) b])), _mm_set1_pd (drive[(size_t) b]));
                wetLR[0][(size_t) b] = _mm_cvtsd_f64 (y);
                wetLR[1][(size_t) b] = _mm_cvtsd_f64 (_mm_unpackhi_pd (y, y));
                continue;
            }
#endif
            wetLR[0][(size_t) b] = shapeWith (type, xl, bias[(size_t) b], offset[(size_t) b]) / drive[(size_t) b];
            wetLR[1][(size_t) b] = shapeWith (type, xr, bias[(size_t) b], offset[(size_t) b]) / drive[(size_t) b];
        }
        for (int c = 0; c < 2; ++c)
        {
            float* d = upBlock.getChannelPointer ((size_t) c);
            const auto& bands = bandsLR[(size_t) c];
            double sum = 0.0, soloSum = 0.0;
            for (int b = 0; b < numBands; ++b)
            {
                const double x = bands[(size_t) b];
                peaks[(size_t) b] = std::max (peaks[(size_t) b], std::abs (x));
                const double wet = wetLR[(size_t) c][(size_t) b];
                const double processed = (x + mixv[(size_t) b] * (wet - x)) * out[(size_t) b];
                const double y = x + level[(size_t) b] * (processed - x);
                sum += y;
                if (tapUpPtr != nullptr)
                    soloSum += y * soloLv[(size_t) b];
            }
            d[i] = (float) dc[(size_t) c].process (sum);
            if (tapUpPtr != nullptr)
                tapUp[c][i] = (float) tapDc[(size_t) c].process (soloSum);
        }
    }
    os.down (block);
    if (wantTap)
    {
        float* tch[2] = { tap.getWritePointer (0), tap.getWritePointer (1) };
        juce::dsp::AudioBlock<float> tapBlock (tch, 2, (size_t) numSamples);
        osTap.down (tapBlock);
    }
    tapActive = wantTap;
    for (int b = 0; b < numBands; ++b)
        peakMeters[(size_t) b].set ((float) peaks[(size_t) b]);
}


// ---- Stereo ------------------------------------------------------------------------------------------
void StereoStage::prepare (const Context& ctx)
{
    fs = ctx.sampleRate;
    energyCoeff = Envelope::coeff (fs, 300.0);
    slowCoeff = Envelope::coeff (fs, 2000.0);
    guardAtt = Envelope::coeff (fs, 20.0);
    guardRel = Envelope::coeff (fs, 300.0);
    tap.assign ((size_t) std::max (1, ctx.maxBlock), 0.0f);
    reset();
}

void StereoStage::updateSplits (double lo, double hi) noexcept
{
    hi = std::max (hi, lo * 2.0);
    loSplit.setup (4, fs, lo);
    hiSplit.setup (4, fs, hi);
    hiSplit.makeAllpass (lowAp);
}

void StereoStage::reset()
{
    lowFreq.reset (settings.lowSplit);
    highFreq.reset (settings.split);
    updateSplits (settings.lowSplit, settings.split);
    loSplit.reset();
    hiSplit.reset();
    lowAp.reset();
    midW.reset (settings.midWidth);
    highW.reset (settings.highWidth);
    bal.reset (settings.balanceDb);
    lrBal.reset (settings.lrBalanceDb);
    lrA = 0.5 * (dbToGain (-settings.lrBalanceDb * 0.5) + dbToGain (settings.lrBalanceDb * 0.5));
    lrB = 0.5 * (dbToGain (-settings.lrBalanceDb * 0.5) - dbToGain (settings.lrBalanceDb * 0.5));
    lrAStep = lrBStep = 0.0;
    tapActive = false;
    eM.fill (0.0);
    eS.fill (0.0);
    eMS.fill (0.0);
    eUpM = eUpS = 0.0;
    guard = { 1.0, 1.0, 1.0 };
    guardTarget = guard;
    gainM = dbToGain (-settings.balanceDb * 0.5);
    gainS = dbToGain (settings.balanceDb * 0.5);
    gainMStep = gainSStep = 0.0;
    for (auto& m : guardMeters)
        m.set (1.0f);
    for (auto& m : corrMeters)
        m.set (1.0f);
}

double StereoStage::scaledCorrelation (double a, double b, double c, double k) noexcept
{
    // L = M + kS, R = M - kS: <LR> = a - k^2 b, <LL><RR> = (a + k^2 b)^2 - 4 k^2 c^2
    const double x = k * k;
    const double den = (a + x * b) * (a + x * b) - 4.0 * x * c * c;
    return den > 1.0e-30 ? std::clamp ((a - x * b) / std::sqrt (den), -1.0, 1.0) : 1.0;
}

double StereoStage::guardLimit (double a, double b, double c, double kMax, double threshold) noexcept
{
    if (kMax <= 0.0 || b <= 1.0e-12 * (a + 1.0e-20) || scaledCorrelation (a, b, c, kMax) >= threshold)
        return kMax;
    // the correlation falls as the side grows, so a bisection finds the largest side scale
    double lo = 0.0, hi = kMax;
    for (int i = 0; i < 24; ++i)
    {
        const double k = 0.5 * (lo + hi);
        (scaledCorrelation (a, b, c, k) >= threshold ? lo : hi) = k;
    }
    return lo;
}

void StereoStage::controlUpdate (int samples) noexcept
{
    const double widths[3] = { 1.0, midW.value(), highW.value() };
    const double balanceDb = bal.value();
    const double gm = dbToGain (-balanceDb * 0.5), gs = dbToGain (balanceDb * 0.5);
    for (int b = 1; b < 3; ++b)
    {
        double target = 1.0;
        if (settings.guardOn && widths[b] > 0.0)
        {
            // the guard limits the whole side scale of the band (width and balance)
            const double k = widths[b] * gs / gm;
            target = guardLimit (eM[(size_t) b], eS[(size_t) b], eMS[(size_t) b], k, settings.guardThreshold) / k;
        }
        guardTarget[(size_t) b] = target;
    }

    // balance at a constant loudness of the upper bands: tilt mid against side, then scale both
    double comp = 1.0;
    if (balanceDb != 0.0 && eUpM + eUpS > 1.0e-12)
        comp = std::clamp (std::sqrt ((eUpM + eUpS) / (gm * gm * eUpM + gs * gs * eUpS)), 0.5, 2.0);
    const double inv = 1.0 / std::max (1, samples);
    gainMStep = (gm * comp - gainM) * inv;
    gainSStep = (gs * comp - gainS) * inv;

    // L/R balance (D-060): gL on the left, gR on the right, written in mid/side form
    const double lr = lrBal.value();
    const double gl = lr == 0.0 ? 1.0 : dbToGain (-lr * 0.5), gr = lr == 0.0 ? 1.0 : dbToGain (lr * 0.5);
    lrAStep = (0.5 * (gl + gr) - lrA) * inv;
    lrBStep = (0.5 * (gl - gr) - lrB) * inv;
}

void StereoStage::process (float* left, float* right, int numSamples) noexcept
{
    const int ramp = (int) (0.05 * fs);
    lowFreq.setTarget (settings.lowSplit, ramp);
    highFreq.setTarget (settings.split, ramp);
    midW.setTarget (settings.midWidth, ramp);
    highW.setTarget (settings.highWidth, ramp);
    bal.setTarget (settings.balanceDb, ramp);
    lrBal.setTarget (settings.lrBalanceDb, ramp);
    const bool solo = (settings.soloMid || settings.soloHigh) && numSamples <= (int) tap.size();
    // D-060: with neutral settings the module runs only for the solo; the output stays the input, bit
    // for bit, exactly as when the module is idle (the analysis never hears the solo)
    const bool passThrough = solo && settings.midWidth == 1.0f && settings.highWidth == 1.0f && settings.balanceDb == 0.0f && ! settings.guardOn
                             && settings.lrBalanceDb == 0.0f && ! midW.isRamping() && ! highW.isRamping() && ! bal.isRamping() && ! lrBal.isRamping();
    const double soloM = settings.soloMid ? 1.0 : 0.0, soloH = settings.soloHigh ? 1.0 : 0.0;

    const double ec = energyCoeff, sc = slowCoeff;
    for (int start = 0; start < numSamples; start += controlBlock)
    {
        const int end = std::min (numSamples, start + controlBlock);
        if (lowFreq.isRamping() || highFreq.isRamping())
            updateSplits (lowFreq.next(), highFreq.next());
        controlUpdate (end - start);

        for (int i = start; i < end; ++i)
        {
            const double m = 0.5 * ((double) left[i] + (double) right[i]);
            const double s = 0.5 * ((double) left[i] - (double) right[i]);
            double loM, loS, restM, restS, midM, midS, hiM, hiS;
            loSplit.process (m, s, loM, loS, restM, restS);
            hiSplit.process (restM, restS, midM, midS, hiM, hiS);
            lowAp.process (loM, loS);

            const double w1 = midW.next(), w2 = highW.next();
            bal.next();
            lrBal.next();
            for (int b = 1; b < 3; ++b)
            {
                auto& g = guard[(size_t) b];
                const double t = guardTarget[(size_t) b];
                g = t + (t < g ? guardAtt : guardRel) * (g - t);
                if (g > 1.0 - 1.0e-9 && t >= 1.0)
                    g = 1.0;
            }
            gainM += gainMStep;
            gainS += gainSStep;
            lrA += lrAStep;
            lrB += lrBStep;

            const double sideMid = w1 * guard[1] * midS, sideHigh = w2 * guard[2] * hiS;
            const double upM = gainM * (midM + hiM), upS = gainS * (sideMid + sideHigh);
            const double mo = loM + lrA * upM + lrB * upS;
            const double so = loS + lrB * upM + lrA * upS;
            if (solo)
                tap[(size_t) i] = (float) (gainS * (soloM * sideMid + soloH * sideHigh));
            if (! passThrough)
            {
                left[i] = (float) (mo + so);
                right[i] = (float) (mo - so);
            }

            // energies of the input bands for the guard, of the processed upper bands for the balance
            eM[1] = midM * midM + ec * (eM[1] - midM * midM);
            eS[1] = midS * midS + ec * (eS[1] - midS * midS);
            eMS[1] = midM * midS + ec * (eMS[1] - midM * midS);
            eM[2] = hiM * hiM + ec * (eM[2] - hiM * hiM);
            eS[2] = hiS * hiS + ec * (eS[2] - hiS * hiS);
            eMS[2] = hiM * hiS + ec * (eMS[2] - hiM * hiS);
            const double um = midM + hiM, us = sideMid + sideHigh;
            eUpM = um * um + sc * (eUpM - um * um);
            eUpS = us * us + sc * (eUpS - us * us);
        }
    }

    tapActive = solo;
    const double gm = std::max (1.0e-9, gainM), gsc = gainS;
    for (int b = 1; b < 3; ++b)
    {
        guardMeters[(size_t) b].set ((float) guard[(size_t) b]);
        const double k = (b == 1 ? midW.value() : highW.value()) * guard[(size_t) b] * gsc / gm;
        corrMeters[(size_t) b].set ((float) scaledCorrelation (eM[(size_t) b], eS[(size_t) b], eMS[(size_t) b], k));
    }
}
} // namespace mm::dsp
