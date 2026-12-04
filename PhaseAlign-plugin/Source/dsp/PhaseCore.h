// =====================================================================================================
//  PhaseCore.h  -  PHASE ALIGN: the correlation (phase) reading of a stereo-image processor, plus a
//  phase rotator of -180 .. +180 degrees on the right channel, to phase-align two channels.
//
//  Plain C++17, header only, no framework.  -DPA_REAL=float for single precision (Daisy / Raspberry Pi).
//
//  PHASE ROTATOR   A constant phase shift (the same angle at every frequency) is NOT a delay.  It is made
//                  with two all-pass chains whose outputs are 90 degrees apart (a Hilbert pair, 14 poles,
//                  within 0.1 degree from 20 Hz to 20 kHz):    R' = cos(p) * a(R) - sin(p) * b(R).
//                  The left channel goes through chain 'a' only, so L and R' differ by exactly p, and
//                  there is no latency and no pre-ringing.  p = +-180 is a plain polarity flip.
//                  Positive p = the right channel leads the left.
//  PHASE READING   Like the EDISON meter: the correlation of L and R, shown as an angle 0 .. 180 degrees
//                  (0 = identical / mono, 90 = no common content, 180 = identical but inverted),
//                  independent of level (synchronous-rectifier style: sum(LR) / sqrt(sum(LL) * sum(RR))).
// =====================================================================================================
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "PhaseCoefs.h"

#ifndef PA_REAL
#define PA_REAL double
#endif

namespace pa
{
using Real = PA_REAL;
constexpr double kPi = 3.14159265358979323846;

class Chain      // N first-order all-passes in z^-2:  (c - z^-2) / (1 - c z^-2)
{
public:
    void set (const double* c, int n) { N = n; for (int i = 0; i < n; ++i) k[i] = c[i]; }
    void clear() { for (auto& s : st) s = {}; }
    double run (double x)
    {
        for (int i = 0; i < N; ++i)
        {
            const double y = k[i] * (x + st[i].y2) - st[i].x2;
            st[i].x2 = st[i].x1;  st[i].x1 = x;  st[i].y2 = st[i].y1;  st[i].y1 = y;
            x = y;
        }
        return x;
    }
private:
    struct S { double x1 = 0, x2 = 0, y1 = 0, y2 = 0; };
    S st[coefs::kMaxN];
    double k[coefs::kMaxN] = {};
    int N = 0;
};

class PhaseAlign
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        const coefs::Set& s = coefs::pick (sr);
        chA.set (s.a, s.n);  chB.set (s.b, s.n);  chL.set (s.a, s.n);
        smooth = 1.0 - std::exp (-1.0 / (0.020 * sr));
        corrK = std::exp (-1.0 / (0.300 * sr));
        peakK = std::exp (-1.0 / (0.300 * sr));
        reset();
    }
    void reset()
    {
        chA.clear();  chB.clear();  chL.clear();  rPrev = 0;
        sLL = sRR = sLR = 0;  pk[0] = pk[1] = pk[2] = pk[3] = 0;
        curDeg = tgtDeg;  setAngle (curDeg);
    }
    // degrees, clamped to -180 .. +180 ; bypass = the EDISON IN/OUT switch (out of circuit: inputs pass and are read)
    void setParams (double degrees, bool bypassed)
    {
        tgtDeg = std::min (180.0, std::max (-180.0, degrees));
        byp = bypassed;
    }

    // in-place processing is allowed
    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const double l = (double) inL[i], r = (double) inR[i];
            curDeg += (tgtDeg - curDeg) * smooth;
            if (std::fabs (tgtDeg - curDeg) < 1e-6) curDeg = tgtDeg;
            setAngle (curDeg);

            // every chain always runs, so switching the bypass never glitches the filter state
            const double la = chL.run (l);                       // left: chain a only
            const double ra = chA.run (r);                       // right: chain a ...
            const double rb = chB.run (rPrev);  rPrev = r;       // ... and chain b (one sample later, 90 degrees behind a)
            double ol = la, orr = cs * ra - sn * rb;
            if (byp) { ol = l;  orr = r; }

            meter (l, r, ol, orr);
            outL[i] = (Real) ol;  outR[i] = (Real) orr;
        }
    }

    // ---- readings (any thread; written by process) ----
    double angleDeg() const   // 0 .. 180, from the correlation of what the meter listens to
    {
        const double d = std::sqrt (sLL * sRR);
        if (d < 1e-10) return lastAngle;
        const double r = std::min (1.0, std::max (-1.0, sLR / d));
        lastAngle = std::acos (r) * 180.0 / kPi;
        return lastAngle;
    }
    double correlation() const
    {
        const double d = std::sqrt (sLL * sRR);
        return d < 1e-10 ? 1.0 : std::min (1.0, std::max (-1.0, sLR / d));
    }
    bool signalPresent() const { return std::sqrt (sLL * sRR) > 1e-10; }
    double peakIn (int ch) const { return pk[ch]; }
    double peakOut (int ch) const { return pk[2 + ch]; }
    double currentDeg() const { return curDeg; }

private:
    void setAngle (double d) { const double r = d * kPi / 180.0;  cs = std::cos (r);  sn = std::sin (r); }

    void meter (double l, double r, double ol, double orr)
    {
        // the reading follows the signal the unit is delivering (IN: the inputs, as the EDISON in bypass)
        const double ml = byp ? l : ol, mr = byp ? r : orr;
        sLL = sLL * corrK + (1.0 - corrK) * ml * ml;
        sRR = sRR * corrK + (1.0 - corrK) * mr * mr;
        sLR = sLR * corrK + (1.0 - corrK) * ml * mr;
        const double v[4] = { std::fabs (l), std::fabs (r), std::fabs (ol), std::fabs (orr) };
        for (int k = 0; k < 4; ++k) pk[k] = v[k] > pk[k] ? v[k] : pk[k] * peakK;
    }

    double sr = 48000, smooth = 0.001, corrK = 0.999, peakK = 0.999;
    Chain chA, chB, chL;
    double tgtDeg = 0, curDeg = 0, cs = 1, sn = 0, rPrev = 0;
    bool byp = false;
    double sLL = 0, sRR = 0, sLR = 0, pk[4] = {};
    mutable double lastAngle = 0;
};
} // namespace pa
