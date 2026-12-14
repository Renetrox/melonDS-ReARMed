// SPDX-License-Identifier: GPL-3.0-or-later
#include "GPU3D_TextureCache.h"
#include <cassert>
using GPU3D::DecodedTextureCache;

int main()
{
    DecodedTextureCache cache;
    using R = DecodedTextureCache::Result;
    R result;
    unsigned calls = 0;
    const auto decode = [&](unsigned x, unsigned y, unsigned width)
    { ++calls; return x + y * width; };
    const unsigned param = 3u << 26;
    auto a = cache.Acquire(param, 1, decode, result);
    assert(a && result == R::Decoded && calls == 64 && a[63] == 63);
    auto b = cache.Acquire(param | (15u << 16) | (3u << 30), 1, decode, result);
    assert(a == b && result == R::Hit && calls == 64);
    assert(cache.Acquire(param, 2, decode, result) && result == R::Decoded);
    assert(cache.Acquire(param | (1u << 29), 1, decode, result) && result == R::Decoded);
    assert(!cache.Acquire(0, 0, decode, result) && result == R::Fallback);
    assert(!cache.Acquire(param | (7u << 20) | (7u << 23), 0, decode, result));
    cache.Clear();
    for (unsigned i = 0; i < DecodedTextureCache::MaxEntries; ++i)
        assert(cache.Acquire(param, i, decode, result));
    assert(!cache.Acquire(param, 129, decode, result));
    assert(cache.Acquire(param, 0, decode, result) && result == R::Hit);
    cache.BeginFrame();
    assert(cache.Acquire(param, 129, decode, result) && result == R::Decoded);
    cache.Clear();
    const unsigned large = param | (5u << 20) | (5u << 23);
    for (unsigned i = 0; i < DecodedTextureCache::BudgetBytes / (65536 * 4); ++i)
        assert(cache.Acquire(large, i, decode, result));
    assert(!cache.Acquire(large, 999, decode, result));
    cache.BeginFrame();
    assert(cache.Acquire(large, 999, decode, result) && result == R::Decoded);
}
