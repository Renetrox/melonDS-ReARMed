#ifndef MELONDS_GPU3D_RASTERSIMD_H
#define MELONDS_GPU3D_RASTERSIMD_H

#include <atomic>
#include "types.h"

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#define MELONDS_RASTER_NEON
#elif (defined(__x86_64__) && defined(__SSE2__)) || defined(_M_X64)
#include <emmintrin.h>
#define MELONDS_RASTER_SSE2
#endif

#if defined(MELONDS_RASTER_NEON) || defined(MELONDS_RASTER_SSE2)
#define MELONDS_RASTER_SIMD
#endif

namespace GPU3D::RasterSIMD
{
inline std::atomic<bool> Enabled{false};

#ifdef MELONDS_RASTER_SIMD
inline void FillRow(u32* colors, u32* depths, u32* attrs, u32 color, u32 depth, u32 attr)
{
#ifdef MELONDS_RASTER_NEON
    const auto c = vdupq_n_u32(color);
    const auto z = vdupq_n_u32(depth);
    const auto a = vdupq_n_u32(attr);
#else
    const auto c = _mm_set1_epi32(color);
    const auto z = _mm_set1_epi32(depth);
    const auto a = _mm_set1_epi32(attr);
#endif
    for (int x = 0; x < 256; x += 4)
    {
#ifdef MELONDS_RASTER_NEON
        vst1q_u32(colors + x, c);
        vst1q_u32(depths + x, z);
        vst1q_u32(attrs + x, a);
#else
        _mm_storeu_si128(reinterpret_cast<__m128i*>(colors + x), c);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(depths + x), z);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(attrs + x), a);
#endif
    }
}
#endif
}
#endif
