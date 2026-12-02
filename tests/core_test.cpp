// Engine test for PcmCore.h  -  no framework needed.
//   build:  cmake --build build --target core_test        (double precision)
//           cmake --build build --target core_test_float  (single precision, the Daisy/Pi build)
#include "dsp/PcmCore.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#if defined(__SSE__) || defined(_M_X64)
 #include <xmmintrin.h>
#endif

using namespace pcm;

static int fails = 0, checks = 0;
static bool FLOATBUILD = sizeof (Real) == 4;
#define CHECK(cond, ...) do { ++checks; if (! (cond)) { ++fails; std::printf ("  FAIL: "); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

// ---- helpers ------------------------------------------------------------------------------------
using Vec = std::vector<double>;

static Vec run (Engine& e, const Vec& inL, const Vec& inR, int block, Vec* outR = nullptr)
{
    const size_t n = inL.size();
    Vec oL (n), oR (n);
    std::vector<Real> bl ((size_t) block), br ((size_t) block);
    for (size_t s = 0; s < n; s += (size_t) block)
    {
        const int m = (int) std::min<size_t> ((size_t) block, n - s);
        for (int i = 0; i < m; ++i) { bl[(size_t) i] = (Real) inL[s + (size_t) i]; br[(size_t) i] = (Real) inR[s + (size_t) i]; }
        const Real* ip[2] = { bl.data(), br.data() };
        Real* op[2] = { bl.data(), br.data() };
        e.process (ip, op, m);
        for (int i = 0; i < m; ++i) { oL[s + (size_t) i] = (double) bl[(size_t) i]; oR[s + (size_t) i] = (double) br[(size_t) i]; }
    }
    if (outR) *outR = oR;
    return oL;
}

static void impulse (const Params& p, double sr, double seconds, Vec& L, Vec& R)
{
    Engine e;  e.prepare (sr, 2);  e.setParams (p);
    const size_t n = (size_t) (seconds * sr);
    Vec in (n, 0.0);  in[0] = 1.0;
    L = run (e, in, in, 512, &R);
}

static Params wetOnly (int program, int size, int time, bool bass = false, bool treble = false)
{
    Params p;  p.program = program;  p.size = size;  p.time = time;  p.bass = bass;  p.treble = treble;  p.mix = 1.0;
    return p;
}

// band filtered decay time: 2 cascaded RBJ band-pass sections, Schroeder backward integration, T20 fit
static double bandRT (const Vec& h, double sr, double fc)
{
    const double w = 2.0 * 3.14159265358979323846 * fc / sr, q = 1.4, al = std::sin (w) / (2.0 * q), a0 = 1.0 + al;
    const double b0 = al / a0, b2 = -al / a0, a1 = -2.0 * std::cos (w) / a0, a2 = (1.0 - al) / a0;
    Vec x = h;
    for (int pass = 0; pass < 2; ++pass)
    {
        double z1 = 0, z2 = 0;
        for (auto& v : x)
        {
            const double y = b0 * v + z1;
            z1 = -a1 * y + z2;   // b1 = 0
            z2 = b2 * v - a2 * y;
            v = y;
        }
    }
    const size_t n = x.size();
    Vec E (n);
    double acc = 0;
    for (size_t i = n; i-- > 0;) { acc += x[i] * x[i]; E[i] = acc; }
    const double e0 = E[0];
    if (e0 <= 0) return 0;
    size_t i5 = 0, i25 = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double db = 10.0 * std::log10 (E[i] / e0 + 1e-300);
        if (! i5 && db <= -5.0) i5 = i;
        if (! i25 && db <= -25.0) { i25 = i; break; }
    }
    if (! i5 || ! i25 || i25 <= i5 + 4) return 0;
    // least squares line over [i5, i25]
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    const double m = (double) (i25 - i5 + 1);
    for (size_t i = i5; i <= i25; ++i)
    {
        const double t = (double) i / sr, y = 10.0 * std::log10 (E[i] / e0);
        sx += t; sy += y; sxx += t * t; sxy += t * y;
    }
    const double slope = (m * sxy - sx * sy) / (m * sxx - sx * sx);
    return 60.0 / -slope;
}

static void fft (std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * 3.14159265358979323846 / (double) len;
        const std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;  a[i + k + len / 2] = u - v;  w *= wl;
            }
        }
    }
}

static Vec noise (size_t n, double amp, uint32_t seed)
{
    Vec v (n);
    for (auto& s : v) s = (detail::rand01 (seed) * 2.0 - 1.0) * amp;
    return v;
}
static double rms (const Vec& v, size_t a, size_t b)
{
    double s = 0;
    for (size_t i = a; i < b; ++i) s += v[i] * v[i];
    return std::sqrt (s / (double) std::max<size_t> (1, b - a));
}

// =====================================================================================================
int main (int argc, char** argv)
{
    const bool verbose = argc > 1 && std::string (argv[1]) == "-v";
#if defined(__SSE__) || defined(_M_X64)
    _mm_setcsr (_mm_getcsr() | 0x8040);      // flush denormals, as the plugin hosts do
#endif
    std::printf ("PCM60 engine test  (%s precision, %d lines)\n", FLOATBUILD ? "single" : "double", NLines);
    const double SR = 48000.0;
    const double rtTol = FLOATBUILD ? 0.20 : 0.15;

    // ---- 1. the manual's tables -------------------------------------------------------------------
    {
        std::printf ("1. manual tables and contour rules\n");
        CHECK (rt60 (Room, 3, 3) == 3.8 && rt60 (Room, 0, 0) == 0.3 && rt60 (Room, 2, 1) == 1.5 && rt60 (Room, 1, 2) == 1.9, "room chart");
        CHECK (rt60 (Plate, 3, 3) == 4.5 && rt60 (Plate, 0, 0) == 0.2 && rt60 (Plate, 2, 2) == 2.6 && rt60 (Plate, 1, 3) == 2.7, "plate chart");
        CHECK (preDelayMs (Room, 0) == 6 && preDelayMs (Room, 1) == 9 && preDelayMs (Room, 2) == 16 && preDelayMs (Room, 3) == 37, "room pre-delay");
        CHECK (preDelayMs (Plate, 0) == 1 && preDelayMs (Plate, 1) == 2 && preDelayMs (Plate, 2) == 7 && preDelayMs (Plate, 3) == 46, "plate pre-delay");
        auto c = contourFor (Room, false, false);  CHECK (c.lf == 1 && c.hf == 1 && ! c.rolloff, "room flat");
        c = contourFor (Room, true, false);        CHECK (c.lf == 1.5 && c.hf == 1 && ! c.rolloff, "room bass");
        c = contourFor (Room, false, true);        CHECK (c.lf == 1 && c.hf == 0.75 && c.rolloff, "room treble");
        c = contourFor (Room, true, true);         CHECK (c.lf == 1.5 && c.hf == 0.75 && c.rolloff, "room both");
        c = contourFor (Plate, false, false);      CHECK (c.lf == 0.5 && c.hf == 1 && ! c.rolloff, "plate out/out");
        c = contourFor (Plate, true, false);       CHECK (c.lf == 1.5 && c.hf == 1 && ! c.rolloff, "plate bass");
        c = contourFor (Plate, false, true);       CHECK (c.lf == 1 && c.hf == 1 && ! c.rolloff, "plate treble");
        c = contourFor (Plate, true, true);        CHECK (c.lf == 1 && c.hf == 0.75 && c.rolloff, "plate both");
    }

    // ---- 2. reverb times against the manual (2 kHz octave and 125 Hz octave) -----------------------
    {
        std::printf ("2. reverb time against the chart, all 32 settings (contour off), 2 kHz octave / 125 Hz octave\n");
        double worst = 0, worstLo = 0;
        for (int prog = 0; prog < 2; ++prog)
            for (int sz = 0; sz < 4; ++sz)
                for (int tm = 0; tm < 4; ++tm)
                {
                    Vec L, R;
                    impulse (wetOnly (prog, sz, tm), SR, 16.0, L, R);
                    const auto c = contourFor (prog, false, false);
                    const double want = rt60 (prog, sz, tm), wantMid = want * c.hf, wantLo = want * c.lf;
                    const double mid = bandRT (L, SR, 2000.0), lo = bandRT (L, SR, 125.0);
                    const double e = std::fabs (mid - wantMid) / wantMid, el = std::fabs (lo - wantLo) / wantLo;
                    worst = std::max (worst, e);  worstLo = std::max (worstLo, el);
                    if (verbose) std::printf ("   %-5s size %d time %d : chart %.2f s | measured 2 kHz %.2f s (%+.0f %%), 125 Hz %.2f s (expected %.2f)\n", prog ? "Plate" : "Room", sz + 1, tm + 1, want, mid, (mid / wantMid - 1.0) * 100.0, lo, wantLo);
                    CHECK (e <= rtTol || std::fabs (mid - wantMid) < 0.06, "%s size %d time %d : 2 kHz RT %.2f s, chart %.2f s", prog ? "Plate" : "Room", sz, tm, mid, wantMid);
                    CHECK (el <= 0.25 || std::fabs (lo - wantLo) < 0.12, "%s size %d time %d : 125 Hz RT %.2f s, expected %.2f s", prog ? "Plate" : "Room", sz, tm, lo, wantLo);
                }
        std::printf ("   worst error: 2 kHz %.1f %%, 125 Hz %.1f %%\n", worst * 100.0, worstLo * 100.0);
    }

    // ---- 3. contour: bass and treble change the decay the way the manual says --------------------------
    {
        std::printf ("3. contour\n");
        for (int prog = 0; prog < 2; ++prog)
            for (int b = 0; b < 2; ++b)
                for (int t = 0; t < 2; ++t)
                {
                    Vec L, R;
                    impulse (wetOnly (prog, 3, 3, b != 0, t != 0), SR, 20.0, L, R);
                    const auto c = contourFor (prog, b != 0, t != 0);
                    const double rt = rt60 (prog, 3, 3);
                    const double lo = bandRT (L, SR, 125.0), mid = bandRT (L, SR, 2000.0);
                    CHECK (std::fabs (lo - rt * c.lf) / (rt * c.lf) < 0.25, "%s bass %d treble %d : 125 Hz RT %.2f, expected %.2f", prog ? "Plate" : "Room", b, t, lo, rt * c.lf);
                    CHECK (std::fabs (mid - rt * c.hf) / (rt * c.hf) < rtTol, "%s bass %d treble %d : 2 kHz RT %.2f, expected %.2f", prog ? "Plate" : "Room", b, t, mid, rt * c.hf);
                }
    }

    // ---- 4. pre-delay: nothing before it, the first reflection soon after ------------------------------
    {
        std::printf ("4. pre-delay\n");
        for (int prog = 0; prog < 2; ++prog)
            for (int sz = 0; sz < 4; ++sz)
            {
                Vec L, R;
                impulse (wetOnly (prog, sz, 1), SR, 1.0, L, R);
                const double pre = preDelayMs (prog, sz);
                size_t on = 0;
                while (on < L.size() && std::fabs (L[on]) < 1e-7 && std::fabs (R[on]) < 1e-7) ++on;
                const double ms = (double) on / SR * 1000.0;
                CHECK (ms >= pre - 0.2 && ms <= pre + 8.0, "%s size %d : first sound at %.2f ms, pre-delay %.1f ms", prog ? "Plate" : "Room", sz, ms, pre);
            }
    }

    // ---- 5. stereo: decorrelated tails, mono input still gives a stereo tail ----------------------------
    {
        std::printf ("5. stereo tails\n");
        for (int prog = 0; prog < 2; ++prog)
        {
            Vec L, R;
            impulse (wetOnly (prog, 3, 2), SR, 3.0, L, R);
            double sxy = 0, sxx = 0, syy = 0;
            for (size_t i = (size_t) (0.15 * SR); i < (size_t) (2.0 * SR); ++i) { sxy += L[i] * R[i]; sxx += L[i] * L[i]; syy += R[i] * R[i]; }
            const double rho = sxy / std::sqrt (sxx * syy);
            CHECK (std::fabs (rho) < 0.10, "%s L/R correlation %.3f", prog ? "Plate" : "Room", rho);
            std::printf ("   %s correlation %.3f\n", prog ? "Plate" : "Room", rho);
        }
    }

    // ---- 6. smoothness / density: no combing or ringing in the tail ----------------------------------------
    {
        std::printf ("6. tail density (spectral ripple of the tail, 1-6 kHz; a perfectly dense random tail is about 5.6 dB)\n");
        for (int prog = 0; prog < 2; ++prog)
            for (int sz = 1; sz < 4; sz += 2)
            {
                Vec L, R;
                impulse (wetOnly (prog, sz, 2), SR, 2.0, L, R);
                const size_t N = 32768, st = (size_t) (0.25 * SR);
                std::vector<std::complex<double>> a (N);
                for (size_t i = 0; i < N; ++i)
                {
                    const double w = 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * (double) i / (double) N);
                    a[i] = L[st + i] * w;
                }
                fft (a);
                const size_t k0 = (size_t) (1000.0 / SR * (double) N), k1 = (size_t) (6000.0 / SR * (double) N);
                double m = 0, m2 = 0;
                for (size_t k = k0; k < k1; ++k) { const double d = 10.0 * std::log10 (std::norm (a[k]) + 1e-30); m += d; m2 += d * d; }
                const double cnt = (double) (k1 - k0), mean = m / cnt, sd = std::sqrt (m2 / cnt - mean * mean);
                CHECK (sd < (NLines >= 12 ? 6.6 : 7.6), "%s size %d : spectral ripple %.2f dB", prog ? "Plate" : "Room", sz, sd);
                std::printf ("   %s size %d : %.2f dB\n", prog ? "Plate" : "Room", sz, sd);
            }
    }

    // ---- 7. stability with loud noise, then a clean decay to silence ------------------------------------------
    {
        std::printf ("7. stability and decay to silence\n");
        for (int prog = 0; prog < 2; ++prog)
            for (int b = 0; b < 2; ++b)
            {
                Params p = wetOnly (prog, 3, 3, b != 0, b != 0);
                p.mix = 0.6;  p.inDb = 6.0;
                Engine e;  e.prepare (SR, 2);  e.setParams (p);
                const size_t nIn = (size_t) (15.0 * SR), nTail = (size_t) (30.0 * SR);
                Vec in = noise (nIn, 0.8, 99u + (uint32_t) prog);
                in.resize (nIn + nTail, 0.0);
                Vec outR;
                Vec out = run (e, in, in, 512, &outR);
                double mx = 0;  bool bad = false;
                for (auto v : out) { if (! std::isfinite (v)) bad = true; mx = std::max (mx, std::fabs (v)); }
                const double endRms = rms (out, out.size() - (size_t) SR, out.size());
                CHECK (! bad && mx < 6.0, "%s : output peak %.2f (nan=%d)", prog ? "Plate" : "Room", mx, (int) bad);
                CHECK (endRms < (FLOATBUILD ? 1e-5 : 1e-9), "%s : 30 s after the input stopped the level is still %.3g", prog ? "Plate" : "Room", endRms);
            }
    }

    // ---- 8. mix, level, bypass ---------------------------------------------------------------------------------
    {
        std::printf ("8. mix / level / bypass\n");
        const size_t n = (size_t) (1.0 * SR);
        Vec in = noise (n, 0.3, 7u);
        { Params p; p.mix = 0.0;  Engine e; e.prepare (SR, 2); e.setParams (p);
          Vec o = run (e, in, in, 256); double md = 0; for (size_t i = 0; i < n; ++i) md = std::max (md, std::fabs (o[i] - in[i]));
          CHECK (md < 1e-5, "mix 0 should pass the input unchanged (max diff %.3g)", md); }
        { Params p; p.mix = 0.0; p.inDb = -6.0; p.outDb = -6.0; Engine e; e.prepare (SR, 2); e.setParams (p);
          Vec o = run (e, in, in, 256); const double r = rms (o, n / 2, n) / rms (in, n / 2, n);
          CHECK (std::fabs (r - 0.25119) < 1e-3, "levels -6 dB and -6 dB should give 0.251, got %.4f", r); }
        { Params p; p.mix = 0.8; p.bypass = true; Engine e; e.prepare (SR, 2); e.setParams (p);
          Vec o = run (e, in, in, 256); double md = 0; for (size_t i = 0; i < n; ++i) md = std::max (md, std::fabs (o[i] - in[i]));
          CHECK (md < 1e-5, "bypass should pass the input unchanged (max diff %.3g)", md); }
        { Params p; p.mix = 0.8; Engine e; e.prepare (SR, 2); e.setParams (p);
          Vec o = run (e, in, in, 256); (void) o;
          p.bypass = true; e.setParams (p);
          Vec o2 = run (e, in, in, 256); double md = 0; for (size_t i = n / 2; i < n; ++i) md = std::max (md, std::fabs (o2[i] - in[i]));
          CHECK (md < 1e-4, "bypass switched on at run time should reach the dry signal (max diff %.3g)", md); }
        { Params p = wetOnly (Room, 2, 1); Engine e; e.prepare (SR, 2); e.setParams (p);
          Vec o = run (e, in, in, 256); double dryLeak = rms (o, 0, 200) ;
          CHECK (dryLeak < 0.02, "mix 100 %% should be wet only, first samples rms %.4f", dryLeak); }
    }

    // ---- 9. block size must not change the sound --------------------------------------------------------------------
    {
        std::printf ("9. block size independence\n");
        Params p = wetOnly (Plate, 2, 2, true, false);  p.mix = 0.5;
        const size_t n = (size_t) (2.0 * SR);
        Vec in = noise (n, 0.4, 31u);
        Engine a, b, c;  a.prepare (SR, 2); b.prepare (SR, 2); c.prepare (SR, 2);
        a.setParams (p); b.setParams (p); c.setParams (p);
        Vec oa = run (a, in, in, 512), ob = run (b, in, in, 1), oc = run (c, in, in, 37);
        double d1 = 0, d2 = 0;
        for (size_t i = 0; i < n; ++i) { d1 = std::max (d1, std::fabs (oa[i] - ob[i])); d2 = std::max (d2, std::fabs (oa[i] - oc[i])); }
        CHECK (d1 < 1e-9 && d2 < 1e-9, "block sizes 512 / 1 / 37 differ by %.3g / %.3g", d1, d2);
    }

    // ---- 10. changing the panel while it plays: no clicks ------------------------------------------------------------
    {
        std::printf ("10. no clicks when the buttons are pressed\n");
        const size_t n = (size_t) (8.0 * SR);
        Vec in (n);
        for (size_t i = 0; i < n; ++i) in[i] = 0.3 * std::sin (2.0 * 3.14159265358979323846 * 220.0 * (double) i / SR);
        auto maxStep = [&] (const Vec& o, size_t a, size_t b) { double m = 0; for (size_t i = a + 1; i < b; ++i) m = std::max (m, std::fabs (o[i] - o[i - 1])); return m; };
        Params p; p.mix = 0.5; p.size = 1; p.time = 1;
        Engine ref; ref.prepare (SR, 2); ref.setParams (p);
        Vec oref = run (ref, in, in, 256);
        const double base = maxStep (oref, (size_t) (1.0 * SR), n);

        Engine e; e.prepare (SR, 2); e.setParams (p);
        Vec out (n);
        const size_t seg = (size_t) (1.0 * SR);
        for (size_t s = 0; s < n; s += seg)
        {
            const int step = (int) (s / seg);
            if (step == 2) p.size = 3;
            if (step == 3) p.time = 3;
            if (step == 4) p.program = Plate;
            if (step == 5) p.bass = true;
            if (step == 6) p.treble = true;
            if (step == 7) p.vintage = true;
            e.setParams (p);
            Vec a (in.begin() + (long) s, in.begin() + (long) std::min (n, s + seg));
            Vec o = run (e, a, a, 256);
            std::copy (o.begin(), o.end(), out.begin() + (long) s);
        }
        const double m = maxStep (out, (size_t) (1.0 * SR), n);
        CHECK (m < base * 1.6, "largest sample step while changing buttons %.4f, steady %.4f", m, base);
        std::printf ("   steady max step %.4f, with changes %.4f\n", base, m);
    }

    // ---- 11. vintage ----------------------------------------------------------------------------------------------------
    {
        std::printf ("11. vintage switch\n");
        auto bandPow = [&] (const Vec& x, double f0, double f1)
        {
            const size_t N = 65536, st = x.size() - N - 1000;
            std::vector<std::complex<double>> a (N);
            for (size_t i = 0; i < N; ++i) { const double w = 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * (double) i / (double) N); a[i] = x[st + i] * w; }
            fft (a);
            double s = 0;
            for (size_t k = (size_t) (f0 / SR * (double) N); k < (size_t) (f1 / SR * (double) N); ++k) s += std::norm (a[k]);
            return 10.0 * std::log10 (s / (double) ((size_t) (f1 / SR * (double) N) - (size_t) (f0 / SR * (double) N)) + 1e-300);
        };
        const size_t n = (size_t) (6.0 * SR);
        Vec in = noise (n, 0.3, 5u);
        double rel[2];
        for (int v = 0; v < 2; ++v)
        {
            Params p = wetOnly (Room, 3, 2);  p.vintage = v != 0;
            Engine e; e.prepare (SR, 2); e.setParams (p);
            Vec o = run (e, in, in, 512);
            rel[v] = bandPow (o, 14000, 20000) - bandPow (o, 1000, 6000);
        }
        std::printf ("   energy above 14 kHz relative to 1-6 kHz: normal %.1f dB, vintage %.1f dB\n", rel[0], rel[1]);
        CHECK (rel[1] < rel[0] - 20.0, "vintage should cut the top end by at least 20 dB more (%.1f vs %.1f)", rel[1], rel[0]);
        // noise floor with silence in
        Params p = wetOnly (Room, 3, 2);  p.vintage = true;
        Engine e; e.prepare (SR, 2); e.setParams (p);
        Vec z ((size_t) (3.0 * SR), 0.0);
        Vec o = run (e, z, z, 512);
        const double r = rms (o, (size_t) (1.5 * SR), o.size());
        const double expect = 1e-4 * Engine::wetNorm (Room, 3, rt60 (Room, 3, 2));
        std::printf ("   vintage noise floor %.1f dBFS (expected %.1f)\n", 20.0 * std::log10 (r + 1e-30), 20.0 * std::log10 (expect));
        CHECK (std::fabs (20.0 * std::log10 (r / expect)) < 3.0, "noise floor off by %.1f dB", 20.0 * std::log10 (r / expect));
        // normal mode is silent
        p.vintage = false;
        Engine e2; e2.prepare (SR, 2); e2.setParams (p);
        Vec o2 = run (e2, z, z, 512);
        CHECK (rms (o2, 0, o2.size()) < 1e-12, "normal mode must be completely silent with silence in");
    }

    // ---- 12. wet level stays steady across settings (calibration) ----------------------------------------------------------
    {
        std::printf ("12. wet level (white noise in at -14 dBFS rms, mix 100 %%): output rms / input rms\n");
        double mn = 1e9, mx = 0;
        for (int prog = 0; prog < 2; ++prog)
            for (int sz = 0; sz < 4; ++sz)
                for (int tm = 0; tm < 4; tm += 3)
                {
                    Params p = wetOnly (prog, sz, tm);
                    Engine e; e.prepare (SR, 2); e.setParams (p);
                    const size_t n = (size_t) (12.0 * SR);
                    Vec in = noise (n, 0.3, 123u);
                    Vec o = run (e, in, in, 512);
                    const double r = rms (o, n / 2, n) / rms (in, n / 2, n);
                    mn = std::min (mn, r);  mx = std::max (mx, r);
                }
        std::printf ("   range %.2f .. %.2f (%.1f dB spread)\n", mn, mx, 20.0 * std::log10 (mx / mn));
        CHECK (mn > 0.45 && mx < 0.80, "wet level out of range");
        CHECK (20.0 * std::log10 (mx / mn) < 3.5, "wet level changes too much between settings");
    }

    // ---- 13. other sample rates ----------------------------------------------------------------------------------------------
    {
        std::printf ("13. sample rates (Room, large, 1.6 s)\n");
        for (double sr : { 44100.0, 88200.0, 96000.0, 192000.0 })
        {
            Vec L, R;
            impulse (wetOnly (Room, 3, 1), sr, 8.0, L, R);
            const double rt = bandRT (L, sr, 2000.0);
            std::printf ("   %.0f Hz : %.2f s\n", sr, rt);
            CHECK (std::fabs (rt - 1.6) / 1.6 < rtTol, "%.0f Hz : RT %.2f", sr, rt);
        }
    }

    // ---- 14. a mono bus ----------------------------------------------------------------------------------------------------------------
    {
        std::printf ("14. mono\n");
        Params p = wetOnly (Plate, 2, 2);
        Engine e; e.prepare (SR, 1); e.setParams (p);
        Vec in ((size_t) (3.0 * SR), 0.0);  in[0] = 1.0;
        std::vector<Real> buf (in.size());
        for (size_t i = 0; i < in.size(); ++i) buf[i] = (Real) in[i];
        const Real* ip[1] = { buf.data() };  Real* op[1] = { buf.data() };
        e.process (ip, op, (int) buf.size());
        double en = 0;  bool bad = false;
        for (auto v : buf) { en += (double) v * (double) v; if (! std::isfinite ((double) v)) bad = true; }
        CHECK (! bad && en > 0.05, "mono reverb gave no tail (energy %.4f)", en);
    }

    // ---- 15. speed ---------------------------------------------------------------------------------------------------------------------------
    {
        const size_t n = (size_t) (10.0 * SR);
        Vec in = noise (n, 0.3, 77u);
        Engine e; e.prepare (SR, 2); e.setParams (wetOnly (Plate, 3, 3));
        const auto t0 = std::chrono::steady_clock::now();
        Vec o = run (e, in, in, 512);
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("15. speed: %.0f ms for 10 s of stereo at 48 kHz (%.1f %% of one core)\n", ms, ms / 100.0);
        CHECK (ms < 3000.0, "too slow: %.0f ms", ms);
    }

    std::printf ("\n%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
