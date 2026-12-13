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

inline u32 BlendEdgeScalar(u32 top, u32 bottom, u32 attr)
{
    const u32 coverage = (attr >> 8) & 31;
    if (!(attr & 3) || coverage == 31) return top;
    if (coverage == 0) return bottom;

    const u32 topWeight = coverage + 1;
    const u32 bottomWeight = 32 - topWeight;
    const u32 bottomAlpha = (bottom >> 24) & 31;
    const u32 alpha = ((((top >> 24) & 31) * topWeight) + bottomAlpha * bottomWeight) >> 5;
    u32 rgb = top & 0x003F3F3F;
    if (bottomAlpha)
    {
        rgb = 0;
        for (int shift = 0; shift < 24; shift += 8)
        {
            const u32 a = (top >> shift) & 63;
            const u32 b = (bottom >> shift) & 63;
            rgb |= ((a * topWeight + b * bottomWeight) >> 5) << shift;
        }
    }
    return rgb | (alpha << 24);
}

#ifdef MELONDS_RASTER_SIMD
inline void FillRow(u32* colors, u32* depths, u32* attrs, u32 color, u32 depth, u32 attr)
{
#ifdef MELONDS_RASTER_NEON
    const auto c = vdupq_n_u32(color);
    const auto z = vdupq_n_u32(depth);
    const auto a = vdupq_n_u32(attr);
    // As in DeSmuME's SSE2 clear, broadcast once and fill 16 pixels
    // in each plane per iteration. The renderer's padded rows are unaligned.
    const uint32x4x4_t colors16 = {{c, c, c, c}};
    const uint32x4x4_t depths16 = {{z, z, z, z}};
    const uint32x4x4_t attrs16 = {{a, a, a, a}};
    for (int x = 0; x < 256; x += 16)
    {
        vst1q_u32_x4(colors + x, colors16);
        vst1q_u32_x4(depths + x, depths16);
        vst1q_u32_x4(attrs + x, attrs16);
    }
#else
    const auto c = _mm_set1_epi32(color);
    const auto z = _mm_set1_epi32(depth);
    const auto a = _mm_set1_epi32(attr);
    for (int x = 0; x < 256; x += 4)
    {
        _mm_storeu_si128(reinterpret_cast<__m128i*>(colors + x), c);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(depths + x), z);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(attrs + x), a);
    }
#endif
}

// Each 32-bit lane is a pixel. Split even and odd channels into 16-bit
// lanes so each product and sum fits (maximum 63 * 32).
#ifdef MELONDS_RASTER_NEON
inline uint32x4_t BlendChannelPairs(uint32x4_t top, uint32x4_t bottom,
                                   uint16x8_t weight, uint16x8_t inverse)
{
    auto sum = vmulq_u16(vreinterpretq_u16_u32(top), weight);
    sum = vmlaq_u16(sum, vreinterpretq_u16_u32(bottom), inverse);
    return vreinterpretq_u32_u16(vshrq_n_u16(sum, 5));
}

inline void BlendEdgeRow(u32* top, const u32* bottom, const u32* attrs)
{
    const auto zero = vdupq_n_u32(0);
    const auto maxCoverage = vdupq_n_u32(31);
    const auto rgb = vdupq_n_u32(0x003F3F3F);
    const auto rb = vdupq_n_u32(0x003F003F);
    const auto ga = vdupq_n_u32(0x001F003F);
    for (int x = 0; x < 256; x += 4)
    {
        const auto attr = vld1q_u32(attrs + x);
        const auto coverage = vandq_u32(vshrq_n_u32(attr, 8), maxCoverage);
        const auto active = vmvnq_u32(vorrq_u32(vceqq_u32(vandq_u32(attr, vdupq_n_u32(3)), zero),
                                               vceqq_u32(coverage, maxCoverage)));
        if (!vmaxvq_u32(active)) continue;

        const auto t = vld1q_u32(top + x);
        const auto b = vld1q_u32(bottom + x);
        const auto transparent = vceqq_u32(vandq_u32(vshrq_n_u32(b, 24), maxCoverage), zero);
        const auto source = vbslq_u32(vandq_u32(transparent, rgb), t, b);
        const auto weight = vaddq_u32(coverage, vdupq_n_u32(1));
        const auto packed = vreinterpretq_u16_u32(vorrq_u32(weight, vshlq_n_u32(weight, 16)));
        const auto inverse = vsubq_u16(vdupq_n_u16(32), packed);
        const auto even = BlendChannelPairs(vandq_u32(t, rb), vandq_u32(source, rb), packed, inverse);
        const auto odd = BlendChannelPairs(vandq_u32(vshrq_n_u32(t, 8), ga),
                                           vandq_u32(vshrq_n_u32(source, 8), ga), packed, inverse);
        const auto blended = vorrq_u32(even, vshlq_n_u32(odd, 8));
        const auto result = vbslq_u32(vceqq_u32(coverage, zero), b, blended);
        vst1q_u32(top + x, vbslq_u32(active, result, t));
    }
}
#else
inline __m128i Select(__m128i mask, __m128i yes, __m128i no)
{
    return _mm_or_si128(_mm_and_si128(mask, yes), _mm_andnot_si128(mask, no));
}

inline __m128i BlendChannelPairs(__m128i top, __m128i bottom, __m128i weight, __m128i inverse)
{
    return _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(top, weight),
                                      _mm_mullo_epi16(bottom, inverse)), 5);
}

inline void BlendEdgeRow(u32* top, const u32* bottom, const u32* attrs)
{
    const auto zero = _mm_setzero_si128();
    const auto maxCoverage = _mm_set1_epi32(31);
    const auto rgb = _mm_set1_epi32(0x003F3F3F);
    const auto rb = _mm_set1_epi32(0x003F003F);
    const auto ga = _mm_set1_epi32(0x001F003F);
    for (int x = 0; x < 256; x += 4)
    {
        const auto attr = _mm_loadu_si128(reinterpret_cast<const __m128i*>(attrs + x));
        const auto coverage = _mm_and_si128(_mm_srli_epi32(attr, 8), maxCoverage);
        const auto inactive = _mm_or_si128(_mm_cmpeq_epi32(_mm_and_si128(attr, _mm_set1_epi32(3)), zero),
                                           _mm_cmpeq_epi32(coverage, maxCoverage));
        if (_mm_movemask_epi8(inactive) == 0xFFFF) continue;

        const auto t = _mm_loadu_si128(reinterpret_cast<const __m128i*>(top + x));
        const auto b = _mm_loadu_si128(reinterpret_cast<const __m128i*>(bottom + x));
        const auto transparent = _mm_cmpeq_epi32(_mm_and_si128(_mm_srli_epi32(b, 24), maxCoverage), zero);
        const auto source = Select(_mm_and_si128(transparent, rgb), t, b);
        const auto weight = _mm_add_epi32(coverage, _mm_set1_epi32(1));
        const auto packed = _mm_or_si128(weight, _mm_slli_epi32(weight, 16));
        const auto inverse = _mm_sub_epi16(_mm_set1_epi16(32), packed);
        const auto even = BlendChannelPairs(_mm_and_si128(t, rb), _mm_and_si128(source, rb), packed, inverse);
        const auto odd = BlendChannelPairs(_mm_and_si128(_mm_srli_epi32(t, 8), ga),
                                           _mm_and_si128(_mm_srli_epi32(source, 8), ga), packed, inverse);
        const auto blended = _mm_or_si128(even, _mm_slli_epi32(odd, 8));
        const auto result = Select(_mm_cmpeq_epi32(coverage, zero), b, blended);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(top + x), Select(inactive, t, result));
    }
}
#endif
#endif
}
#endif
