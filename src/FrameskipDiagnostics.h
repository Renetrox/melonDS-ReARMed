#ifndef MELONDS_FRAMESKIP_DIAGNOSTICS_H
#define MELONDS_FRAMESKIP_DIAGNOSTICS_H

#include <atomic>
#include <chrono>
#include <cstdint>

namespace FrameskipDiagnostics
{
using Clock = std::chrono::steady_clock;

inline std::atomic<bool> Enabled{false};
inline unsigned Avoided2DLines = 0;
inline unsigned Skipped3DFrames = 0;
inline unsigned Blocked3DFrames = 0;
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
