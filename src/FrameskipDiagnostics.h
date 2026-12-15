#ifndef MELONDS_FRAMESKIP_DIAGNOSTICS_H
#define MELONDS_FRAMESKIP_DIAGNOSTICS_H

#include "SkipBlock.h"
#include <atomic>
#include <chrono>
#include <cstdint>

namespace FrameskipDiagnostics
{
using Clock = std::chrono::steady_clock;

inline std::atomic<bool> Enabled{false};
inline std::atomic<unsigned> Parallel{0}, Serial{0};
// Emulation thread only. Prediction never authorizes dropping a capture.
inline unsigned CaptureStreak = 0, CaptureRows = 0, AvoidedThisFrame = 0;
inline bool LateRaster = false;
inline std::atomic<std::int64_t> LateWaitNs{0};
inline bool SavedRaster = false;
inline unsigned Avoided2DLines = 0;
inline unsigned Skipped3DFrames = 0;
// Written only by the emulation thread. Count at most one refusal per retro_run.
struct SkipStats
{
    unsigned requested = 0, effective = 0, bands = 0;
    unsigned blocked = 0, capture = 0, latch = 0, fifo = 0, dma = 0;
    unsigned missing = 0, sync = 0, lineWaits = 0, joins = 0, starts = 0;
    unsigned skipped2D = 0, identical = 0, predicted = 0, repeats = 0;
    unsigned rawRows = 0, compositeRows = 0, sizes[4]{};
    bool reported = false;
};
inline SkipStats Stats;
inline void RecordBlock(GPU::SkipBlock reason)
{
    if (Stats.reported || !Enabled.load(std::memory_order_relaxed)) return;
    Stats.reported = true;
    ++Stats.blocked;
    switch (reason)
    {
    case GPU::SkipBlock::Capture: ++Stats.capture; break;
    case GPU::SkipBlock::Latch: ++Stats.latch; break;
    case GPU::SkipBlock::FIFO: ++Stats.fifo; break;
    case GPU::SkipBlock::DMA: ++Stats.dma; break;
    case GPU::SkipBlock::None: ++Stats.missing; break;
    }
}
inline unsigned Reused3DFrames = 0;
inline unsigned Early3DFrames = 0;
inline std::atomic<unsigned> TextureCacheHits{0};
inline std::atomic<unsigned> TextureCacheDecodes{0};
inline std::atomic<unsigned> TextureCacheFallbacks{0};
inline std::atomic<std::int64_t> Wait3DNs{0};
inline std::atomic<std::int64_t> ARM9InterpreterNs{0};
inline std::atomic<std::int64_t> ARM7InterpreterNs{0};
inline std::atomic<std::int64_t> Render2DNs{0};
inline std::atomic<std::int64_t> Render3DNs{0};

class RenderTimer
{
public:
    explicit RenderTimer(std::atomic<std::int64_t>& total)
        : Total(total), Measuring(Enabled.load(std::memory_order_relaxed))
    {
        Resume();
    }

    ~RenderTimer()
    {
        Pause();
        if (Measuring)
            Total.fetch_add(Elapsed.count(), std::memory_order_relaxed);
    }

    void Pause()
    {
        if (Measuring)
            Elapsed += std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - Start);
    }

    void Resume()
    {
        if (Measuring)
            Start = Clock::now();
    }

private:
    std::atomic<std::int64_t>& Total;
    const bool Measuring;
    Clock::time_point Start{};
    std::chrono::nanoseconds Elapsed{};
};
}

#endif
