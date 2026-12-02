// =====================================================================================================
//  PcmCore.h  -  the PCM60 reverb engine.  Plain C++17, header only, no framework.
//
//  Portable on purpose: the same file is meant to run in the DAW plugin (double precision),
//  on a Raspberry Pi, and on a Daisy (compile with -DPCM_REAL=float).
//
//  What is taken from the Lexicon PCM 60 owner's manual (exactly):
//    - two programs, Room and Plate
//    - four Sizes and four Reverb Times, with the reverb time (seconds) and the pre-delay (ms)
//      from the manual's charts
//    - Bass / Treble contour rules from the Specifications page (800 Hz split, +-50 %, -25 %,
//      gentle roll-off above 2 kHz), program dependent
//    - the "vintage" switch uses the quoted reverberant-signal figures: 20 Hz - 10 kHz (+-1 dB) and
//      an 80 dB dynamic range
//  What is my own design (the manual does not describe the inside):
//    - the reverb itself: a 12 line feedback delay network with modulated delay lines, per-line
//      frequency dependent decay, input diffusion and early reflections
// =====================================================================================================
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#ifndef PCM_REAL
 #define PCM_REAL double
#endif
#ifndef PCM_LINES
 #define PCM_LINES 12            // 8 is lighter (small processors), 12 is lusher
#endif

namespace pcm
{
using Real = PCM_REAL;
constexpr int NLines = PCM_LINES;
static_assert (NLines >= 8 && NLines % 4 == 0, "PCM_LINES must be a multiple of 4 and at least 8");
constexpr Real Pi = (Real) 3.14159265358979323846;

enum Program { Room = 0, Plate = 1 };

// ---- the manual's charts (rows = Size small..large, columns = Reverb Time short..long) -------------
inline double rt60 (int program, int size, int time)
{
    static const double room[4][4]  = { { 0.3, 0.7, 1.1, 1.6 }, { 0.6, 1.1, 1.9, 2.6 }, { 0.7, 1.5, 2.4, 3.4 }, { 0.8, 1.6, 2.7, 3.8 } };
    static const double plate[4][4] = { { 0.2, 0.6, 1.1, 1.6 }, { 0.4, 0.9, 1.7, 2.7 }, { 0.6, 1.4, 2.6, 4.0 }, { 0.7, 1.5, 2.9, 4.5 } };
    size = std::min (std::max (size, 0), 3);  time = std::min (std::max (time, 0), 3);
    return program == Plate ? plate[size][time] : room[size][time];
}

inline double preDelayMs (int program, int size)
{
    static const double room[4]  = { 6.0, 9.0, 16.0, 37.0 };
    static const double plate[4] = { 1.0, 2.0, 7.0, 46.0 };
    size = std::min (std::max (size, 0), 3);
    return program == Plate ? plate[size] : room[size];
}

// ---- the contour rules (manual, Specifications / Frequency Contouring) ------------------------------
struct Contour { double lf; double hf; bool rolloff; };   // reverb-time factors below / above 800 Hz
inline Contour contourFor (int program, bool bass, bool treble)
{
    if (program == Plate)
    {
        if (! bass && ! treble) return { 0.50, 1.00, false };   // low-frequency time -50 %
        if (  bass && ! treble) return { 1.50, 1.00, false };   // low-frequency time +50 %
        if (! bass &&   treble) return { 1.00, 1.00, false };   // flat
        return { 1.00, 0.75, true };                             // high-frequency time -25 %, roll-off
    }
    if (! bass && ! treble) return { 1.00, 1.00, false };       // flat
    if (  bass && ! treble) return { 1.50, 1.00, false };
    if (! bass &&   treble) return { 1.00, 0.75, true };
    return { 1.50, 0.75, true };
}

// ---- the panel -------------------------------------------------------------------------------------
struct Params
{
    int program = Room;        // Room / Plate
    int size = 2;              // 0..3  (small .. large)
    int time = 1;              // 0..3  (short .. long)
    bool bass = false, treble = false;
    double mix = 0.3;          // 0 = dry .. 1 = wet
    double inDb = 0.0;         // input level
    double outDb = 0.0;        // output level
    bool bypass = false;
    bool vintage = false;      // 10 kHz reverb bandwidth, 80 dB range, almost no modulation
};

inline double tailSeconds (const Params& p)
{
    const auto c = contourFor (p.program, p.bass, p.treble);
    return rt60 (p.program, p.size, p.time) * std::max (c.lf, 1.0) * 1.5 + preDelayMs (p.program, p.size) * 0.001 + 0.2;
}

namespace detail
{
inline Real flush (Real v) { return (v < (Real) 1e-30 && v > (Real) -1e-30) ? (Real) 0 : v; }

struct Ring
{
    std::vector<Real> b;
    size_t mask = 0, w = 0;
    void init (size_t minLen)
    {
        size_t n = 16;
        while (n < minLen + 16) n <<= 1;
        b.assign (n, (Real) 0);
        mask = n - 1;
        w = 0;
    }
    void clear() { std::fill (b.begin(), b.end(), (Real) 0); w = 0; }
    inline Real at (size_t d) const { return b[(w - d) & mask]; }          // the sample written d steps ago (d >= 1, read before push)
    inline void push (Real x) { b[w] = x; w = (w + 1) & mask; }
    // fractional read, 4-point cubic (Catmull-Rom).  d >= 2.
    inline Real cubic (double d) const
    {
        const size_t i = (size_t) d;
        const Real f = (Real) (d - (double) i);
        const Real ym = at (i + 2), y0 = at (i + 1), y1 = at (i), y2 = at (i - 1);   // older .. newer
        const Real t = (Real) 1 - f;
        const Real c1 = (Real) 0.5 * (y1 - ym);
        const Real c2 = ym - (Real) 2.5 * y0 + (Real) 2 * y1 - (Real) 0.5 * y2;
        const Real c3 = (Real) 0.5 * (y2 - ym) + (Real) 1.5 * (y0 - y1);
        return ((c3 * t + c2) * t + c1) * t + y0;
    }
    inline Real linear (double d) const
    {
        const size_t i = (size_t) d;
        const Real f = (Real) (d - (double) i);
        return at (i) * ((Real) 1 - f) + at (i + 1) * f;
    }
};

struct Allpass
{
    Ring r;
    size_t len = 1;
    Real g = (Real) 0.62;
    void init (size_t n) { len = std::max<size_t> (n, 2); r.init (len + 2); }
    inline Real process (Real x)
    {
        const Real wd = r.at (len);
        const Real w = x + g * wd;
        r.push (w);
        return -g * w + wd;
    }
};

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    Real z1 = 0, z2 = 0;
    void lowpass (double fc, double q, double sr)
    {
        const double w = 2.0 * 3.14159265358979323846 * fc / sr, c = std::cos (w), s = std::sin (w), al = s / (2.0 * q);
        const double a0 = 1.0 + al;
        b0 = (1.0 - c) * 0.5 / a0;  b1 = (1.0 - c) / a0;  b2 = b0;  a1 = -2.0 * c / a0;  a2 = (1.0 - al) / a0;
    }
    void highpass (double fc, double q, double sr)
    {
        const double w = 2.0 * 3.14159265358979323846 * fc / sr, c = std::cos (w), s = std::sin (w), al = s / (2.0 * q);
        const double a0 = 1.0 + al;
        b0 = (1.0 + c) * 0.5 / a0;  b1 = -(1.0 + c) / a0;  b2 = b0;  a1 = -2.0 * c / a0;  a2 = (1.0 - al) / a0;
    }
    inline Real process (Real x)
    {
        const Real y = (Real) b0 * x + z1;
        z1 = (Real) b1 * x - (Real) a1 * y + z2;
        z2 = (Real) b2 * x - (Real) a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
};

// per-line frequency dependent decay.  Two Linkwitz-Riley (4th order) splits in series:
//   split 1 at 800 Hz : low band gain ga, high band gain gb   (the manual's bass / treble contour)
//   split 2 at 6.5 kHz: gain 1 below, rB above                 (natural air absorption)
// With a Linkwitz-Riley split the two bands add to an all-pass, so  |ga*LP + gb*HP| <= max(ga, gb).
// Both blocks are therefore passive and the loop can never gain energy.  Being 24 dB/octave, the split
// keeps each band's decay time clear of the other, so the chart's reverb time holds in the mid band.
struct LineFilter
{
    Biquad lpA[2], hpA[2], lpB[2], hpB[2];
    Real ga = 0, gb = 0, rB = 1;
    void design (double sr)
    {
        for (int i = 0; i < 2; ++i)
        {
            lpA[i].lowpass (800.0, 0.70710678118, sr);   hpA[i].highpass (800.0, 0.70710678118, sr);
            lpB[i].lowpass (6500.0, 0.70710678118, sr);  hpB[i].highpass (6500.0, 0.70710678118, sr);
        }
    }
    inline Real process (Real x)
    {
        const Real l = lpA[1].process (lpA[0].process (x)), h = hpA[1].process (hpA[0].process (x));
        const Real y = ga * l + gb * h;
        const Real l2 = lpB[1].process (lpB[0].process (y)), h2 = hpB[1].process (hpB[0].process (y));
        return l2 + rB * h2;
    }
    void reset()
    {
        for (int i = 0; i < 2; ++i) { lpA[i].reset(); hpA[i].reset(); lpB[i].reset(); hpB[i].reset(); }
    }
};

inline uint32_t nextRand (uint32_t& s) { s = s * 1664525u + 1013904223u; return s; }
inline double rand01 (uint32_t& s) { return (double) (nextRand (s) >> 8) / 16777216.0; }
} // namespace detail

// =====================================================================================================
class Engine
{
public:
    static constexpr int ErTaps = 12;

    void prepare (double sampleRate, int channels)
    {
        sr = sampleRate;
        nch = std::min (std::max (channels, 1), 2);
        const size_t maxLine = (size_t) (0.0797 * 1.0 * sr + 0.002 * sr) + 16;
        for (auto& l : line) l.init (maxLine);
        pre[0].init ((size_t) (0.07 * sr));  pre[1].init ((size_t) (0.07 * sr));
        er.init ((size_t) (0.13 * sr));

        // input diffusers (ms), different for the two channels
        static const double apMsL[4] = { 4.2, 6.7, 9.1, 12.3 }, apMsR[4] = { 4.7, 7.3, 8.3, 11.3 };
        for (int k = 0; k < 4; ++k)
        {
            apL[k].init ((size_t) std::lround (apMsL[k] * 0.001 * sr));
            apR[k].init ((size_t) std::lround (apMsR[k] * 0.001 * sr));
        }

        // early reflections: fixed pseudo-random pattern, times normalised 0..1 (scaled by the size)
        uint32_t seed = 0x5eed1234u;
        for (int s = 0; s < 2; ++s)
            for (int k = 0; k < ErTaps; ++k)
            {
                const double u = ((double) k + 0.15 + 0.7 * detail::rand01 (seed)) / (double) ErTaps;
                erT[s][k] = 0.06 + 0.94 * std::pow (u, 1.35);
                const double sign = (detail::nextRand (seed) & 0x10000u) ? 1.0 : -1.0;
                erG[s][k] = sign * std::pow (1.0 - 0.8 * u, 1.6) * (0.75 + 0.5 * detail::rand01 (seed));
            }
        // normalise the early reflection energy
        for (int s = 0; s < 2; ++s)
        {
            double e = 0;
            for (int k = 0; k < ErTaps; ++k) e += erG[s][k] * erG[s][k];
            const double n = 1.0 / std::sqrt (e);
            for (int k = 0; k < ErTaps; ++k) erG[s][k] *= n;
        }

        // modulation phasors
        for (int i = 0; i < NLines; ++i)
        {
            const double ph = 2.0 * 3.14159265358979323846 * (double) i / (double) NLines + 0.7 * (double) i;
            mc[i] = (Real) std::cos (ph);  ms[i] = (Real) std::sin (ph);
            const double hz = 0.11 + 0.0573 * (double) i;
            const double w = 2.0 * 3.14159265358979323846 * hz / sr;
            mcw[i] = (Real) std::cos (w);  msw[i] = (Real) std::sin (w);
        }

        // fixed taps / injection vectors
        for (int i = 0; i < NLines; ++i)
        {
            pL[i] = (i & 1) ? (Real) -1 : (Real) 1;
            pR[i] = ((i >> 1) & 1) ? (Real) -1 : (Real) 1;
        }

        // vintage reverb bandwidth: 6th order Butterworth, -1 dB at 10 kHz
        for (int c = 0; c < 2; ++c)
        {
            vint[c][0].lowpass (11200.0, 0.5176, sr);
            vint[c][1].lowpass (11200.0, 0.7071, sr);
            vint[c][2].lowpass (11200.0, 1.9319, sr);
        }
        for (auto& f : lf) f.design (sr);
        aRoll = (Real) std::exp (-2.0 * 3.14159265358979323846 * 5000.0 / sr);
        dcR = (Real) (1.0 - 2.0 * 3.14159265358979323846 * 20.0 / sr);
        kCtl = (Real) (1.0 - std::exp (-32.0 / (sr * 0.080)));
        kGain = (Real) (1.0 - std::exp (-1.0 / (sr * 0.015)));
        kByp = (Real) (1.0 - std::exp (-1.0 / (sr * 0.010)));
        maxSlew = 0.25;                      // samples per sample: how fast delay lengths may change
        reset();
        first = true;
        setParams (P);                       // safe defaults until the host sets the real ones
    }

    void reset()
    {
        for (auto& l : line) l.clear();
        for (auto& p : pre) p.clear();
        er.clear();
        for (auto& a : apL) a.r.clear();
        for (auto& a : apR) a.r.clear();
        for (auto& f : lf) f.reset();
        for (auto& c : vint) for (auto& b : c) b.reset();
        for (int c = 0; c < 2; ++c) { dcX[c] = dcY[c] = 0; rollS[c] = 0; }
        ctr = 0;
        peak = 0;
        pristine = true;
        noiseSeed = 0x2468ace1u;
    }

    void setParams (const Params& p)
    {
        P = p;
        const auto c = contourFor (p.program, p.bass, p.treble);
        tgt.rt = rt60 (p.program, p.size, p.time);
        tgt.lf = c.lf;  tgt.hf = c.hf;
        tgt.roll = c.rolloff ? 1.0 : 0.0;
        tgt.preSamples = std::max (2.5, preDelayMs (p.program, p.size) * 0.001 * sr);
        static const double roomScale[4] = { 0.28, 0.42, 0.68, 1.00 }, plateScale[4] = { 0.30, 0.38, 0.55, 0.80 };
        static const double roomEr[4] = { 8.0, 14.0, 24.0, 45.0 }, plateEr[4] = { 5.0, 6.0, 8.0, 10.0 };
        const int s = std::min (std::max (p.size, 0), 3);
        tgt.scale = p.program == Plate ? plateScale[s] : roomScale[s];
        tgt.erSpan = (p.program == Plate ? plateEr[s] : roomEr[s]) * 0.001 * sr;
        tgt.erLevel = p.program == Plate ? 0.20 : 0.50;
        tgt.air = p.program == Plate ? 0.92 : 0.78;            // natural high-frequency absorption (reverb time factor above ~6.5 kHz)
        tgt.modMs = p.vintage ? 0.03 : (p.program == Plate ? 0.55 : 0.35);
        tgt.vint = p.vintage ? 1.0 : 0.0;
        tgt.gIn = std::pow (10.0, p.inDb / 20.0);
        tgt.gOut = std::pow (10.0, p.outDb / 20.0);
        const double m = std::min (std::max (p.mix, 0.0), 1.0);
        tgt.dry = std::cos (m * 3.14159265358979323846 * 0.5);
        tgt.wet = std::sin (m * 3.14159265358979323846 * 0.5) * wetNorm (p.program, p.size, tgt.rt);
        tgt.byp = p.bypass ? 1.0 : 0.0;
        if (first || pristine) snap();           // before any audio has run: jump straight to the settings
    }

    // The wet level is kept even from setting to setting.  Measured by the test program (white noise in, mix 100 %):
    // the network's raw level rises with the reverb time (compensated by the first factor) and falls with the size
    // (the second factor).  The result is a steady wet level of about 0.6 x the input (-4.4 dB).
    static double wetNorm (int program, int size, double rt)
    {
        static const double sizeRoom[4]  = { 0.569, 0.490, 0.411, 0.357 };
        static const double sizePlate[4] = { 0.480, 0.450, 0.390, 0.330 };
        size = std::min (std::max (size, 0), 3);
        return 0.62 * std::pow (1.5 / rt, 0.35) * 0.60 / (program == Plate ? sizePlate[size] : sizeRoom[size])
               * std::sqrt ((double) NLines / 12.0);     // calibrated for 12 lines; fewer lines carry less energy per tap
    }

    // in/out: nch pointers each; in-place is allowed
    void process (const Real* const* in, Real** out, int n)
    {
        pristine = false;
        const bool two = nch > 1;
        const Real invSqrtN = (Real) (1.0 / std::sqrt ((double) NLines));
        const Real hh = (Real) (2.0 / (double) NLines);
        for (int i = 0; i < n; ++i)
        {
            if (ctr == 0) control();
            ctr = (ctr + 1) & 31;

            // smoothing
            gIn += (T.gIn - gIn) * kGain;   gOut += (T.gOut - gOut) * kGain;
            dry += (T.dry - dry) * kGain;   wet += (T.wet - wet) * kGain;
            byp += (T.byp - byp) * kByp;
            vin += (T.vint - vin) * kGain;
            rollK += (T.roll - rollK) * kGain;

            const Real xl = in[0][i];
            const Real xr = two ? in[1][i] : xl;
            const Real sl = xl * gIn, sr_ = xr * gIn;
            const Real pk = std::max (std::fabs (sl), std::fabs (sr_));
            if (pk > peak) peak = pk;

            // pre-delay (glides)
            curPre += clampd (T.preSamples - curPre, -maxSlew, maxSlew);
            const Real pl = pre[0].cubic (curPre), pr = pre[1].cubic (curPre);
            pre[0].push (sl);  pre[1].push (sr_);

            // early reflections
            const Real erIn = (pl + pr) * (Real) 0.5;
            Real eL = 0, eR = 0;
            for (int k = 0; k < ErTaps; ++k)
            {
                double dl = erT[0][k] * erSpan, dr = erT[1][k] * erSpan;
                if (! erMoving) { dl = std::floor (dl + 0.5); dr = std::floor (dr + 0.5); }
                eL += (Real) erG[0][k] * er.linear (std::max (dl, 2.0));
                eR += (Real) erG[1][k] * er.linear (std::max (dr, 2.0));
            }
            er.push (erIn);

            // input diffusion
            Real dl_ = pl, dr_ = pr;
            for (int k = 0; k < 4; ++k) { dl_ = apL[k].process (dl_); dr_ = apR[k].process (dr_); }

            // feedback delay network
            Real f[NLines];
            Real sum = 0;
            for (int k = 0; k < NLines; ++k)
            {
                curLen[k] += clampd (tgtLen[k] - curLen[k], -maxSlew, maxSlew);
                const double mod = (double) ms[k] * modSamples;
                const Real d = line[k].cubic (curLen[k] + mod);
                const Real r = lf[k].process (d);
                f[k] = r;
                sum += r;
                // advance the modulation phasor
                const Real c = mc[k], s = ms[k];
                mc[k] = c * mcw[k] - s * msw[k];
                ms[k] = s * mcw[k] + c * msw[k];
            }
            Real oL = 0, oR = 0;
            for (int k = 0; k < NLines; ++k)
            {
                const Real inj = (pL[k] * dl_ + pR[k] * dr_) * invSqrtN + (Real) 1e-20;   // tiny offset keeps the tails out of denormal numbers
                line[k].push (f[k] - hh * sum + inj);
                oL += pR[k] * f[k];
                oR += pL[k] * f[k];
            }
            oL *= invSqrtN;  oR *= invSqrtN;

            Real wl = oL + (Real) erLevel * eL * (Real) 0.7;
            Real wr = oR + (Real) erLevel * eR * (Real) 0.7;

            // treble contour roll-off (gentle, from about 2 kHz)
            rollS[0] += ((Real) 1 - aRoll) * (wl - rollS[0]);   rollS[1] += ((Real) 1 - aRoll) * (wr - rollS[1]);
            wl += (Real) rollK * (rollS[0] - wl);               wr += (Real) rollK * (rollS[1] - wr);
            rollS[0] = detail::flush (rollS[0]);                rollS[1] = detail::flush (rollS[1]);

            // vintage: 10 kHz bandwidth and an 80 dB noise floor
            if (vin > (Real) 1e-5 || T.vint > 0.0)
            {
                const Real vl = vint[0][2].process (vint[0][1].process (vint[0][0].process (wl)));
                const Real vr = vint[1][2].process (vint[1][1].process (vint[1][0].process (wr)));
                const Real nl = (Real) ((detail::rand01 (noiseSeed) * 2.0 - 1.0) * 1.7320508 * 1e-4);
                const Real nr = (Real) ((detail::rand01 (noiseSeed) * 2.0 - 1.0) * 1.7320508 * 1e-4);
                wl += (Real) vin * ((vl + nl) - wl);
                wr += (Real) vin * ((vr + nr) - wr);
            }

            // keep DC and sub-20 Hz out of the reverb
            { const Real y = wl - dcX[0] + dcR * dcY[0]; dcX[0] = wl; dcY[0] = detail::flush (y); wl = y; }
            { const Real y = wr - dcX[1] + dcR * dcY[1]; dcX[1] = wr; dcY[1] = detail::flush (y); wr = y; }

            // mix, level, bypass
            Real ol = (dry * sl + wet * wl) * gOut;
            Real orr = (dry * sr_ + wet * wr) * gOut;
            if (! two) ol = (ol + orr) * (Real) 0.7071067811865476;
            const Real b = (Real) byp;
            out[0][i] = ol + b * (xl - ol);
            if (two) out[1][i] = orr + b * (xr - orr);
        }
    }

    Real takePeak() { const Real p = peak; peak = 0; return p; }     // linear peak of the level-controlled input
    const Params& params() const { return P; }

private:
    static double clampd (double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

    struct Targets { double rt = 1.5, lf = 1, hf = 1, roll = 0, preSamples = 100, scale = 1, erSpan = 100, erLevel = 0.5, air = 0.8, modMs = 0.35,
                     vint = 0, gIn = 1, gOut = 1, dry = 0.7, wet = 0.7, byp = 0; };

    void snap()
    {
        T = tgt;
        rtS = tgt.rt;  lfS = tgt.lf;  hfS = tgt.hf;  airS = tgt.air;  scaleS = tgt.scale;
        erSpan = tgt.erSpan;  erLevel = tgt.erLevel;  modSamples = tgt.modMs * 0.001 * sr;
        curPre = tgt.preSamples;
        gIn = (Real) T.gIn;  gOut = (Real) T.gOut;  dry = (Real) T.dry;  wet = (Real) T.wet;  byp = T.byp;  vin = (Real) T.vint;  rollK = T.roll;
        static const double base[12] = { 19.3, 23.9, 28.1, 31.7, 36.3, 41.9, 46.7, 52.9, 58.3, 64.1, 71.3, 79.7 };
        for (int k = 0; k < NLines; ++k)
        {
            const double ms_ = (NLines == 12) ? base[k] : base[(k * 11) / (NLines - 1)];
            baseLenMs[k] = ms_;
            curLen[k] = tgtLen[k] = ms_ * 0.001 * sr * scaleS;
        }
        first = false;
        control();
    }

    // every 32 samples: smooth the slow parameters and recompute the per-line decay filters
    void control()
    {
        if (first) snap();
        T = tgt;
        rtS += (tgt.rt - rtS) * (double) kCtl;   lfS += (tgt.lf - lfS) * (double) kCtl;   hfS += (tgt.hf - hfS) * (double) kCtl;
        airS += (tgt.air - airS) * (double) kCtl;
        scaleS += (tgt.scale - scaleS) * (double) kCtl * 0.5;
        const double e0 = erSpan;
        erSpan += (tgt.erSpan - erSpan) * (double) kCtl;
        erMoving = std::fabs (erSpan - tgt.erSpan) > 0.02;
        (void) e0;
        erLevel += (tgt.erLevel - erLevel) * (double) kCtl;
        modSamples += (tgt.modMs * 0.001 * sr - modSamples) * (double) kCtl;
        for (int k = 0; k < NLines; ++k) tgtLen[k] = baseLenMs[k] * 0.001 * sr * tgt.scale;

        const double tLo = rtS * lfS, tMid = rtS * hfS, tAir = tMid * airS;
        for (int k = 0; k < NLines; ++k)
        {
            const double d = curLen[k] / sr;
            const double gLo = std::pow (10.0, -3.0 * d / tLo), gMid = std::pow (10.0, -3.0 * d / tMid), gAir = std::pow (10.0, -3.0 * d / tAir);
            auto& F = lf[k];
            F.ga = (Real) gLo;  F.gb = (Real) gMid;
            F.rB = (Real) std::min (1.0, gAir / gMid);
        }
        // keep the phasors on the unit circle
        for (int k = 0; k < NLines; ++k)
        {
            const Real m = (Real) 1.0 / std::sqrt (mc[k] * mc[k] + ms[k] * ms[k]);
            mc[k] *= m;  ms[k] *= m;
        }
    }

    double sr = 48000.0;
    int nch = 2;
    Params P;
    Targets tgt, T;
    bool first = true, pristine = true;
    bool erMoving = false;
    int ctr = 0;
    double maxSlew = 0.25;

    detail::Ring line[NLines], pre[2], er;
    detail::Allpass apL[4], apR[4];
    detail::LineFilter lf[NLines];
    detail::Biquad vint[2][3];
    double baseLenMs[NLines] = {}, curLen[NLines] = {}, tgtLen[NLines] = {};
    double erT[2][ErTaps] = {}, erG[2][ErTaps] = {};
    Real mc[NLines] = {}, ms[NLines] = {}, mcw[NLines] = {}, msw[NLines] = {};
    Real pL[NLines] = {}, pR[NLines] = {};

    double rtS = 1.5, lfS = 1, hfS = 1, airS = 0.8, scaleS = 1, erSpan = 100, erLevel = 0.5, modSamples = 10, curPre = 100;
    Real aRoll = 0, dcR = 1, kCtl = 0, kGain = 0, kByp = 0;
    Real gIn = 1, gOut = 1, dry = 1, wet = 0, vin = 0;
    double byp = 0, rollK = 0;
    Real rollS[2] = {}, dcX[2] = {}, dcY[2] = {};
    Real peak = 0;
    uint32_t noiseSeed = 0x2468ace1u;
};
} // namespace pcm
