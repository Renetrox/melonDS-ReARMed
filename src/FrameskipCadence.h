#ifndef MELONDS_FRAMESKIP_CADENCE_H
#define MELONDS_FRAMESKIP_CADENCE_H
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
