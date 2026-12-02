// =====================================================================================================
//  MoneDetail.h  -  small DSP building blocks shared by all M-ONE effects.  Plain C++17, no framework.
// =====================================================================================================
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#ifndef MONE_REAL
 #define MONE_REAL double          // use float on a Daisy / Raspberry Pi
#endif
#ifndef MONE_LINES
 #define MONE_LINES 12             // reverb feedback lines: 12 = lush, 8 = lighter (small processors)
#endif

namespace mone
{
using Real = MONE_REAL;
constexpr int NLines = MONE_LINES;
static_assert (NLines >= 8 && NLines % 4 == 0, "MONE_LINES must be a multiple of 4 and at least 8");
constexpr double kPi = 3.14159265358979323846;

namespace detail
{
inline double clampd (double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline Real flush (Real v) { return (v < (Real) 1e-30 && v > (Real) -1e-30) ? (Real) 0 : v; }
inline double dbToGain (double db) { return std::pow (10.0, db / 20.0); }
inline double gainToDb (double g) { return 20.0 * std::log10 (std::max (g, 1e-12)); }
inline double lerp (double a, double b, double t) { return a + (b - a) * t; }

inline uint32_t nextRand (uint32_t& s) { s = s * 1664525u + 1013904223u; return s; }
inline double rand01 (uint32_t& s) { return (double) (nextRand (s) >> 8) / 16777216.0; }

// one-pole smoothing coefficient for a time constant
inline double smoothCoef (double seconds, double rate) { return 1.0 - std::exp (-1.0 / std::max (seconds * rate, 1e-9)); }

// ---- circular buffer with integer and cubic reads ----------------------------------------------------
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
    inline Real at (size_t d) const { return b[(w - d) & mask]; }           // sample written d steps ago (d >= 1) - read before push
    inline void push (Real x) { b[w] = x; w = (w + 1) & mask; }
    inline Real cubic (double d) const                                       // 4-point Catmull-Rom, d >= 2
    {
        const size_t i = (size_t) d;
        const Real f = (Real) (d - (double) i);
        const Real ym = at (i + 2), y0 = at (i + 1), y1 = at (i), y2 = at (i - 1);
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

// ---- RBJ biquad, transposed direct form II -------------------------------------------------------------
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    Real z1 = 0, z2 = 0;
    void setRaw (double B0, double B1, double B2, double A0, double A1, double A2)
    {
        b0 = B0 / A0;  b1 = B1 / A0;  b2 = B2 / A0;  a1 = A1 / A0;  a2 = A2 / A0;
    }
    void lowpass (double fc, double q, double sr)
    {
        fc = clampd (fc, 5.0, sr * 0.499);
        const double w = 2.0 * kPi * fc / sr, c = std::cos (w), s = std::sin (w), al = s / (2.0 * q);
        setRaw ((1 - c) * 0.5, 1 - c, (1 - c) * 0.5, 1 + al, -2 * c, 1 - al);
    }
    void highpass (double fc, double q, double sr)
    {
        fc = clampd (fc, 5.0, sr * 0.499);
        const double w = 2.0 * kPi * fc / sr, c = std::cos (w), s = std::sin (w), al = s / (2.0 * q);
        setRaw ((1 + c) * 0.5, -(1 + c), (1 + c) * 0.5, 1 + al, -2 * c, 1 - al);
    }
    void bandpass (double fc, double q, double sr)          // constant 0 dB peak gain
    {
        fc = clampd (fc, 5.0, sr * 0.499);
        const double w = 2.0 * kPi * fc / sr, c = std::cos (w), s = std::sin (w), al = s / (2.0 * q);
        setRaw (al, 0, -al, 1 + al, -2 * c, 1 - al);
    }
    // peaking EQ, bandwidth in octaves
    void peaking (double fc, double gainDb, double bwOct, double sr)
    {
        fc = clampd (fc, 5.0, sr * 0.49);
        const double A = std::pow (10.0, gainDb / 40.0), w = 2.0 * kPi * fc / sr, c = std::cos (w), s = std::sin (w);
        const double al = s * std::sinh (0.34657359027997264 * bwOct * w / std::max (s, 1e-9));
        setRaw (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    // RBJ shelves with shelf slope S (S = 1 is the steepest monotonic shelf)
    void lowShelf (double fc, double gainDb, double S, double sr)
    {
        fc = clampd (fc, 5.0, sr * 0.49);
        const double A = std::pow (10.0, gainDb / 40.0), w = 2.0 * kPi * fc / sr, c = std::cos (w), s = std::sin (w);
        const double al = s * 0.5 * std::sqrt ((A + 1 / A) * (1 / S - 1) + 2), sq = 2 * std::sqrt (A) * al;
        setRaw (A * ((A + 1) - (A - 1) * c + sq), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sq),
                (A + 1) + (A - 1) * c + sq, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sq);
    }
    void highShelf (double fc, double gainDb, double S, double sr)
    {
        fc = clampd (fc, 5.0, sr * 0.49);
        const double A = std::pow (10.0, gainDb / 40.0), w = 2.0 * kPi * fc / sr, c = std::cos (w), s = std::sin (w);
        const double al = s * 0.5 * std::sqrt ((A + 1 / A) * (1 / S - 1) + 2), sq = 2 * std::sqrt (A) * al;
        setRaw (A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq),
                (A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq);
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

// one-pole low-pass (6 dB/oct)
struct OnePole
{
    Real a = 1, z = 0;
    void setLowpass (double fc, double sr) { a = (Real) (1.0 - std::exp (-2.0 * kPi * clampd (fc, 1.0, sr * 0.49) / sr)); }
    inline Real process (Real x) { z += a * (x - z); z = flush (z); return z; }
    void reset() { z = 0; }
};

// per-line frequency dependent decay.  Two Linkwitz-Riley (4th order) splits in series:
//   split 1 at fA: low band gain ga, rest gain gb
//   split 2 at fB: 1 below, rB above
// With LR4 splits the two bands add to an all-pass, so |ga*LP + gb*HP| <= max(ga, gb): the loop cannot gain energy
// as long as the gains stay <= 1 (rB is limited so that gb*rB <= 1).
struct LineFilter
{
    Biquad lpA[2], hpA[2], lpB[2], hpB[2];
    Real ga = 0, gb = 0, rB = 1;
    void design (double fA, double fB, double sr)
    {
        for (int i = 0; i < 2; ++i)
        {
            lpA[i].lowpass (fA, 0.70710678118, sr);  hpA[i].highpass (fA, 0.70710678118, sr);
            lpB[i].lowpass (fB, 0.70710678118, sr);  hpB[i].highpass (fB, 0.70710678118, sr);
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

// first-order all-pass (used for phasers and the spring's dispersion)
struct AP1
{
    Real z = 0;
    inline Real process (Real x, Real a) { const Real y = -a * x + z; z = x + a * y; return y; }
    void reset() { z = 0; }
};

// sine LFO by phasor rotation (no trig in the loop)
struct Phasor
{
    double c = 1, s = 0, cw = 1, sw = 0;
    void setRate (double hz, double sr) { const double w = 2.0 * kPi * hz / sr; cw = std::cos (w); sw = std::sin (w); }
    void setPhase (double ph) { c = std::cos (ph); s = std::sin (ph); }
    inline double step() { const double nc = c * cw - s * sw, ns = s * cw + c * sw; c = nc; s = ns; return s; }   // returns sin
    void renorm() { const double m = 1.0 / std::sqrt (c * c + s * s); c *= m; s *= m; }
};
} // namespace detail
} // namespace mone
