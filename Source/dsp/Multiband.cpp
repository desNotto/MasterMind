#include "dsp/Multiband.h"

namespace mm::dsp
{
namespace
{
int firLengthFor (double fs) { return fs <= 50000.0 ? 4096 : (fs <= 100000.0 ? 8192 : 16384); }
} // namespace

std::array<double, Multiband::numXo> Multiband::sanitise (const std::array<float, numXo>& xo, double fs)
{
    std::array<double, numXo> out {};
    double prev = 20.0;
    for (int i = 0; i < numXo; ++i)
    {
        out[(size_t) i] = std::clamp ((double) xo[(size_t) i], prev * 1.25, fs * 0.45);
        prev = out[(size_t) i];
    }
    return out;
}

void Multiband::prepare (const Context& ctx)
{
    fs = ctx.sampleRate;
    maxBlock = ctx.maxBlock;
    firLength = firLengthFor (fs);
    bandBuf.setSize (2 * numBands, maxBlock, false, true, false);
    scratch.setSize (3, maxBlock, false, true, false);
    tap.setSize (2, maxBlock, false, true, false);
    conv.prepare (fs, maxBlock, firLength, numXo);
    linDelay.prepare (2, firLength / 2 + 1);
    linDelay.setDelay (firLength / 2);
    for (auto& d : dyn)
        for (auto& s : d.smooth)
            s.prepare (fs);
    reset();
}

void Multiband::reset()
{
    const auto xo = sanitise (settings.crossovers, fs);
    for (int i = 0; i < numXo; ++i)
        xoRamp[(size_t) i].reset (xo[(size_t) i]);
    updateCrossovers (xo);
    for (auto& c : chans)
    {
        for (auto& x : c.xo)
            x.reset();
        for (auto& a : c.ap)
            a.reset();
    }
    for (int b = 0; b < numBands; ++b)
    {
        auto& d = dyn[(size_t) b];
        for (auto& s : d.smooth)
            s.reset();
        d.makeup.reset (dbToGain (settings.bands[(size_t) b].makeupDb));
        d.trim.reset (dbToGain (settings.bands[(size_t) b].trimDb));
        d.mix.reset (settings.bands[(size_t) b].mix);
        grMeters[(size_t) b].set (0.0f);
    }
    conv.reset();
    linDelay.reset();
}

void Multiband::updateCrossovers (const std::array<double, numXo>& xo) noexcept
{
    for (auto& c : chans)
    {
        for (int i = 0; i < numXo; ++i)
            c.xo[(size_t) i].setup (4, fs, xo[(size_t) i]);
        // allpass compensation: b1 gets xo2 and xo3, b2 gets xo3
        c.xo[1].makeAllpass (c.ap[0]);
        c.xo[2].makeAllpass (c.ap[1]);
        c.xo[2].makeAllpass (c.ap[2]);
    }
}

void Multiband::splitMinimumPhase (int ch, float* x, int len, int offset) noexcept
{
    auto& c = chans[(size_t) ch];
    float* b[numBands];
    for (int k = 0; k < numBands; ++k)
        b[k] = bandBuf.getWritePointer (ch * numBands + k) + offset;

    for (int i = 0; i < len; ++i)
    {
        double lo, hi, lo2, hi2, lo3, hi3;
        c.xo[0].process (x[i], lo, hi);
        c.xo[1].process (hi, lo2, hi2);
        c.xo[2].process (hi2, lo3, hi3);
        b[0][i] = (float) c.ap[1].process (c.ap[0].process (lo));
        b[1][i] = (float) c.ap[2].process (lo2);
        b[2][i] = (float) lo3;
        b[3][i] = (float) hi3;
    }
}

void Multiband::splitLinearPhase (float* inL, float* inR, int len) noexcept
{
    float* outs[2][StereoConvolver::maxKernels] {};
    for (int ch = 0; ch < 2; ++ch)
        for (int k = 0; k < numXo; ++k)
            outs[ch][k] = bandBuf.getWritePointer (ch * numBands + k);
    const float* ins[2] = { inL, inR };
    conv.process (ins, outs, len);
    for (int ch = 0; ch < 2; ++ch)
    {
        float* b[numBands];
        for (int k = 0; k < numBands; ++k)
            b[k] = bandBuf.getWritePointer (ch * numBands + k);
        const float* x = ch == 0 ? inL : inR;
        // b[k] holds low-pass k; convert to bands: b4 = delayed x - lp3, bk = lpk - lp(k-1)
        for (int i = 0; i < len; ++i)
        {
            const float lp1 = b[0][i], lp2 = b[1][i], lp3 = b[2][i];
            b[3][i] = x[i] - lp3; // x is already delayed by the caller
            b[2][i] = lp3 - lp2;
            b[1][i] = lp2 - lp1;
            b[0][i] = lp1;
        }
    }
}

void Multiband::process (float* left, float* right, int numSamples) noexcept
{
    const auto target = sanitise (settings.crossovers, fs);
    for (int i = 0; i < numXo; ++i)
        xoRamp[(size_t) i].setTarget (target[(size_t) i], (int) (0.05 * fs));
    for (int b = 0; b < numBands; ++b)
    {
        const auto& s = settings.bands[(size_t) b];
        auto& d = dyn[(size_t) b];
        for (auto& sm : d.smooth)
            sm.setTimes (s.attackMs, s.releaseMs, s.releaseAuto);
        // D-050: auto gain gives back the average reduction of the band (both channels), Makeup
        // adds or removes level on top
        const double autoDb = s.autoGain && ! s.bypass ? std::max (0.0, -0.5 * (d.smooth[0].average() + d.smooth[1].average())) : 0.0;
        autoMeters[(size_t) b].set ((float) autoDb);
        d.makeup.setTarget (dbToGain (s.makeupDb + autoDb), 1200);
        d.trim.setTarget (dbToGain (s.trimDb), 1200);
        d.mix.setTarget (s.mix, 1200);
    }

    if (settings.linearPhase)
    {
        // D-059: the FFT convolution runs once on the whole block. Fed in 32-sample pieces, the
        // engine (partition = the maximum block) did a full FFT and inverse FFT for every piece.
        const int len = numSamples;
        float* lr[2] = { left, right };
        // the subtraction for the top band needs the input delayed like the FIR outputs
        float* inL = scratch.getWritePointer (0);
        float* inR = scratch.getWritePointer (1);
        std::copy (left, left + len, inL);
        std::copy (right, right + len, inR);
        splitLinearPhase (inL, inR, len); // uses undelayed copy for convolution input
        // fix the top band: needs delayed input instead of the undelayed copy
        linDelay.process (lr, 2, len);
        for (int ch = 0; ch < 2; ++ch)
        {
            float* top = bandBuf.getWritePointer (ch * numBands + numBands - 1);
            const float* inp = ch == 0 ? inL : inR;
            const float* del = ch == 0 ? left : right;
            for (int i = 0; i < len; ++i)
                top[i] += del[i] - inp[i];
        }
    }

    for (int start = 0; start < numSamples; start += controlBlock)
    {
        const int len = std::min (controlBlock, numSamples - start);
        float* l = left + start;
        float* r = right + start;

        if (! settings.linearPhase)
        {
            bool ramping = false;
            std::array<double, numXo> xo {};
            for (int i = 0; i < numXo; ++i)
            {
                ramping = ramping || xoRamp[(size_t) i].isRamping();
                xo[(size_t) i] = xoRamp[(size_t) i].next();
            }
            if (ramping)
                updateCrossovers (xo);
            splitMinimumPhase (0, l, len, start);
            splitMinimumPhase (1, r, len, start);
        }

        compressBands (start, len);

        bool anySolo = false;
        for (const auto& b : settings.bands)
            anySolo = anySolo || b.solo;
        // D-050: the output is always the sum of all bands; the soloed bands go to the solo tap
        const bool tapOk = anySolo && start + len <= tap.getNumSamples();
        for (int i = 0; i < len; ++i)
        {
            double sl = 0.0, sr = 0.0, tl = 0.0, tr = 0.0;
            for (int b = 0; b < numBands; ++b)
            {
                const double xl = bandBuf.getSample (b, start + i), xr = bandBuf.getSample (numBands + b, start + i);
                sl += xl;
                sr += xr;
                if (settings.bands[(size_t) b].solo)
                {
                    tl += xl;
                    tr += xr;
                }
            }
            l[i] = (float) sl;
            r[i] = (float) sr;
            if (tapOk)
            {
                tap.setSample (0, start + i, (float) tl);
                tap.setSample (1, start + i, (float) tr);
            }
        }
        tapActive = tapOk;
    }
}

void Multiband::compressBands (int offset, int len) noexcept
{
    for (int b = 0; b < numBands; ++b)
    {
        const auto& s = settings.bands[(size_t) b];
        auto& d = dyn[(size_t) b];
        float* x0 = bandBuf.getWritePointer (b) + offset;
        float* x1 = bandBuf.getWritePointer (numBands + b) + offset;
        if (s.bypass)
        {
            // D-056: B switches off only the compression; the band keeps its Trim level
            for (int i = 0; i < len; ++i)
            {
                const double tr = d.trim.next();
                x0[i] = (float) (x0[i] * tr);
                x1[i] = (float) (x1[i] * tr);
            }
            grMeters[(size_t) b].set (0.0f);
            levelMeters[(size_t) b].set (-100.0f);
            continue;
        }

        const bool ms = s.mode == 1;
        float maxGr = 0.0f;
        double maxLevel = -100.0;
        for (int i = 0; i < len; ++i)
        {
            double a = x0[i], c = x1[i];
            if (ms)
            {
                const double m = 0.5 * (a + c), sd = 0.5 * (a - c);
                a = m;
                c = sd;
            }
            const double link = ms ? 0.0 : s.link;
            double ga, gc;
            if (link == 1.0)
            {
                // D-049, fully linked (the default): both channels see the same level, so the level
                // (the dB conversion is monotonic: max of the logs = log of the max) and the curve are
                // computed once; bit-exact with the general path
                const double linked = gainToDb (std::max (std::abs (a), std::abs (c)) + 1.0e-9);
                maxLevel = std::max (maxLevel, linked);
                const double target = compressorGainDb (linked, s.thresholdDb, s.ratio, s.kneeDb);
                ga = d.smooth[0].process (target);
                gc = d.smooth[1].process (target);
            }
            else
            {
                const double la = gainToDb (std::abs (a) + 1.0e-9), lc = gainToDb (std::abs (c) + 1.0e-9);
                const double linked = std::max (la, lc);
                maxLevel = std::max (maxLevel, linked);
                ga = d.smooth[0].process (compressorGainDb (link * linked + (1.0 - link) * la, s.thresholdDb, s.ratio, s.kneeDb));
                gc = d.smooth[1].process (compressorGainDb (link * linked + (1.0 - link) * lc, s.thresholdDb, s.ratio, s.kneeDb));
            }
            maxGr = std::min (maxGr, (float) std::min (ga, gc));

            const double mk = d.makeup.next(), mixv = d.mix.next(), tr = d.trim.next();
            const double gainA = dbToGain (ga), gainC = gc == ga ? gainA : dbToGain (gc);
            double wa = a * gainA * mk, wc = c * gainC * mk;
            wa = a + mixv * (wa - a);
            wc = c + mixv * (wc - c);
            if (ms)
            {
                const double l = wa + wc, r = wa - wc;
                wa = l;
                wc = r;
            }
            x0[i] = (float) (wa * tr);
            x1[i] = (float) (wc * tr);
        }
        grMeters[(size_t) b].set (maxGr);
        levelMeters[(size_t) b].set ((float) maxLevel);
    }
}

bool Multiband::buildLinearPhase (const Settings& snap)
{
    const int n = firLength;
    juce::dsp::FFT fft (juce::roundToInt (std::log2 ((double) n)));
    std::vector<float> probe ((size_t) (2 * n), 0.0f);
    for (int k = 0; k <= n / 2; ++k)
        probe[(size_t) (2 * k)] = 1.0f;
    fft.performRealOnlyInverseTransform (probe.data());
    const double scale = 1.0 / std::max (1.0e-9, (double) probe[0]);

    const auto xo = sanitise (snap.crossovers, fs);
    std::vector<float> kernels ((size_t) numXo * (size_t) n, 0.0f);
    for (int k = 0; k < numXo; ++k)
    {
        LinkwitzRiley lr;
        lr.setup (4, fs, xo[(size_t) k]);
        std::vector<float> spec ((size_t) (2 * n), 0.0f);
        for (int bin = 0; bin <= n / 2; ++bin)
        {
            const double f = std::max (1.0e-3, bin * fs / n);
            const double h = std::abs (lr.lowResponse (fs, f));
            spec[(size_t) (2 * bin)] = (float) (h * ((bin & 1) ? -1.0 : 1.0));
        }
        fft.performRealOnlyInverseTransform (spec.data());
        float* d = kernels.data() + (size_t) k * (size_t) n;
        for (int i = 0; i < n; ++i)
        {
            const double w = 0.42 - 0.5 * std::cos (2.0 * pi * i / (n - 1)) + 0.08 * std::cos (4.0 * pi * i / (n - 1));
            d[i] = (float) (spec[(size_t) i] * scale * w);
        }
    }
    const float* ptrs[numXo];
    for (int k = 0; k < numXo; ++k)
        ptrs[k] = kernels.data() + (size_t) k * (size_t) n;
    return conv.setKernels (ptrs);
}
} // namespace mm::dsp
