#pragma once

#include <array>
#include <cmath>
#include <complex>
#include <vector>

#if defined(_M_X64) || defined(__SSE2__)
    #include <emmintrin.h>
    #define MM_FILTERS_SSE 1
#else
    #define MM_FILTERS_SSE 0
#endif

/*  Basic filter building blocks. All states are double precision so that low-frequency filters at
    high sample rates stay accurate. Nothing here allocates after construction. */
namespace mm::dsp
{
inline constexpr double pi = 3.14159265358979323846;

/** Normalised biquad: y = b0 x + b1 x1 + b2 x2 - a1 y1 - a2 y2. A first-order section has b2 = a2 = 0. */
struct Coeffs
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    static Coeffs identity() { return {}; }

    // RBJ audio EQ cookbook designs
    static Coeffs lowpass (double fs, double f, double q);
    static Coeffs highpass (double fs, double f, double q);
    static Coeffs bandpass (double fs, double f, double q); // constant 0 dB peak gain
    static Coeffs peak (double fs, double f, double q, double gainDb);
    static Coeffs lowShelf (double fs, double f, double q, double gainDb);
    static Coeffs highShelf (double fs, double f, double q, double gainDb);
    static Coeffs notch (double fs, double f, double q);
    static Coeffs allpass (double fs, double f, double q);

    // First-order sections (bilinear transform)
    static Coeffs lowpass1 (double fs, double f);
    static Coeffs highpass1 (double fs, double f);
    static Coeffs allpass1 (double fs, double f);

    /** Complex response at frequency f. */
    std::complex<double> response (double fs, double f) const;
    double magnitudeDb (double fs, double f) const { return 20.0 * std::log10 (std::max (1.0e-12, std::abs (response (fs, f)))); }
};

/** Transposed direct form II biquad. */
class Biquad
{
public:
    void setCoeffs (const Coeffs& c) noexcept { k = c; }
    const Coeffs& coeffs() const noexcept { return k; }
    void reset() noexcept { s1 = s2 = 0.0; }

    inline double process (double x) noexcept
    {
        const double y = k.b0 * x + s1;
        s1 = k.b1 * x - k.a1 * y + s2;
        s2 = k.b2 * x - k.a2 * y;
        return y;
    }

private:
    Coeffs k;
    double s1 = 0.0, s2 = 0.0;
};

/** Up to 8 cascaded sections (enough for 48 dB/oct). */
class Cascade
{
public:
    static constexpr int maxSections = 8;

    void setSections (const Coeffs* c, int count) noexcept
    {
        num = std::min (count, maxSections);
        for (int i = 0; i < num; ++i)
            sections[(size_t) i].setCoeffs (c[i]);
    }

    void setSections (const std::vector<Coeffs>& c) noexcept { setSections (c.data(), (int) c.size()); }

    void reset() noexcept
    {
        for (auto& s : sections)
            s.reset();
    }

    inline double process (double x) noexcept
    {
        for (int i = 0; i < num; ++i)
            x = sections[(size_t) i].process (x);
        return x;
    }

    int numSections() const noexcept { return num; }
    const Coeffs& section (int i) const noexcept { return sections[(size_t) i].coeffs(); }

    std::complex<double> response (double fs, double f) const
    {
        std::complex<double> h { 1.0, 0.0 };
        for (int i = 0; i < num; ++i)
            h *= sections[(size_t) i].coeffs().response (fs, f);
        return h;
    }

private:
    std::array<Biquad, maxSections> sections;
    int num = 0;
};

/** Butterworth design of the given order (1..8) as cascaded sections. */
std::vector<Coeffs> butterworth (int order, bool highpass, double fs, double f);

/** Butterworth allpass with the same poles as butterworth(order): B(-s)/B(s). */
std::vector<Coeffs> butterworthAllpass (int order, double fs, double f);

/** Allocation-free forms of the two designs above for the audio thread (D-059): they write at most
    Cascade::maxSections sections to `out` and return the count. */
int butterworthInto (int order, bool highpass, double fs, double f, Coeffs* out) noexcept;
int butterworthAllpassInto (int order, double fs, double f, Coeffs* out) noexcept;

/** Linkwitz-Riley two-way split of order 2, 4 or 8 (12, 24, 48 dB/oct). lo + hi equals an allpass,
    whose sections are available through makeAllpass() for phase compensation of other bands. */
class LinkwitzRiley
{
public:
    void setup (int order, double fs, double f) noexcept; // allocation-free (D-059)
    void reset() noexcept;

    inline void process (double x, double& lo, double& hi) noexcept
    {
        lo = lp.process (x);
        hi = hp.process (x) * hpSign;
    }

    /** The allpass equivalent of lo + hi (same order and frequency). */
    void makeAllpass (Cascade& ap) const noexcept { ap.setSections (apSections.data(), apCount); }
    const Coeffs* allpassSections() const noexcept { return apSections.data(); }
    int numAllpassSections() const noexcept { return apCount; }
    const Cascade& lowCascade() const noexcept { return lp; }
    const Cascade& highCascade() const noexcept { return hp; }
    double highSign() const noexcept { return hpSign; }

    std::complex<double> lowResponse (double fs, double f) const { return lp.response (fs, f); }
    std::complex<double> highResponse (double fs, double f) const { return hp.response (fs, f) * hpSign; }

private:
    Cascade lp, hp;
    std::array<Coeffs, Cascade::maxSections> apSections {};
    int apCount = 0;
    double hpSign = 1.0;
};

/** D-049: one cascade for two channels side by side (left and right in one SIMD register). Each
    lane does exactly the arithmetic of Biquad::process in the same order (no fused multiply-add),
    so it is bit-exact with a Cascade per channel. */
class StereoCascade
{
public:
    void setSections (const Cascade& c) noexcept
    {
        num = c.numSections();
        for (int i = 0; i < num; ++i)
            set (i, c.section (i));
    }

    void setSections (const Coeffs* c, int count) noexcept
    {
        num = std::min (count, Cascade::maxSections);
        for (int i = 0; i < num; ++i)
            set (i, c[i]);
    }

    void setSections (const std::vector<Coeffs>& c) noexcept { setSections (c.data(), (int) c.size()); }

    void reset() noexcept
    {
#if MM_FILTERS_SSE
        for (auto& st : s1)
            st = _mm_setzero_pd();
        for (auto& st : s2)
            st = _mm_setzero_pd();
#else
        s1l.fill (0.0), s1r.fill (0.0), s2l.fill (0.0), s2r.fill (0.0);
#endif
    }

#if MM_FILTERS_SSE
    /** x holds left in the low lane and right in the high lane. */
    inline __m128d process (__m128d x) noexcept
    {
        for (int i = 0; i < num; ++i)
        {
            const auto& c = k[(size_t) i];
            const __m128d y = _mm_add_pd (_mm_mul_pd (c.b0, x), s1[(size_t) i]);
            s1[(size_t) i] = _mm_add_pd (_mm_sub_pd (_mm_mul_pd (c.b1, x), _mm_mul_pd (c.a1, y)), s2[(size_t) i]);
            s2[(size_t) i] = _mm_sub_pd (_mm_mul_pd (c.b2, x), _mm_mul_pd (c.a2, y));
            x = y;
        }
        return x;
    }
#endif

    inline void process (double& l, double& r) noexcept
    {
#if MM_FILTERS_SSE
        const __m128d y = process (_mm_set_pd (r, l));
        l = _mm_cvtsd_f64 (y);
        r = _mm_cvtsd_f64 (_mm_unpackhi_pd (y, y));
#else
        for (int i = 0; i < num; ++i)
        {
            const auto& c = kc[(size_t) i];
            double yl = c.b0 * l + s1l[(size_t) i];
            s1l[(size_t) i] = c.b1 * l - c.a1 * yl + s2l[(size_t) i];
            s2l[(size_t) i] = c.b2 * l - c.a2 * yl;
            double yr = c.b0 * r + s1r[(size_t) i];
            s1r[(size_t) i] = c.b1 * r - c.a1 * yr + s2r[(size_t) i];
            s2r[(size_t) i] = c.b2 * r - c.a2 * yr;
            l = yl;
            r = yr;
        }
#endif
    }

private:
    void set (int i, const Coeffs& c) noexcept
    {
#if MM_FILTERS_SSE
        auto& d = k[(size_t) i];
        d.b0 = _mm_set1_pd (c.b0);
        d.b1 = _mm_set1_pd (c.b1);
        d.b2 = _mm_set1_pd (c.b2);
        d.a1 = _mm_set1_pd (c.a1);
        d.a2 = _mm_set1_pd (c.a2);
#else
        kc[(size_t) i] = c;
#endif
    }

#if MM_FILTERS_SSE
    struct V
    {
        __m128d b0, b1, b2, a1, a2;
    };
    std::array<V, Cascade::maxSections> k {};
    std::array<__m128d, Cascade::maxSections> s1 {}, s2 {};
#else
    std::array<Coeffs, Cascade::maxSections> kc {};
    std::array<double, Cascade::maxSections> s1l {}, s1r {}, s2l {}, s2r {};
#endif
    int num = 0;
};

/** D-049: a Linkwitz-Riley split for two channels side by side, bit-exact with one LinkwitzRiley
    per channel. */
class StereoLinkwitzRiley
{
public:
    void setup (int order, double fs, double f) noexcept
    {
        LinkwitzRiley design;
        design.setup (order, fs, f);
        lp.setSections (design.lowCascade());
        hp.setSections (design.highCascade());
        apCount = design.numAllpassSections();
        for (int i = 0; i < apCount; ++i)
            apSections[(size_t) i] = design.allpassSections()[i];
        hpSign = design.highSign();
    }

    void reset() noexcept
    {
        lp.reset();
        hp.reset();
    }

    void makeAllpass (StereoCascade& ap) const noexcept { ap.setSections (apSections.data(), apCount); }

#if MM_FILTERS_SSE
    inline void process (__m128d x, __m128d& lo, __m128d& hi) noexcept
    {
        lo = lp.process (x);
        hi = _mm_mul_pd (hp.process (x), _mm_set1_pd (hpSign));
    }
#endif

    inline void process (double xl, double xr, double& loL, double& loR, double& hiL, double& hiR) noexcept
    {
        loL = xl, loR = xr;
        lp.process (loL, loR);
        hiL = xl, hiR = xr;
        hp.process (hiL, hiR);
        hiL *= hpSign;
        hiR *= hpSign;
    }

private:
    StereoCascade lp, hp;
    std::array<Coeffs, Cascade::maxSections> apSections {};
    int apCount = 0;
    double hpSign = 1.0;
};

/** Single-pole smoother of a gain or level with separate attack and release times. */
class Envelope
{
public:
    void setup (double fs, double attackMs, double releaseMs) noexcept
    {
        att = coeff (fs, attackMs);
        rel = coeff (fs, releaseMs);
    }

    inline double process (double x) noexcept
    {
        const double c = x > state ? att : rel;
        state = x + c * (state - x);
        return state;
    }

    void reset (double v = 0.0) noexcept { state = v; }
    double value() const noexcept { return state; }

    static double coeff (double fs, double ms) noexcept
    {
        return ms <= 0.0 ? 0.0 : std::exp (-1.0 / (0.001 * ms * fs));
    }

private:
    double att = 0.0, rel = 0.0, state = 0.0;
};

/** Fixed-capacity multichannel delay line (latency compensation). Allocates only in prepare. */
class DelayLine
{
public:
    void prepare (int channels, int maxDelay)
    {
        capacity = std::max (1, maxDelay + 1);
        data.assign ((size_t) channels, std::vector<float> ((size_t) capacity, 0.0f));
        pos = 0;
    }

    void setDelay (int samples) noexcept { delay = std::min (std::max (0, samples), capacity - 1); }
    int getDelay() const noexcept { return delay; }

    void reset() noexcept
    {
        for (auto& c : data)
            std::fill (c.begin(), c.end(), 0.0f);
        pos = 0;
    }

    /** Delays numSamples of each channel in place. */
    void process (float* const* channels, int numChannels, int numSamples) noexcept
    {
        if (delay == 0)
            return;

        int p = pos;
        const int nc = std::min (numChannels, (int) data.size());
        for (int i = 0; i < numSamples; ++i)
        {
            int r = p - delay;
            if (r < 0)
                r += capacity;
            for (int ch = 0; ch < nc; ++ch)
            {
                auto& line = data[(size_t) ch];
                line[(size_t) p] = channels[ch][i];
                channels[ch][i] = line[(size_t) r];
            }
            if (++p == capacity)
                p = 0;
        }
        pos = p;
    }

private:
    std::vector<std::vector<float>> data;
    int capacity = 1, delay = 0, pos = 0;
};

inline double dbToGain (double db) noexcept { return std::pow (10.0, db / 20.0); }
inline double gainToDb (double g) noexcept { return 20.0 * std::log10 (std::max (g, 1.0e-12)); }
} // namespace mm::dsp
