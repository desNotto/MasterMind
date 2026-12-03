#include "dsp/TruePeak.h"

#if defined(_M_X64) || defined(__x86_64__)
    #include <immintrin.h>
    #if defined(_MSC_VER)
        #include <intrin.h>
    #else
        #include <cpuid.h>
    #endif
    #define MM_TRUEPEAK_AVX 1
#else
    #define MM_TRUEPEAK_AVX 0
#endif

namespace mm::dsp
{
namespace
{
bool detectAvx() noexcept
{
#if MM_TRUEPEAK_AVX
    #if defined(_MSC_VER)
    int r[4] {};
    __cpuid (r, 1);
    const unsigned ecx = (unsigned) r[2];
    #else
    unsigned eax = 0, ebx = 0, ecx = 0, edx = 0;
    if (! __get_cpuid (1, &eax, &ebx, &ecx, &edx))
        return false;
    #endif
    const bool osxsave = (ecx & (1u << 27)) != 0, avx = (ecx & (1u << 28)) != 0;
    if (! (osxsave && avx))
        return false;
    // the OS saves the YMM registers
    return (_xgetbv (0) & 6u) == 6u;
#else
    return false;
#endif
}
} // namespace

bool cpuHasAvx() noexcept
{
    static const bool has = detectAvx();
    return has;
}

#if MM_TRUEPEAK_AVX && defined(__GNUC__)
__attribute__ ((target ("avx")))
#endif
float truePeakPhasesAvx8 (const float* h, const float* c, int taps) noexcept
{
#if MM_TRUEPEAK_AVX
    // four partial sums break the dependency chain of the additions (taps is a multiple of 4)
    __m256 a0 = _mm256_setzero_ps(), a1 = a0, a2 = a0, a3 = a0;
    int k = 0;
    for (; k + 4 <= taps; k += 4, c += 32)
    {
        a0 = _mm256_add_ps (a0, _mm256_mul_ps (_mm256_loadu_ps (c), _mm256_set1_ps (h[k])));
        a1 = _mm256_add_ps (a1, _mm256_mul_ps (_mm256_loadu_ps (c + 8), _mm256_set1_ps (h[k + 1])));
        a2 = _mm256_add_ps (a2, _mm256_mul_ps (_mm256_loadu_ps (c + 16), _mm256_set1_ps (h[k + 2])));
        a3 = _mm256_add_ps (a3, _mm256_mul_ps (_mm256_loadu_ps (c + 24), _mm256_set1_ps (h[k + 3])));
    }
    for (; k < taps; ++k, c += 8)
        a0 = _mm256_add_ps (a0, _mm256_mul_ps (_mm256_loadu_ps (c), _mm256_set1_ps (h[k])));
    const __m256 acc = _mm256_add_ps (_mm256_add_ps (a0, a1), _mm256_add_ps (a2, a3));
    alignas (32) float lanes[8];
    _mm256_store_ps (lanes, acc);
    float peak = 0.0f;
    for (int p = 1; p < 8; ++p)
        peak = std::max (peak, std::abs (lanes[p]));
    return peak;
#else
    (void) h;
    (void) c;
    (void) taps;
    return 0.0f;
#endif
}
} // namespace mm::dsp
