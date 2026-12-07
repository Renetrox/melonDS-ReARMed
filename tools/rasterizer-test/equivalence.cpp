#include <algorithm>
#include <cassert>
#include <cstring>
#include <memory>
#include <random>

#include "GPU3D_Soft.h"
#include "GPU3D_RasterSIMD.h"

namespace GPU3D
{
struct RasterizerEquivalenceTest
{
    static void Compare(const SoftRenderer& scalar, const SoftRenderer& simd)
    {
        assert(std::memcmp(scalar.ColorBuffer, simd.ColorBuffer, sizeof(scalar.ColorBuffer)) == 0);
        assert(std::memcmp(scalar.DepthBuffer, simd.DepthBuffer, sizeof(scalar.DepthBuffer)) == 0);
        assert(std::memcmp(scalar.AttrBuffer, simd.AttrBuffer, sizeof(scalar.AttrBuffer)) == 0);
    }

    static void Run()
    {
        auto scalar = std::make_unique<SoftRenderer>();
        auto simd = std::make_unique<SoftRenderer>();
        std::mt19937 random(0x52415354);

        for (std::size_t i = 0; i < sizeof(scalar->ColorBuffer) / sizeof(u32); ++i)
        {
            scalar->ColorBuffer[i] = simd->ColorBuffer[i] = random();
            scalar->DepthBuffer[i] = simd->DepthBuffer[i] = random();
            scalar->AttrBuffer[i] = simd->AttrBuffer[i] = random();
        }

        // Check borders and the untouched lower plane as well as the visible clear.
        RenderDispCnt = 0;
        for (u32 clear : {0u, 0x3F1FFFFFu, 0x130082A5u})
        {
            RenderClearAttr1 = clear;
            RenderClearAttr2 = random();
            RasterSIMD::Enabled = false;
            scalar->ClearBuffers();
            RasterSIMD::Enabled = true;
            simd->ClearBuffers();
            assert(simd->UseRasterSIMD);
            Compare(*scalar, *simd);
        }

        for (u16& edge : RenderEdgeTable) edge = random() & 0x7FFF;
        for (u8& density : RenderFogDensityTable) density = random() & 127;
        RenderFogColor = 0x001555A7;
        RenderFogOffset = 0x010000;
        RenderFogShift = 4;

        // Exercise all coverages and lower alphas, both fog modes, and
        // edge marking before blending. Include aligned and unaligned rows.
        for (int mode = 0; mode < 8; ++mode)
        {
            RenderDispCnt = (1 << 4) | ((mode & 1) ? 1 << 5 : 0) |
                            ((mode & 2) ? 1 << 7 : 0) | ((mode & 4) ? 1 << 6 : 0);
            for (int i = 0; i < 2 * SoftRenderer::BufferSize; ++i)
            {
                const u32 color = random() & 0x1F3F3F3F;
                const u32 depth = random() & 0x00FFFFFF;
                const u32 attr = random() & 0x3F7F9FFF;
                scalar->ColorBuffer[i] = simd->ColorBuffer[i] = color;
                scalar->DepthBuffer[i] = simd->DepthBuffer[i] = depth;
                scalar->AttrBuffer[i] = simd->AttrBuffer[i] = attr;
            }
            for (int y = 0; y < 192; ++y)
            {
                const int row = SoftRenderer::FirstPixelOffset + y * SoftRenderer::ScanlineWidth;
                for (int x = 0; x < 256; ++x)
                {
                    const int lower = row + x + SoftRenderer::BufferSize;
                    const u32 alpha = (y + x/32) & 31;
                    scalar->ColorBuffer[lower] = simd->ColorBuffer[lower] =
                        (scalar->ColorBuffer[lower] & 0x00FFFFFF) | (alpha << 24);
                    scalar->AttrBuffer[row+x] = simd->AttrBuffer[row+x] =
                        (scalar->AttrBuffer[row+x] & ~0x1F00u) | ((x & 31) << 8);
                }
                scalar->ScanlineFinalPass(y);
                simd->ScanlineFinalPass(y);
            }
            Compare(*scalar, *simd);
        }
    }
};
}

int main()
{
#ifndef MELONDS_RASTER_SIMD
#error This test requires AArch64 NEON or x86-64 SSE2
#endif
    GPU3D::RasterizerEquivalenceTest::Run();
}
