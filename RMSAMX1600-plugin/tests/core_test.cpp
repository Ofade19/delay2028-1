#include "../Source/dsp/RmxCore.h"
#include <cstdio>
using namespace rmx;
static int fails = 0, checks = 0;
#define CHECK(c, msg) do { ++checks; if (!(c)) { ++fails; std::printf ("FAIL: %s (line %d)\n", msg, __LINE__); } } while (0)
static const double SR = 48000;

static double rmsRange (const std::vector<Real>& v, int a, int b)
{ double s = 0; for (int i = a; i < b; ++i) s += (double) v[i] * v[i]; return std::sqrt (s / std::max (1, b - a)); }

static void run (Rmx& r, const std::vector<Real>& in, std::vector<Real>& L, std::vector<Real>& R)
{
    L.assign (in.size(), 0);  R.assign (in.size(), 0);
    for (size_t i = 0; i < in.size(); i += 256)
    { int n = (int) std::min<size_t> (256, in.size() - i); r.process (&in[i], nullptr, &L[i], &R[i], n); }
}
static std::vector<Real> impulse (int n) { std::vector<Real> v (n, 0); v[0] = (Real) 0.5; return v; }
static std::vector<Real> burst (int n, int len)
{ std::vector<Real> v (n, 0); for (int i = 0; i < len; ++i) v[i] = (Real) (0.5 * std::sin (2 * kPi * 440.0 * i / SR)); return v; }

int main()
{
    // every program: finite, bounded, produces sound
    for (int p = 1; p <= kNumPrograms; ++p)
    {
        Rmx r;  r.prepare (SR);
        Params q;  q.program = p;  q.decay[0] = q.decay[1] = info (p).defDecay;
        q.pre[0] = info (p).defPre;  q.pre[1] = info (p).defPre;  q.hi[0] = q.hi[1] = info (p).defHi;
        r.setParams (q, true);
        std::vector<Real> L, R;  run (r, burst (int (3 * SR), 4800), L, R);
        bool fin = true;  double pk = 0;
        for (size_t i = 0; i < L.size(); ++i) { if (! std::isfinite ((double) L[i]) || ! std::isfinite ((double) R[i])) fin = false; pk = std::max ({ pk, (double) std::fabs (L[i]), (double) std::fabs (R[i]) }); }
        CHECK (fin, "finite");  CHECK (pk < 4.0, "bounded");
        if (p != 11) CHECK (pk > 0.001, "produces output");
    }
    // reverb tail: longer decay time -> more energy later
    {
        double e[2];
        for (int k = 0; k < 2; ++k)
        {
            Rmx r;  r.prepare (SR);  Params q;  q.program = 3;  q.decay[0] = k ? 4.0 : 1.0;  r.setParams (q, true);
            std::vector<Real> L, R;  run (r, impulse (int (4 * SR)), L, R);
            e[k] = rmsRange (L, int (1.5 * SR), int (2.0 * SR));
        }
        CHECK (e[1] > 3.0 * e[0], "decay time controls tail");
    }
    // RT60 roughly right on plate (-60 dB within a factor)
    {
        Rmx r;  r.prepare (SR);  Params q;  q.program = 4;  q.decay[0] = 2.0;  r.setParams (q, true);
        std::vector<Real> L, R;  run (r, impulse (int (6 * SR)), L, R);
        double e1 = rmsRange (L, int (0.3 * SR), int (0.5 * SR)), e2 = rmsRange (L, int (2.3 * SR), int (2.5 * SR));
        double dB = 20 * std::log10 (e2 / e1);                            // 2 s apart = one RT60 = about -60 dB
        CHECK (dB < -45 && dB > -80, "plate decay slope near RT60");
    }
    // high filter shortens HF decay: -9 darker than 0
    {
        double e[2];
        for (int k = 0; k < 2; ++k)
        {
            Rmx r;  r.prepare (SR);  Params q;  q.program = 3;  q.decay[0] = 3.0;  q.hi[0] = k ? -9 : 0;  r.setParams (q, true);
            std::vector<Real> in (int (3 * SR), 0);  for (int i = 0; i < 200; ++i) in[i] = (Real) (0.5 * ((i * 7) % 11 - 5) / 5.0);
            std::vector<Real> L, R;  run (r, in, L, R);
            e[k] = rmsRange (L, int (1.5 * SR), int (2.0 * SR));
        }
        CHECK (e[1] < e[0], "high filter -9 reduces late energy");
    }
    // low filter + increases late energy
    {
        double e[2];
        for (int k = 0; k < 2; ++k)
        {
            Rmx r;  r.prepare (SR);  Params q;  q.program = 3;  q.decay[0] = 2.0;  q.lo[0] = k ? 9 : -9;  r.setParams (q, true);
            std::vector<Real> L, R;  run (r, impulse (int (3 * SR)), L, R);
            e[k] = rmsRange (L, int (1.5 * SR), int (2.0 * SR));
        }
        CHECK (e[1] > e[0], "low filter +9 gives more late energy than -9");
    }
    // predelay: first output arrives later
    {
        int first[2];
        for (int k = 0; k < 2; ++k)
        {
            Rmx r;  r.prepare (SR);  Params q;  q.program = 4;  q.pre[0] = k ? 100 : 0;  r.setParams (q, true);
            std::vector<Real> L, R;  run (r, impulse (int (1 * SR)), L, R);
            first[k] = 0;  for (size_t i = 0; i < L.size(); ++i) if (std::fabs ((double) L[i]) > 1e-4) { first[k] = (int) i; break; }
        }
        CHECK (first[1] - first[0] > int (0.09 * SR) && first[1] - first[0] < int (0.11 * SR), "predelay 100 ms");
    }
    // ECHO: delay time and independent output B
    {
        Rmx r;  r.prepare (SR);  Params q;  q.program = 7;  q.pre[0] = 300;  q.pre[1] = 100;  q.decay[0] = q.decay[1] = 0;  r.setParams (q, true);
        std::vector<Real> L, R;  run (r, impulse (int (1 * SR)), L, R);
        int a = 0, b = 0;
        for (size_t i = 0; i < L.size(); ++i) { if (! a && std::fabs ((double) L[i]) > 0.1) a = (int) i;  if (! b && std::fabs ((double) R[i]) > 0.1) b = (int) i; }
        CHECK (std::abs (a - int (0.3 * SR)) <= 3, "echo A 300 ms");  CHECK (std::abs (b - int (0.1 * SR)) <= 3, "echo B 100 ms");
    }
    // DELAY: output 1 straight through, output 2 delayed
    {
        Rmx r;  r.prepare (SR);  Params q;  q.program = 10;  q.pre[0] = 500;  q.decay[0] = 0;  r.setParams (q, true);
        std::vector<Real> L, R;  run (r, impulse (int (1 * SR)), L, R);
        CHECK (std::fabs ((double) L[0] - 0.5) < 1e-6, "delay out1 dry");
        int b = 0;  for (size_t i = 0; i < R.size(); ++i) if (std::fabs ((double) R[i]) > 0.1) { b = (int) i; break; }
        CHECK (std::abs (b - int (0.5 * SR)) <= 3, "delay out2 500 ms");
    }
    // CHORUS: five voices spread in time
    {
        Rmx r;  r.prepare (SR);  Params q;  q.program = 6;  q.pre[0] = 20;  q.decay[0] = 0;  r.setParams (q, true);
        std::vector<Real> L, R;  run (r, impulse (int (0.3 * SR)), L, R);
        int hits = 0;  bool in = false;
        for (size_t i = 0; i < L.size(); ++i) { double m = std::fabs ((double) L[i]) + std::fabs ((double) R[i]); if (m > 0.02 && ! in) { ++hits; in = true; } else if (m < 0.002) in = false; }
        CHECK (hits >= 4, "chorus voices");
    }
    // FREEZE: 0.1 holds sound, 0.0 lets it die
    {
        double e[2];
        for (int k = 0; k < 2; ++k)
        {
            Rmx r;  r.prepare (SR);  Params q;  q.program = 11;  q.decay[0] = k ? 0.1 : 0.0;  r.setParams (q, true);
            std::vector<Real> L, R;  run (r, burst (int (6 * SR), 9600), L, R);
            e[k] = rmsRange (L, int (4 * SR), int (5 * SR));
        }
        CHECK (e[1] > 20.0 * std::max (e[0], 1e-9), "freeze holds");
    }
    // AMBIENCE 9.9 near infinite
    {
        Rmx r;  r.prepare (SR);  Params q;  q.program = 1;  q.decay[0] = 9.9;  r.setParams (q, true);
        std::vector<Real> L, R;  run (r, burst (int (8 * SR), 4800), L, R);
        double a = rmsRange (L, int (2 * SR), int (3 * SR)), b = rmsRange (L, int (6 * SR), int (7 * SR));
        CHECK (a > 1e-4 && b > 0.5 * a, "ambience 9.9 sustains");
    }
    // program change: mute and no clicks, new program arrives
    {
        Rmx r;  r.prepare (SR);  Params q;  q.program = 3;  r.setParams (q, true);
        std::vector<Real> in (int (1 * SR), (Real) 0.1), L, R;  run (r, in, L, R);
        q.program = 5;  r.setParams (q);  run (r, in, L, R);
        CHECK (r.currentProgram() == 5, "program switched");
        double mx = 0;  for (size_t i = 1; i < L.size(); ++i) mx = std::max (mx, (double) std::fabs (L[i] - L[i - 1]));
        CHECK (mx < 0.2, "no click on change");
    }
    // clamps
    {
        Rmx r;  r.prepare (SR);  Params q;  q.program = 99;  q.pre[0] = 99999;  q.decay[0] = 50;  q.lo[0] = 40;  q.hi[0] = 40;  r.setParams (q, true);
        std::vector<Real> L, R;  run (r, impulse (4800), L, R);
        CHECK (r.currentProgram() == kNumPrograms, "program clamp");
    }
    // sample-rate sweep
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        Rmx r;  r.prepare (sr);  Params q;  q.program = 3;  r.setParams (q, true);
        std::vector<Real> in ((size_t) sr, 0), L, R;  in[0] = (Real) 0.5;
        L.assign (in.size(), 0);  R.assign (in.size(), 0);  r.process (in.data(), nullptr, L.data(), R.data(), (int) in.size());
        bool ok = true;  for (auto v : L) if (! std::isfinite ((double) v)) ok = false;
        CHECK (ok, "sr finite");
    }
    std::printf ("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
