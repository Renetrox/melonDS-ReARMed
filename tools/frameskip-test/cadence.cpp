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
