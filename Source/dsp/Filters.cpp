#include "dsp/Filters.h"

#include <algorithm>

namespace mm::dsp
{
namespace
{
double clampFreq (double fs, double f) { return std::clamp (f, 1.0, fs * 0.49); }

Coeffs normalise (double b0, double b1, double b2, double a0, double a1, double a2)
{
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

struct Rbj
{
    double cw, sw, alpha;
    Rbj (double fs, double f, double q)
    {
        const double w = 2.0 * pi * clampFreq (fs, f) / fs;
        cw = std::cos (w);
        sw = std::sin (w);
        alpha = sw / (2.0 * std::max (q, 1.0e-4));
    }
};
} // namespace

Coeffs Coeffs::lowpass (double fs, double f, double q)
{
    const Rbj r (fs, f, q);
    return normalise ((1 - r.cw) / 2, 1 - r.cw, (1 - r.cw) / 2, 1 + r.alpha, -2 * r.cw, 1 - r.alpha);
}

Coeffs Coeffs::highpass (double fs, double f, double q)
{
    const Rbj r (fs, f, q);
    return normalise ((1 + r.cw) / 2, -(1 + r.cw), (1 + r.cw) / 2, 1 + r.alpha, -2 * r.cw, 1 - r.alpha);
}

Coeffs Coeffs::bandpass (double fs, double f, double q)
{
    const Rbj r (fs, f, q);
    return normalise (r.alpha, 0, -r.alpha, 1 + r.alpha, -2 * r.cw, 1 - r.alpha);
}

Coeffs Coeffs::peak (double fs, double f, double q, double gainDb)
{
    const Rbj r (fs, f, q);
    const double a = std::pow (10.0, gainDb / 40.0);
    return normalise (1 + r.alpha * a, -2 * r.cw, 1 - r.alpha * a, 1 + r.alpha / a, -2 * r.cw, 1 - r.alpha / a);
}

Coeffs Coeffs::lowShelf (double fs, double f, double q, double gainDb)
{
    const Rbj r (fs, f, q);
    const double a = std::pow (10.0, gainDb / 40.0);
    const double sa = 2.0 * std::sqrt (a) * r.alpha;
    return normalise (a * ((a + 1) - (a - 1) * r.cw + sa),
                      2 * a * ((a - 1) - (a + 1) * r.cw),
                      a * ((a + 1) - (a - 1) * r.cw - sa),
                      (a + 1) + (a - 1) * r.cw + sa,
                      -2 * ((a - 1) + (a + 1) * r.cw),
                      (a + 1) + (a - 1) * r.cw - sa);
}

Coeffs Coeffs::highShelf (double fs, double f, double q, double gainDb)
{
    const Rbj r (fs, f, q);
    const double a = std::pow (10.0, gainDb / 40.0);
    const double sa = 2.0 * std::sqrt (a) * r.alpha;
    return normalise (a * ((a + 1) + (a - 1) * r.cw + sa),
                      -2 * a * ((a - 1) + (a + 1) * r.cw),
                      a * ((a + 1) + (a - 1) * r.cw - sa),
                      (a + 1) - (a - 1) * r.cw + sa,
                      2 * ((a - 1) - (a + 1) * r.cw),
                      (a + 1) - (a - 1) * r.cw - sa);
}

Coeffs Coeffs::notch (double fs, double f, double q)
{
    const Rbj r (fs, f, q);
    return normalise (1, -2 * r.cw, 1, 1 + r.alpha, -2 * r.cw, 1 - r.alpha);
}

Coeffs Coeffs::allpass (double fs, double f, double q)
{
    const Rbj r (fs, f, q);
    return normalise (1 - r.alpha, -2 * r.cw, 1 + r.alpha, 1 + r.alpha, -2 * r.cw, 1 - r.alpha);
}

Coeffs Coeffs::lowpass1 (double fs, double f)
{
    const double k = std::tan (pi * clampFreq (fs, f) / fs);
    return normalise (k, k, 0, k + 1, k - 1, 0);
}

Coeffs Coeffs::highpass1 (double fs, double f)
{
    const double k = std::tan (pi * clampFreq (fs, f) / fs);
    return normalise (1, -1, 0, k + 1, k - 1, 0);
}

Coeffs Coeffs::allpass1 (double fs, double f)
{
    const double k = std::tan (pi * clampFreq (fs, f) / fs);
    return normalise (k - 1, k + 1, 0, k + 1, k - 1, 0);
}

std::complex<double> Coeffs::response (double fs, double f) const
{
    const double w = 2.0 * pi * f / fs;
    const std::complex<double> z1 = std::polar (1.0, -w), z2 = z1 * z1;
    return (b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2);
}

int butterworthInto (int order, bool highpass, double fs, double f, Coeffs* out) noexcept
{
    int n = 0;
    order = std::clamp (order, 1, 16);
    for (int k = 0; k < order / 2 && n < Cascade::maxSections; ++k)
    {
        const double q = 1.0 / (2.0 * std::cos ((2.0 * k + 1.0) * pi / (2.0 * order)));
        out[n++] = highpass ? Coeffs::highpass (fs, f, q) : Coeffs::lowpass (fs, f, q);
    }
    if (order % 2 == 1 && n < Cascade::maxSections)
        out[n++] = highpass ? Coeffs::highpass1 (fs, f) : Coeffs::lowpass1 (fs, f);
    return n;
}

int butterworthAllpassInto (int order, double fs, double f, Coeffs* out) noexcept
{
    int n = 0;
    for (int k = 0; k < order / 2 && n < Cascade::maxSections; ++k)
    {
        const double q = 1.0 / (2.0 * std::cos ((2.0 * k + 1.0) * pi / (2.0 * order)));
        out[n++] = Coeffs::allpass (fs, f, q);
    }
    if (order % 2 == 1 && n < Cascade::maxSections)
        out[n++] = Coeffs::allpass1 (fs, f);
    return n;
}

std::vector<Coeffs> butterworth (int order, bool highpass, double fs, double f)
{
    std::array<Coeffs, Cascade::maxSections> c;
    const int n = butterworthInto (order, highpass, fs, f, c.data());
    return { c.begin(), c.begin() + n };
}

std::vector<Coeffs> butterworthAllpass (int order, double fs, double f)
{
    std::array<Coeffs, Cascade::maxSections> c;
    const int n = butterworthAllpassInto (order, fs, f, c.data());
    return { c.begin(), c.begin() + n };
}

void LinkwitzRiley::setup (int order, double fs, double f) noexcept
{
    // D-059: no allocation, so the split can follow a frequency ramp on the audio thread
    const int bw = std::clamp (order / 2, 1, Cascade::maxSections / 2);
    std::array<Coeffs, Cascade::maxSections> lo, hi;
    const int nLo = butterworthInto (bw, false, fs, f, lo.data());
    const int nHi = butterworthInto (bw, true, fs, f, hi.data());
    for (int i = 0; i < nLo && nLo + i < Cascade::maxSections; ++i)
        lo[(size_t) (nLo + i)] = lo[(size_t) i];
    for (int i = 0; i < nHi && nHi + i < Cascade::maxSections; ++i)
        hi[(size_t) (nHi + i)] = hi[(size_t) i];
    lp.setSections (lo.data(), std::min (2 * nLo, Cascade::maxSections));
    hp.setSections (hi.data(), std::min (2 * nHi, Cascade::maxSections));
    apCount = butterworthAllpassInto (bw, fs, f, apSections.data());
    // LR2 (two first-order Butterworth sections) needs an inverted high band to sum to an allpass.
    hpSign = (bw % 2 == 1) ? -1.0 : 1.0;
}

void LinkwitzRiley::reset() noexcept
{
    lp.reset();
    hp.reset();
}
} // namespace mm::dsp
