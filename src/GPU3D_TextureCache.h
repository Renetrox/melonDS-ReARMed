// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>

namespace GPU3D
{
// The emulation thread changes this option; the worker samples it once per job.
inline std::atomic<bool> DecodedTextureCacheEnabled{false};

// Full decoded color16/alpha5 textures, bounded in both slots and bytes.
// Entries are never evicted while a raster job can hold a pointer to one.
class DecodedTextureCache
{
public:
    static constexpr std::size_t MaxEntries = 128;
    static constexpr std::size_t MaxTexels = 65536;
    static constexpr std::size_t BudgetBytes = 8 * 1024 * 1024;
    enum class Result { Hit, Decoded, Fallback };

    static std::uint64_t Key(std::uint32_t param, std::uint32_t palette)
    {
        // Base, dimensions, format, color-zero transparency. Wrap/flip and
        // coordinate transform affect sampling, not the decoded texel array.
        return (std::uint64_t(palette) << 32) | (param & 0x3FF0FFFFu);
    }

    void Clear()
    {
        for (auto& entry : Entries)
            entry.Pixels.reset();
        Count = Bytes = 0;
        Exhausted = false;
    }

    void BeginFrame()
    {
        if (Exhausted) Clear();
    }

    template<typename Decode>
    const std::uint32_t* Acquire(std::uint32_t param, std::uint32_t palette,
                                Decode decode, Result& result)
    {
        const auto key = Key(param, palette);
        for (std::size_t i = 0; i < Count; ++i)
        {
            if (Entries[i].Key == key)
            {
                result = Result::Hit;
                return Entries[i].Pixels.get();
            }
        }
        result = Result::Fallback;
        const unsigned width = 8u << ((param >> 20) & 7);
        const unsigned height = 8u << ((param >> 23) & 7);
        const std::size_t texels = std::size_t(width) * height;
        const std::size_t bytes = texels * sizeof(std::uint32_t);
        if (((param >> 26) & 7) == 0 || texels > MaxTexels)
            return nullptr;
        if (Count == MaxEntries || bytes > BudgetBytes - Bytes)
        {
            Exhausted = true;
            return nullptr;
        }
        auto pixels = std::unique_ptr<std::uint32_t[]>(new (std::nothrow) std::uint32_t[texels]);
        if (!pixels) return nullptr;
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < width; ++x)
                pixels[y * width + x] = decode(x, y, width);
        auto& entry = Entries[Count++];
        entry.Key = key;
        entry.Pixels = std::move(pixels);
        Bytes += bytes;
        result = Result::Decoded;
        return entry.Pixels.get();
    }

private:
    struct Entry
    {
        std::uint64_t Key = 0;
        std::unique_ptr<std::uint32_t[]> Pixels;
    };
    std::array<Entry, MaxEntries> Entries{};
    std::size_t Count = 0, Bytes = 0;
    bool Exhausted = false;
};
}
