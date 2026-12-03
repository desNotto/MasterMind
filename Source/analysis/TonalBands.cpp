#include "analysis/TonalBands.h"

#include "analysis/Loudness.h"

#include <algorithm>
#include <cmath>

namespace mm::analysis
{
namespace
{
std::vector<float> hann (int n, double& power)
{
    std::vector<float> w ((size_t) n);
    power = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double v = 0.5 - 0.5 * std::cos (2.0 * dsp::pi * i / n);
        w[(size_t) i] = (float) v;
        power += v * v;
    }
    return w;
}

/** Band index of every FFT bin inside [lo, hi), -1 outside. */
std::vector<int> bandsOfBins (int n, double rate, double lo, double hi)
{
    std::vector<int> out ((size_t) (n / 2 + 1), -1);
    for (int k = 0; k <= n / 2; ++k)
    {
        const double f = k * rate / n;
        if (f < lo || f >= hi)
            continue;
        for (int b = 0; b < TonalBands::numBands; ++b)
            if (f >= TonalBands::edges[b] && f < TonalBands::edges[b + 1])
                out[(size_t) k] = b;
    }
    return out;
}
} // namespace

void TonalBands::prepare (double sampleRate, double lowRate)
{
    fs = sampleRate;
    lowFs = lowRate;
    for (int ch = 0; ch < 2; ++ch)
    {
        kPre[(size_t) ch].setCoeffs (kWeightingShelf (fs));
        kRlb[(size_t) ch].setCoeffs (kWeightingHighpass (fs));
    }
    // about 5.9 Hz bins at every rate
    highOrder = std::clamp (13 + (int) std::lround (std::log2 (fs / 48000.0)), 12, 16);
    highN = 1 << highOrder;
    highFft = std::make_unique<dsp::FastFFT> (highOrder);
    double p = 0.0;
    highWin = hann (highN, p);
    highNorm = 1.0 / ((double) highN * p);
    highL.assign ((size_t) highN, 0.0f);
    highR.assign ((size_t) highN, 0.0f);
    highWork.assign ((size_t) (4 * highN), 0.0f);
    highBandOfBin = bandsOfBins (highN, fs, lowSplit, edges[numBands]);

    lowFft = std::make_unique<dsp::FastFFT> (lowOrder);
    lowWin = hann (lowN, p);
    lowNorm = 1.0 / ((double) lowN * p);
    lowL.assign ((size_t) lowN, 0.0f);
    lowR.assign ((size_t) lowN, 0.0f);
    lowWork.assign ((size_t) (4 * lowN), 0.0f);
    lowBandOfBin = bandsOfBins (lowN, lowFs, edges[0], lowSplit);
    reset();
}

void TonalBands::reset()
{
    for (int ch = 0; ch < 2; ++ch)
    {
        kPre[(size_t) ch].reset();
        kRlb[(size_t) ch].reset();
    }
    kSum = 0.0;
    kCount = 0;
    std::fill (highL.begin(), highL.end(), 0.0f);
    std::fill (highR.begin(), highR.end(), 0.0f);
    std::fill (lowL.begin(), lowL.end(), 0.0f);
    std::fill (lowR.begin(), lowR.end(), 0.0f);
    highFill = highPos = lowFill = lowPos = 0;
    highPushed = lowPushed = 0;
    total.clear();
    second.clear();
    lastSeconds.clear();
    samplesThisSecond = 0;
}

void TonalBands::push (float left, float right) noexcept
{
    const double kl = kRlb[0].process (kPre[0].process (left));
    const double kr = kRlb[1].process (kPre[1].process (right));
    const double k = 0.5 * (kl * kl + kr * kr);
    kSum += k;
    ++kCount;
    total.k += k;
    ++total.kCount;
    second.k += k;
    ++second.kCount;

    highL[(size_t) highPos] = left;
    highR[(size_t) highPos] = right;
    if (++highPos == highN)
        highPos = 0;
    ++highPushed;
    if (++highFill >= highN / 2 && highPushed >= (uint64_t) highN) // Hann, 50 % overlap: even weighting
    {
        highFill = 0;
        analyseHigh();
    }

    if (++samplesThisSecond >= (int) fs)
    {
        samplesThisSecond = 0;
        lastSeconds.push_back (second);
        while (lastSeconds.size() > 10)
            lastSeconds.pop_front();
        second.clear();
    }
}

void TonalBands::pushLow (float left, float right) noexcept
{
    lowL[(size_t) lowPos] = left;
    lowR[(size_t) lowPos] = right;
    if (++lowPos == lowN)
        lowPos = 0;
    ++lowPushed;
    if (++lowFill >= lowN / 2 && lowPushed >= (uint64_t) lowN)
    {
        lowFill = 0;
        analyseLow();
    }
}

void TonalBands::analyseHigh()
{
    // D-058: both channels in one complex FFT (z = L + iR), half the work of two real FFTs:
    // |L(k)|^2 + |R(k)|^2 = (|Z(k)|^2 + |Z(N-k)|^2) / 2
    auto* z = reinterpret_cast<juce::dsp::Complex<float>*> (highWork.data());
    auto* zo = z + highN;
    for (int i = 0; i < highN; ++i)
    {
        const int idx = (highPos + i) & (highN - 1); // powers of two
        z[i] = { highL[(size_t) idx] * highWin[(size_t) i], highR[(size_t) idx] * highWin[(size_t) i] };
    }
    highFft->perform (z, zo, false);
    std::array<double, numBands> bands {};
    for (int k = 1; k < highN / 2; ++k)
    {
        const int b = highBandOfBin[(size_t) k];
        if (b < 0)
            continue;
        const auto zk = zo[k], zn = zo[highN - k];
        const double p2 = (double) zk.real() * zk.real() + (double) zk.imag() * zk.imag() + (double) zn.real() * zn.real() + (double) zn.imag() * zn.imag();
        bands[(size_t) b] += highNorm * 0.5 * p2; // (pl + pr): 2 x one-sided, averaged over the two channels
    }
    for (int b = 0; b < numBands; ++b)
    {
        total.high[(size_t) b] += bands[(size_t) b];
        second.high[(size_t) b] += bands[(size_t) b];
    }
    ++total.highFrames;
    ++second.highFrames;
}

void TonalBands::analyseLow()
{
    // D-058: both channels in one complex FFT (z = L + iR), half the work of two real FFTs:
    // |L(k)|^2 + |R(k)|^2 = (|Z(k)|^2 + |Z(N-k)|^2) / 2
    auto* z = reinterpret_cast<juce::dsp::Complex<float>*> (lowWork.data());
    auto* zo = z + lowN;
    for (int i = 0; i < lowN; ++i)
    {
        const int idx = (lowPos + i) & (lowN - 1);
        z[i] = { lowL[(size_t) idx] * lowWin[(size_t) i], lowR[(size_t) idx] * lowWin[(size_t) i] };
    }
    lowFft->perform (z, zo, false);
    std::array<double, numBands> bands {};
    for (int k = 1; k < lowN / 2; ++k)
    {
        const int b = lowBandOfBin[(size_t) k];
        if (b < 0)
            continue;
        const auto zk = zo[k], zn = zo[lowN - k];
        const double p2 = (double) zk.real() * zk.real() + (double) zk.imag() * zk.imag() + (double) zn.real() * zn.real() + (double) zn.imag() * zn.imag();
        bands[(size_t) b] += lowNorm * 0.5 * p2; // (pl + pr): 2 x one-sided, averaged over the two channels
    }
    for (int b = 0; b < numBands; ++b)
    {
        total.low[(size_t) b] += bands[(size_t) b];
        second.low[(size_t) b] += bands[(size_t) b];
    }
    ++total.lowFrames;
    ++second.lowFrames;
}

std::array<double, TonalBands::numBands> TonalBands::levels (const Acc& a)
{
    std::array<double, numBands> out;
    out.fill (-100.0);
    if (a.kCount == 0 || a.k <= 1.0e-20)
        return out;
    const double k = a.k / (double) a.kCount;
    for (int b = 0; b < numBands; ++b)
    {
        double p = 0.0;
        if (a.lowFrames > 0)
            p += a.low[(size_t) b] / (double) a.lowFrames;
        if (a.highFrames > 0)
            p += a.high[(size_t) b] / (double) a.highFrames;
        out[(size_t) b] = p > 1.0e-20 ? 10.0 * std::log10 (p / k) : -100.0;
    }
    return out;
}

std::array<double, TonalBands::numBands> TonalBands::integrated() const { return levels (total); }

std::array<double, TonalBands::numBands> TonalBands::recent() const
{
    Acc sum = second;
    for (const auto& s : lastSeconds)
    {
        for (int b = 0; b < numBands; ++b)
        {
            sum.low[(size_t) b] += s.low[(size_t) b];
            sum.high[(size_t) b] += s.high[(size_t) b];
        }
        sum.lowFrames += s.lowFrames;
        sum.highFrames += s.highFrames;
        sum.k += s.k;
        sum.kCount += s.kCount;
    }
    return levels (sum);
}
} // namespace mm::analysis
