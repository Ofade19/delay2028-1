// =====================================================================================================
//  RmxCore.h  -  RMS AMX1600: a digital reverberation system after the AMS RMX 16 (User Manual, Issue 3).
//
//  Plain C++17, header only, no framework.  Compile with -DRMX_REAL=float for single precision
//  (Daisy / Raspberry Pi).  Mono in (a stereo input is summed), true stereo out, 100 % wet (as the unit).
//
//  The nine factory programs and the nine bar-code programs are named and controlled as in the manual:
//  program, pre-delay, decay time (0.0 - 9.9 s), low and high decay filters (-9 .. +9 / -9 .. 0).
//  The reverb algorithms themselves were never published, so they are my own reconstruction
//  (feedback delay networks, early reflections, gates), built to fit each program's description.
// =====================================================================================================
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#ifndef RMX_REAL
#define RMX_REAL double
#endif

namespace rmx
{
using Real = RMX_REAL;
constexpr double kPi = 3.14159265358979323846;
constexpr int kNumPrograms = 18;

enum Kind { kReverb, kChorus, kEcho, kNonlin, kReverse, kDelay, kFreeze, kImage };

struct ProgInfo
{
    const char* name;
    Kind kind;
    int maxPre;            // ms
    int preStep;           // nudge step, ms
    bool lo, hi;           // are the decay filters available?
    double defDecay;
    int defPre, defHi;
};

// 1 - 9 the factory programs (Appendix B), 10 - 18 the bar-code programs (Appendix E)
inline const ProgInfo& info (int prog)
{
    static const ProgInfo t[kNumPrograms] = {
        { "AMBIENCE",  kReverb,  200, 10, true,  true,  2.0,   0,  0 },
        { "ROOM A1",   kReverb,  300, 10, false, true,  1.0,   0, -7 },
        { "HALL C1",   kReverb,  300, 10, true,  true,  2.5,   0,  0 },
        { "PLATE A1",  kReverb,  300, 10, true,  true,  2.0,   0,  0 },
        { "HALL B3",   kReverb,  300, 10, true,  true,  2.5,   0,  0 },
        { "CHORUS",    kChorus,   50,  1, false, true,  3.0,  20,  0 },
        { "ECHO",      kEcho,   1200, 10, true,  true,  3.0, 300,  0 },
        { "NONLIN 2",  kNonlin,  100, 10, false, true,  3.0,   0,  0 },
        { "REVERSE 1", kReverse, 300, 10, false, false, 4.0,   0,  0 },
        { "DELAY",     kDelay,  1630, 10, true,  true,  2.0, 200,  0 },
        { "FREEZE",    kFreeze,    0, 10, false, false, 0.0,   0,  0 },
        { "HALL A1",   kReverb,  300, 10, false, true,  2.5,   0,  0 },
        { "NONLIN 1",  kNonlin,  100, 10, false, false, 3.0,   0,  0 },
        { "IMAGE P1",  kImage,   100, 10, false, true,  3.0,   0,  0 },
        { "PLATE B1",  kReverb,  300, 10, true,  true,  2.0,   0,  0 },
        { "REVERSE 2", kReverse, 300, 10, false, true,  4.0,   0,  0 },
        { "ROOM A0",   kReverb,  300, 10, false, true,  1.0,   0, -7 },
        { "ROOM B1",   kReverb,  300, 10, false, true,  3.0,   0,  0 },
    };
    return t[std::min (std::max (prog, 1), kNumPrograms) - 1];
}

inline int maxPreFor (int prog, int ab) { return (info (prog).kind == kEcho && ab == 1) ? 400 : info (prog).maxPre; }   // Echo B: 400 ms

struct Params
{
    int program = 1;
    double pre[2]   = { 0, 0 };          // ms        (index 1 = output B of ECHO only)
    double decay[2] = { 2.0, 2.0 };      // 0.0 - 9.9
    int lo[2] = { 0, 0 };                // -9 .. +9
    int hi[2] = { 0, 0 };                // -9 .. 0
    int mon = 0;                         // two-character programs: 0 = both (1 left, 2 right), 1 = output 1 only, 2 = output 2 only
};

inline double clampd (double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Appendix C: the high-frequency decay setting -> the frequency at which the decay time is halved
inline double hiFreq (int h)
{
    static const double t[10] = { 18000, 15000, 10000, 8000, 6500, 5000, 3500, 2000, 1500, 1000 };
    return t[std::min (std::max (-h, 0), 9)];
}
// Appendix C: the low-frequency setting scales the decay time at 350 Hz from 1/4 (-9) to x4 (+9)
inline double loFactor (int l) { return std::pow (4.0, clampd ((double) l, -9.0, 9.0) / 9.0); }

// ---- little building blocks ------------------------------------------------------------------------------
class Delay
{
public:
    void init (double maxSamples)
    {
        int n = 64;  while ((double) n < maxSamples + 8.0) n <<= 1;
        buf.assign ((size_t) n, (Real) 0);  mask = n - 1;  w = 0;
    }
    void clear() { std::fill (buf.begin(), buf.end(), (Real) 0);  w = 0; }
    void push (Real x) { buf[(size_t) w] = x;  w = (w + 1) & mask; }
    // read d samples behind the newest pushed sample (d >= 1; d = 1 is the last pushed)
    Real read (double d) const
    {
        const int i = (int) d;  const double f = d - (double) i;
        const Real a = buf[(size_t) ((w - i) & mask)], b = buf[(size_t) ((w - i - 1) & mask)];
        return (Real) ((double) a * (1.0 - f) + (double) b * f);
    }
    Real readInt (int d) const { return buf[(size_t) ((w - d) & mask)]; }
private:
    std::vector<Real> buf;
    int mask = 63, w = 0;
};

struct OnePole       // lowpass, unity DC gain
{
    double a = 0, z = 0;
    void setFreq (double f, double sr) { a = (f >= 0.45 * sr) ? 0.0 : std::exp (-2.0 * kPi * f / sr); }
    double run (double x) { z = (1.0 - a) * x + a * z;  return z; }
    void clear() { z = 0; }
};

// a gate / swell envelope that follows the input level
struct Gate
{
    double level = 0, env = 0, hold = 0, t = 0, quiet = 0;
    bool open = false;
    void reset() { level = env = hold = t = 0;  quiet = 1e9;  open = false; }
    // returns true on a new trigger
    bool detect (double x, double sr)
    {
        level = std::max (std::fabs (x), level * std::exp (-1.0 / (0.020 * sr)));
        const bool above = level > 0.01;
        bool trig = false;
        if (above) { if (quiet > 0.060 * sr) trig = true;  quiet = 0;  hold = holdSamples; }
        else quiet += 1.0;
        return trig;
    }
    double holdSamples = 0;
};

// ---- the feedback delay network used for all reverberant programs -------------------------------------------
struct FdnCfg { double len[8]; double er, erTime, diff, mod; };

inline const FdnCfg& cfgFor (int prog)
{
    static const FdnCfg amb   = { { 23.3, 29.7, 37.1, 41.9, 47.3, 53.9, 61.3, 67.7 }, 0.00, 0.0, 0.62, 0.25 };
    static const FdnCfg roomA = { { 11.3, 14.9, 17.7, 21.1, 24.7, 29.3, 33.1, 37.9 }, 0.60, 0.5, 0.15, 0.00 };
    static const FdnCfg roomB = { { 13.7, 17.9, 21.3, 25.3, 29.9, 35.1, 39.7, 45.5 }, 0.40, 0.4, 0.55, 0.10 };
    static const FdnCfg hallC = { { 31.7, 39.3, 47.9, 56.3, 64.9, 73.7, 83.1, 91.9 }, 0.95, 1.0, 0.45, 0.20 };
    static const FdnCfg hallB = { { 33.1, 41.3, 49.3, 57.7, 66.1, 75.9, 85.7, 93.1 }, 0.35, 1.0, 0.55, 0.25 };
    static const FdnCfg hallA = { { 29.3, 37.9, 45.1, 53.3, 61.7, 71.3, 79.9, 87.7 }, 0.60, 0.9, 0.20, 0.00 };
    static const FdnCfg plateA= { { 13.1, 17.3, 21.9, 26.3, 31.7, 37.1, 42.9, 49.3 }, 0.00, 0.0, 0.72, 0.35 };
    static const FdnCfg plateB= { { 11.3, 15.1, 19.7, 24.1, 29.3, 34.9, 40.1, 46.7 }, 0.00, 0.0, 0.70, 0.40 };
    static const FdnCfg dense = { { 17.3, 21.1, 25.9, 31.3, 37.7, 43.1, 49.7, 57.3 }, 0.55, 0.7, 0.65, 0.20 };   // gates, swells, freeze
    switch (prog)
    {
        case 1: case 11:  return amb;
        case 2: case 17:  return roomA;
        case 3:           return hallC;
        case 4:           return plateA;
        case 5:           return hallB;
        case 12:          return hallA;
        case 15:          return plateB;
        case 18:          return roomB;
        default:          return dense;
    }
}

class Fdn
{
public:
    static constexpr int N = 8;
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (int i = 0; i < N; ++i) line[i].init (0.200 * sr);
        const double dl[4] = { 5.3, 7.9, 11.3, 13.7 };
        for (int k = 0; k < 4; ++k) { apLen[k] = std::max (2, (int) std::lround (dl[k] * 0.001 * sr));  ap[k].init ((double) apLen[k] + 4); }
        erLine.init (0.200 * sr);
        lowK = 1.0 - std::exp (-2.0 * kPi * 350.0 / sr);
        clear();
    }
    void clear()
    {
        for (int i = 0; i < N; ++i) { line[i].clear();  lowband[i] = hf[i] = 0;  phase[i] = 0.137 * i; }
        for (int k = 0; k < 4; ++k) ap[k].clear();
        erLine.clear();
    }
    void configure (const FdnCfg& c, double lenScale)
    {
        cfg = c;
        for (int i = 0; i < N; ++i) lens[i] = std::max (4.0, c.len[i] * lenScale * 0.001 * sr);
        diff = c.diff;
        erScale = std::max (0.1, c.erTime);
    }
    // rt60 in seconds; lo / hi are the decay filter settings; flat = ignore the filters
    void setDecay (double rt60, int lo, int hi, bool flat = false)
    {
        const double c = std::cos (2.0 * kPi * hiFreq (flat ? 0 : hi) / sr);
        const bool noHi = flat || hi >= 0 || hiFreq (hi) >= 0.45 * sr;
        const double lf = flat ? 1.0 : loFactor (lo);
        for (int i = 0; i < N; ++i)
        {
            const double d = lens[i] / sr;
            double g  = std::pow (10.0, -3.0 * d / rt60);
            double gl = std::pow (10.0, -3.0 * d / (rt60 * lf));
            g = std::min (g, 0.99999);  gl = std::min (gl, 0.99999);
            gMid[i] = g;  gLow[i] = gl;
            if (noHi || g > 0.999999) pLp[i] = 0.0;
            else
            {
                const double g2 = g * g, b = 1.0 - g2 * c;
                const double disc = std::max (0.0, b * b - (1.0 - g2) * (1.0 - g2));
                pLp[i] = std::min (0.98, std::max (0.0, (b - std::sqrt (disc)) / (1.0 - g2)));
            }
        }
    }
    void process (double in, double& oL, double& oR)
    {
        // input diffusion
        double x = in;
        for (int k = 0; k < 4; ++k)
        {
            const double dly = (double) ap[k].readInt (apLen[k]);
            const double y = -diff * x + dly;
            ap[k].push ((Real) (x + diff * y));
            x = y;
        }
        double y[N], f[N], sum = 0;
        for (int i = 0; i < N; ++i)
        {
            phase[i] += rate[i] / sr;  if (phase[i] >= 1.0) phase[i] -= 1.0;
            const double md = cfg.mod * 0.001 * sr * std::sin (2.0 * kPi * phase[i]);
            y[i] = (double) line[i].read (lens[i] + md);
            lowband[i] += lowK * (y[i] - lowband[i]);
            const double v = (y[i] - lowband[i]) * gMid[i] + lowband[i] * gLow[i];
            hf[i] = (1.0 - pLp[i]) * v + pLp[i] * hf[i];
            f[i] = hf[i];  sum += f[i];
        }
        const double k2 = 2.0 / (double) N;
        double aL = 0, aR = 0;
        static const double cl[N] = { 1, 1, -1, -1, 1, 1, -1, -1 }, cr[N] = { 1, -1, 1, -1, 1, -1, 1, -1 };
        for (int i = 0; i < N; ++i)
        {
            line[i].push ((Real) (0.5 * x + f[i] - k2 * sum));
            aL += y[i] * cl[i];  aR += y[i] * cr[i];
        }
        oL = aL * 0.35;  oR = aR * 0.35;
    }
    // early reflections from the (pre-delayed) input
    void pushEr (double x) { erLine.push ((Real) x); }
    void earlyOut (double& eL, double& eR) const
    {
        double l = 0, r = 0;
        for (int k = 0; k < 8; ++k)
        {
            const double g = std::pow (0.88, (double) k) * ((k & 1) ? -0.7 : 0.7);
            const double tl = (4.1 + 7.3 * k + 0.6 * k * k) * erScale, tr = (5.7 + 8.1 * k + 0.5 * k * k) * erScale;
            l += g * (double) erLine.read (std::max (1.0, tl * 0.001 * sr));
            r += g * (double) erLine.read (std::max (1.0, tr * 0.001 * sr));
        }
        eL = l;  eR = r;
    }
    double erGain() const { return cfg.er; }
private:
    double sr = 48000, lowK = 0.04, diff = 0.5, erScale = 1;
    FdnCfg cfg {};
    Delay line[N], ap[4], erLine;
    int apLen[4] = {};
    double lens[N] = {}, gMid[N] = {}, gLow[N] = {}, pLp[N] = {}, lowband[N] = {}, hf[N] = {}, phase[N] = {};
    const double rate[N] = { 0.31, 0.37, 0.43, 0.47, 0.53, 0.59, 0.61, 0.67 };
};

// ---- the whole unit ----------------------------------------------------------------------------------------
class Rmx
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        fdn.prepare (sr);
        pre.init (1.70 * sr);
        chorus.init (0.40 * sr);
        echoA.init (1.30 * sr);  echoB.init (0.50 * sr);
        dly.init (1.75 * sr);
        smoothCoef = 1.0 - std::exp (-1.0 / (0.050 * sr));
        fadeLen = std::max (16.0, 0.012 * sr);
        reset();
        setParams (P, true);
    }
    void reset()
    {
        fdn.clear();  pre.clear();  chorus.clear();  echoA.clear();  echoB.clear();  dly.clear();
        gate.reset();  rev = 1e9;  muteGain = 1.0;  fading = false;  rising = false;
        for (auto& s : lpS) s.clear();
        for (int k = 0; k < 4; ++k) { fbLp[k].clear();  fbLow[k] = 0; }
        frozen = false;  imageT = 0;
        for (int v = 0; v < 5; ++v) { cph[v] = 0.173 * v;  cNoise[v] = 0;  cTarget[v] = 0; }
    }
    void setParams (const Params& p, bool jump = false)
    {
        Params q = p;
        q.program = std::min (std::max (p.program, 1), kNumPrograms);
        for (int a = 0; a < 2; ++a)
        {
            q.pre[a] = clampd (p.pre[a], 0.0, (double) maxPreFor (q.program, a));
            q.decay[a] = clampd (p.decay[a], 0.0, 9.9);
            q.lo[a] = std::min (std::max (p.lo[a], -9), 9);
            q.hi[a] = std::min (std::max (p.hi[a], -9), 0);
        }
        if (jump || ! started)
        {
            P = q;  curProgram = q.program;  applyProgram();
            curPre[0] = q.pre[0] * 0.001 * sr;  curPre[1] = q.pre[1] * 0.001 * sr;
            started = true;  fading = rising = false;  muteGain = 1.0;
            updateDecay();
            return;
        }
        const bool progChange = q.program != curProgram;
        P = q;
        if (progChange && ! fading) { fading = true;  rising = false; }
        updateDecay();
    }

    // inR may be nullptr.  In-place processing is allowed.
    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const double x = inR ? 0.5 * ((double) inL[i] + (double) inR[i]) : (double) inL[i];
            for (int a = 0; a < 2; ++a) curPre[a] += (P.pre[a] * 0.001 * sr - curPre[a]) * smoothCoef;
            double l = 0, r = 0;
            runProgram (x, l, r);

            // muting while the basic program changes ('memory flush-out' is not output, as on the unit)
            if (fading)
            {
                muteGain -= 1.0 / fadeLen;
                if (muteGain <= 0.0)
                {
                    muteGain = 0.0;  fading = false;  rising = true;
                    curProgram = P.program;  applyProgram();  updateDecay();
                }
            }
            else if (rising) { muteGain += 1.0 / fadeLen;  if (muteGain >= 1.0) { muteGain = 1.0;  rising = false; } }
            l *= muteGain;  r *= muteGain;

            const double pk = std::max (std::fabs (l), std::fabs (r));
            if (pk > 1.0) overflow = (int) (0.5 * sr);   else if (overflow > 0) --overflow;
            if (! (pk < 1e6)) { l = r = 0; fdn.clear(); }                   // never let a runaway reach the output
            outL[i] = (Real) l;  outR[i] = (Real) r;
        }
    }
    bool overflowing() const { return overflow > 0; }
    int currentProgram() const { return curProgram; }
    double tailSeconds() const { return 12.0; }

private:
    // ---- per sample, per program kind
    void runProgram (double x, double& oL, double& oR)
    {
        const ProgInfo& pi = info (curProgram);
        switch (pi.kind)
        {
            case kReverb:
            {
                const double xd = preRead (x, 0);
                double fl, fr, el, er;
                fdn.process (xd, fl, fr);
                fdn.pushEr (xd);
                if (fdn.erGain() > 0) { fdn.earlyOut (el, er); fl += el * fdn.erGain();  fr += er * fdn.erGain(); }
                if (curProgram == 2) { fl = lpS[0].run (fl);  fr = lpS[1].run (fr); }       // ROOM A1: the very top end restrained (A0 is the original)
                oL = fl;  oR = fr;
                break;
            }
            case kFreeze:
            {
                double in = 0;
                if (freezeMode == 0) in = x; else if (freezeMode == 1) in = x * 0.6;
                double fl, fr;  fdn.process (in, fl, fr);
                oL = fl;  oR = fr;
                break;
            }
            case kNonlin: case kImage: case kReverse:
            {
                const double xd = preRead (x, 0);
                double fl, fr, el, er;
                fdn.process (xd, fl, fr);
                fdn.pushEr (xd);
                fdn.earlyOut (el, er);
                const double e = envelope (x, pi.kind);
                if (pi.kind == kImage)
                {
                    const double m = lpS[0].run (0.7 * (fl + fr)) * e;
                    const double a = clampd (imageT / std::max (1.0, imageLen), 0.0, 1.0) * 0.5 * kPi;
                    oL = m * std::cos (a);  oR = m * std::sin (a);
                    imageT += 1.0;
                }
                else if (curProgram == 9 || curProgram == 13)            // two outputs of separate character: 1 diffuse, 2 discrete
                {
                    const double o1 = 0.7 * (fl + fr) * e, o2 = 0.9 * (el + er) * e;
                    oL = P.mon == 2 ? o2 : o1;  oR = P.mon == 1 ? o1 : o2;
                }
                else { oL = lpS[0].run (fl * e);  oR = lpS[1].run (fr * e); }
                break;
            }
            case kChorus: runChorus (x, oL, oR); break;
            case kEcho:   runEcho (x, oL, oR); break;
            case kDelay:  runDelay (x, oL, oR); break;
        }
    }
    double preRead (double x, int a)
    {
        pre.push ((Real) x);
        const double d = curPre[a];
        if (d < 1.0) return x * (1.0 - d) + (double) pre.readInt (1) * d;
        return (double) pre.read (d);
    }
    // gate (NONLIN, IMAGE) and swell (REVERSE) envelope
    double envelope (double x, Kind k)
    {
        const bool trig = gate.detect (x, sr);
        if (k == kReverse)
        {
            if (trig) rev = 0;
            double e = 0;
            if (rev < revLen) { const double u = rev / revLen;  e = u * u; }
            else if (rev < revLen + 0.004 * sr) e = 0;
            rev += 1.0;
            return e;
        }
        if (trig) imageT = 0;
        const double target = (gate.hold > 0) ? 1.0 : 0.0;
        if (gate.hold > 0) gate.hold -= 1.0;
        const double c = target > gate.env ? 1.0 - std::exp (-1.0 / (0.001 * sr)) : 1.0 - std::exp (-1.0 / (0.025 * sr));
        gate.env += (target - gate.env) * c;
        return gate.env;
    }
    void runChorus (double x, double& oL, double& oR)
    {
        chorus.push ((Real) x);
        const double sep = curPre[0];                                    // voice separation (the PREDELAY control)
        const double depth = (P.decay[0] / 9.9) * 0.004 * sr;           // randomising depth (the DECAY control)
        double l = 0, r = 0;
        static const double pan[5] = { -1.0, -0.5, 0.0, 0.5, 1.0 };
        for (int v = 0; v < 5; ++v)
        {
            cph[v] += (0.35 + 0.17 * v) / sr;
            if (cph[v] >= 1.0) { cph[v] -= 1.0;  cTarget[v] = rndNext() ; }
            cNoise[v] += (cTarget[v] - cNoise[v]) * (1.0 - std::exp (-1.0 / (0.25 * sr)));
            const double d = std::max (1.0, sep * (double) (v + 1) + 1.0 + depth * cNoise[v]);
            double s = (double) chorus.read (d);
            s = lpS[v].run (s);
            const double a = (pan[v] + 1.0) * 0.25 * kPi;
            l += s * std::cos (a);  r += s * std::sin (a);
        }
        oL = l * 0.45;  oR = r * 0.45;
    }
    void runEcho (double x, double& oL, double& oR)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            Delay& d = ch == 0 ? echoA : echoB;
            const double maxD = (ch == 0 ? 1.2 : 0.4) * sr;
            const double D = clampd (std::max (1.0, curPre[ch]), 1.0, maxD);
            const double y = (double) d.read (D);
            double fb = clampd (P.decay[ch] / 9.9, 0.0, 1.0) * 0.95;
            const double lf = loFactor (P.lo[ch]);
            fbLow[ch] += lowKe * (y - fbLow[ch]);
            double v = (y - fbLow[ch]) + fbLow[ch] * std::min (lf, 0.98 / std::max (fb, 1e-6));
            v = fbLp[ch].run (v) * fb;
            d.push ((Real) (x + v));
            (ch == 0 ? oL : oR) = y;
        }
    }
    void runDelay (double x, double& oL, double& oR)
    {
        const double D = clampd (std::max (1.0, curPre[0]), 1.0, 1.65 * sr);
        const double y = (double) dly.read (D);
        const double fb = clampd (P.decay[0] / 9.9, 0.0, 1.0) * 0.95;
        fbLow[2] += lowKe * (y - fbLow[2]);
        double v = (y - fbLow[2]) + fbLow[2] * std::min (loFactor (P.lo[0]), 0.98 / std::max (fb, 1e-6));
        v = fbLp[2].run (v) * fb;
        dly.push ((Real) (x + v));
        oL = x;  oR = y;                                                  // output 1 straight through, the delay on output 2
    }
    double rndNext() { seed = seed * 1664525u + 1013904223u;  return ((double) (seed >> 8) / 8388608.0) - 1.0; }

    // ---- program set-up
    void applyProgram()
    {
        const ProgInfo& pi = info (curProgram);
        fdn.clear();  pre.clear();  chorus.clear();  echoA.clear();  echoB.clear();  dly.clear();
        gate.reset();  rev = 1e9;  imageT = 0;  frozen = false;
        for (auto& s : lpS) s.clear();
        for (int k = 0; k < 4; ++k) { fbLp[k].clear();  fbLow[k] = 0; }
        lowKe = 1.0 - std::exp (-2.0 * kPi * 350.0 / sr);
        if (pi.kind == kReverb || pi.kind == kNonlin || pi.kind == kImage || pi.kind == kReverse || pi.kind == kFreeze)
            fdn.configure (cfgFor (curProgram), curProgram == 18 ? 1.0 : 1.0);
    }
    void updateDecay()
    {
        const int p = curProgram;
        const ProgInfo& pi = info (p);
        const double dec = P.decay[0];
        const int lo = P.lo[0], hi = pi.hi ? P.hi[0] : 0;
        switch (pi.kind)
        {
            case kReverb:
                if (p == 18)                                      // ROOM B1: constant diffusion, decay up to ~0.7 s; DECAY changes the size
                {
                    const double u = dec / 9.9;
                    fdn.configure (cfgFor (18), 0.4 + 1.0 * u);
                    fdn.setDecay (0.15 + 0.55 * u, 0, hi);
                }
                else if (p == 1 && dec >= 9.85 && lo == 0 && hi == 0) fdn.setDecay (1e7, 0, 0, true);    // AMBIENCE 9.9: almost infinite decay
                else fdn.setDecay (std::max (0.05, dec), pi.lo ? lo : 0, hi);
                break;
            case kFreeze:
                if (dec < 0.05) { freezeMode = 3;  fdn.setDecay (0.25, 0, 0, true); }          // 0.0 clear
                else if (dec < 0.15) { freezeMode = 0;  fdn.setDecay (1e7, 0, 0, true); }      // 0.1 freeze / add
                else { freezeMode = 2;  fdn.setDecay (1e7, 0, 0, true); }                      // above 0.2 freeze / mute input
                if (freezeMode == 3) freezeMode = 0;                                           // clear: input accepted, the reverb dies away
                break;
            case kNonlin: case kImage: case kReverse:
                fdn.setDecay (1.0, 0, 0, true);
                gate.holdSamples = (0.03 + dec * 0.09) * sr;
                imageLen = (0.05 + dec / 9.9 * 0.55) * sr;
                revLen = (0.10 + dec * 0.12) * sr;
                if (pi.hi) for (int c = 0; c < 2; ++c) lpS[c].setFreq (hiFreq (P.hi[0]), sr);
                break;
            case kChorus:
                for (int v = 0; v < 5; ++v) lpS[v].setFreq (hiFreq (P.hi[0]), sr);
                break;
            case kEcho:
                for (int c = 0; c < 2; ++c) fbLp[c].setFreq (hiFreq (P.hi[c]), sr);
                break;
            case kDelay:
                fbLp[2].setFreq (hiFreq (P.hi[0]), sr);
                break;
        }
        if (p == 2) lpS[0].setFreq (9000.0, sr), lpS[1].setFreq (9000.0, sr);
    }

    double sr = 48000, smoothCoef = 0.001, fadeLen = 600, lowKe = 0.04;
    Params P;
    int curProgram = 1, freezeMode = 0, overflow = 0;
    bool started = false, fading = false, rising = false, frozen = false;
    double muteGain = 1.0, curPre[2] = {}, rev = 1e9, revLen = 1000, imageT = 0, imageLen = 1000;
    Fdn fdn;
    Delay pre, chorus, echoA, echoB, dly;
    Gate gate;
    OnePole lpS[5], fbLp[4];
    double fbLow[4] = {}, cph[5] = {}, cNoise[5] = {}, cTarget[5] = {};
    uint32_t seed = 12345u;
};
} // namespace rmx
