#include <algorithm>
#include <cassert>
#include <cstring>
#include <memory>
#include <random>
#include <thread>

#include "GPU.h"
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

    static void CheckPolygonBands(SoftRenderer& renderer)
    {
        Vertex vertices[2] {};
        vertices[1].FinalPosition[0] = 12;
        Polygon polygons[70] {};
        Polygon* submitted[70];
        for (int i = 0; i < 70; ++i)
        {
            auto& polygon = polygons[i];
            submitted[i] = &polygon;
            polygon.NumVertices = 2;
            polygon.Vertices[0] = &vertices[0];
            polygon.Vertices[1] = &vertices[1];
            polygon.YTop = i < 64 ? 7 : 8;
            polygon.YBottom = polygon.YTop;
        }
        polygons[68].Degenerate = true;
        polygons[69].YTop = polygons[69].YBottom = 192;
        assert(renderer.PreparePolygons(submitted, 70) == 2);
        assert(renderer.PolygonBands[0][0] == ~u64{0});
        assert(renderer.PolygonBands[0][1] == 0);
        assert(renderer.PolygonBands[1][0] == 0);
        assert(renderer.PolygonBands[1][1] == 15);
        assert(renderer.PolygonList[64].PolyData == submitted[64]);
        assert(renderer.PreparePolygons(submitted, 0) == 0);
        assert(renderer.PolygonBands[1][1] == 0);
    }

    static void CheckCompressedPalettes(SoftRenderer& renderer)
    {
        // One byte with a different selector for each column.
        GPU::VRAMFlat_Texture[0] = 0xE4;
        const u16 palette[] = {0x001F, 0x7C00, 0x03E0, 0x7FFF};
        std::memcpy(GPU::VRAMFlat_TexPal, palette, sizeof(palette));
        const u16 expected[4][4] = {
            {0x001F, 0x7C00, 0x03E0, 0},
            {0x001F, 0x7C00, 0x3C0F, 0},
            {0x001F, 0x7C00, 0x03E0, 0x7FFF},
            {0x001F, 0x7C00, 0x2C13, 0x4C0B},
        };
        for (unsigned mode = 0; mode < 4; ++mode)
        {
            GPU::VRAMFlat_Texture[0x20001] = mode << 6;
            for (unsigned column = 0; column < 4; ++column)
            {
                u16 color;
                u8 alpha;
                renderer.LookupCompressedTexel(0, 0, column, &color, &alpha);
                assert(color == expected[mode][column]);
                assert(alpha == ((column == 3 && mode < 2) ? 0 : 31));
            }
        }

        GPU::VRAMFlat_TexPal[0] = 0;
        renderer.InvalidateCompressedPalettes();
        u16 color;
        u8 alpha;
        renderer.LookupCompressedTexel(0, 0, 0, &color, &alpha);
        assert(color == 0 && alpha == 31);
    }

    static void CheckDecodedTextures(SoftRenderer& renderer)
    {
        std::mt19937 random(0x54455843);
        for (auto& byte : GPU::VRAMFlat_Texture) byte = random();
        for (auto& byte : GPU::VRAMFlat_TexPal) byte = random();
        renderer.InvalidateCompressedPalettes();
        renderer.TextureCache.Clear();
        for (u32 format = 1; format <= 7; ++format)
        for (u32 transparent = 0; transparent <= 1; ++transparent)
        {
            const u32 param = (format << 26) | (transparent << 29) | (1u << 20) | 0xFFF0u;
            const u32 palette = 0x1FFEu;
            const u32* cached = renderer.AcquireDecodedTexture(param, palette);
            assert(cached);
            for (u32 wrap = 0; wrap < 16; ++wrap)
            {
                const u32 sampling = param | (wrap << 16);
                assert(renderer.AcquireDecodedTexture(sampling, palette) == cached);
                for (int y = -12; y < 24; ++y)
                for (int x = -20; x < 36; ++x)
                {
                    u16 c0, c1;
                    u8 a0, a1;
                    renderer.TextureLookup(sampling, palette, x * 16 + 3, y * 16 + 9, &c0, &a0);
                    renderer.TextureLookup(sampling, palette, x * 16 + 3, y * 16 + 9, &c1, &a1, cached);
                    assert(c0 == c1 && a0 == a1);
                }
            }
        }
        renderer.TextureCache.Clear();
        renderer.InvalidateCompressedPalettes();
        const u32 direct = 7u << 26;
        GPU::VRAMFlat_Texture[0] = 0x12;
        GPU::VRAMFlat_Texture[1] = 0x80;
        auto cached = renderer.AcquireDecodedTexture(direct, 0);
        assert(cached && cached[0] == (0x8012u | (31u << 16)));
        renderer.TextureCache.Clear();
        GPU::VRAMFlat_Texture[0] = 0x34;
        cached = renderer.AcquireDecodedTexture(direct, 0);
        assert(cached && cached[0] == (0x8034u | (31u << 16)));
        assert(!renderer.AcquireDecodedTexture(direct | (7u << 20) | (7u << 23), 0));
        renderer.TextureCache.Clear();
    }

    static void CheckPublication(SoftRenderer& renderer)
    {
        renderer.Init();
        renderer.RenderPending = true;
        // A capture after discarded lines must wake only at its requested prefix.
        std::thread producer([&] {
            while (renderer.PublishedLines.load() < SoftRenderer::RequestUnit)
                std::this_thread::yield();
            for (int count = 1; count < 144; ++count)
            {
                renderer.PublishScanlines(count);
                assert(renderer.PublishedLines.load() == 144 * SoftRenderer::RequestUnit);
            }
            renderer.PublishScanlines(144);
        });
        renderer.GetLine(143);
        producer.join();
        assert(renderer.PublishedLines.load() == 144);
        renderer.GetLine(0);
        renderer.RenderPending = false;
        renderer.DeInit();
    }

    static void CheckWorkers(SoftRenderer& reference, SoftRenderer& parallel)
    {
        Vertex vertices[4] {};
        Polygon p {};
        p.NumVertices = 4;
        p.FacingView = true;
        p.VBottom = 2;
        p.YTop = 2;
        p.YBottom = 192;
        p.Attr = 0x031F8000;
        const int xy[][2] = {{94,2}, {5,96}, {120,192}, {250,48}};
        for (int i = 0; i < 4; ++i)
        {
            p.Vertices[i] = &vertices[i];
            vertices[i].FinalPosition[0] = xy[i][0];
            vertices[i].FinalPosition[1] = xy[i][1];
            vertices[i].FinalColor[i%3] = 500;
            p.FinalW[i] = 128 + i * 33;
            p.FinalZ[i] = 0x500000 + i * 1234;
        }
        Polygon overlay = p;
        overlay.Attr = 0x040F8000;
        for (auto& z : overlay.FinalZ) z /= 2;
        Polygon* scene[] = {&p, &overlay};
        RenderClearAttr1 = 0;
        RenderClearAttr2 = 0x7FFF;
        for (int workers : {2, 4, 2, 4})
        {
            RenderDispCnt = 0xB8;
            p.WBuffer = workers == 4;
            reference.ClearBuffers();
            parallel.ClearBuffers();
            RasterWorkers = 1;
            reference.RenderPolygons(false, scene, 2);
            RasterWorkers = workers;
            parallel.PublishedLines = 0;
            parallel.RenderPolygons(true, scene, 2);
            assert(parallel.BandWorkers == workers);
            assert(parallel.PublishedLines == 192);
            Compare(reference, parallel);
        }
        RasterWorkers = 1;
        parallel.StopBands();
    }

    static void Run()
    {
        // Compare deferred perspective setup with the original eager path.
        for (int width : {0, 1, 7, 256})
        for (int w : {127, 128, 8191})
        for (bool useW : {false, true})
        {
            SoftRenderer::Interpolator<0> eager(-3, width-3, 128, w);
            SoftRenderer::Interpolator<0> delayed(-3, width-3, 128, w);
            for (int x = -3; x <= width-3; ++x)
            {
                eager.SetX(x);
                delayed.SetDepthX(x, useW);
                assert(eager.InterpolateZ(0x800000, w == 128 ? 0x800000 : 12, useW) ==
                       delayed.InterpolateZ(0x800000, w == 128 ? 0x800000 : 12, useW));
                if (x & 1) continue; // rejected fragment
                if (!useW) delayed.SetX(x);
                assert(eager.Interpolate(-512, 1234) == delayed.Interpolate(-512, 1234));
            }
        }

        auto scalar = std::make_unique<SoftRenderer>();
        auto simd = std::make_unique<SoftRenderer>();
        CheckPublication(*scalar);
        CheckPolygonBands(*scalar);
        CheckCompressedPalettes(*scalar);
        CheckDecodedTextures(*scalar);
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

        CheckWorkers(*scalar, *simd);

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
                    u32 attr = (scalar->AttrBuffer[row+x] & ~0x1F00u) | ((x & 31) << 8);
                    // Alternate groups with no edges and groups with mixed candidates.
                    if ((x & 7) < 4)
                        attr &= ~0xFu;
                    scalar->AttrBuffer[row+x] = simd->AttrBuffer[row+x] = attr;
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
