#pragma once

// Linux test builds only. Measure one hot region per pass to avoid
// charging decoder timer overhead to the mixer or SPU.
#ifdef MELONDS_AUDIO_PROFILE
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cstdint>
namespace AudioProfile {
enum Region { Spu, Channels, Decode, Transfer, Read, Count };
inline const char* names[] = {"spu", "channels", "decode", "transfer", "read"};
inline uint64_t total[Count], calls[Count], sampled[Count];
inline unsigned mode = [] {
    const char* value = std::getenv("MELONDS_AUDIO_PROFILE");
    return value ? unsigned(std::atoi(value)) : 0u;
}();
inline uint64_t now()
{
    timespec t;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t)) std::abort();
    return uint64_t(t.tv_sec)*1000000000 + t.tv_nsec;
}
template<Region R> struct Timer {
    uint64_t start = 0;
    Timer()
    {
        if (R < Transfer && mode != R) return;
        // Prime stride avoids always selecting the same one of 16 channels.
        if (++calls[R] % (R < Transfer ? 31 : 1) == 0)
            start = now();
    }
    ~Timer() { stop(); }
    void stop()
    {
        if (!start) return;
        total[R] += now() - start;
        ++sampled[R];
        start = 0;
    }
};
inline void report()
{
    uint64_t cost = 0;
    for (int i = 0; i < 10000; ++i) {
        auto start = now();
        cost += now() - start;
    }
    for (unsigned i = 0; i < Count; ++i) {
        if (sampled[i]) {
            double ns = (double(total[i])/sampled[i] - cost/10000.0)*calls[i];
            dprintf(2, "audio_ns %s %.0f calls %llu sampled %llu raw_ns %llu clock_ns %.2f\n",
                names[i], ns, (unsigned long long)calls[i], (unsigned long long)sampled[i],
                (unsigned long long)total[i], cost/10000.0);
        }
        total[i] = calls[i] = sampled[i] = 0;
    }
}
}
#define AUDIO_TIMER(region) AudioProfile::Timer<AudioProfile::region> timer##region
#define AUDIO_STOP(region) timer##region.stop()
#else
#define AUDIO_STOP(region) ((void)0)
#define AUDIO_TIMER(region) ((void)0)
#endif
