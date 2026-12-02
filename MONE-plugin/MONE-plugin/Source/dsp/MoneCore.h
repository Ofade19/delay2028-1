// =====================================================================================================
//  MoneCore.h  -  the M-ONE XL: two effect engines, six routings, tap tempo, bypass modes.
//  Plain C++17, header only, no framework.  Compile with -DMONE_REAL=float for single precision
//  (Daisy / Raspberry Pi) and -DMONE_LINES=8 for a lighter reverb.
// =====================================================================================================
#pragma once
#include <memory>
#include "MoneFx.h"
#include "MoneReverb.h"

namespace mone
{
// the values of one engine: the effect type and every parameter in the manual's units
struct EngineState
{
    int fx = FxOff;
    float v[MaxParams] = {};
    void setDefaults (int type)
    {
        fx = type;
        const FxInfo& I = fxInfo (type);
        for (int i = 0; i < MaxParams; ++i) v[i] = i < I.n ? (float) I.p[i].def : 0.0f;
    }
    // set one parameter by id (ignored if the effect does not have it)
    EngineState& set (Id id, double value)
    {
        const int s = fxInfo (fx).slotOf (id);
        if (s >= 0) v[s] = (float) clampParam (fxInfo (fx).p[s], value);
        return *this;
    }
    double get (Id id, double fallback = 0) const { const int s = fxInfo (fx).slotOf (id); return s >= 0 ? (double) v[s] : fallback; }
};

// everything the panel and the preset define
struct UnitParams
{
    int routing = Parallel;
    double eng2Feed = 0.5;              // 0..1, Parallel/Serial only
    EngineState e[2];
    double mix = 0.35;                  // 0..1   (front panel MIX)
    double bal = 0.0;                   // -1..1  (front panel EFFECT BAL)
    double inDb = 0.0, outDb = 0.0;
    int bypassMode = 1;                 // 0 = 0% Mix, 1 = FX Input, 2 = FX Output
    bool bypass[2] = { false, false };
    int inputMode = 0;                  // 0 = as hardware (Dual Send/Return and Parallel/Serial: L -> Eng 1, R -> Eng 2), 1 = sum to both
    double tapMs = 500.0;               // tapped quarter note
    int subdiv = 0;                     // tap subdivision, 0 = ignored
    int tapFunc = 2;                    // 0 = Eng 1, 1 = Eng 2, 2 = both
};

// ---- one engine: owns one instance of every effect family ------------------------------------------------
class Slot
{
public:
    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        for (auto& r : rv) r.prepare (sr);
        sp.prepare (sr);
        for (auto& d : dl) d.prepare (sr);
        mod.prepare (sr);  pit.prepare (sr);
        eq.prepare (sr);  dyn.prepare (sr);  trm.prepare (sr);  pha.prepare (sr);
        tmpL.assign ((size_t) maxBlock, (Real) 0);  tmpR.assign ((size_t) maxBlock, (Real) 0);
        cur = FxOff;  old = nullptr;  fadeIn = 0;  xf = 0;
    }
    void reset() { for (auto* f : all()) f->reset(); fadeIn = 0; old = nullptr; xf = 0; }

    FxBase* ptr (int fx)
    {
        switch (fx)
        {
            case Hall: case Room: case SmallRoom: case Plate1: case Plate2: case Live: case Ambience: return &rv[rvIdx];
            case Spring: return &sp;
            case Delay1: case Delay2: case PingPong: return &dl[dlIdx];
            case ChorusClassic: case Chorus4: case FlangeClassic: case Flange4: return &mod;
            case PitchDetune: case PitchShift: return &pit;
            case ParamEQ: return &eq;
            case Compressor: case Limiter: case Gate: case DeEsser: return &dyn;
            case TremoloHard: case TremoloSoft: return &trm;
            case PhaserVintage: case PhaserSmooth: return &pha;
            default: return nullptr;
        }
    }

    // select the effect; a change starts a short crossfade (the old effect is faded out if it is a different object)
    void setFx (int fx)
    {
        if (fx == cur) return;
        FxBase* o = ptr (cur);
        // two instances of the long-tail families: a change inside the family fades the old one out on the spare
        if (isReverb (cur) && isReverb (fx)) rvIdx ^= 1;
        if (isDelay (cur) && isDelay (fx)) dlIdx ^= 1;
        FxBase* n = ptr (fx);
        old = (o && o != n) ? o : nullptr;
        xf = old ? XfLen : 0;
        if (n) { n->reset(); n->configure (fx); }
        cur = fx;
        fadeIn = n ? XfLen : 0;
        needSet = true;
    }
    int current() const { return cur; }

    void set (const EngineState& s, const Tempo& t)
    {
        setFx (s.fx);
        if (auto* p = ptr (cur)) { View v; v.v = s.v; v.info = &fxInfo (cur); p->set (v, t); }
        needSet = false;
    }

    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n)
    {
        FxBase* p = ptr (cur);
        if (! p) { for (int i = 0; i < n; ++i) outL[i] = outR[i] = 0; return; }
        p->process (inL, inR, outL, outR, n);
        if (fadeIn > 0)
            for (int i = 0; i < n && fadeIn > 0; ++i, --fadeIn)
            {
                const Real g = (Real) (1.0 - (double) fadeIn / (double) XfLen);
                outL[i] *= g;  outR[i] *= g;
            }
        if (old && xf > 0)
        {
            old->process (inL, inR, tmpL.data(), tmpR.data(), n);
            for (int i = 0; i < n; ++i)
            {
                const Real g = xf > 0 ? (Real) ((double) xf / (double) XfLen) : (Real) 0;
                outL[i] += tmpL[(size_t) i] * g;  outR[i] += tmpR[(size_t) i] * g;
                if (xf > 0) --xf;
            }
            if (xf <= 0) old = nullptr;
        }
    }

    double gainReductionDb() const { return cur == Compressor || cur == Limiter || cur == Gate || cur == DeEsser ? dyn.gainReductionDb() : 0.0; }
    double tailSeconds()
    {
        const FxBase* p = ptr (cur);
        return p ? p->tailSeconds() : 0.0;
    }

private:
    static constexpr int XfLen = 256;
    static bool isReverb (int fx) { return fx >= Hall && fx <= Ambience && fx != Spring; }
    static bool isDelay (int fx) { return fx >= Delay1 && fx <= PingPong; }
    std::array<FxBase*, 13> all() { return { &rv[0], &rv[1], &sp, &dl[0], &dl[1], &mod, &pit, &eq, &dyn, &trm, &pha, &sp, &sp }; }
    double sr = 48000.0;
    Reverb rv[2];  SpringReverb sp;  DelayFx dl[2];  ModFx mod;  PitchFx pit;  EqFx eq;  DynFx dyn;  TremoloFx trm;  PhaserFx pha;
    int cur = FxOff, fadeIn = 0, xf = 0, rvIdx = 0, dlIdx = 0;
    FxBase* old = nullptr;
    bool needSet = false;
    std::vector<Real> tmpL, tmpR;
};

// ---- the unit: input -> routing -> output ------------------------------------------------------------------
class Unit
{
public:
    static constexpr int Chunk = 256;

    void prepare (double sampleRate, int maxBlock)
    {
        (void) maxBlock;
        sr = sampleRate;
        for (auto& s : slot) s.prepare (sr, Chunk);
        for (auto* b : { &x1L, &x1R, &x2L, &x2R, &y1L, &y1R, &y2L, &y2R, &xL, &xR }) b->assign ((size_t) Chunk, (Real) 0);
        kG = detail::smoothCoef (0.015, sr);
        kB = detail::smoothCoef (0.010, sr);
        applyParams (P, true);
        reset();
    }
    void reset()
    {
        for (auto& s : slot) s.reset();
        inPeak = outPeak = 0;
        first = true;
    }

    void setParams (const UnitParams& p) { P = p; applyParams (P, false); }
    const UnitParams& params() const { return P; }

    // in-place processing is allowed
    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n)
    {
        int pos = 0;
        while (pos < n)
        {
            const int m = std::min (Chunk, n - pos);
            chunk (inL + pos, inR + pos, outL + pos, outR + pos, m);
            pos += m;
        }
    }

    double gainReductionDb (int engine) const { return slot[engine].gainReductionDb(); }
    double tailSeconds() { return std::max (slot[0].tailSeconds(), slot[1].tailSeconds()) + 0.1; }
    Real takeInPeak() { const Real p = inPeak; inPeak = 0; return p; }
    Real takeOutPeak() { const Real p = outPeak; outPeak = 0; return p; }

private:
    static double bypassTarget (bool on) { return on ? 0.0 : 1.0; }

    void applyParams (const UnitParams& p, bool force)
    {
        (void) force;
        Tempo t[2];
        const double q = subdivQuarters (p.subdiv);
        if (q > 0.0)
        {
            const double ms = p.tapMs * q;
            if (p.tapFunc == 0 || p.tapFunc == 2) t[0].periodMs = ms;
            if (p.tapFunc == 1 || p.tapFunc == 2) t[1].periodMs = ms;
        }
        const bool linked = p.routing == StereoLinked;
        slot[0].set (p.e[0], t[0]);
        slot[1].set (linked ? p.e[0] : p.e[1], linked ? t[0] : t[1]);
        gIn.t = detail::dbToGain (p.inDb);  gOut.t = detail::dbToGain (p.outDb);
        const double th = detail::clampd (p.mix, 0, 1) * kPi * 0.5;
        dryT = std::cos (th);  wetT = std::sin (th);
        const double b = detail::clampd (p.bal, -1, 1);
        balT[0] = std::min (1.0, 1.0 - b);  balT[1] = std::min (1.0, 1.0 + b);
        const bool allBypassed = linked ? p.bypass[0] : (p.bypass[0] && p.bypass[1]);
        dry0 = (p.bypassMode == 0 && allBypassed);
        for (int e = 0; e < 2; ++e)
        {
            const bool by = p.bypass[e] || (linked && p.bypass[0]);
            inGateT[e] = (p.bypassMode == 1 && by) ? 0.0 : 1.0;                  // FX Input: engine input shut, tail rings out
            outGateT[e] = (p.bypassMode != 1 && by) ? 0.0 : 1.0;                 // FX Output / 0% Mix: engine output shut
        }
        feedT = detail::clampd (p.eng2Feed, 0, 1);
        if (first)
        {
            gIn.s = gIn.t;  gOut.s = gOut.t;  dry = dryT;  wet = wetT;  bal[0] = balT[0];  bal[1] = balT[1];
            for (int e = 0; e < 2; ++e) { inGate[e] = inGateT[e]; outGate[e] = outGateT[e]; }
            feed = feedT;  first = false;
        }
    }

    struct Sm { double s = 1, t = 1; };

    void chunk (const Real* inL, const Real* inR, Real* outL, Real* outR, int n)
    {
        const UnitParams& p = P;
        const int rt = p.routing;
        // 1. read the input, apply the input level and the bypass crossfades
        double pkIn = 0;
        for (int i = 0; i < n; ++i)
        {
            gIn.s += (gIn.t - gIn.s) * kG;
            xL[(size_t) i] = inL[i] * (Real) gIn.s;
            xR[(size_t) i] = inR[i] * (Real) gIn.s;
            pkIn = std::max (pkIn, std::max (std::fabs ((double) xL[(size_t) i]), std::fabs ((double) xR[(size_t) i])));
        }
        if (pkIn > inPeak) inPeak = (Real) pkIn;

        const bool sum = p.inputMode == 1;
        // 2. engine inputs
        for (int i = 0; i < n; ++i)
        {
            const size_t k = (size_t) i;
            const Real l = xL[k], r = xR[k], m = (l + r) * (Real) 0.5;
            switch (rt)
            {
                case DualSR:  case ParSerial:  { const Real a = sum ? m : l, b = sum ? m : r; x1L[k] = x1R[k] = a; x2L[k] = x2R[k] = b; break; }
                case Parallel:                   x1L[k] = x1R[k] = x2L[k] = x2R[k] = m; break;
                case Serial: case StereoLinked:  x1L[k] = l; x1R[k] = r; break;
                case DualMono:                   x1L[k] = x1R[k] = l; x2L[k] = x2R[k] = r; break;
                default: break;
            }
            // FX Input bypass: shut the engine input smoothly
            for (int e = 0; e < 2; ++e) inGate[e] += (inGateT[e] - inGate[e]) * kB;
            x1L[k] *= (Real) inGate[0];  x1R[k] *= (Real) inGate[0];
            if (rt != Serial && rt != StereoLinked) { x2L[k] *= (Real) inGate[1]; x2R[k] *= (Real) inGate[1]; }
        }

        // 3. engines
        slot[0].process (x1L.data(), x1R.data(), y1L.data(), y1R.data(), n);
        if (rt == ParSerial)
            for (int i = 0; i < n; ++i)
            {
                const size_t k = (size_t) i;
                feed += (feedT - feed) * kG;
                x2L[k] += (Real) feed * y1L[k];  x2R[k] += (Real) feed * y1R[k];
            }
        if (rt == Serial)
        {
            // MIX is the mix of Engine 1; the second engine sees the result
            for (int i = 0; i < n; ++i)
            {
                const size_t k = (size_t) i;
                dry += (dryT - dry) * kG;  wet += (wetT - wet) * kG;
                const double d = dry0 ? 1.0 : dry, w = dry0 ? 0.0 : wet;
                outGate[0] += (outGateT[0] - outGate[0]) * kB;
                const Real zl = (Real) (d * xL[k] + w * outGate[0] * y1L[k]), zr = (Real) (d * xR[k] + w * outGate[0] * y1R[k]);
                x2L[k] = zl;  x2R[k] = zr;
                inGate[1] += (inGateT[1] - inGate[1]) * kB;
                x2L[k] *= (Real) inGate[1];  x2R[k] *= (Real) inGate[1];
                y1L[k] = zl;  y1R[k] = zr;                      // keep the post-Engine-1 signal for the dry-around-Engine-2 path
            }
        }
        if (rt != StereoLinked) slot[1].process (x2L.data(), x2R.data(), y2L.data(), y2R.data(), n);

        // 4. mix
        double pkOut = 0;
        for (int i = 0; i < n; ++i)
        {
            const size_t k = (size_t) i;
            bal[0] += (balT[0] - bal[0]) * kG;  bal[1] += (balT[1] - bal[1]) * kG;
            for (int e = 0; e < 2; ++e) outGate[e] += (outGateT[e] - outGate[e]) * kB;
            gOut.s += (gOut.t - gOut.s) * kG;
            Real ol, orr;
            if (rt == Serial)
            {
                // y1 = signal after Engine 1 (dry around Engine 2); y2 = Engine 2 output
                ol  = (Real) (bal[0] * y1L[k] + bal[1] * outGate[1] * y2L[k]);
                orr = (Real) (bal[0] * y1R[k] + bal[1] * outGate[1] * y2R[k]);
            }
            else
            {
                dry += (dryT - dry) * kG;  wet += (wetT - wet) * kG;
                const double d = dry0 ? 1.0 : dry, w = dry0 ? 0.0 : wet;
                Real wl, wr, dl = xL[k], dr = xR[k];
                if (rt == StereoLinked) { wl = y1L[k] * (Real) outGate[0]; wr = y1R[k] * (Real) outGate[0]; }
                else if (rt == DualMono)
                {
                    wl = (Real) (bal[0] * outGate[0]) * (y1L[k] + y1R[k]) * (Real) 0.70710678;
                    wr = (Real) (bal[1] * outGate[1]) * (y2L[k] + y2R[k]) * (Real) 0.70710678;
                }
                else
                {
                    wl = (Real) (bal[0] * outGate[0]) * y1L[k] + (Real) (bal[1] * outGate[1]) * y2L[k];
                    wr = (Real) (bal[0] * outGate[0]) * y1R[k] + (Real) (bal[1] * outGate[1]) * y2R[k];
                    if (rt == DualSR || rt == ParSerial) { dl = dr = (xL[k] + xR[k]) * (Real) 0.5; }    // dry is passed in mono
                }
                ol = (Real) d * dl + (Real) w * wl;
                orr = (Real) d * dr + (Real) w * wr;
            }
            ol *= (Real) gOut.s;  orr *= (Real) gOut.s;
            pkOut = std::max (pkOut, std::max (std::fabs ((double) ol), std::fabs ((double) orr)));
            outL[i] = ol;  outR[i] = orr;
        }
        if (pkOut > outPeak) outPeak = (Real) pkOut;
    }

    double sr = 48000.0, kG = 0.001, kB = 0.001;
    UnitParams P;
    Slot slot[2];
    std::vector<Real> x1L, x1R, x2L, x2R, y1L, y1R, y2L, y2R, xL, xR;
    Sm gIn, gOut;
    double dry = 0.7, wet = 0.7, dryT = 0.7, wetT = 0.7, bal[2] = { 1, 1 }, balT[2] = { 1, 1 }, feed = 0.5, feedT = 0.5;
    double inGate[2] = { 1, 1 }, inGateT[2] = { 1, 1 }, outGate[2] = { 1, 1 }, outGateT[2] = { 1, 1 };
    bool dry0 = false, first = true;
    Real inPeak = 0, outPeak = 0;
};
} // namespace mone
