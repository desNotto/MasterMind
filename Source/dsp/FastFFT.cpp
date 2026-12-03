#include "dsp/FastFFT.h"

#include <cmath>

#if defined(_M_X64) || defined(__SSE2__)
    #include <emmintrin.h>
    #define MM_FFT_SSE 1
#else
    #define MM_FFT_SSE 0
#endif

namespace mm::dsp
{
namespace
{
std::vector<int> bitReversal (int size)
{
    std::vector<int> rev ((size_t) size, 0);
    int bits = 0;
    while ((1 << bits) < size)
        ++bits;
    for (int i = 0; i < size; ++i)
    {
        int r = 0;
        for (int b = 0; b < bits; ++b)
            r |= ((i >> b) & 1) << (bits - 1 - b);
        rev[(size_t) i] = r;
    }
    return rev;
}
} // namespace

FastFFT::FastFFT (int order)
{
    n = 1 << order;
    half = n / 2;
    revN = bitReversal (n);
    revHalf = bitReversal (std::max (1, half));
    constexpr double pi = 3.14159265358979323846;
    twRe.assign ((size_t) std::max (1, n), 0.0f);
    twIm.assign ((size_t) std::max (1, n), 0.0f);
    for (int h = 1; h < n; h *= 2)
        for (int j = 0; j < h; ++j)
        {
            twRe[(size_t) (h - 1 + j)] = (float) std::cos (pi * j / h);
            twIm[(size_t) (h - 1 + j)] = (float) -std::sin (pi * j / h);
        }
    rtRe.assign ((size_t) half + 1, 0.0f);
    rtIm.assign ((size_t) half + 1, 0.0f);
    for (int k = 0; k <= half; ++k)
    {
        rtRe[(size_t) k] = (float) std::cos (2.0 * pi * k / n);
        rtIm[(size_t) k] = (float) -std::sin (2.0 * pi * k / n);
    }
    sre.assign ((size_t) n + 4, 0.0f);
    sim.assign ((size_t) n + 4, 0.0f);
}

void FastFFT::core (float* re, float* im, int size, bool inverse) const noexcept
{
    if (size < 2)
        return;
    // stage 1: butterflies of neighbours, twiddle 1
    for (int i = 0; i < size; i += 2)
    {
        const float ar = re[i], ai = im[i], br = re[i + 1], bi = im[i + 1];
        re[i] = ar + br;
        im[i] = ai + bi;
        re[i + 1] = ar - br;
        im[i + 1] = ai - bi;
    }
    if (size < 4)
        return;
    // stage 2: twiddles 1 and -i (forward) or +i (inverse)
    for (int i = 0; i < size; i += 4)
    {
        {
            const float ar = re[i], ai = im[i], br = re[i + 2], bi = im[i + 2];
            re[i] = ar + br;
            im[i] = ai + bi;
            re[i + 2] = ar - br;
            im[i + 2] = ai - bi;
        }
        {
            const float ar = re[i + 1], ai = im[i + 1], br = re[i + 3], bi = im[i + 3];
            const float tr = inverse ? -bi : bi, ti = inverse ? br : -br;
            re[i + 1] = ar + tr;
            im[i + 1] = ai + ti;
            re[i + 3] = ar - tr;
            im[i + 3] = ai - ti;
        }
    }
    // stages 3 and up: four butterflies at a time
    for (int h = 4; h < size; h *= 2)
    {
        const float* wr = twRe.data() + (h - 1);
        const float* wi = twIm.data() + (h - 1);
        for (int g = 0; g < size; g += 2 * h)
        {
            float* ar = re + g;
            float* ai = im + g;
            float* br = re + g + h;
            float* bi = im + g + h;
#if MM_FFT_SSE
            for (int j = 0; j < h; j += 4)
            {
                const __m128 vwr = _mm_loadu_ps (wr + j);
                const __m128 vwi = _mm_loadu_ps (wi + j);
                const __m128 vbr = _mm_loadu_ps (br + j);
                const __m128 vbi = _mm_loadu_ps (bi + j);
                __m128 tr, ti;
                if (inverse)
                {
                    tr = _mm_add_ps (_mm_mul_ps (vbr, vwr), _mm_mul_ps (vbi, vwi));
                    ti = _mm_sub_ps (_mm_mul_ps (vbi, vwr), _mm_mul_ps (vbr, vwi));
                }
                else
                {
                    tr = _mm_sub_ps (_mm_mul_ps (vbr, vwr), _mm_mul_ps (vbi, vwi));
                    ti = _mm_add_ps (_mm_mul_ps (vbr, vwi), _mm_mul_ps (vbi, vwr));
                }
                const __m128 var = _mm_loadu_ps (ar + j);
                const __m128 vai = _mm_loadu_ps (ai + j);
                _mm_storeu_ps (ar + j, _mm_add_ps (var, tr));
                _mm_storeu_ps (ai + j, _mm_add_ps (vai, ti));
                _mm_storeu_ps (br + j, _mm_sub_ps (var, tr));
                _mm_storeu_ps (bi + j, _mm_sub_ps (vai, ti));
            }
#else
            for (int j = 0; j < h; ++j)
            {
                const float tr = inverse ? br[j] * wr[j] + bi[j] * wi[j] : br[j] * wr[j] - bi[j] * wi[j];
                const float ti = inverse ? bi[j] * wr[j] - br[j] * wi[j] : br[j] * wi[j] + bi[j] * wr[j];
                const float xr = ar[j], xi = ai[j];
                ar[j] = xr + tr;
                ai[j] = xi + ti;
                br[j] = xr - tr;
                bi[j] = xi - ti;
            }
#endif
        }
    }
}

void FastFFT::perform (const std::complex<float>* in, std::complex<float>* out, bool inverse) const noexcept
{
    float* re = sre.data();
    float* im = sim.data();
    for (int i = 0; i < n; ++i)
    {
        const int r = revN[(size_t) i];
        re[r] = in[i].real();
        im[r] = in[i].imag();
    }
    core (re, im, n, inverse);
    const float s = inverse ? 1.0f / (float) n : 1.0f;
    for (int i = 0; i < n; ++i)
        out[i] = { re[i] * s, im[i] * s };
}

void FastFFT::forwardRealSplit (const float* x, float* re, float* im) const noexcept
{
    float* zr = sre.data();
    float* zi = sim.data();
    const int m = half;
    for (int i = 0; i < m; ++i)
    {
        const int r = revHalf[(size_t) i];
        zr[r] = x[2 * i];
        zi[r] = x[2 * i + 1];
    }
    core (zr, zi, m, false);
    // X[k] = Fe + W^k Fo with Fe = (Z[k] + conj Z[m-k]) / 2, Fo = (Z[k] - conj Z[m-k]) / 2i
    const float r0 = zr[0], i0 = zi[0];
    for (int k = 1; k < m; ++k)
    {
        const float ar = zr[k], ai = zi[k], br = zr[m - k], bi = -zi[m - k];
        const float fer = 0.5f * (ar + br), fei = 0.5f * (ai + bi);
        const float forr = 0.5f * (ai - bi), foi = -0.5f * (ar - br);
        const float wr = rtRe[(size_t) k], wi = rtIm[(size_t) k];
        re[k] = fer + (forr * wr - foi * wi);
        im[k] = fei + (forr * wi + foi * wr);
    }
    re[0] = r0 + i0;
    im[0] = 0.0f;
    re[m] = r0 - i0;
    im[m] = 0.0f;
}

void FastFFT::inverseRealSplit (const float* re, const float* im, float* x) const noexcept
{
    float* zr = sre.data();
    float* zi = sim.data();
    const int m = half;
    for (int k = 0; k < m; ++k)
    {
        const float xr = re[k], xi = k == 0 ? 0.0f : im[k];
        const float yr = re[m - k], yi = k == 0 ? 0.0f : -im[m - k]; // conj X[m-k]
        const float fer = 0.5f * (xr + yr), fei = 0.5f * (xi + yi);
        const float dr = 0.5f * (xr - yr), di = 0.5f * (xi - yi);
        const float wr = rtRe[(size_t) k], wi = rtIm[(size_t) k];
        const float forr = dr * wr + di * wi, foi = di * wr - dr * wi; // d * conj W^k
        const int r = revHalf[(size_t) k];
        zr[r] = fer - foi;
        zi[r] = fei + forr;
    }
    core (zr, zi, m, true);
    const float s = 1.0f / (float) m;
    for (int i = 0; i < m; ++i)
    {
        x[2 * i] = zr[i] * s;
        x[2 * i + 1] = zi[i] * s;
    }
}

void FastFFT::forwardReal (float* d) const noexcept
{
    float* zr = sre.data();
    float* zi = sim.data();
    const int m = half;
    for (int i = 0; i < m; ++i)
    {
        const int r = revHalf[(size_t) i];
        zr[r] = d[2 * i];
        zi[r] = d[2 * i + 1];
    }
    core (zr, zi, m, false);
    const float r0 = zr[0], i0 = zi[0];
    for (int k = 1; k < m; ++k)
    {
        const float ar = zr[k], ai = zi[k], br = zr[m - k], bi = -zi[m - k];
        const float fer = 0.5f * (ar + br), fei = 0.5f * (ai + bi);
        const float forr = 0.5f * (ai - bi), foi = -0.5f * (ar - br);
        const float wr = rtRe[(size_t) k], wi = rtIm[(size_t) k];
        d[2 * k] = fer + (forr * wr - foi * wi);
        d[2 * k + 1] = fei + (forr * wi + foi * wr);
    }
    d[0] = r0 + i0;
    d[1] = 0.0f;
    d[2 * m] = r0 - i0;
    d[2 * m + 1] = 0.0f;
}

void FastFFT::inverseReal (float* d) const noexcept
{
    float* zr = sre.data();
    float* zi = sim.data();
    const int m = half;
    for (int k = 0; k < m; ++k)
    {
        const float xr = d[2 * k], xi = k == 0 ? 0.0f : d[2 * k + 1];
        const float yr = d[2 * (m - k)], yi = k == 0 ? 0.0f : -d[2 * (m - k) + 1];
        const float fer = 0.5f * (xr + yr), fei = 0.5f * (xi + yi);
        const float dr = 0.5f * (xr - yr), di = 0.5f * (xi - yi);
        const float wr = rtRe[(size_t) k], wi = rtIm[(size_t) k];
        const float forr = dr * wr + di * wi, foi = di * wr - dr * wi;
        const int r = revHalf[(size_t) k];
        zr[r] = fer - foi;
        zi[r] = fei + forr;
    }
    core (zr, zi, m, true);
    const float s = 1.0f / (float) m;
    for (int i = 0; i < m; ++i)
    {
        d[2 * i] = zr[i] * s;
        d[2 * i + 1] = zi[i] * s;
    }
}

void complexMultiplyAdd (const float* xr, const float* xi, const float* hr, const float* hi, float* yr, float* yi, int n) noexcept
{
    int k = 0;
#if MM_FFT_SSE
    for (; k + 4 <= n; k += 4)
    {
        const __m128 a = _mm_loadu_ps (xr + k), b = _mm_loadu_ps (xi + k), c = _mm_loadu_ps (hr + k), d = _mm_loadu_ps (hi + k);
        _mm_storeu_ps (yr + k, _mm_add_ps (_mm_loadu_ps (yr + k), _mm_sub_ps (_mm_mul_ps (a, c), _mm_mul_ps (b, d))));
        _mm_storeu_ps (yi + k, _mm_add_ps (_mm_loadu_ps (yi + k), _mm_add_ps (_mm_mul_ps (a, d), _mm_mul_ps (b, c))));
    }
#endif
    for (; k < n; ++k)
    {
        yr[k] += xr[k] * hr[k] - xi[k] * hi[k];
        yi[k] += xr[k] * hi[k] + xi[k] * hr[k];
    }
}
} // namespace mm::dsp
