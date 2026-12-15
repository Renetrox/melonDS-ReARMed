/*
    Copyright 2016-2021 Arisotura

    This file is part of melonDS.

    melonDS is free software: you can redistribute it and/or modify it under
    the terms of the GNU General Public License as published by the Free
    Software Foundation, either version 3 of the License, or (at your option)
    any later version.

    melonDS is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
    FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with melonDS. If not, see http://www.gnu.org/licenses/.
*/

#include "FrameskipDiagnostics.h"
#include "GPU3D_Soft.h"
#include "GPU3D_RasterSIMD.h"

#include <cstdlib>

#include <algorithm>
#include <stdio.h>
#include <string.h>
#include "NDS.h"
#include "GPU.h"
#include "Config.h"
#undef fprintf


// Keep stable symbols for external sampling, with no timers in the pixel loop.
#ifdef RASTERIZER_PROFILE
#define RASTERIZER_STAGE __attribute__((noinline, noclone))
#else
#define RASTERIZER_STAGE
#endif

namespace GPU3D
{

void RenderThreadFunc();


void SoftRenderer::StopRenderThread()
{
    if (RenderThreadRunning.load(std::memory_order_relaxed))
    {
        WaitForRender();
        RenderThreadRunning = false;
        Platform::Semaphore_Post(Sema_RenderStart);
        Platform::Thread_Wait(RenderThread);
        Platform::Thread_Free(RenderThread);
        RenderThread = nullptr;
    }
}

void SoftRenderer::SetupRenderThread()
{
    WaitForRender();
    if (!Sema_RenderStart || !Sema_RenderDone || !Sema_ScanlineCount)
        Threaded = false;
    if (Threaded)
    {
        if (!RenderThreadRunning.load(std::memory_order_relaxed))
        {
            RenderThreadRunning = true;
            RenderThread = Platform::Thread_Create(std::bind(&SoftRenderer::RenderThreadFunc, this));
            if (!RenderThread)
            {
                RenderThreadRunning = false;
                Threaded = false;
            }
        }
    }
    else
    {
        StopRenderThread();
    }
}


SoftRenderer::SoftRenderer()
    : Renderer3D(false)
{

}

bool SoftRenderer::Init()
{
    Sema_RenderStart = Platform::Semaphore_Create();
    Sema_RenderDone = Platform::Semaphore_Create();
    Sema_ScanlineCount = Platform::Semaphore_Create();

    Threaded = false;
    RenderThreadRunning = false;
    return true;
}

void SoftRenderer::DeInit()
{
    StopRenderThread();
    StopBands();

    Platform::Semaphore_Free(Sema_RenderStart);
    Platform::Semaphore_Free(Sema_RenderDone);
    Platform::Semaphore_Free(Sema_ScanlineCount);
}

void SoftRenderer::Reset()
{
    WaitForRender();
    FrameDeferred = false;
    RasterValid = false;
    LastRasterAvailable = false;
    ReusedLines = false;
    InvalidateCompressedPalettes();
    TextureCache.Clear();
    memset(ColorBuffer, 0, BufferSize * 2 * 4);
    memset(DepthBuffer, 0, BufferSize * 2 * 4);
    memset(AttrBuffer, 0, BufferSize * 2 * 4);

    PrevIsShadowMask = false;

    SetupRenderThread();
    if (Threaded)
    {
        FrameIdentical = false;
        StartRasterization();
    }
}

void SoftRenderer::SetRenderSettings(GPU::RenderSettings& settings)
{
    Threaded = settings.Soft_Threaded;
    SetupRenderThread();
    if (Threaded && !FrameDeferred)
        StartRasterization();
}

RASTERIZER_STAGE void SoftRenderer::TextureLookup(u32 texparam, u32 texpal, s16 s, s16 t, u16* color, u8* alpha, const u32* decoded)
{

    s32 width = 8 << ((texparam >> 20) & 0x7);
    s32 height = 8 << ((texparam >> 23) & 0x7);

    s >>= 4;
    t >>= 4;

    // texture wrapping
    // TODO: optimize this somehow
    // testing shows that it's hardly worth optimizing, actually

    if (texparam & (1<<16))
    {
        if (texparam & (1<<18))
        {
            if (s & width) s = (width-1) - (s & (width-1));
            else           s = (s & (width-1));
        }
        else
            s &= width-1;
    }
    else
    {
        if (s < 0) s = 0;
        else if (s >= width) s = width-1;
    }

    if (texparam & (1<<17))
    {
        if (texparam & (1<<19))
        {
            if (t & height) t = (height-1) - (t & (height-1));
            else            t = (t & (height-1));
        }
        else
            t &= height-1;
    }
    else
    {
        if (t < 0) t = 0;
        else if (t >= height) t = height-1;
    }

    if (decoded)
    {
        const u32 texel = decoded[t * width + s];
        *color = static_cast<u16>(texel);
        *alpha = static_cast<u8>(texel >> 16);
        return;
    }
    DecodeTexel(texparam, texpal, width, s, t, color, alpha);
}

void SoftRenderer::DecodeTexel(u32 texparam, u32 texpal, s32 width, s32 s, s32 t, u16* color, u8* alpha)
{
    u32 vramaddr = (texparam & 0xFFFF) << 3;
    u8 alpha0;
    if (texparam & (1<<29)) alpha0 = 0;
    else                    alpha0 = 31;

    switch ((texparam >> 26) & 0x7)
    {
    case 1: // A3I5
        {
            vramaddr += ((t * width) + s);
            u8 pixel = ReadVRAM_Texture<u8>(vramaddr);

            texpal <<= 4;
            *color = ReadVRAM_TexPal<u16>(texpal + ((pixel&0x1F)<<1));
            *alpha = ((pixel >> 3) & 0x1C) + (pixel >> 6);
        }
        break;

    case 2: // 4-color
        {
            vramaddr += (((t * width) + s) >> 2);
            u8 pixel = ReadVRAM_Texture<u8>(vramaddr);
            pixel >>= ((s & 0x3) << 1);
            pixel &= 0x3;

            texpal <<= 3;
            *color = ReadVRAM_TexPal<u16>(texpal + (pixel<<1));
            *alpha = (pixel==0) ? alpha0 : 31;
        }
        break;

    case 3: // 16-color
        {
            vramaddr += (((t * width) + s) >> 1);
            u8 pixel = ReadVRAM_Texture<u8>(vramaddr);
            if (s & 0x1) pixel >>= 4;
            else         pixel &= 0xF;

            texpal <<= 4;
            *color = ReadVRAM_TexPal<u16>(texpal + (pixel<<1));
            *alpha = (pixel==0) ? alpha0 : 31;
        }
        break;

    case 4: // 256-color
        {
            vramaddr += ((t * width) + s);
            u8 pixel = ReadVRAM_Texture<u8>(vramaddr);

            texpal <<= 4;
            *color = ReadVRAM_TexPal<u16>(texpal + (pixel<<1));
            *alpha = (pixel==0) ? alpha0 : 31;
        }
        break;

    case 5: // compressed
        vramaddr += ((t & 0x3FC) * (width >> 2)) + (s & 0x3FC) + (t & 3);
        LookupCompressedTexel(vramaddr, texpal, s & 3, color, alpha);
        break;

    case 6: // A5I3
        {
            vramaddr += ((t * width) + s);
            u8 pixel = ReadVRAM_Texture<u8>(vramaddr);

            texpal <<= 4;
            *color = ReadVRAM_TexPal<u16>(texpal + ((pixel&0x7)<<1));
            *alpha = (pixel >> 3);
        }
        break;

    case 7: // direct color
        {
            vramaddr += (((t * width) + s) << 1);
            *color = ReadVRAM_Texture<u16>(vramaddr);
            *alpha = (*color & 0x8000) ? 31 : 0;
        }
        break;
    }
}

const u32* SoftRenderer::AcquireDecodedTexture(u32 texparam, u32 texpal)
{
    DecodedTextureCache::Result result;
    const u32* decoded = TextureCache.Acquire(texparam, texpal,
        [this, texparam, texpal](unsigned x, unsigned y, unsigned width) -> u32
        {
            u16 color = 0;
            u8 alpha = 0;
            DecodeTexel(texparam, texpal, width, x, y, &color, &alpha);
            return u32(color) | (u32(alpha) << 16);
        }, result);
    if (FrameskipDiagnostics::Enabled.load(std::memory_order_relaxed))
    {
        using Result = DecodedTextureCache::Result;
        if (result == Result::Hit) ++FrameskipDiagnostics::TextureCacheHits;
        else if (result == Result::Decoded) ++FrameskipDiagnostics::TextureCacheDecodes;
        else ++FrameskipDiagnostics::TextureCacheFallbacks;
    }
    return decoded;
}

void SoftRenderer::InvalidateCompressedPalettes()
{
    for (auto& bank : CompressedPalettes)
        for (auto& palette : bank)
            palette.Key = ~0u;
}

static u16 MixCompressedColors(u16 a, u16 b, unsigned weightA, unsigned weightB, unsigned shift)
{
    const u32 r = ((a & 0x001F) * weightA + (b & 0x001F) * weightB) >> shift;
    const u32 g = ((a & 0x03E0) * weightA + (b & 0x03E0) * weightB) >> shift;
    const u32 blue = ((a & 0x7C00) * weightA + (b & 0x7C00) * weightB) >> shift;
    return r | (g & 0x03E0) | (blue & 0x7C00);
}

void SoftRenderer::LookupCompressedTexel(u32 address, u32 palette, unsigned column, u16* color, u8* alpha)
{
    u32 slot1addr = 0x20000 + ((address & 0x1FFFC) >> 1);
    if (address >= 0x40000)
        slot1addr += 0x10000;

    const unsigned index = (ReadVRAM_Texture<u8>(address) >> (2 * column)) & 3;
    const u16 info = ReadVRAM_Texture<u16>(slot1addr);
    const unsigned mode = info >> 14;
    const u32 base = ((palette << 4) + ((info & 0x3FFF) << 2)) & 0x1FFFF;
    const u32 key = base | (mode << 17);
    auto& decoded = CompressedPalettes[PaletteBank][((key * 0x9E3779B1u) >> 23)];

    if (decoded.Key != key)
    {
        const u16 a = ReadVRAM_TexPal<u16>(base);
        const u16 b = ReadVRAM_TexPal<u16>(base + 2);
        decoded.Colors[0] = a;
        decoded.Colors[1] = b;
        if (mode == 3)
        {
            decoded.Colors[2] = MixCompressedColors(a, b, 5, 3, 3);
            decoded.Colors[3] = MixCompressedColors(a, b, 3, 5, 3);
        }
        else
        {
            decoded.Colors[2] = mode == 1 ? MixCompressedColors(a, b, 1, 1, 1)
                                          : ReadVRAM_TexPal<u16>(base + 4);
            decoded.Colors[3] = mode == 2 ? ReadVRAM_TexPal<u16>(base + 6) : 0;
        }
        decoded.Key = key;
    }

    *color = decoded.Colors[index];
    *alpha = (index == 3 && mode < 2) ? 0 : 31;
}

// depth test is 'less or equal' instead of 'less than' under the following conditions:
// * when drawing a front-facing pixel over an opaque back-facing pixel
// * when drawing wireframe edges, under certain conditions (TODO)
//
// range is different based on depth-buffering mode
// Z-buffering: +-0x200
// W-buffering: +-0xFF

bool DepthTest_Equal_Z(s32 dstz, s32 z, u32 dstattr)
{
    s32 diff = dstz - z;
    if ((u32)(diff + 0x200) <= 0x400)
        return true;

    return false;
}

bool DepthTest_Equal_W(s32 dstz, s32 z, u32 dstattr)
{
    s32 diff = dstz - z;
    if ((u32)(diff + 0xFF) <= 0x1FE)
        return true;

    return false;
}

bool DepthTest_LessThan(s32 dstz, s32 z, u32 dstattr)
{
    if (z < dstz)
        return true;

    return false;
}

bool DepthTest_LessThan_FrontFacing(s32 dstz, s32 z, u32 dstattr)
{
    if ((dstattr & 0x00400010) == 0x00000010) // opaque, back facing
    {
        if (z <= dstz)
            return true;
    }
    else
    {
        if (z < dstz)
            return true;
    }

    return false;
}

u32 AlphaBlend(u32 srccolor, u32 dstcolor, u32 alpha)
{
    u32 dstalpha = dstcolor >> 24;

    if (dstalpha == 0)
        return srccolor;

    u32 srcR = srccolor & 0x3F;
    u32 srcG = (srccolor >> 8) & 0x3F;
    u32 srcB = (srccolor >> 16) & 0x3F;

    if (RenderDispCnt & (1<<3))
    {
        u32 dstR = dstcolor & 0x3F;
        u32 dstG = (dstcolor >> 8) & 0x3F;
        u32 dstB = (dstcolor >> 16) & 0x3F;

        alpha++;
        srcR = ((srcR * alpha) + (dstR * (32-alpha))) >> 5;
        srcG = ((srcG * alpha) + (dstG * (32-alpha))) >> 5;
        srcB = ((srcB * alpha) + (dstB * (32-alpha))) >> 5;
        alpha--;
    }

    if (alpha > dstalpha)
        dstalpha = alpha;

    return srcR | (srcG << 8) | (srcB << 16) | (dstalpha << 24);
}

RASTERIZER_STAGE u32 SoftRenderer::RenderPixel(RendererPolygon* rp, u8 vr, u8 vg, u8 vb, s16 s, s16 t)
{
    Polygon* polygon = rp->PolyData;
    u8 r, g, b, a;

    u32 blendmode = (polygon->Attr >> 4) & 0x3;
    u32 polyalpha = (polygon->Attr >> 16) & 0x1F;
    bool wireframe = (polyalpha == 0);

    if (blendmode == 2)
    {
        if (RenderDispCnt & (1<<1))
        {
            // highlight mode: color is calculated normally
            // except all vertex color components are set
            // to the red component
            // the toon color is added to the final color

            vg = vr;
            vb = vr;
        }
        else
        {
            // toon mode: vertex color is replaced by toon color

            u16 tooncolor = RenderToonTable[vr >> 1];

            vr = (tooncolor << 1) & 0x3E; if (vr) vr++;
            vg = (tooncolor >> 4) & 0x3E; if (vg) vg++;
            vb = (tooncolor >> 9) & 0x3E; if (vb) vb++;
        }
    }

    if ((RenderDispCnt & (1<<0)) && (((polygon->TexParam >> 26) & 0x7) != 0))
    {
        u8 tr, tg, tb;

        u16 tcolor; u8 talpha;
        if (UseDecodedTextures && !rp->TextureResolved)
        {
            // Only resolve textures of polygons that actually pass depth testing.
            rp->DecodedTexels = AcquireDecodedTexture(polygon->TexParam, polygon->TexPalette);
            rp->TextureResolved = true;
        }
        TextureLookup(polygon->TexParam, polygon->TexPalette, s, t, &tcolor, &talpha, rp->DecodedTexels);

        tr = (tcolor << 1) & 0x3E; if (tr) tr++;
        tg = (tcolor >> 4) & 0x3E; if (tg) tg++;
        tb = (tcolor >> 9) & 0x3E; if (tb) tb++;

        if (blendmode & 0x1)
        {
            // decal

            if (talpha == 0)
            {
                r = vr;
                g = vg;
                b = vb;
            }
            else if (talpha == 31)
            {
                r = tr;
                g = tg;
                b = tb;
            }
            else
            {
                r = ((tr * talpha) + (vr * (31-talpha))) >> 5;
                g = ((tg * talpha) + (vg * (31-talpha))) >> 5;
                b = ((tb * talpha) + (vb * (31-talpha))) >> 5;
            }
            a = polyalpha;
        }
        else
        {
            // modulate

            r = ((tr+1) * (vr+1) - 1) >> 6;
            g = ((tg+1) * (vg+1) - 1) >> 6;
            b = ((tb+1) * (vb+1) - 1) >> 6;
            a = ((talpha+1) * (polyalpha+1) - 1) >> 5;
        }
    }
    else
    {
        r = vr;
        g = vg;
        b = vb;
        a = polyalpha;
    }

    if ((blendmode == 2) && (RenderDispCnt & (1<<1)))
    {
        u16 tooncolor = RenderToonTable[vr >> 1];

        vr = (tooncolor << 1) & 0x3E; if (vr) vr++;
        vg = (tooncolor >> 4) & 0x3E; if (vg) vg++;
        vb = (tooncolor >> 9) & 0x3E; if (vb) vb++;

        r += vr;
        g += vg;
        b += vb;

        if (r > 63) r = 63;
        if (g > 63) g = 63;
        if (b > 63) b = 63;
    }

    // checkme: can wireframe polygons use texture alpha?
    if (wireframe) a = 31;

    return r | (g << 8) | (b << 16) | (a << 24);
}

void SoftRenderer::PlotTranslucentPixel(u32 pixeladdr, u32 color, u32 z, u32 polyattr, u32 shadow)
{
    u32 dstattr = AttrBuffer[pixeladdr];
    u32 attr = (polyattr & 0xE0F0) | ((polyattr >> 8) & 0xFF0000) | (1<<22) | (dstattr & 0xFF001F0F);

    if (shadow)
    {
        // for shadows, opaque pixels are also checked
        if (dstattr & (1<<22))
        {
            if ((dstattr & 0x007F0000) == (attr & 0x007F0000))
                return;
        }
        else
        {
            if ((dstattr & 0x3F000000) == (polyattr & 0x3F000000))
                return;
        }
    }
    else
    {
        // skip if translucent polygon IDs are equal
        if ((dstattr & 0x007F0000) == (attr & 0x007F0000))
            return;
    }

    // fog flag
    if (!(dstattr & (1<<15)))
        attr &= ~(1<<15);

    color = AlphaBlend(color, ColorBuffer[pixeladdr], color>>24);

    if (z != -1)
        DepthBuffer[pixeladdr] = z;

    ColorBuffer[pixeladdr] = color;
    AttrBuffer[pixeladdr] = attr;
}

void SoftRenderer::SetupPolygonLeftEdge(SoftRenderer::RendererPolygon* rp, s32 y)
{
    Polygon* polygon = rp->PolyData;

    while (y >= polygon->Vertices[rp->NextVL]->FinalPosition[1] && rp->CurVL != polygon->VBottom)
    {
        rp->CurVL = rp->NextVL;

        if (polygon->FacingView)
        {
            rp->NextVL = rp->CurVL + 1;
            if (rp->NextVL >= polygon->NumVertices)
                rp->NextVL = 0;
        }
        else
        {
            rp->NextVL = rp->CurVL - 1;
            if ((s32)rp->NextVL < 0)
                rp->NextVL = polygon->NumVertices - 1;
        }
    }

    rp->XL = rp->SlopeL.Setup(polygon->Vertices[rp->CurVL]->FinalPosition[0], polygon->Vertices[rp->NextVL]->FinalPosition[0],
                              polygon->Vertices[rp->CurVL]->FinalPosition[1], polygon->Vertices[rp->NextVL]->FinalPosition[1],
                              polygon->FinalW[rp->CurVL], polygon->FinalW[rp->NextVL], y);
}

void SoftRenderer::SetupPolygonRightEdge(SoftRenderer::RendererPolygon* rp, s32 y)
{
    Polygon* polygon = rp->PolyData;

    while (y >= polygon->Vertices[rp->NextVR]->FinalPosition[1] && rp->CurVR != polygon->VBottom)
    {
        rp->CurVR = rp->NextVR;

        if (polygon->FacingView)
        {
            rp->NextVR = rp->CurVR - 1;
            if ((s32)rp->NextVR < 0)
                rp->NextVR = polygon->NumVertices - 1;
        }
        else
        {
            rp->NextVR = rp->CurVR + 1;
            if (rp->NextVR >= polygon->NumVertices)
                rp->NextVR = 0;
        }
    }

    rp->XR = rp->SlopeR.Setup(polygon->Vertices[rp->CurVR]->FinalPosition[0], polygon->Vertices[rp->NextVR]->FinalPosition[0],
                              polygon->Vertices[rp->CurVR]->FinalPosition[1], polygon->Vertices[rp->NextVR]->FinalPosition[1],
                              polygon->FinalW[rp->CurVR], polygon->FinalW[rp->NextVR], y);
}

void SoftRenderer::SetupPolygon(SoftRenderer::RendererPolygon* rp, Polygon* polygon)
{
    u32 nverts = polygon->NumVertices;

    u32 vtop = polygon->VTop, vbot = polygon->VBottom;
    s32 ytop = polygon->YTop, ybot = polygon->YBottom;

    rp->PolyData = polygon;
    rp->DecodedTexels = nullptr;
    rp->TextureResolved = false;

    rp->CurVL = vtop;
    rp->CurVR = vtop;

    if (polygon->FacingView)
    {
        rp->NextVL = rp->CurVL + 1;
        if (rp->NextVL >= nverts) rp->NextVL = 0;
        rp->NextVR = rp->CurVR - 1;
        if ((s32)rp->NextVR < 0) rp->NextVR = nverts - 1;
    }
    else
    {
        rp->NextVL = rp->CurVL - 1;
        if ((s32)rp->NextVL < 0) rp->NextVL = nverts - 1;
        rp->NextVR = rp->CurVR + 1;
        if (rp->NextVR >= nverts) rp->NextVR = 0;
    }

    if (ybot == ytop)
    {
        vtop = 0; vbot = 0;
        int i;

        i = 1;
        if (polygon->Vertices[i]->FinalPosition[0] < polygon->Vertices[vtop]->FinalPosition[0]) vtop = i;
        if (polygon->Vertices[i]->FinalPosition[0] > polygon->Vertices[vbot]->FinalPosition[0]) vbot = i;

        i = nverts - 1;
        if (polygon->Vertices[i]->FinalPosition[0] < polygon->Vertices[vtop]->FinalPosition[0]) vtop = i;
        if (polygon->Vertices[i]->FinalPosition[0] > polygon->Vertices[vbot]->FinalPosition[0]) vbot = i;

        rp->CurVL = vtop; rp->NextVL = vtop;
        rp->CurVR = vbot; rp->NextVR = vbot;

        rp->XL = rp->SlopeL.SetupDummy(polygon->Vertices[rp->CurVL]->FinalPosition[0]);
        rp->XR = rp->SlopeR.SetupDummy(polygon->Vertices[rp->CurVR]->FinalPosition[0]);
    }
    else
    {
        SetupPolygonLeftEdge(rp, ytop);
        SetupPolygonRightEdge(rp, ytop);
    }
}

void SoftRenderer::RenderShadowMaskScanline(RendererPolygon* rp, s32 y)
{
    Polygon* polygon = rp->PolyData;

    u32 polyattr = (polygon->Attr & 0x3F008000);
    if (!polygon->FacingView) polyattr |= (1<<4);

    u32 polyalpha = (polygon->Attr >> 16) & 0x1F;
    bool wireframe = (polyalpha == 0);

    bool (*fnDepthTest)(s32 dstz, s32 z, u32 dstattr);
    if (polygon->Attr & (1<<14))
        fnDepthTest = polygon->WBuffer ? DepthTest_Equal_W : DepthTest_Equal_Z;
    else if (polygon->FacingView)
        fnDepthTest = DepthTest_LessThan_FrontFacing;
    else
        fnDepthTest = DepthTest_LessThan;

    if (!PrevIsShadowMask)
        memset(&StencilBuffer[256 * (y&0x1)], 0, 256);

    PrevIsShadowMask = true;

    if (polygon->YTop != polygon->YBottom)
    {
        if (y >= polygon->Vertices[rp->NextVL]->FinalPosition[1] && rp->CurVL != polygon->VBottom)
        {
            SetupPolygonLeftEdge(rp, y);
        }

        if (y >= polygon->Vertices[rp->NextVR]->FinalPosition[1] && rp->CurVR != polygon->VBottom)
        {
            SetupPolygonRightEdge(rp, y);
        }
    }

    Vertex *vlcur, *vlnext, *vrcur, *vrnext;
    s32 xstart, xend;
    bool l_filledge, r_filledge;
    s32 l_edgelen, r_edgelen;
    s32 l_edgecov, r_edgecov;
    Interpolator<1>* interp_start;
    Interpolator<1>* interp_end;

    xstart = rp->XL;
    xend = rp->XR;

    // CHECKME: edge fill rules for opaque shadow mask polygons

    if ((polyalpha < 31) || (RenderDispCnt & (3<<4)))
    {
        l_filledge = true;
        r_filledge = true;
    }
    else
    {
        l_filledge = (rp->SlopeL.Negative || !rp->SlopeL.XMajor);
        r_filledge = (!rp->SlopeR.Negative && rp->SlopeR.XMajor) || (rp->SlopeR.Increment==0);
    }

    s32 wl = rp->SlopeL.Interp.Interpolate(polygon->FinalW[rp->CurVL], polygon->FinalW[rp->NextVL]);
    s32 wr = rp->SlopeR.Interp.Interpolate(polygon->FinalW[rp->CurVR], polygon->FinalW[rp->NextVR]);

    s32 zl = rp->SlopeL.Interp.InterpolateZ(polygon->FinalZ[rp->CurVL], polygon->FinalZ[rp->NextVL], polygon->WBuffer);
    s32 zr = rp->SlopeR.Interp.InterpolateZ(polygon->FinalZ[rp->CurVR], polygon->FinalZ[rp->NextVR], polygon->WBuffer);

    // if the left and right edges are swapped, render backwards.
    if (xstart > xend)
    {
        vlcur = polygon->Vertices[rp->CurVR];
        vlnext = polygon->Vertices[rp->NextVR];
        vrcur = polygon->Vertices[rp->CurVL];
        vrnext = polygon->Vertices[rp->NextVL];

        interp_start = &rp->SlopeR.Interp;
        interp_end = &rp->SlopeL.Interp;

        rp->SlopeR.EdgeParams_YMajor(&l_edgelen, &l_edgecov);
        rp->SlopeL.EdgeParams_YMajor(&r_edgelen, &r_edgecov);

        std::swap(xstart, xend);
        std::swap(wl, wr);
        std::swap(zl, zr);
        std::swap(l_filledge, r_filledge);
    }
    else
    {
        vlcur = polygon->Vertices[rp->CurVL];
        vlnext = polygon->Vertices[rp->NextVL];
        vrcur = polygon->Vertices[rp->CurVR];
        vrnext = polygon->Vertices[rp->NextVR];

        interp_start = &rp->SlopeL.Interp;
        interp_end = &rp->SlopeR.Interp;

        rp->SlopeL.EdgeParams(&l_edgelen, &l_edgecov);
        rp->SlopeR.EdgeParams(&r_edgelen, &r_edgecov);
    }

    // color/texcoord attributes aren't needed for shadow masks
    // all the pixels are guaranteed to have the same alpha
    // even if a texture is used (decal blending is used for shadows)
    // similarly, we can perform alpha test early (checkme)

    if (wireframe) polyalpha = 31;
    if (polyalpha <= RenderAlphaRef) return;

    // in wireframe mode, there are special rules for equal Z (TODO)

    int yedge = 0;
    if (y == polygon->YTop)           yedge = 0x4;
    else if (y == polygon->YBottom-1) yedge = 0x8;
    int edge;

    s32 x = xstart;
    Interpolator<0> interpX(xstart, xend+1, wl, wr);

    if (x < 0) x = 0;
    s32 xlimit;

    // for shadow masks: set stencil bits where the depth test fails.
    // draw nothing.

    // part 1: left edge
    edge = yedge | 0x1;
    xlimit = xstart+l_edgelen;
    if (xlimit > xend+1) xlimit = xend+1;
    if (xlimit > 256) xlimit = 256;

    for (; x < xlimit; x++)
    {
        u32 pixeladdr = FirstPixelOffset + (y*ScanlineWidth) + x;

        interpX.SetDepthX(x, polygon->WBuffer);

        s32 z = interpX.InterpolateZ(zl, zr, polygon->WBuffer);
        u32 dstattr = AttrBuffer[pixeladdr];

        // checkme
        if (!l_filledge)
            continue;

        if (!fnDepthTest(DepthBuffer[pixeladdr], z, dstattr))
            StencilBuffer[256*(y&0x1) + x] = 1;

        if (dstattr & 0x3)
        {
            pixeladdr += BufferSize;
            if (!fnDepthTest(DepthBuffer[pixeladdr], z, AttrBuffer[pixeladdr]))
                StencilBuffer[256*(y&0x1) + x] |= 0x2;
        }
    }

    // part 2: polygon inside
    edge = yedge;
    xlimit = xend-r_edgelen+1;
    if (xlimit > xend+1) xlimit = xend+1;
    if (xlimit > 256) xlimit = 256;
    if (wireframe && !edge) x = xlimit;
    else for (; x < xlimit; x++)
    {
        u32 pixeladdr = FirstPixelOffset + (y*ScanlineWidth) + x;

        interpX.SetDepthX(x, polygon->WBuffer);

        s32 z = interpX.InterpolateZ(zl, zr, polygon->WBuffer);
        u32 dstattr = AttrBuffer[pixeladdr];

        if (!fnDepthTest(DepthBuffer[pixeladdr], z, dstattr))
            StencilBuffer[256*(y&0x1) + x] = 1;

        if (dstattr & 0x3)
        {
            pixeladdr += BufferSize;
            if (!fnDepthTest(DepthBuffer[pixeladdr], z, AttrBuffer[pixeladdr]))
                StencilBuffer[256*(y&0x1) + x] |= 0x2;
        }
    }

    // part 3: right edge
    edge = yedge | 0x2;
    xlimit = xend+1;
    if (xlimit > 256) xlimit = 256;

    for (; x < xlimit; x++)
    {
        u32 pixeladdr = FirstPixelOffset + (y*ScanlineWidth) + x;

        interpX.SetDepthX(x, polygon->WBuffer);

        s32 z = interpX.InterpolateZ(zl, zr, polygon->WBuffer);
        u32 dstattr = AttrBuffer[pixeladdr];

        // checkme
        if (!r_filledge)
            continue;

        if (!fnDepthTest(DepthBuffer[pixeladdr], z, dstattr))
            StencilBuffer[256*(y&0x1) + x] = 1;

        if (dstattr & 0x3)
        {
            pixeladdr += BufferSize;
            if (!fnDepthTest(DepthBuffer[pixeladdr], z, AttrBuffer[pixeladdr]))
                StencilBuffer[256*(y&0x1) + x] |= 0x2;
        }
    }

    rp->XL = rp->SlopeL.Step();
    rp->XR = rp->SlopeR.Step();
}

RASTERIZER_STAGE void SoftRenderer::RenderPolygonScanline(RendererPolygon* rp, s32 y)
{
    Polygon* polygon = rp->PolyData;

    u32 polyattr = (polygon->Attr & 0x3F008000);
    if (!polygon->FacingView) polyattr |= (1<<4);

    u32 polyalpha = (polygon->Attr >> 16) & 0x1F;
    bool wireframe = (polyalpha == 0);

    bool (*fnDepthTest)(s32 dstz, s32 z, u32 dstattr);
    if (polygon->Attr & (1<<14))
        fnDepthTest = polygon->WBuffer ? DepthTest_Equal_W : DepthTest_Equal_Z;
    else if (polygon->FacingView)
        fnDepthTest = DepthTest_LessThan_FrontFacing;
    else
        fnDepthTest = DepthTest_LessThan;

    if (polygon->YTop != polygon->YBottom)
    {
        if (y >= polygon->Vertices[rp->NextVL]->FinalPosition[1] && rp->CurVL != polygon->VBottom)
        {
            SetupPolygonLeftEdge(rp, y);
        }

        if (y >= polygon->Vertices[rp->NextVR]->FinalPosition[1] && rp->CurVR != polygon->VBottom)
        {
            SetupPolygonRightEdge(rp, y);
        }
    }

    Vertex *vlcur, *vlnext, *vrcur, *vrnext;
    s32 xstart, xend;
    bool l_filledge, r_filledge;
    s32 l_edgelen, r_edgelen;
    s32 l_edgecov, r_edgecov;
    Interpolator<1>* interp_start;
    Interpolator<1>* interp_end;

    xstart = rp->XL;
    xend = rp->XR;

    // edge fill rules for opaque pixels:
    // * right edge is filled if slope > 1
    // * left edge is filled if slope <= 1
    // * edges with slope = 0 are always filled
    // right vertical edges are pushed 1px to the left
    // edges are always filled if antialiasing/edgemarking are enabled or if the pixels are translucent

    if (wireframe || (RenderDispCnt & ((1<<4)|(1<<5))))
    {
        l_filledge = true;
        r_filledge = true;
    }
    else
    {
        l_filledge = (rp->SlopeL.Negative || !rp->SlopeL.XMajor);
        r_filledge = (!rp->SlopeR.Negative && rp->SlopeR.XMajor) || (rp->SlopeR.Increment==0);
    }

    s32 wl = rp->SlopeL.Interp.Interpolate(polygon->FinalW[rp->CurVL], polygon->FinalW[rp->NextVL]);
    s32 wr = rp->SlopeR.Interp.Interpolate(polygon->FinalW[rp->CurVR], polygon->FinalW[rp->NextVR]);

    s32 zl = rp->SlopeL.Interp.InterpolateZ(polygon->FinalZ[rp->CurVL], polygon->FinalZ[rp->NextVL], polygon->WBuffer);
    s32 zr = rp->SlopeR.Interp.InterpolateZ(polygon->FinalZ[rp->CurVR], polygon->FinalZ[rp->NextVR], polygon->WBuffer);

    // if the left and right edges are swapped, render backwards.
    // on hardware, swapped edges seem to break edge length calculation,
    // causing X-major edges to be rendered wrong when
    // wireframe/edgemarking/antialiasing are used
    // it also causes bad antialiasing, but not sure what's going on (TODO)
    // most probable explanation is that such slopes are considered to be Y-major

    if (xstart > xend)
    {
        vlcur = polygon->Vertices[rp->CurVR];
        vlnext = polygon->Vertices[rp->NextVR];
        vrcur = polygon->Vertices[rp->CurVL];
        vrnext = polygon->Vertices[rp->NextVL];

        interp_start = &rp->SlopeR.Interp;
        interp_end = &rp->SlopeL.Interp;

        rp->SlopeR.EdgeParams_YMajor(&l_edgelen, &l_edgecov);
        rp->SlopeL.EdgeParams_YMajor(&r_edgelen, &r_edgecov);

        std::swap(xstart, xend);
        std::swap(wl, wr);
        std::swap(zl, zr);
        std::swap(l_filledge, r_filledge);
    }
    else
    {
        vlcur = polygon->Vertices[rp->CurVL];
        vlnext = polygon->Vertices[rp->NextVL];
        vrcur = polygon->Vertices[rp->CurVR];
        vrnext = polygon->Vertices[rp->NextVR];

        interp_start = &rp->SlopeL.Interp;
        interp_end = &rp->SlopeR.Interp;

        rp->SlopeL.EdgeParams(&l_edgelen, &l_edgecov);
        rp->SlopeR.EdgeParams(&r_edgelen, &r_edgecov);
    }

    // interpolate attributes along Y

    s32 rl = interp_start->Interpolate(vlcur->FinalColor[0], vlnext->FinalColor[0]);
    s32 gl = interp_start->Interpolate(vlcur->FinalColor[1], vlnext->FinalColor[1]);
    s32 bl = interp_start->Interpolate(vlcur->FinalColor[2], vlnext->FinalColor[2]);

    s32 sl = interp_start->Interpolate(vlcur->TexCoords[0], vlnext->TexCoords[0]);
    s32 tl = interp_start->Interpolate(vlcur->TexCoords[1], vlnext->TexCoords[1]);

    s32 rr = interp_end->Interpolate(vrcur->FinalColor[0], vrnext->FinalColor[0]);
    s32 gr = interp_end->Interpolate(vrcur->FinalColor[1], vrnext->FinalColor[1]);
    s32 br = interp_end->Interpolate(vrcur->FinalColor[2], vrnext->FinalColor[2]);

    s32 sr = interp_end->Interpolate(vrcur->TexCoords[0], vrnext->TexCoords[0]);
    s32 tr = interp_end->Interpolate(vrcur->TexCoords[1], vrnext->TexCoords[1]);

    // in wireframe mode, there are special rules for equal Z (TODO)

    int yedge = 0;
    if (y == polygon->YTop)           yedge = 0x4;
    else if (y == polygon->YBottom-1) yedge = 0x8;
    int edge;

    s32 x = xstart;
    Interpolator<0> interpX(xstart, xend+1, wl, wr);

    if (x < 0) x = 0;
    s32 xlimit;

    s32 xcov = 0;

    // part 1: left edge
    edge = yedge | 0x1;
    xlimit = xstart+l_edgelen;
    if (xlimit > xend+1) xlimit = xend+1;
    if (xlimit > 256) xlimit = 256;
    if (l_edgecov & (1<<31))
    {
        xcov = (l_edgecov >> 12) & 0x3FF;
        if (xcov == 0x3FF) xcov = 0;
    }

    if (!l_filledge) x = std::min(xlimit, xend-r_edgelen+1);
    else
    for (; x < xlimit; x++)
    {
        u32 pixeladdr = FirstPixelOffset + (y*ScanlineWidth) + x;
        u32 dstattr = AttrBuffer[pixeladdr];

        // check stencil buffer for shadows
        if (polygon->IsShadow)
        {
            u8 stencil = StencilBuffer[256*(y&0x1) + x];
            if (!stencil)
                continue;
            if (!(stencil & 0x1))
                pixeladdr += BufferSize;
            if (!(stencil & 0x2))
                dstattr &= ~0x3; // quick way to prevent drawing the shadow under antialiased edges
        }

        interpX.SetDepthX(x, polygon->WBuffer);

        s32 z = interpX.InterpolateZ(zl, zr, polygon->WBuffer);

        // if depth test against the topmost pixel fails, test
        // against the pixel underneath
        if (!fnDepthTest(DepthBuffer[pixeladdr], z, dstattr))
        {
            if (!(dstattr & 0x3) || pixeladdr >= BufferSize) continue;

            pixeladdr += BufferSize;
            dstattr = AttrBuffer[pixeladdr];
            if (!fnDepthTest(DepthBuffer[pixeladdr], z, dstattr))
                continue;
        }

        if (!polygon->WBuffer) interpX.SetX(x);
        u32 vr = interpX.Interpolate(rl, rr);
        u32 vg = interpX.Interpolate(gl, gr);
        u32 vb = interpX.Interpolate(bl, br);

        s16 s = interpX.Interpolate(sl, sr);
        s16 t = interpX.Interpolate(tl, tr);

        u32 color = RenderPixel(rp, vr>>3, vg>>3, vb>>3, s, t);
        u8 alpha = color >> 24;

        // alpha test
        if (alpha <= RenderAlphaRef) continue;

        if (alpha == 31)
        {
            u32 attr = polyattr | edge;

            if (RenderDispCnt & (1<<4))
            {
                // anti-aliasing: all edges are rendered

                // calculate coverage
                s32 cov = l_edgecov;
                if (cov & (1<<31))
                {
                    cov = xcov >> 5;
                    if (cov > 31) cov = 31;
                    xcov += (l_edgecov & 0x3FF);
                }
                attr |= (cov << 8);

                // push old pixel down if needed
                if (pixeladdr < BufferSize)
                {
                    ColorBuffer[pixeladdr+BufferSize] = ColorBuffer[pixeladdr];
                    DepthBuffer[pixeladdr+BufferSize] = DepthBuffer[pixeladdr];
                    AttrBuffer[pixeladdr+BufferSize] = AttrBuffer[pixeladdr];
                }
            }

            DepthBuffer[pixeladdr] = z;
            ColorBuffer[pixeladdr] = color;
            AttrBuffer[pixeladdr] = attr;
        }
        else
        {
            if (!(polygon->Attr & (1<<11))) z = -1;
            PlotTranslucentPixel(pixeladdr, color, z, polyattr, polygon->IsShadow);

            // blend with bottom pixel too, if needed
            if ((dstattr & 0x3) && (pixeladdr < BufferSize))
                PlotTranslucentPixel(pixeladdr+BufferSize, color, z, polyattr, polygon->IsShadow);
        }
    }

    // part 2: polygon inside
    edge = yedge;
    xlimit = xend-r_edgelen+1;
    if (xlimit > xend+1) xlimit = xend+1;
    if (xlimit > 256) xlimit = 256;

    if (wireframe && !edge) x = xlimit;
    else
    for (; x < xlimit; x++)
    {
        u32 pixeladdr = FirstPixelOffset + (y*ScanlineWidth) + x;
        u32 dstattr = AttrBuffer[pixeladdr];

        // check stencil buffer for shadows
        if (polygon->IsShadow)
        {
            u8 stencil = StencilBuffer[256*(y&0x1) + x];
            if (!stencil)
                continue;
            if (!(stencil & 0x1))
                pixeladdr += BufferSize;
            if (!(stencil & 0x2))
                dstattr &= ~0x3; // quick way to prevent drawing the shadow under antialiased edges
        }

        interpX.SetDepthX(x, polygon->WBuffer);

        s32 z = interpX.InterpolateZ(zl, zr, polygon->WBuffer);

        // if depth test against the topmost pixel fails, test
        // against the pixel underneath
        if (!fnDepthTest(DepthBuffer[pixeladdr], z, dstattr))
        {
            if (!(dstattr & 0x3) || pixeladdr >= BufferSize) continue;

            pixeladdr += BufferSize;
            dstattr = AttrBuffer[pixeladdr];
            if (!fnDepthTest(DepthBuffer[pixeladdr], z, dstattr))
                continue;
        }

        if (!polygon->WBuffer) interpX.SetX(x);
        u32 vr = interpX.Interpolate(rl, rr);
        u32 vg = interpX.Interpolate(gl, gr);
        u32 vb = interpX.Interpolate(bl, br);

        s16 s = interpX.Interpolate(sl, sr);
        s16 t = interpX.Interpolate(tl, tr);

        u32 color = RenderPixel(rp, vr>>3, vg>>3, vb>>3, s, t);
        u8 alpha = color >> 24;

        // alpha test
        if (alpha <= RenderAlphaRef) continue;

        if (alpha == 31)
        {
            u32 attr = polyattr | edge;
            DepthBuffer[pixeladdr] = z;
            ColorBuffer[pixeladdr] = color;
            AttrBuffer[pixeladdr] = attr;
        }
        else
        {
            if (!(polygon->Attr & (1<<11))) z = -1;
            PlotTranslucentPixel(pixeladdr, color, z, polyattr, polygon->IsShadow);

            // blend with bottom pixel too, if needed
            if ((dstattr & 0x3) && (pixeladdr < BufferSize))
                PlotTranslucentPixel(pixeladdr+BufferSize, color, z, polyattr, polygon->IsShadow);
        }
    }

    // part 3: right edge
    edge = yedge | 0x2;
    xlimit = xend+1;
    if (xlimit > 256) xlimit = 256;
    if (r_edgecov & (1<<31))
    {
        xcov = (r_edgecov >> 12) & 0x3FF;
        if (xcov == 0x3FF) xcov = 0;
    }

    if (r_filledge)
    for (; x < xlimit; x++)
    {
        u32 pixeladdr = FirstPixelOffset + (y*ScanlineWidth) + x;
        u32 dstattr = AttrBuffer[pixeladdr];

        // check stencil buffer for shadows
        if (polygon->IsShadow)
        {
            u8 stencil = StencilBuffer[256*(y&0x1) + x];
            if (!stencil)
                continue;
            if (!(stencil & 0x1))
                pixeladdr += BufferSize;
            if (!(stencil & 0x2))
                dstattr &= ~0x3; // quick way to prevent drawing the shadow under antialiased edges
        }

        interpX.SetDepthX(x, polygon->WBuffer);

        s32 z = interpX.InterpolateZ(zl, zr, polygon->WBuffer);

        // if depth test against the topmost pixel fails, test
        // against the pixel underneath
        if (!fnDepthTest(DepthBuffer[pixeladdr], z, dstattr))
        {
            if (!(dstattr & 0x3) || pixeladdr >= BufferSize) continue;

            pixeladdr += BufferSize;
            dstattr = AttrBuffer[pixeladdr];
            if (!fnDepthTest(DepthBuffer[pixeladdr], z, dstattr))
                continue;
        }

        if (!polygon->WBuffer) interpX.SetX(x);
        u32 vr = interpX.Interpolate(rl, rr);
        u32 vg = interpX.Interpolate(gl, gr);
        u32 vb = interpX.Interpolate(bl, br);

        s16 s = interpX.Interpolate(sl, sr);
        s16 t = interpX.Interpolate(tl, tr);

        u32 color = RenderPixel(rp, vr>>3, vg>>3, vb>>3, s, t);
        u8 alpha = color >> 24;

        // alpha test
        if (alpha <= RenderAlphaRef) continue;

        if (alpha == 31)
        {
            u32 attr = polyattr | edge;

            if (RenderDispCnt & (1<<4))
            {
                // anti-aliasing: all edges are rendered

                // calculate coverage
                s32 cov = r_edgecov;
                if (cov & (1<<31))
                {
                    cov = 0x1F - (xcov >> 5);
                    if (cov < 0) cov = 0;
                    xcov += (r_edgecov & 0x3FF);
                }
                attr |= (cov << 8);

                // push old pixel down if needed
                if (pixeladdr < BufferSize)
                {
                    ColorBuffer[pixeladdr+BufferSize] = ColorBuffer[pixeladdr];
                    DepthBuffer[pixeladdr+BufferSize] = DepthBuffer[pixeladdr];
                    AttrBuffer[pixeladdr+BufferSize] = AttrBuffer[pixeladdr];
                }
            }

            DepthBuffer[pixeladdr] = z;
            ColorBuffer[pixeladdr] = color;
            AttrBuffer[pixeladdr] = attr;
        }
        else
        {
            if (!(polygon->Attr & (1<<11))) z = -1;
            PlotTranslucentPixel(pixeladdr, color, z, polyattr, polygon->IsShadow);

            // blend with bottom pixel too, if needed
            if ((dstattr & 0x3) && (pixeladdr < BufferSize))
                PlotTranslucentPixel(pixeladdr+BufferSize, color, z, polyattr, polygon->IsShadow);
        }
    }

    rp->XL = rp->SlopeL.Step();
    rp->XR = rp->SlopeR.Step();
}

int SoftRenderer::PreparePolygons(Polygon** polygons, int npolys)
{
    memset(PolygonBands, 0, sizeof(PolygonBands));
    int count = 0;
    for (int i = 0; i < npolys; ++i)
    {
        Polygon* polygon = polygons[i];
        if (polygon->Degenerate || polygon->YTop >= VisibleLines)
            continue;

        // A horizontal polygon still covers its top line.
        const int last = std::min(VisibleLines - 1,
                                  std::max<int>(polygon->YTop, polygon->YBottom - 1));
        SetupPolygon(&PolygonList[count], polygon);
        for (int band = std::max<int>(0, polygon->YTop) / BandHeight;
             band <= last / BandHeight; ++band)
            PolygonBands[band][count / 64] |= u64{1} << (count % 64);

        ++count;
    }
    return (count + 63) / 64;
}

void SoftRenderer::RenderScanline(s32 y, int groups)
{
    const auto& band = PolygonBands[y / BandHeight];
    for (int group = 0; group < groups; ++group)
    {
        // Visit set bits in submission order to preserve shadows and transparency.
        for (u64 candidates = band[group]; candidates; candidates &= candidates - 1)
        {
            RendererPolygon* rp = &PolygonList[group * 64 + __builtin_ctzll(candidates)];
            Polygon* polygon = rp->PolyData;
            if (y >= polygon->YTop && (y < polygon->YBottom ||
                (y == polygon->YTop && polygon->YBottom == polygon->YTop)))
            {
                if (polygon->IsShadowMask)
                    RenderShadowMaskScanline(rp, y);
                else
                {
                    PrevIsShadowMask = false;
                    RenderPolygonScanline(rp, y);
                }
            }
        }
    }
}

u32 SoftRenderer::CalculateFogDensity(u32 pixeladdr)
{
    u32 z = DepthBuffer[pixeladdr];
    u32 densityid, densityfrac;

    if (z < RenderFogOffset)
    {
        densityid = 0;
        densityfrac = 0;
    }
    else
    {
        // technically: Z difference is shifted right by two, then shifted left by fog shift
        // then bit 0-16 are the fractional part and bit 17-31 are the density index
        // on hardware, the final value can overflow the 32-bit range with a shift big enough,
        // causing fog to 'wrap around' and accidentally apply to larger Z ranges

        z -= RenderFogOffset;
        z = (z >> 2) << RenderFogShift;

        densityid = z >> 17;
        if (densityid >= 32)
        {
            densityid = 32;
            densityfrac = 0;
        }
        else
            densityfrac = z & 0x1FFFF;
    }

    // checkme (may be too precise?)
    u32 density =
        ((RenderFogDensityTable[densityid] * (0x20000-densityfrac)) +
         (RenderFogDensityTable[densityid+1] * densityfrac)) >> 17;
    if (density >= 127) density = 128;

    return density;
}

RASTERIZER_STAGE void SoftRenderer::ScanlineFinalPass(s32 y)
{
    // to consider:
    // clearing all polygon fog flags if the master flag isn't set?
    // merging all final pass loops into one?

    if (RenderDispCnt & (1<<5))
    {
        // edge marking
        // only applied to topmost pixels

        for (int x = 0; x < 256; x++)
        {
            u32 pixeladdr = FirstPixelOffset + (y*ScanlineWidth) + x;

#ifdef MELONDS_RASTER_NEON
            if (UseRasterSIMD && (x & 3) == 0)
            {
                const auto attrs = vld1q_u32(AttrBuffer + pixeladdr);
                if (!vmaxvq_u32(vandq_u32(attrs, vdupq_n_u32(0xF))))
                {
                    x += 3;
                    continue;
                }
            }
#endif
            u32 attr = AttrBuffer[pixeladdr];
            if (!(attr & 0xF)) continue;

            u32 polyid = attr >> 24; // opaque polygon IDs are used for edgemarking
            u32 z = DepthBuffer[pixeladdr];

            if (((polyid != (AttrBuffer[pixeladdr-1] >> 24)) && (z < DepthBuffer[pixeladdr-1])) ||
                ((polyid != (AttrBuffer[pixeladdr+1] >> 24)) && (z < DepthBuffer[pixeladdr+1])) ||
                ((polyid != (AttrBuffer[pixeladdr-ScanlineWidth] >> 24)) && (z < DepthBuffer[pixeladdr-ScanlineWidth])) ||
                ((polyid != (AttrBuffer[pixeladdr+ScanlineWidth] >> 24)) && (z < DepthBuffer[pixeladdr+ScanlineWidth])))
            {
                u16 edgecolor = RenderEdgeTable[polyid >> 3];
                u32 edgeR = (edgecolor << 1) & 0x3E; if (edgeR) edgeR++;
                u32 edgeG = (edgecolor >> 4) & 0x3E; if (edgeG) edgeG++;
                u32 edgeB = (edgecolor >> 9) & 0x3E; if (edgeB) edgeB++;

                ColorBuffer[pixeladdr] = edgeR | (edgeG << 8) | (edgeB << 16) | (ColorBuffer[pixeladdr] & 0xFF000000);

                // break antialiasing coverage (checkme)
                AttrBuffer[pixeladdr] = (AttrBuffer[pixeladdr] & 0xFFFFE0FF) | 0x00001000;
            }
        }
    }

    if (RenderDispCnt & (1<<7))
    {
        // fog

        // hardware testing shows that the fog step is 0x80000>>SHIFT
        // basically, the depth values used in GBAtek need to be
        // multiplied by 0x200 to match Z-buffer values

        // fog is applied to the topmost two pixels, which is required for
        // proper antialiasing

        // TODO: check the 'fog alpha glitch with small Z' GBAtek talks about

        bool fogcolor = !(RenderDispCnt & (1<<6));

        u32 fogR = (RenderFogColor << 1) & 0x3E; if (fogR) fogR++;
        u32 fogG = (RenderFogColor >> 4) & 0x3E; if (fogG) fogG++;
        u32 fogB = (RenderFogColor >> 9) & 0x3E; if (fogB) fogB++;
        u32 fogA = (RenderFogColor >> 16) & 0x1F;

        for (int x = 0; x < 256; x++)
        {
            u32 pixeladdr = FirstPixelOffset + (y*ScanlineWidth) + x;
            u32 density, srccolor, srcR, srcG, srcB, srcA;

            u32 attr = AttrBuffer[pixeladdr];
            if (!(attr & (1<<15))) continue;

            density = CalculateFogDensity(pixeladdr);

            srccolor = ColorBuffer[pixeladdr];
            srcR = srccolor & 0x3F;
            srcG = (srccolor >> 8) & 0x3F;
            srcB = (srccolor >> 16) & 0x3F;
            srcA = (srccolor >> 24) & 0x1F;

            if (fogcolor)
            {
                srcR = ((fogR * density) + (srcR * (128-density))) >> 7;
                srcG = ((fogG * density) + (srcG * (128-density))) >> 7;
                srcB = ((fogB * density) + (srcB * (128-density))) >> 7;
            }

            srcA = ((fogA * density) + (srcA * (128-density))) >> 7;

            ColorBuffer[pixeladdr] = srcR | (srcG << 8) | (srcB << 16) | (srcA << 24);

            // fog for lower pixel
            // TODO: make this code nicer, but avoid using a loop

            if (!(attr & 0x3)) continue;
            pixeladdr += BufferSize;

            attr = AttrBuffer[pixeladdr];
            if (!(attr & (1<<15))) continue;

            density = CalculateFogDensity(pixeladdr);

            srccolor = ColorBuffer[pixeladdr];
            srcR = srccolor & 0x3F;
            srcG = (srccolor >> 8) & 0x3F;
            srcB = (srccolor >> 16) & 0x3F;
            srcA = (srccolor >> 24) & 0x1F;

            if (fogcolor)
            {
                srcR = ((fogR * density) + (srcR * (128-density))) >> 7;
                srcG = ((fogG * density) + (srcG * (128-density))) >> 7;
                srcB = ((fogB * density) + (srcB * (128-density))) >> 7;
            }

            srcA = ((fogA * density) + (srcA * (128-density))) >> 7;

            ColorBuffer[pixeladdr] = srcR | (srcG << 8) | (srcB << 16) | (srcA << 24);
        }
    }

    if (RenderDispCnt & (1<<4))
    {
        // anti-aliasing

        // edges were flagged and their coverages calculated during rendering
        // this is where such edge pixels are blended with the pixels underneath

        const u32 row = FirstPixelOffset + y*ScanlineWidth;
        u32* top = ColorBuffer + row;
        const u32* bottom = top + BufferSize;
        const u32* attrs = AttrBuffer + row;
#ifdef MELONDS_RASTER_SIMD
        if (UseRasterSIMD)
        {
#ifdef RASTERIZER_VERIFY
            u32 expected[256];
            for (int x = 0; x < 256; ++x)
                expected[x] = RasterSIMD::BlendEdgeScalar(top[x], bottom[x], attrs[x]);
#endif
            RasterSIMD::BlendEdgeRow(top, bottom, attrs);
#ifdef RASTERIZER_VERIFY
            if (memcmp(top, expected, sizeof(expected)) != 0)
                std::abort();
#endif
            return;
        }
#endif
        for (int x = 0; x < 256; ++x)
        {
            if (!(attrs[x] & 3)) continue;
            top[x] = RasterSIMD::BlendEdgeScalar(top[x], bottom[x], attrs[x]);
        }
    }
}

RASTERIZER_STAGE void SoftRenderer::ClearBuffers()
{
#ifdef MELONDS_RASTER_SIMD
    UseRasterSIMD = RasterSIMD::Enabled.load(std::memory_order_relaxed);
#endif
    u32 clearz = ((RenderClearAttr2 & 0x7FFF) * 0x200) + 0x1FF;
    u32 polyid = RenderClearAttr1 & 0x3F000000; // this sets the opaque polygonID

    // fill screen borders for edge marking

    for (int x = 0; x < ScanlineWidth; x++)
    {
        ColorBuffer[x] = 0;
        DepthBuffer[x] = clearz;
        AttrBuffer[x] = polyid;
    }

    for (int x = ScanlineWidth; x < ScanlineWidth*193; x+=ScanlineWidth)
    {
        ColorBuffer[x] = 0;
        DepthBuffer[x] = clearz;
        AttrBuffer[x] = polyid;
        ColorBuffer[x+257] = 0;
        DepthBuffer[x+257] = clearz;
        AttrBuffer[x+257] = polyid;
    }

    for (int x = ScanlineWidth*193; x < ScanlineWidth*194; x++)
    {
        ColorBuffer[x] = 0;
        DepthBuffer[x] = clearz;
        AttrBuffer[x] = polyid;
    }

    // clear the screen

    if (RenderDispCnt & (1<<14))
    {
        u8 xoff = (RenderClearAttr2 >> 16) & 0xFF;
        u8 yoff = (RenderClearAttr2 >> 24) & 0xFF;

        for (int y = 0; y < ScanlineWidth*192; y+=ScanlineWidth)
        {
            for (int x = 0; x < 256; x++)
            {
                u16 val2 = ReadVRAM_Texture<u16>(0x40000 + (yoff << 9) + (xoff << 1));
                u16 val3 = ReadVRAM_Texture<u16>(0x60000 + (yoff << 9) + (xoff << 1));

                // TODO: confirm color conversion
                u32 r = (val2 << 1) & 0x3E; if (r) r++;
                u32 g = (val2 >> 4) & 0x3E; if (g) g++;
                u32 b = (val2 >> 9) & 0x3E; if (b) b++;
                u32 a = (val2 & 0x8000) ? 0x1F000000 : 0;
                u32 color = r | (g << 8) | (b << 16) | a;

                u32 z = ((val3 & 0x7FFF) * 0x200) + 0x1FF;

                u32 pixeladdr = FirstPixelOffset + y + x;
                ColorBuffer[pixeladdr] = color;
                DepthBuffer[pixeladdr] = z;
                AttrBuffer[pixeladdr] = polyid | (val3 & 0x8000);

                xoff++;
            }

            yoff++;
        }
    }
    else
    {
        // TODO: confirm color conversion
        u32 r = (RenderClearAttr1 << 1) & 0x3E; if (r) r++;
        u32 g = (RenderClearAttr1 >> 4) & 0x3E; if (g) g++;
        u32 b = (RenderClearAttr1 >> 9) & 0x3E; if (b) b++;
        u32 a = (RenderClearAttr1 >> 16) & 0x1F;
        u32 color = r | (g << 8) | (b << 16) | (a << 24);

        polyid |= (RenderClearAttr1 & 0x8000);

        for (int y = 0; y < ScanlineWidth*192; y+=ScanlineWidth)
        {
            const u32 row = FirstPixelOffset + y;
#ifdef MELONDS_RASTER_SIMD
            if (UseRasterSIMD)
            {
                RasterSIMD::FillRow(ColorBuffer + row, DepthBuffer + row, AttrBuffer + row,
                                    color, clearz, polyid);
#ifdef RASTERIZER_VERIFY
                for (int x = 0; x < 256; ++x)
                {
                    if (ColorBuffer[row+x] != color || DepthBuffer[row+x] != clearz ||
                        AttrBuffer[row+x] != polyid)
                        std::abort();
                }
#endif
                continue;
            }
#endif
            for (int x = 0; x < 256; x++)
            {
                u32 pixeladdr = row + x;
                ColorBuffer[pixeladdr] = color;
                DepthBuffer[pixeladdr] = clearz;
                AttrBuffer[pixeladdr] = polyid;
            }
        }
    }
}

// One wakeup per helper per frame. The submitting thread owns the top band.
bool SoftRenderer::StartBands(int workers)
{
    for (int i = 1; i < workers; ++i)
    {
        auto& h = Helpers[i-1];
        if (h.Thread) continue;
        h.Start = Platform::Semaphore_Create();
        h.Done = Platform::Semaphore_Create();
        if (h.Start && h.Done)
            h.Thread = Platform::Thread_Create([this, i] {
                PaletteBank = i;
                auto& helper = Helpers[i-1];
                for (;;)
                {
                    Platform::Semaphore_Wait(helper.Start);
                    if (!BandWorkers) return;
                    DrawBand(i);
                    Platform::Semaphore_Post(helper.Done);
                }
            });
        if (!h.Thread)
        {
            StopBands();
            return false;
        }
    }
    BandWorkers = workers;
    return true;
}

void SoftRenderer::StopBands()
{
    BandWorkers = 0;
    for (auto& h : Helpers)
    {
        if (h.Thread)
        {
            Platform::Semaphore_Post(h.Start);
            Platform::Thread_Wait(h.Thread);
            Platform::Thread_Free(h.Thread);
        }
        if (h.Start) Platform::Semaphore_Free(h.Start);
        if (h.Done) Platform::Semaphore_Free(h.Done);
        h = {};
    }
}

void SoftRenderer::DrawBand(int index)
{
    const int height = VisibleLines / BandWorkers;
    const int first = index * height;
    const int end = first + height;
    // Keep one polygon's interpolators hot. Each pixel still sees submission order.
    for (int g = 0; g < BandGroups; ++g)
    {
        u64 mask = 0;
        for (int b = first / BandHeight; b < end / BandHeight; ++b)
            mask |= PolygonBands[b][g];
        for (; mask; mask &= mask - 1)
        {
            const auto& source = PolygonList[g * 64 + __builtin_ctzll(mask)];
            Polygon* p = source.PolyData;
            RendererPolygon local = source;
            if (p->YTop < first)
            {
                // Setup uses the same fixed-point increment as repeated Step().
                SetupPolygonLeftEdge(&local, first);
                SetupPolygonRightEdge(&local, first);
            }
            const int limit = std::min(end, std::max(p->YTop + 1, p->YBottom));
            for (int y = std::max(first, p->YTop); y < limit; ++y)
                RenderPolygonScanline(&local, y);
        }
    }
}

void SoftRenderer::RenderPolygons(bool threaded, Polygon** polygons, int npolys)
{
    UseDecodedTextures = DecodedTextureCacheEnabled.load(std::memory_order_relaxed);
    if (UseDecodedTextures) TextureCache.BeginFrame();
    else TextureCache.Clear();
    const int groups = PreparePolygons(polygons, npolys);
    const int workers = RasterWorkers.load(std::memory_order_relaxed);
    bool split = groups && (workers == 2 || workers == 4);
    // The serial stencil carries state between lines, including across bands.
    for (int i = 0; split && i < npolys; ++i)
        if (polygons[i]->IsShadowMask || polygons[i]->IsShadow || polygons[i]->YTop < 0)
            split = false;
    if (split && StartBands(workers))
    {
        if (FrameskipDiagnostics::Enabled.load()) ++FrameskipDiagnostics::Parallel;
        // Resolve once before sharing immutable texels, including cache misses.
        if (UseDecodedTextures && (RenderDispCnt & 1))
            for (int g = 0; g < groups; ++g)
            {
                u64 mask = 0;
                for (const auto& band : PolygonBands) mask |= band[g];
                for (; mask; mask &= mask - 1)
                {
                    auto& rp = PolygonList[g * 64 + __builtin_ctzll(mask)];
                    auto* p = rp.PolyData;
                    if ((p->TexParam >> 26) & 7)
                    {
                        rp.DecodedTexels = AcquireDecodedTexture(p->TexParam, p->TexPalette);
                        rp.TextureResolved = true;
                    }
                }
            }
        BandGroups = groups;
        for (int i = 0; i < workers - 1; ++i)
            Platform::Semaphore_Post(Helpers[i].Start);
        DrawBand(0);
        PrevIsShadowMask = false;
        // Edge marking reads the next row. Join before crossing each boundary.
        const int height = VisibleLines / workers;
        for (int y = 0; y < VisibleLines; ++y)
        {
            if (y + 1 < VisibleLines && (y + 1) % height == 0)
                Platform::Semaphore_Wait(Helpers[(y + 1) / height - 1].Done);
            ScanlineFinalPass(y);
            if (threaded) PublishScanlines(y + 1);
        }
        return;
    }
    if (FrameskipDiagnostics::Enabled.load()) ++FrameskipDiagnostics::Serial;
    RenderScanline(0, groups);

    for (s32 y = 1; y < VisibleLines; ++y)
    {
        RenderScanline(y, groups);
        ScanlineFinalPass(y-1);

        if (threaded)
            PublishScanlines(y);
    }

    ScanlineFinalPass(VisibleLines - 1);

    if (threaded)
        PublishScanlines(VisibleLines);
}

void SoftRenderer::PublishScanlines(int count)
{
    if (TraceLines)
        FinishedNs[count-1] = std::chrono::duration_cast<std::chrono::nanoseconds>(
            FrameskipDiagnostics::Clock::now().time_since_epoch()).count();

    // One consumer. While it sleeps on a later line, group the entire
    // intervening prefix. A racing request must survive the exchange.
    int state = PublishedLines.load(std::memory_order_relaxed);
    do
    {
        if (state / RequestUnit > count) return;
    } while (!PublishedLines.compare_exchange_weak(state, count, std::memory_order_release,
                                                    std::memory_order_relaxed));
    if (state >= RequestUnit)
        Platform::Semaphore_Post(Sema_ScanlineCount);
}

void SoftRenderer::WaitForRender()
{
    if (!RenderPending) return;

    FrameskipDiagnostics::RenderTimer wait(FrameskipDiagnostics::LateRaster ? FrameskipDiagnostics::LateWaitNs : FrameskipDiagnostics::Wait3DNs);
    if (FrameskipDiagnostics::Enabled.load(std::memory_order_relaxed))
        ++FrameskipDiagnostics::Stats.joins;
    Platform::Semaphore_Wait(Sema_RenderDone);
    RenderPending = false;
}

void SoftRenderer::VCount144()
{
    WaitForRender();
    if (!FrameDeferred) return;

    FrameskipDiagnostics::SavedRaster = !FrameIdentical && (GPU::Skip3DFrame || GPU::SkipFrameDrawing);
    if (FrameskipDiagnostics::SavedRaster && FrameskipDiagnostics::Enabled.load(std::memory_order_relaxed))
    {
        FrameskipDiagnostics::Stats.bands += RasterWorkers.load(std::memory_order_relaxed);
        ++FrameskipDiagnostics::Skipped3DFrames;
        if (ReusedLines) ++FrameskipDiagnostics::Reused3DFrames;
    }
    FrameDeferred = false;
    RasterValid = FrameIdentical;
}

void SoftRenderer::ResolveDeferredFrame()
{
    if (!FrameDeferred) return;


    FrameDeferred = false;
    StartRasterization();
}

void SoftRenderer::BeginVisibleFrame()
{
    if (!FrameDeferred || !RenderThreadRunning.load(std::memory_order_relaxed)) return;
    if (FrameskipDiagnostics::Enabled.load(std::memory_order_relaxed))
        ++FrameskipDiagnostics::Stats.starts;
    ResolveDeferredFrame();
}

void SoftRenderer::SyncRenderState()
{
    if (FrameDeferred && FrameskipDiagnostics::Enabled.load(std::memory_order_relaxed))
        ++FrameskipDiagnostics::Stats.sync;
    ResolveDeferredFrame();
    WaitForRender();
    RasterValid = false;
    LastRasterAvailable = false;
    InvalidateCompressedPalettes();
    TextureCache.Clear();
}

void SoftRenderer::RenderFrame()
{
    WaitForRender();
    if (FrameDeferred)
        RasterValid = FrameIdentical;

    // Keep the line-215 texture snapshot even when rasterization is deferred.
    FrameskipDiagnostics::RenderTimer timer(FrameskipDiagnostics::Render3DNs);
    auto textureDirty = GPU::VRAMDirty_Texture.DeriveState(GPU::VRAMMap_Texture);
    auto texPalDirty = GPU::VRAMDirty_TexPal.DeriveState(GPU::VRAMMap_TexPal);

    bool textureChanged = GPU::MakeVRAMFlat_TextureCoherent(textureDirty);
    bool texPalChanged = GPU::MakeVRAMFlat_TexPalCoherent(texPalDirty);
    if (texPalChanged)
        InvalidateCompressedPalettes();
    // Both flat VRAM snapshots are coherent and the previous worker is done.
    // Conservative global invalidation also covers compressed block metadata.
    if (textureChanged || texPalChanged)
        TextureCache.Clear();

    FrameIdentical = RasterValid && !(textureChanged || texPalChanged) && RenderFrameIdentical;
    using namespace FrameskipDiagnostics;
    LateRaster = false;
    // At line 215 all visible capture reads for this frame are known.
    CaptureStreak = CaptureRows ? std::min(2u, CaptureStreak + 1) : 0;
    const bool predict = CaptureStreak == 2;
    const bool early = GPU::Experimental3DFrameskip && (GPU::PreferEarly3D || predict) &&
        RenderThreadRunning.load(std::memory_order_relaxed);
    FrameDeferred = GPU::Experimental3DFrameskip && !early;
    ReusedLines = false;
    if (FrameskipDiagnostics::Enabled.load(std::memory_order_relaxed))
    {
        Stats.identical += FrameIdentical;
        Stats.predicted += early && predict && !GPU::PreferEarly3D && !FrameIdentical;
    }
    if (early && FrameskipDiagnostics::Enabled.load(std::memory_order_relaxed))
        ++FrameskipDiagnostics::Early3DFrames;
    if (!FrameDeferred)
    {
        timer.Pause();
        StartRasterization();
        timer.Resume();
    }
}

void SoftRenderer::StartRasterization()
{
    // Callers already waited for the previous worker. Reused pixels are
    // immediately readable, so there is no scanline or completion to signal.
    if (FrameIdentical)
    {
        RasterValid = true;
        LastRasterAvailable = true;
        return;
    }

    FrameskipDiagnostics::RenderTimer timer(FrameskipDiagnostics::Render3DNs);
    if (RenderThreadRunning.load(std::memory_order_relaxed))
    {
        static const bool trace = std::getenv("MELONDS_TRACE_LINES") != nullptr;
        TraceLines = trace && FrameskipDiagnostics::Enabled.load(std::memory_order_relaxed);
        // Every registered request consumes exactly one post before returning.
        PublishedLines.store(0, std::memory_order_relaxed);
        RenderPending = true;
        Platform::Semaphore_Post(Sema_RenderStart);
    }
    else
    {
        ClearBuffers();
        RenderPolygons(false, &RenderPolygonRAM[0], RenderNumPolygons);
    }
    RasterValid = true;
    LastRasterAvailable = true;
}

void SoftRenderer::RestartFrame()
{
    // Keep any prepared frame for the next screen, or restart the
    // regular threaded renderer after a VCount write.
    WaitForRender();
    if (Threaded && !FrameDeferred)
        StartRasterization();
}

void SoftRenderer::RenderThreadFunc()
{
    for (;;)
    {
        Platform::Semaphore_Wait(Sema_RenderStart);
        if (!RenderThreadRunning) return;

        {
            FrameskipDiagnostics::RenderTimer timer(FrameskipDiagnostics::Render3DNs);
            ClearBuffers();
            RenderPolygons(true, &RenderPolygonRAM[0], RenderNumPolygons);
        }

        Platform::Semaphore_Post(Sema_RenderDone);
    }
}

void SoftRenderer::DiscardLine(int line)
{
    // No consumer reads this line. A later capture still waits in GetLine,
    // and VCount144 joins the worker before its inputs can change.
    // A later GetLine can still resolve the unchanged line-215 snapshot.
    (void)line;
}

u32* SoftRenderer::GetLine(int line)
{
    if (GPU::Experimental3DFrameskip &&
        (GPU::Skip3DFrame || GPU::SkipFrameDrawing))
    {
        const auto block = GPU::FrameSkipBlock();
        if (FrameDeferred && GPU::Skip3DFrame && LastRasterAvailable && block == GPU::SkipBlock::None)
        {
            ReusedLines = true;
            return &ColorBuffer[(line * ScanlineWidth) + FirstPixelOffset];
        }
        if (FrameDeferred || block != GPU::SkipBlock::None)
            FrameskipDiagnostics::RecordBlock(block);
    }
    if (FrameDeferred && !FrameIdentical)
        FrameskipDiagnostics::LateRaster = true;
    ResolveDeferredFrame();
    // If capture or FIFO use appears after earlier discarded lines, catch up
    // to the requested line before exposing the pixels to the 2D renderer.
    if (RenderPending && line < VisibleLines)
    {
        int ready = PublishedLines.load(std::memory_order_acquire);
        if (ready <= line)
        {
            FrameskipDiagnostics::RenderTimer wait(FrameskipDiagnostics::LateRaster ? FrameskipDiagnostics::LateWaitNs : FrameskipDiagnostics::Wait3DNs);
            auto now = []() -> long long {
                return std::chrono::duration_cast<std::chrono::nanoseconds>(
                    FrameskipDiagnostics::Clock::now().time_since_epoch()).count();
            };
            const auto start = TraceLines ? now() : 0;
            bool slept = false;
            for (int i = 0; i < 32 && ready <= line; ++i)
                ready = PublishedLines.load(std::memory_order_acquire);
            while (ready <= line)
            {
                if (!PublishedLines.compare_exchange_weak(ready, ready + (line+1)*RequestUnit,
                        std::memory_order_acq_rel, std::memory_order_acquire))
                    continue;
                if (FrameskipDiagnostics::Enabled.load(std::memory_order_relaxed))
                    ++FrameskipDiagnostics::Stats.lineWaits;
                Platform::Semaphore_Wait(Sema_ScanlineCount);
                slept = true;
                ready = PublishedLines.load(std::memory_order_acquire);
            }
            if (TraceLines)
            {
                const auto end = now();
                wait.Pause();
                const auto data = std::max(0LL, FinishedNs[line] - start);
                fprintf(stderr, "line_wait y=%d semaphore=%d data_ns=%lld sync_ns=%lld total_ns=%lld\n",
                        line, int(slept), data, end-start-data, end-start);
                wait.Resume();
            }
        }
    }

    return &ColorBuffer[(line * ScanlineWidth) + FirstPixelOffset];
}

}
