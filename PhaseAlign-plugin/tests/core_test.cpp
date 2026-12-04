#include "../Source/dsp/PhaseCore.h"
#include <cstdio>
#include <vector>
using namespace pa;
static int fails = 0, checks = 0;
#define CHECK(c, msg) do { ++checks; if (!(c)) { ++fails; std::printf ("FAIL: %s (line %d)\n", msg, __LINE__); } } while (0)

// phase of R relative to L at one frequency, measured on the output (degrees, -180..180)
static double measure (double sr, double f, double setDeg, double* gainDb = nullptr)
{
    PhaseAlign p;  p.prepare (sr);  p.setParams (setDeg, false);  p.reset();
    const int n = (int) (sr * 1.5);
    std::vector<Real> l (n), r (n), ol (n), orr (n);
    for (int i = 0; i < n; ++i) { l[i] = (Real) std::sin (2 * kPi * f * i / sr);  r[i] = l[i]; }
    p.process (l.data(), r.data(), ol.data(), orr.data(), n);
    double sLs = 0, sLc = 0, sRs = 0, sRc = 0;
    for (int i = n / 2; i < n; ++i)
    {
        const double s = std::sin (2 * kPi * f * i / sr), c = std::cos (2 * kPi * f * i / sr);
        sLs += ol[i] * s; sLc += ol[i] * c; sRs += orr[i] * s; sRc += orr[i] * c;
    }
    if (gainDb) *gainDb = 20 * std::log10 (std::hypot (sRs, sRc) / std::hypot (sLs, sLc));
    double d = std::atan2 (sRc, sRs) - std::atan2 (sLc, sLs);          // phase = atan2(cos part, sin part)
    d = std::remainder (d, 2 * kPi);
    return d * 180.0 / kPi;
}

int main()
{
    // 1. the rotator delivers the angle that is set, at every frequency, at the common sample rates
    const double rates[] = { 44100, 48000, 96000, 192000 };
    const double angles[] = { -180, -135, -90, -45, -10, 0, 25, 45, 90, 135, 180 };
    const double freqs[] = { 30, 50, 100, 250, 1000, 4000, 10000, 16000, 20000 };
    for (double sr : rates)
        for (double a : angles)
            for (double f : freqs)
            {
                double g;  const double m = measure (sr, f, a, &g);
                const double e = std::fabs (std::remainder (m - a, 360.0));
                CHECK (e < 1.0, "phase angle within 1 degree");
                CHECK (std::fabs (g) < 0.05, "no level change");
            }
    // 2. +-180 is an exact polarity flip
    {
        PhaseAlign p;  p.prepare (48000);  p.setParams (180.0, false);  p.reset();
        std::vector<Real> l (4800), r (4800), ol (4800), orr (4800);
        for (int i = 0; i < 4800; ++i) l[i] = r[i] = (Real) std::sin (2 * kPi * 440.0 * i / 48000.0);
        p.process (l.data(), r.data(), ol.data(), orr.data(), 4800);
        double sum = 0;  for (int i = 2400; i < 4800; ++i) sum += std::fabs ((double) ol[i] + (double) orr[i]);
        CHECK (sum / 2400 < 1e-3, "180 deg is an inversion");
    }
    // 3. the meter reads 0 deg for mono, 90 for uncorrelated, 180 for inverted; level independent
    for (double lvl : { 0.001, 0.1, 1.0 })
    {
        PhaseAlign p;  p.prepare (48000);  p.setParams (0.0, true);  p.reset();    // bypass: reads the inputs
        const int n = 48000 * 3;
        std::vector<Real> l (n), r (n), ol (n), orr (n);
        unsigned s = 1;  auto rnd = [&] { s = s * 1664525u + 1013904223u; return (double) (s >> 8) / 8388608.0 - 1.0; };
        for (int i = 0; i < n; ++i) l[i] = (Real) (lvl * rnd());
        for (int i = 0; i < n; ++i) r[i] = l[i];
        p.process (l.data(), r.data(), ol.data(), orr.data(), n);
        CHECK (p.angleDeg() < 3.0, "mono reads 0");
        for (int i = 0; i < n; ++i) r[i] = -l[i];
        p.process (l.data(), r.data(), ol.data(), orr.data(), n);
        CHECK (p.angleDeg() > 177.0, "inverted reads 180");
        for (int i = 0; i < n; ++i) r[i] = (Real) (lvl * rnd());
        p.process (l.data(), r.data(), ol.data(), orr.data(), n);
        CHECK (std::fabs (p.angleDeg() - 90.0) < 8.0, "uncorrelated reads about 90");
    }
    // 4. aligning: R inverted, rotate 180 in the unit (reads the output): the meter goes from 180 to 0
    {
        PhaseAlign p;  p.prepare (48000);  p.setParams (180.0, false);  p.reset();
        const int n = 48000 * 3;
        std::vector<Real> l (n), r (n), ol (n), orr (n);
        unsigned s = 7;  auto rnd = [&] { s = s * 1664525u + 1013904223u; return (double) (s >> 8) / 8388608.0 - 1.0; };
        for (int i = 0; i < n; ++i) { l[i] = (Real) (0.3 * rnd());  r[i] = -l[i]; }
        p.process (l.data(), r.data(), ol.data(), orr.data(), n);
        CHECK (p.angleDeg() < 3.0, "inverted channel aligned by 180");
        p.setParams (180.0, true);                                                     // OUT: bypass reads the inputs
        p.process (l.data(), r.data(), ol.data(), orr.data(), n);
        CHECK (p.angleDeg() > 177.0, "bypass reads the inputs");
    }
    // 5. input meters see the input level; output finite; float build
    {
        PhaseAlign p;  p.prepare (44100);  p.setParams (60.0, false);  p.reset();
        std::vector<Real> l (44100), r (44100), ol (44100), orr (44100);
        for (int i = 0; i < 44100; ++i) { l[i] = (Real) (0.5 * std::sin (0.05 * i));  r[i] = (Real) (0.25 * std::sin (0.05 * i)); }
        p.process (l.data(), r.data(), ol.data(), orr.data(), 44100);
        CHECK (std::fabs (p.peakIn (0) - 0.5) < 0.02 && std::fabs (p.peakIn (1) - 0.25) < 0.02, "input peaks");
        bool fin = true;  for (int i = 0; i < 44100; ++i) if (! std::isfinite ((double) ol[i]) || ! std::isfinite ((double) orr[i])) fin = false;
        CHECK (fin, "finite");
    }
    // 6. a sweep of the knob is smooth (no clicks)
    {
        PhaseAlign p;  p.prepare (48000);  p.setParams (0.0, false);  p.reset();
        const int n = 48000;
        std::vector<Real> l (n), r (n), ol (n), orr (n);
        for (int i = 0; i < n; ++i) l[i] = r[i] = (Real) (0.5 * std::sin (2 * kPi * 200.0 * i / 48000.0));
        p.setParams (-170.0, false);
        p.process (l.data(), r.data(), ol.data(), orr.data(), n);
        double mx = 0;  for (int i = 1; i < n; ++i) mx = std::max (mx, std::fabs ((double) orr[i] - (double) orr[i - 1]));
        CHECK (mx < 0.1, "no click on a jump to -170");
    }
    std::printf ("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
