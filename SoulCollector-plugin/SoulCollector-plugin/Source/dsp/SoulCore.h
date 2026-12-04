// =====================================================================================================
//  SoulCore.h  -  SOUL COLLECTOR: a three-tap short delay (L, C, R), mono in, stereo out.
//
//  Plain C++17, header only, no framework.  Compile with -DSC_REAL=float for single precision
//  (Daisy / Raspberry Pi).  Everything that decides what the three taps do (times, pans, modulation)
//  is in derive(), a pure function, so the plugin window, the tests and a hardware port all use the same rules.
//
//  THE RULES (as specified)
//    C time      = quarter-note ms / 8 = 7500 / BPM.  While it is over 80 ms, all three times are halved.
//    C pan = 0   : L = 1.5 x C, R = 2 x C (the same as a pan just off center).   L pan = -W, R pan = +W   (W = 10, 20 or 30, the width switch)
//    C pan < 0   : L = 1.5 x C (shorter, same side as the pan),  R = 2 x C (longer)
//                  L pan = 1.5 x Cpan,  R pan = 1.5 x W + 0.375 x Cpan
//    C pan > 0   : R = 1.5 x C (shorter, same side as the pan),  L = 2 x C (longer)
//                  R pan = 1.5 x Cpan,  L pan = -1.5 x W + 0.375 x Cpan
//    Modulation  : the knobs set the C tap.  Pan left:  R = x1.05, L = x0.95 (rate and depth).
//                  Pan right: L = x1.05, R = x0.95.   Pan center: L = x0.95, R = x1.05.
//    All pans are limited to -100 .. +100.  |C pan| <= 1 counts as center (the knob snaps there).
// =====================================================================================================
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#ifndef SC_REAL
#define SC_REAL double
#endif

namespace sc
{
using Real = SC_REAL;
constexpr double kPi = 3.14159265358979323846;

constexpr double kMinBpm = 30.0, kMaxBpm = 300.0;
constexpr double kHalveAbove = 80.0;            // ms: if C is longer than this, all three times are halved
constexpr double kCenterZone = 1.0;             // |C pan| <= this is the center state
constexpr double kMaxModDepthMs = 5.0;          // the depth knob's top, for the C tap
constexpr double kMaxDelayMs = 2.0 * kHalveAbove + 2.0 * kMaxModDepthMs * 1.05 + 4.0;     // longest possible read position

struct Params
{
    double bpm = 120.0;          // the tempo to use (the plugin picks host or manual before calling)
    double cPan = 0.0;           // -100 .. +100
    int width = 1;               // 0, 1, 2  ->  W = 10, 20, 30
    double balance = 35.0;       // 0 .. 100 %   (0 = dry only, 100 = the three delays only)
    double rate = 0.6;           // Hz, the C tap's LFO
    double depth = 1.5;          // ms (peak), the C tap's LFO
};

inline double widthValue (int w) { return w <= 0 ? 10.0 : (w == 1 ? 20.0 : 30.0); }

struct Derived
{
    double timeMs[3];            // L, C, R  (before modulation)
    double pan[3];               // L, C, R  (-100 .. +100)
    double rate[3];              // Hz
    double depth[3];             // ms
    bool center;
    double cMs;                  // C time after the halving rule
    int halvings;
};

inline double clampd (double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

inline Derived derive (const Params& p)
{
    Derived d {};
    const double bpm = clampd (p.bpm, kMinBpm, kMaxBpm);
    double C = 7500.0 / bpm;
    int h = 0;
    while (C > kHalveAbove && h < 8) { C *= 0.5; ++h; }
    d.cMs = C;  d.halvings = h;

    const double pan = clampd (p.cPan, -100.0, 100.0);
    const double W = widthValue (p.width);
    d.center = std::fabs (pan) <= kCenterZone;

    double fL, fR;                                        // modulation factors of the L and R taps
    if (d.center)
    {
        d.timeMs[0] = 1.5 * C;  d.timeMs[2] = 2.0 * C;          // times as if the pan were just left of center; the pans stay at the width setting
        d.pan[0] = -W;          d.pan[2] = W;
        fL = 0.95;  fR = 1.05;
    }
    else if (pan < 0.0)
    {
        d.timeMs[0] = 1.5 * C;  d.timeMs[2] = 2.0 * C;
        d.pan[0] = 1.5 * pan;   d.pan[2] = 1.5 * W + 0.375 * pan;
        fL = 0.95;  fR = 1.05;
    }
    else
    {
        d.timeMs[0] = 2.0 * C;  d.timeMs[2] = 1.5 * C;
        d.pan[2] = 1.5 * pan;   d.pan[0] = -1.5 * W + 0.375 * pan;
        fL = 1.05;  fR = 0.95;
    }
    d.timeMs[1] = C;
    d.pan[1] = pan;
    d.pan[0] = clampd (d.pan[0], -100.0, 100.0);
    d.pan[2] = clampd (d.pan[2], -100.0, 100.0);

    d.rate[1] = p.rate;   d.rate[0] = p.rate * fL;   d.rate[2] = p.rate * fR;
    d.depth[1] = p.depth; d.depth[0] = p.depth * fL; d.depth[2] = p.depth * fR;
    return d;
}

// ---- the engine --------------------------------------------------------------------------------------------
class SoulCollector
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        const int need = (int) std::ceil (kMaxDelayMs * 0.001 * sr) + 16;
        int n = 64;  while (n < need) n <<= 1;
        buf.assign ((size_t) n, (Real) 0);
        mask = n - 1;
        for (int k = -2; k <= 3; ++k)                          // 6-point Lagrange: denominators
        {
            double den = 1.0;
            for (int j = -2; j <= 3; ++j) if (j != k) den *= (double) (k - j);
            lagDen[k + 2] = den;
        }
        timeCoef = 1.0 - std::exp (-1.0 / (0.040 * sr));      // delay time glide: 40 ms
        panCoef  = 1.0 - std::exp (-1.0 / (0.020 * sr));      // pan glide: 20 ms
        gainCoef = 1.0 - std::exp (-1.0 / (0.010 * sr));      // balance glide: 10 ms
        modCoef  = 1.0 - std::exp (-1.0 / (0.030 * sr));      // depth glide: 30 ms
        reset();
        setParams (P, true);
    }

    void reset()
    {
        std::fill (buf.begin(), buf.end(), (Real) 0);
        wpos = 0;
        for (int t = 0; t < 3; ++t) phase[t] = 0.0;
    }

    void setParams (const Params& p, bool jump = false)
    {
        P = p;
        const Derived d = derive (p);
        for (int t = 0; t < 3; ++t) { tgtTime[t] = d.timeMs[t]; tgtPan[t] = d.pan[t]; tgtRate[t] = d.rate[t]; tgtDepth[t] = d.depth[t]; }
        const double b = clampd (p.balance, 0.0, 100.0) * 0.01 * (kPi * 0.5);
        tgtDry = std::cos (b);  tgtWet = std::sin (b);
        if (jump || ! started)
        {
            for (int t = 0; t < 3; ++t) { curTime[t] = tgtTime[t]; curPan[t] = tgtPan[t]; curDepth[t] = tgtDepth[t]; }
            for (int t = 0; t < 3; ++t) { liveMs[t] = curTime[t]; livePan[t] = curPan[t]; }
            curDry = tgtDry;  curWet = tgtWet;
            started = true;
        }
    }

    // inR may be nullptr (mono input).  In-place processing is allowed.
    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n)
    {
        const double msToSamples = sr * 0.001;
        for (int i = 0; i < n; ++i)
        {
            const Real x = inR ? (Real) 0.5 * (inL[i] + inR[i]) : inL[i];
            buf[(size_t) wpos] = x;

            curDry += (tgtDry - curDry) * gainCoef;
            curWet += (tgtWet - curWet) * gainCoef;

            double accL = 0.0, accR = 0.0;
            for (int t = 0; t < 3; ++t)
            {
                curTime[t]  += (tgtTime[t]  - curTime[t])  * timeCoef;
                curPan[t]   += (tgtPan[t]   - curPan[t])   * panCoef;
                curDepth[t] += (tgtDepth[t] - curDepth[t]) * modCoef;
                phase[t] += tgtRate[t] / sr;
                if (phase[t] >= 1.0) phase[t] -= std::floor (phase[t]);
                liveMs[t] = curTime[t] + curDepth[t] * std::sin (2.0 * kPi * phase[t]);

                const double v = readTap (liveMs[t] * msToSamples);
                const double a = (curPan[t] + 100.0) * (0.5 * kPi * 0.005);        // 0 .. pi/2
                accL += v * std::cos (a);
                accR += v * std::sin (a);
            }
            const double dry = (double) x * curDry * kCenter;
            const double wet = curWet * kTapGain;
            outL[i] = (Real) (dry + wet * accL);
            outR[i] = (Real) (dry + wet * accR);

            wpos = (wpos + 1) & mask;
        }
        for (int t = 0; t < 3; ++t) livePan[t] = curPan[t];
    }

    // what the displays show: the delay time of each tap right now, including the modulation
    double liveTimeMs (int tap) const { return liveMs[tap]; }
    double livePanValue (int tap) const { return livePan[tap]; }
    double tailSeconds() const { return (kMaxDelayMs + 5.0) * 0.001; }

    // 6-point Lagrange read of the delay line at 'delaySamples' behind the newest sample (exposed for the tests)
    double readTap (double delaySamples) const
    {
        const double pos = (double) wpos - delaySamples;
        const double fl = std::floor (pos);
        const double t = pos - fl;
        const int i0 = (int) fl;
        double acc = 0.0;
        for (int k = -2; k <= 3; ++k)
        {
            double num = 1.0;
            for (int j = -2; j <= 3; ++j) if (j != k) num *= (t - (double) j);
            acc += (double) buf[(size_t) ((i0 + k) & mask)] * (num / lagDen[k + 2]);
        }
        return acc;
    }

private:
    static constexpr double kCenter = 0.70710678118654752;       // a mono dry signal in the center of the stereo field
    static constexpr double kTapGain = 0.57735026918962576;      // 1 / sqrt (3): three taps add up to about unity

    Params P;
    double sr = 48000.0;
    std::vector<Real> buf;
    int mask = 0, wpos = 0;
    double lagDen[6] = {};
    double timeCoef = 0, panCoef = 0, gainCoef = 0, modCoef = 0;
    double tgtTime[3] = {}, tgtPan[3] = {}, tgtRate[3] = {}, tgtDepth[3] = {};
    double curTime[3] = {}, curPan[3] = {}, curDepth[3] = {};
    double phase[3] = {};
    double liveMs[3] = {}, livePan[3] = {};
    double tgtDry = 1, tgtWet = 0, curDry = 1, curWet = 0;
    bool started = false;
};
} // namespace sc
