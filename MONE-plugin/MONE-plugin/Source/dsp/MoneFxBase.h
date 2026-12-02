// =====================================================================================================
//  MoneFxBase.h  -  common interface of every effect block (one block runs in each of the two engines)
// =====================================================================================================
#pragma once
#include "MoneDetail.h"
#include "MoneParams.h"

namespace mone
{
// read-only view of one engine's parameter values, in the units printed in the manual
struct View
{
    const float* v = nullptr;
    const FxInfo* info = nullptr;
    double get (Id id, double fallback) const
    {
        const int s = info ? info->slotOf (id) : -1;
        return s >= 0 ? (double) v[s] : fallback;
    }
};

// tempo handed to an effect by the tap function (0 = not tapped, use the effect's own time)
struct Tempo { double periodMs = 0.0; };

class FxBase
{
public:
    virtual ~FxBase() = default;
    virtual void prepare (double sampleRate) = 0;
    virtual void reset() = 0;
    virtual void configure (int fxType) { (void) fxType; }
    virtual void set (const View& v, const Tempo& t) = 0;
    // stereo in, stereo out (never in place).  Output is the effect signal only (dry is mixed outside).
    virtual void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n) = 0;
    virtual double gainReductionDb() const { return 0.0; }
    virtual double tailSeconds() const { return 0.0; }
};
} // namespace mone
