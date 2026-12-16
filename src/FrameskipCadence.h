#ifndef MELONDS_FRAMESKIP_CADENCE_H
#define MELONDS_FRAMESKIP_CADENCE_H
#include <cstdint>

// Observe structural display choices, not animation/scroll/brightness.
// Capture is sampled at visible line zero, including on omitted frames.
inline std::uint32_t DisplayPhaseSignature(std::uint32_t power, std::uint32_t a,
                                           std::uint32_t b, std::uint32_t cap,
                                           bool latched)
{
    const auto modeA = (a >> 16) & 3u;
    const auto bankA = modeA == 2 ? (a >> 18) & 3u : 0u;
    const auto capture = (latched || (cap >> 31)) ? 1u + ((cap >> 16) & 3u) : 0u;
    return ((power >> 15) & 1u) | (modeA << 1) | (bankA << 3) |
           (((b >> 16) & 1u) << 5) | (unsigned((a & 0x108u) == 0x108u) << 6) |
           (((a >> 7) & 1u) << 7) | (((b >> 7) & 1u) << 8) | (capture << 9);
}

class DisplayPhaseHistory
{
    static constexpr unsigned Size = 8;
    std::uint32_t history[Size]{};
    unsigned next = 0, count = 0, period = 1;
public:
    void Reset() { next = count = 0; period = 1; }
    unsigned Period() const { return period; }

    void Observe(std::uint32_t signature)
    {
        history[next] = signature;
        next = (next + 1) % Size;
        if (count < Size) ++count;
        period = 1;
        if (count != Size) return;

        // The oldest sample is at next. Require two complete cycles of
        // the smallest candidate period, and agreement across the window.
        for (unsigned p = 1; p <= Size / 2; ++p)
        {
            bool matches = true;
            for (unsigned i = p; i < Size; ++i)
                if (history[(next + i) % Size] != history[(next + i - p) % Size])
                {
                    matches = false;
                    break;
                }
            if (matches) { period = p; return; }
        }
    }
};

// A normal game retains the original cadence. With alternating screens,
// draw one complete period, then omit limit periods (same average ratio).
// Advance even if capture forces a redraw; restart with a draw on changes.
class FixedFrameskip
{
    unsigned phase = 0, period = 1;
public:
    void Reset() { phase = 0; period = 1; }
    void SetPeriod(unsigned value)
    {
        if (value == 0 || value > 4) value = 1;
        if (period != value) { period = value; phase = 0; }
    }
    bool ShouldSkip() const { return phase >= period; }
    void Advance(unsigned limit)
    {
        phase = phase + 1 >= (limit + 1) * period ? 0 : phase + 1;
    }
};

// Adaptive retains its current limit in individual frames, but after a
// skip run, allow each display phase to be drawn before another skip run.
class AdaptiveDisplayRecovery
{
    unsigned period = 1, drawn = 0;
public:
    void Reset() { period = 1; drawn = 0; }
    bool MaySkip(unsigned value, bool wasSkipping)
    {
        if (value != period)
        {
            period = value;
            drawn = 0;
            if (period > 1) return false;
        }
        return period == 1 || wasSkipping || drawn >= period;
    }
    void Observe(bool skipped)
    {
        if (skipped) drawn = 0;
        else if (drawn < period) ++drawn;
    }
};

// Every emulated frame contributes to bounded debt, including skipped frames.
class FrameskipCadence
{
public:
    static constexpr double BudgetMs = 1000.0 * 560190.0 / (32.0 * 1024.0 * 1024.0);
    void Reset() { Debt = 0; }
    void Observe(double elapsedMs)
    {
        Debt += elapsedMs - BudgetMs;
        if (Debt < 0) Debt = 0;
        if (Debt > 2 * BudgetMs) Debt = 2 * BudgetMs;
    }
    bool ShouldSkip() const { return Debt > 1.5; }
    double DebtMs() const { return Debt; }
private:
    double Debt = 0;
};
#endif
