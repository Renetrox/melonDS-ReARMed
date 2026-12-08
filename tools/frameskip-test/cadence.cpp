#include <cassert>
#include "../../src/FrameskipCadence.h"
int main()
{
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
