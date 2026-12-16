#include <cassert>
#include "../../src/FrameskipCadence.h"
int main()
{
    FixedFrameskip fixed;
    for (unsigned limit = 0; limit <= 5; ++limit) {
        fixed.Reset();
        for (unsigned frame = 0; frame < 120; ++frame) {
            assert(fixed.ShouldSkip() == (frame % (limit + 1) != 0));
            fixed.Advance(limit);
        }
    }
    fixed.Advance(2);
    fixed.Reset();
    assert(!fixed.ShouldSkip());
    // Exercise the fixed pattern for all limits, preserving each display
    // phase in every drawn group and the original long-term skip ratio.
    for (unsigned period = 1; period <= 4; ++period)
        for (unsigned limit = 0; limit <= 5; ++limit)
        {
            fixed.Reset();
            fixed.SetPeriod(period);
            const unsigned cycle = (limit + 1) * period;
            for (unsigned offset = 0; offset < period; ++offset)
            {
                unsigned mask = 0, skips = 0;
                fixed.Reset();
                fixed.SetPeriod(period);
                for (unsigned i = 0; i < cycle * 10; ++i)
                {
                    assert(fixed.ShouldSkip() == (i % cycle >= period));
                    if (fixed.ShouldSkip()) ++skips;
                    else mask |= 1u << ((i + offset) % period);
                    fixed.Advance(limit);
                }
                assert(mask == (1u << period) - 1);
                assert(skips == limit * period * 10);
            }
        }

    fixed.Reset();
    fixed.Advance(5);
    assert(fixed.ShouldSkip());
    fixed.SetPeriod(2);
    assert(!fixed.ShouldSkip());
    fixed.Advance(5);
    fixed.SetPeriod(2); // No reset on identical period.
    assert(!fixed.ShouldSkip());
    fixed.Advance(5);
    assert(fixed.ShouldSkip());
    fixed.SetPeriod(1);
    assert(!fixed.ShouldSkip());

    DisplayPhaseHistory history;
    const auto sigA = DisplayPhaseSignature(0x820f, 0x10108, 0x10000, 0, false);
    const auto sigB = DisplayPhaseSignature(0x020f, 0x10108, 0x10000, 0, false);
    assert(sigA != sigB);
    // Unselected VRAM bank bits and disabled capture bank bits are irrelevant.
    assert(sigA == DisplayPhaseSignature(0x820f, 0xd0108, 0x10000, 0x00030000, false));
    assert(sigA != DisplayPhaseSignature(0x820f, 0x10108, 0x10000, 0x80030000, false));
    assert(DisplayPhaseSignature(0, 0, 0, 0x80010000, false) ==
           DisplayPhaseSignature(0, 0, 0, 0x00010000, true));
    for (unsigned period = 1; period <= 4; ++period)
    {
        history.Reset();
        for (unsigned i = 0; i < 64; ++i)
        {
            history.Observe(100 + i % period);
            assert(history.Period() == (i < 7 ? 1 : period));
        }
        for (unsigned i = 0; i < 16; ++i) history.Observe(200 + i);
        assert(history.Period() == 1);
        history.Reset();
        assert(history.Period() == 1);
    }
    // Simulate observation after rendering line zero and use its result
    // on the next frame, just as GPU.cpp and retro_run do.
    for (unsigned limit = 1; limit <= 5; ++limit)
    {
        fixed.Reset();
        history.Reset();
        unsigned seen = 0;
        for (unsigned frame = 0; frame < 120; ++frame)
        {
            fixed.SetPeriod(history.Period());
            if (frame >= 8 && !fixed.ShouldSkip()) seen |= 1u << (frame % 2);
            fixed.Advance(limit);
            history.Observe(frame % 2 ? sigA : sigB);
        }
        assert(seen == 3);
    }

    AdaptiveDisplayRecovery recovery;
    assert(recovery.MaySkip(1, false));
    assert(!recovery.MaySkip(2, true)); // Transition interrupts a skip run.
    recovery.Observe(false);
    assert(!recovery.MaySkip(2, false));
    recovery.Observe(false);
    assert(recovery.MaySkip(2, false));
    recovery.Observe(true);
    assert(recovery.MaySkip(2, true)); // Continue within original adaptive limit.
    recovery.Observe(false);
    assert(!recovery.MaySkip(2, false));
    recovery.Observe(false);
    assert(recovery.MaySkip(2, false));
    assert(recovery.MaySkip(1, false));
    recovery.Reset();
    assert(recovery.MaySkip(1, false));

    FrameskipCadence c;
    const double b = FrameskipCadence::BudgetMs;
    assert(!c.ShouldSkip());
    c.Observe(b + 3);
    assert(c.ShouldSkip());
    c.Observe(b - 4);
    assert(!c.ShouldSkip());
    for (int i = 0; i < 100; ++i) c.Observe(b + 10);
    assert(c.DebtMs() <= 2 * b);
    for (int i = 0; i < 10; ++i) c.Observe(b - 5);
    assert(!c.ShouldSkip());
    c.Observe(b + 4);
    c.Reset();
    assert(!c.ShouldSkip());
}
