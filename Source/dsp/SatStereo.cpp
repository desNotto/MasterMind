#include "dsp/SatStereo.h"

namespace mm::dsp
{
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
        for (int c = 0; c < 2; ++c)
        {
            float* d = upBlock.getChannelPointer ((size_t) c);
            const auto& bands = bandsLR[(size_t) c];
            double sum = 0.0, soloSum = 0.0;
            for (int b = 0; b < numBands; ++b)
            {
                const int type = settings.bands[(size_t) b].type;
                const double x = bands[(size_t) b];
                peaks[(size_t) b] = std::max (peaks[(size_t) b], std::abs (x));
                // drive into the shaper, then divide by the drive so the level stays comparable
                const double wet = shapeWith (type, x * drive[(size_t) b], bias[(size_t) b], offset[(size_t) b]) / drive[(size_t) b];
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
    corrCoeff = Envelope::coeff (fs, 300.0);
    guardCoeff = Envelope::coeff (fs, 150.0);
    reset();
}

void StereoStage::updateSplits (double lo, double hi) noexcept
{
    hi = std::max (hi, lo * 2.0);
    for (auto& s : split)
    {
        s.lo.setup (4, fs, lo);
        s.hi.setup (4, fs, hi);
        s.hi.makeAllpass (s.ap);
    }
}

void StereoStage::reset()
{
    lowFreq.reset (settings.lowSplit);
    highFreq.reset (settings.split);
    updateSplits (settings.lowSplit, settings.split);
    for (auto& s : split)
    {
        s.lo.reset();
        s.hi.reset();
        s.ap.reset();
    }
    midW.reset (settings.midWidth);
    highW.reset (settings.highWidth);
    bal.reset (settings.balanceDb);
    corrLR.fill (0.0);
    corrLL.fill (0.0);
    corrRR.fill (0.0);
    guard = { 1.0, 1.0, 1.0 };
    for (auto& m : guardMeters)
        m.set (1.0f);
}

void StereoStage::process (float* left, float* right, int numSamples) noexcept
{
    const int ramp = (int) (0.05 * fs);
    lowFreq.setTarget (settings.lowSplit, ramp);
    highFreq.setTarget (settings.split, ramp);
    midW.setTarget (settings.midWidth, ramp);
    highW.setTarget (settings.highWidth, ramp);
    bal.setTarget (settings.balanceDb, ramp);

    for (int start = 0; start < numSamples; start += controlBlock)
    {
        const int end = std::min (numSamples, start + controlBlock);
        if (lowFreq.isRamping() || highFreq.isRamping())
            updateSplits (lowFreq.next(), highFreq.next());

        for (int i = start; i < end; ++i)
        {
            const double m = 0.5 * (left[i] + right[i]);
            const double s = 0.5 * (left[i] - right[i]);
            double mb[3], sb[3];
            for (int k = 0; k < 2; ++k)
            {
                auto& sp = split[(size_t) k];
                double lo, rest, mid, hi;
                sp.lo.process (k == 0 ? m : s, lo, rest);
                sp.hi.process (rest, mid, hi);
                lo = sp.ap.process (lo);
                double* out = k == 0 ? mb : sb;
                out[0] = lo;
                out[1] = mid;
                out[2] = hi;
            }

            const double widths[3] = { 1.0, midW.next(), highW.next() };
            const double balance = bal.next();
            const double gm = dbToGain (-balance * 0.5), gs = dbToGain (balance * 0.5);
            double mo = 0.0, so = 0.0;
            for (int b = 0; b < 3; ++b)
            {
                if (settings.guardOn && b > 0)
                {
                    const double l = mb[b] + sb[b], r = mb[b] - sb[b];
                    corrLR[(size_t) b] = l * r + corrCoeff * (corrLR[(size_t) b] - l * r);
                    corrLL[(size_t) b] = l * l + corrCoeff * (corrLL[(size_t) b] - l * l);
                    corrRR[(size_t) b] = r * r + corrCoeff * (corrRR[(size_t) b] - r * r);
                    const double denom = std::sqrt (corrLL[(size_t) b] * corrRR[(size_t) b]);
                    const double corr = denom > 1.0e-12 ? corrLR[(size_t) b] / denom : 1.0;
                    const double target = std::clamp (1.0 - (settings.guardThreshold - corr) / 0.5, 0.0, 1.0);
                    guard[(size_t) b] = target + guardCoeff * (guard[(size_t) b] - target);
                }
                else
                {
                    guard[(size_t) b] = 1.0;
                }
                mo += mb[b];
                so += sb[b] * widths[b] * guard[(size_t) b];
            }
            mo *= gm;
            so *= gs;
            left[i] = (float) (mo + so);
            right[i] = (float) (mo - so);
        }
    }
    for (int b = 0; b < 3; ++b)
        guardMeters[(size_t) b].set ((float) guard[(size_t) b]);
    double corrMin = 2.0;
    if (settings.guardOn)
        for (int b = 1; b < 3; ++b)
        {
            const double denom = std::sqrt (corrLL[(size_t) b] * corrRR[(size_t) b]);
            corrMin = std::min (corrMin, denom > 1.0e-12 ? corrLR[(size_t) b] / denom : 1.0);
        }
    corrMeter.set ((float) corrMin);
}
} // namespace mm::dsp
