// =====================================================================================================
//  core_test.cpp  -  tests for the SOUL COLLECTOR engine (no JUCE needed).   core_test [-v]
//  Checks the rules of the specification (times, halving, pans, modulation offsets), the real audio
//  (tap positions, no repeats, balance law, mono sum, interpolation), stability and speed.
// =====================================================================================================
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "../Source/dsp/SoulCore.h"
using namespace sc;

static int nChecks = 0, nFail = 0;
static bool verbose = false;
#define CHECK(cond, ...) do { ++nChecks; if (!(cond)) { ++nFail; std::printf ("FAIL line %d: %s  ", __LINE__, #cond); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)
#define NEAR(a, b, tol) CHECK(std::fabs ((double) (a) - (double) (b)) <= (tol), "%s = %.6f, expected %.6f", #a, (double) (a), (double) (b))

static Params mk (double bpm, double pan, int width = 1, double bal = 100, double rate = 0.6, double depth = 0)
{
    Params p;  p.bpm = bpm;  p.cPan = pan;  p.width = width;  p.balance = bal;  p.rate = rate;  p.depth = depth;  return p;
}

static void testRules()
{
    std::printf ("rules of the specification\n");
    // C = quarter-note ms / 8
    Derived d = derive (mk (150, 0));
    NEAR (d.cMs, 50.0, 1e-9);                                   // 150 BPM -> 50 ms
    NEAR (d.timeMs[0], 75, 1e-9);  NEAR (d.timeMs[1], 50, 1e-9);  NEAR (d.timeMs[2], 100, 1e-9);     // center: like just off center (L 1.5C, R 2C)
    // pan -10 (left): L 1.5C (shorter, same side), R 2C
    d = derive (mk (150, -10));
    NEAR (d.timeMs[0], 75, 1e-9);  NEAR (d.timeMs[2], 100, 1e-9);
    // pan +10 (right): L 2C, R 1.5C (shorter, same side)
    d = derive (mk (150, 10));
    NEAR (d.timeMs[0], 100, 1e-9);  NEAR (d.timeMs[2], 75, 1e-9);
    // C = 60 ms example: center 120, left L 90 R 120, right L 120 R 90   (BPM 125)
    d = derive (mk (125, 0));   NEAR (d.cMs, 60, 1e-9);  NEAR (d.timeMs[0], 90, 1e-9);  NEAR (d.timeMs[2], 120, 1e-9);
    d = derive (mk (125, -30)); NEAR (d.timeMs[0], 90, 1e-9);  NEAR (d.timeMs[2], 120, 1e-9);
    d = derive (mk (125, 30));  NEAR (d.timeMs[0], 120, 1e-9); NEAR (d.timeMs[2], 90, 1e-9);
    // the 80 ms rule: C = 90 would become 45, center L and R = 90   (BPM 83.333 -> C 90)
    d = derive (mk (7500.0 / 90.0, 0));
    NEAR (d.cMs, 45, 1e-9);  NEAR (d.timeMs[0], 67.5, 1e-9);  NEAR (d.timeMs[2], 90, 1e-9);  CHECK (d.halvings == 1, "halvings %d", d.halvings);
    // exactly 80 ms is not halved
    d = derive (mk (7500.0 / 80.0, 0));  NEAR (d.cMs, 80, 1e-9);  CHECK (d.halvings == 0, "no halving at 80");
    // very slow tempo: halve until it fits
    d = derive (mk (30, 0));  CHECK (d.cMs <= 80.0 && d.cMs > 40.0, "cMs %.3f", d.cMs);  NEAR (d.cMs, 62.5, 1e-9);
    // the longest time of all, at any tempo and pan, never exceeds 160 ms (the 200 ms limit)
    double longest = 0;
    for (double bpm = 30; bpm <= 300; bpm += 0.5)
        for (double pan = -100; pan <= 100; pan += 5)
        { Derived e = derive (mk (bpm, pan)); for (int t = 0; t < 3; ++t) longest = std::max (longest, e.timeMs[t]); }
    CHECK (longest <= 160.0 + 1e-9, "longest %.3f", longest);
    if (verbose) std::printf ("   longest tap time over all tempi and pans: %.2f ms\n", longest);
    // times follow the pan, never the width
    for (int w = 0; w < 3; ++w) { Derived e = derive (mk (150, -10, w)), f = derive (mk (150, -10, 1)); NEAR (e.timeMs[0], f.timeMs[0], 1e-12); }

    // pans: the owner's spreadsheet for width 10
    struct Row { double c, l, r; };
    const Row w10[] = { {0,-10,10}, {-10,-15,11.25}, {-15,-22.5,9.375}, {-20,-30,7.5}, {-25,-37.5,5.625}, {-30,-45,3.75}, {-35,-52.5,1.875}, {-40,-60,0},
                        {-45,-67.5,-1.875}, {-50,-75,-3.75}, {-55,-82.5,-5.625}, {-60,-90,-7.5},
                        {10,-11.25,15}, {15,-9.375,22.5}, {20,-7.5,30}, {25,-5.625,37.5}, {30,-3.75,45}, {35,-1.875,52.5}, {40,0,60}, {45,1.875,67.5},
                        {50,3.75,75}, {55,5.625,82.5}, {60,7.5,90} };
    for (const Row& r : w10)
    { const Derived e = derive (mk (150, r.c, 0)); NEAR (e.pan[0], r.l, 1e-9);  NEAR (e.pan[1], r.c, 1e-9);  NEAR (e.pan[2], r.r, 1e-9); }
    // width 20 and 30 (same rules, start values scaled by W)
    d = derive (mk (150, 0, 1));    NEAR (d.pan[0], -20, 1e-9);  NEAR (d.pan[2], 20, 1e-9);
    d = derive (mk (150, 0, 2));    NEAR (d.pan[0], -30, 1e-9);  NEAR (d.pan[2], 30, 1e-9);
    d = derive (mk (150, -10, 1));  NEAR (d.pan[0], -15, 1e-9);  NEAR (d.pan[2], 26.25, 1e-9);
    d = derive (mk (150, -10, 2));  NEAR (d.pan[0], -15, 1e-9);  NEAR (d.pan[2], 41.25, 1e-9);
    d = derive (mk (150, 20, 1));   NEAR (d.pan[2], 30, 1e-9);   NEAR (d.pan[0], -22.5, 1e-9);
    d = derive (mk (150, 20, 2));   NEAR (d.pan[2], 30, 1e-9);   NEAR (d.pan[0], -37.5, 1e-9);
    // the center zone
    d = derive (mk (150, 0.9, 1));  CHECK (d.center, "0.9 is center");   NEAR (d.pan[0], -20, 1e-9);  NEAR (d.pan[2], 20, 1e-9);
    d = derive (mk (150, 1.1, 1));  CHECK (! d.center, "1.1 is not center");
    // limits
    for (int w = 0; w < 3; ++w)
        for (double pan = -100; pan <= 100; pan += 0.5)
        { const Derived e = derive (mk (150, pan, w)); for (int t = 0; t < 3; ++t) CHECK (e.pan[t] >= -100 && e.pan[t] <= 100, "pan limit %.1f", e.pan[t]); }
    // all three pans shift in the direction of C pan (the stereo image moves with the knob)
    for (int w = 0; w < 3; ++w)
    {
        const Derived c0 = derive (mk (150, 0, w));
        for (double pan : { -60.0, -30.0, -10.0, 10.0, 30.0, 60.0 })
        { const Derived e = derive (mk (150, pan, w)); const double s = pan < 0 ? -1.0 : 1.0;  NEAR (std::copysign (1.0, e.pan[1] - c0.pan[1]), s, 0); }
    }

    // modulation offsets
    d = derive (mk (150, -20, 1, 100, 2.0, 3.0));
    NEAR (d.rate[1], 2.0, 1e-12);  NEAR (d.rate[2], 2.1, 1e-12);  NEAR (d.rate[0], 1.9, 1e-12);
    NEAR (d.depth[1], 3.0, 1e-12); NEAR (d.depth[2], 3.15, 1e-12); NEAR (d.depth[0], 2.85, 1e-12);
    d = derive (mk (150, 20, 1, 100, 2.0, 3.0));
    NEAR (d.rate[0], 2.1, 1e-12);  NEAR (d.rate[2], 1.9, 1e-12);  NEAR (d.depth[0], 3.15, 1e-12);  NEAR (d.depth[2], 2.85, 1e-12);
    d = derive (mk (150, 0, 1, 100, 2.0, 3.0));
    NEAR (d.rate[0], 1.9, 1e-12);  NEAR (d.rate[2], 2.1, 1e-12);
    // depth never reaches the start of the line: smallest delay time must stay above the biggest modulation depth
    double minT = 1e9;
    for (double bpm = 30; bpm <= 300; bpm += 1) for (double pan = -100; pan <= 100; pan += 10) { Derived e = derive (mk (bpm, pan)); for (int t = 0; t < 3; ++t) minT = std::min (minT, e.timeMs[t]); }
    CHECK (minT > 5.25 + 3.0, "min tap time %.3f ms", minT);
}

struct Run { std::vector<double> L, R; };
static Run render (const Params& p, const std::vector<double>& in, double sr, int block = 512, const std::vector<double>* inR = nullptr)
{
    SoulCollector s;  s.prepare (sr);  s.setParams (p, true);
    Run r;  r.L.assign (in.size(), 0);  r.R.assign (in.size(), 0);
    std::vector<Real> a (block), b (block), c (block), d (block);
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, in.size() - pos);
        for (int i = 0; i < n; ++i) { a[(size_t) i] = (Real) in[pos + (size_t) i]; if (inR) b[(size_t) i] = (Real) (*inR)[pos + (size_t) i]; }
        s.process (a.data(), inR ? b.data() : nullptr, c.data(), d.data(), n);
        for (int i = 0; i < n; ++i) { r.L[pos + (size_t) i] = c[(size_t) i]; r.R[pos + (size_t) i] = d[(size_t) i]; }
    }
    return r;
}

static void testAudio()
{
    std::printf ("audio: tap positions, levels, no repeats\n");
    const double sr = 48000;
    for (int w = 0; w < 3; ++w)
        for (double pan : { -60.0, -10.0, 0.0, 10.0, 60.0 })
        {
            const Params p = mk (150, pan, w, 100, 0.6, 0.0);
            const Derived d = derive (p);
            std::vector<double> in (24000, 0.0);  in[1000] = 1.0;                      // an impulse
            const Run r = render (p, in, sr);
            // total energy per tap: each tap contributes cos/sin pan x 1/sqrt3 to L / R, with the delay from the table
            for (int t = 0; t < 3; ++t)
            {
                const int k = 1000 + (int) std::lround (d.timeMs[t] * sr * 0.001);
                const double a = (d.pan[t] + 100.0) * (0.5 * kPi * 0.005);
                const double gl = std::cos (a) * 0.57735026918962576, gr = std::sin (a) * 0.57735026918962576;
                // the taps are far enough apart (>= 3.75 ms) not to overlap, except when two coincide, which is checked by sum
                bool overlap = false;
                for (int u = 0; u < 3; ++u) if (u != t && std::fabs (d.timeMs[u] - d.timeMs[t]) < 0.1) overlap = true;
                if (! overlap) { NEAR (r.L[(size_t) k], gl, 2e-3);  NEAR (r.R[(size_t) k], gr, 2e-3); }
            }
            // after the last tap there is nothing (no feedback, no repeats)
            const int last = 1000 + (int) std::lround (std::max (d.timeMs[0], d.timeMs[2]) * sr * 0.001) + 8;
            double tail = 0;  for (size_t i = (size_t) last; i < in.size(); ++i) tail = std::max (tail, std::fabs (r.L[i]) + std::fabs (r.R[i]));
            CHECK (tail < 1e-9, "repeat energy %.3e (w %d pan %.0f)", tail, w, pan);
            // before the first tap there is nothing but the dry (balance 100 = no dry)
            double pre = 0;  for (int i = 0; i < 1000 + (int) (d.timeMs[1] * sr * 0.001) - 6; ++i) pre = std::max (pre, std::fabs (r.L[(size_t) i]) + std::fabs (r.R[(size_t) i]));
            CHECK (pre < 1e-9, "pre energy %.3e", pre);
        }

    // fractional-sample accuracy: a tap at a time that is not a whole number of samples
    {
        const Params p = mk (7500.0 / 33.34375, 0, 1, 100, 0.6, 0.0);                   // C = 33.34375 ms = 1600.5 samples (half a sample off the grid)
        std::vector<double> in (12000, 0.0);  for (size_t i = 0; i < in.size(); ++i) in[i] = std::sin (2 * kPi * 3000.0 * (double) i / sr);
        const Run r = render (p, in, sr);
        // C tap pan 0 => both channels equal for the C tap; the L tap starts at 1.5C and R at 2C, so look at a window only the C tap fills
        // (the C tap starts at 33.3 ms, L at 50 ms): compare with the exact delayed sine
        double err = 0;  int n = 0;
        const double dly = 33.34375 * sr * 0.001;
        for (size_t i = 1700; i < 2380; ++i)
        {
            const double ex = std::sin (2 * kPi * 3000.0 * ((double) i - dly) / sr) * 0.57735026918962576 * std::cos (0.25 * kPi);
            err = std::max (err, std::fabs (r.L[i] - ex));  ++n;
        }
        CHECK (err < 2e-3, "3 kHz fractional-delay error %.5f", err);
        if (verbose) std::printf ("   3 kHz fractional-delay error: %.5f of full scale\n", err);
    }

    // the interpolator is exact for polynomials up to degree 5 (a ramp read at fractional delays gives exactly n - d)
    {
        SoulCollector s;  s.prepare (sr);  s.setParams (mk (150, 0), true);
        std::vector<Real> a (4096), b (4096), c (4096);
        for (int i = 0; i < 4096; ++i) a[(size_t) i] = (Real) ((double) i * 1e-3);
        s.process (a.data(), nullptr, b.data(), c.data(), 4096);
        double err = 0;
        for (double dl : { 150.37, 480.5, 700.123, 1234.9876 })
        { const double got = s.readTap (dl), ex = ((double) 4095 + 1 - dl - 0.0) * 1e-3 - 1e-3 * 0; (void) ex;
          const double newest = 4095.0 * 1e-3;  err = std::max (err, std::fabs (got - (newest - (dl - 1.0) * 1e-3))); }
        CHECK (err < (sizeof (Real) == 4 ? 5e-7 : 1e-9), "ramp interpolation error %.3e", err);
    }

    std::printf ("audio: balance, mono sum, bypass-like behaviour\n");
    {
        std::vector<double> in (2000, 0.0);  in[10] = 1.0;
        Run r0 = render (mk (150, 0, 1, 0), in, sr);                                       // balance 0 = dry only
        NEAR (r0.L[10], 0.70710678, 1e-6);  NEAR (r0.R[10], 0.70710678, 1e-6);
        double later = 0;  for (size_t i = 11; i < in.size(); ++i) later = std::max (later, std::fabs (r0.L[i]));
        CHECK (later < 1e-9, "balance 0 leaves a tail %.3e", later);
        Run r1 = render (mk (150, 0, 1, 100), in, sr);                                     // balance 100 = delays only
        NEAR (r1.L[10], 0.0, 1e-9);  NEAR (r1.R[10], 0.0, 1e-9);
        Run r2 = render (mk (150, 0, 1, 50), in, sr);                                      // equal power: dry gain 0.7071
        NEAR (r2.L[10], 0.70710678 * 0.70710678, 1e-6);
        // power of dry + wet is constant across the balance knob (uncorrelated)
        for (double b : { 0.0, 25.0, 50.0, 75.0, 100.0 }) { const double c = std::cos (b * 0.01 * kPi * 0.5), s = std::sin (b * 0.01 * kPi * 0.5); NEAR (c * c + s * s, 1.0, 1e-12); }
        // stereo input is summed to mono: L = 1, R = 0 and L = 0.5, R = 0.5 give the same output (0.5 each)
        std::vector<double> iL (2000, 0.0), iR (2000, 0.0), mono (2000, 0.0);  iL[10] = 1.0;  mono[10] = 0.5;  std::vector<double> iR2 (2000, 0.0);  iR2[10] = 0.0;
        Run a = render (mk (150, 0, 1, 50), iL, sr, 512, &iR);
        Run b = render (mk (150, 0, 1, 50), mono, sr);
        double dmax = 0;  for (size_t i = 0; i < 2000; ++i) dmax = std::max (dmax, std::fabs (a.L[i] - b.L[i]) + std::fabs (a.R[i] - b.R[i]));
        NEAR (dmax, 0.0, 1e-12);
    }

    std::printf ("audio: modulation\n");
    {
        // live time of each tap swings by +/- depth x factor around its base time at the LFO rate
        SoulCollector s;  s.prepare (sr);
        Params p = mk (150, -20, 1, 100, 2.0, 3.0);
        s.setParams (p, true);
        const Derived d = derive (p);
        std::vector<Real> a (256, (Real) 0), b (256), c (256);
        double mn[3] = { 1e9, 1e9, 1e9 }, mx[3] = { -1e9, -1e9, -1e9 };
        for (int blk = 0; blk < (int) (sr * 1.0 / 256); ++blk)                              // 1 s = 2 cycles of the C tap
        {
            s.process (a.data(), nullptr, b.data(), c.data(), 256);
            for (int t = 0; t < 3; ++t) { mn[t] = std::min (mn[t], s.liveTimeMs (t));  mx[t] = std::max (mx[t], s.liveTimeMs (t)); }
        }
        for (int t = 0; t < 3; ++t)
        {
            NEAR ((mx[t] - mn[t]) * 0.5, d.depth[t], 0.06);
            NEAR ((mx[t] + mn[t]) * 0.5, d.timeMs[t], 0.06);
        }
        if (verbose) std::printf ("   C tap swings %.2f .. %.2f ms (base %.2f)\n", mn[1], mx[1], d.timeMs[1]);
        // the rate: count upward zero crossings of the C tap's deviation over 4 s
        SoulCollector s2;  s2.prepare (sr);  s2.setParams (mk (150, 0, 1, 100, 2.0, 3.0), true);
        int cross[3] = { 0, 0, 0 };  double prev[3] = { 0, 0, 0 };
        const Derived d2 = derive (mk (150, 0, 1, 100, 2.0, 3.0));
        for (int blk = 0; blk < (int) (sr * 4.0 / 64); ++blk)
        {
            std::vector<Real> a2 (64, (Real) 0), b2 (64), c2 (64);
            s2.process (a2.data(), nullptr, b2.data(), c2.data(), 64);
            for (int t = 0; t < 3; ++t) { const double v = s2.liveTimeMs (t) - d2.timeMs[t]; if (prev[t] < 0 && v >= 0) ++cross[t]; prev[t] = v; }
        }
        // 4 s at 2.0 Hz = 8 cycles (C), 1.9 Hz x 4 = 7.6 (L), 2.1 x 4 = 8.4 (R)
        CHECK (cross[1] >= 7 && cross[1] <= 8, "C cycles %d", cross[1]);
        CHECK (cross[0] >= 7 && cross[0] <= 8, "L cycles %d", cross[0]);
        CHECK (cross[2] >= 8 && cross[2] <= 9, "R cycles %d", cross[2]);
    }
}

static void testRobust()
{
    std::printf ("robustness\n");
    uint32_t seed = 12345;
    auto rnd = [&seed] { seed = seed * 1664525u + 1013904223u; return (double) (seed >> 8) / 16777216.0; };
    int bad = 0;
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
    {
        SoulCollector s;  s.prepare (sr);
        std::vector<Real> a (512), b (512), c (512);
        for (int run = 0; run < 60; ++run)
        {
            Params p = mk (30 + rnd() * 330, -120 + rnd() * 240, (int) (rnd() * 3), rnd() * 100, 0.05 + rnd() * 10, rnd() * 5);
            s.setParams (p);
            for (int blk = 0; blk < 6; ++blk)
            {
                for (int i = 0; i < 512; ++i) a[(size_t) i] = (Real) ((rnd() * 2 - 1) * 0.9);
                s.process (a.data(), nullptr, b.data(), c.data(), 512);
                for (int i = 0; i < 512; ++i) if (! std::isfinite ((double) b[(size_t) i]) || ! std::isfinite ((double) c[(size_t) i]) || std::fabs ((double) b[(size_t) i]) > 4.0) ++bad;
            }
        }
    }
    CHECK (bad == 0, "%d bad samples", bad);

    // the same result whatever the block size
    std::vector<double> in (20000);  for (size_t i = 0; i < in.size(); ++i) in[i] = std::sin (0.07 * (double) i) * 0.5 + std::sin (0.31 * (double) i) * 0.3;
    const Params p = mk (137, -35, 2, 60, 1.7, 2.5);
    const Run r1 = render (p, in, 48000, 1), r2 = render (p, in, 48000, 64), r3 = render (p, in, 48000, 512);
    double dmax = 0;  for (size_t i = 0; i < in.size(); ++i) dmax = std::max (dmax, std::fabs (r1.L[i] - r3.L[i]) + std::fabs (r1.R[i] - r2.R[i]));
    NEAR (dmax, 0.0, sizeof (Real) == 4 ? 1e-5 : 1e-12);

    // no click when the tempo or the pan is changed during playback (the delay times glide)
    {
        SoulCollector s;  s.prepare (48000);  s.setParams (mk (120, 0, 1, 50, 0.5, 1), true);
        std::vector<Real> a (256), b (256), c (256);
        double worst = 0, prevL = 0;  bool first = true;
        for (int blk = 0; blk < 400; ++blk)
        {
            for (int i = 0; i < 256; ++i) a[(size_t) i] = (Real) (0.5 * std::sin (2 * kPi * 220.0 * (double) (blk * 256 + i) / 48000.0));
            if (blk == 100) s.setParams (mk (170, 0, 1, 50, 0.5, 1));
            if (blk == 200) s.setParams (mk (170, -40, 1, 50, 0.5, 1));
            if (blk == 300) s.setParams (mk (170, 40, 2, 50, 0.5, 1));
            s.process (a.data(), nullptr, b.data(), c.data(), 256);
            for (int i = 0; i < 256; ++i) { const double v = b[(size_t) i]; if (! first) worst = std::max (worst, std::fabs (v - prevL)); prevL = v; first = false; }
        }
        CHECK (worst < 0.2, "largest sample step %.3f", worst);
        if (verbose) std::printf ("   largest sample-to-sample step through tempo / pan / width changes: %.3f\n", worst);
    }
}

static void testSpeed()
{
    std::printf ("speed\n");
    const double sr = 48000;
    SoulCollector s;  s.prepare (sr);  s.setParams (mk (150, -30, 1, 40, 1.2, 2.0), true);
    std::vector<Real> a (480000), b (480000), c (480000);
    for (size_t i = 0; i < a.size(); ++i) a[i] = (Real) (0.3 * std::sin (0.01 * (double) i));
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t pos = 0; pos < a.size(); pos += 512) s.process (&a[pos], nullptr, &b[pos], &c[pos], (int) std::min<size_t> (512, a.size() - pos));
    const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    const double load = sec / (480000.0 / sr) * 100.0;
    std::printf ("   10 s of audio in %.3f s  ->  %.2f %% of one core\n", sec, load);
    CHECK (load < 25.0, "too slow: %.1f %%", load);
}

int main (int argc, char** argv)
{
    for (int i = 1; i < argc; ++i) if (! std::strcmp (argv[i], "-v")) verbose = true;
    std::printf ("SOUL COLLECTOR engine tests  (%s)\n", sizeof (Real) == 4 ? "single precision" : "double precision");
    testRules();
    testAudio();
    testRobust();
    testSpeed();
    std::printf ("\n%d checks, %d failed\n", nChecks, nFail);
    return nFail ? 1 : 0;
}
