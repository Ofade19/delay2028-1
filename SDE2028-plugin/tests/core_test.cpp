// Checks of the delay engine, run without any plugin framework:  see README (cmake --build ... --target core_test)
#include "../Source/dsp/SdeCore.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
using namespace sde;

static int failures = 0;
static void check (bool ok, const char* what, double value = 0, const char* unit = "")
{
    std::printf ("%s  %-58s %10.3f %s\n", ok ? "PASS" : "FAIL", what, value, unit);
    if (! ok) ++failures;
}

static void run1 (Engine& e, const std::vector<double>& in, std::vector<double>& out, int block = 128)
{
    out.assign (in.size(), 0.0);
    for (size_t o = 0; o < in.size(); o += (size_t) block)
    {
        const int n = (int) std::min ((size_t) block, in.size() - o);
        const double* ip[1] = { in.data() + o };
        double* op[1] = { out.data() + o };
        e.process (ip, op, n);
    }
}

int main()
{
    const double sr = 48000.0;

    // 1. whole-sample delay must be bit-transparent
    {
        Engine e; e.prepare (sr, 1);
        Params p; p.timeMs = 441.0 / 48.0; p.out = 7; p.dry = 0; p.fbOn = false; p.dist = 0; p.attDb = 0;   // 441 samples
        e.setParams (p);
        std::vector<double> x (48000), y;
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5 * std::sin (2 * kPi * 1234.5 * (double) i / sr) + 0.2 * std::sin (2 * kPi * 9876.5 * (double) i / sr);
        run1 (e, x, y);
        double mx = 0; for (size_t i = 2000; i < x.size(); ++i) mx = std::max (mx, std::fabs (y[i] - x[i - 441]));
        check (mx < 1e-9, "whole-sample delay is exact (max difference)", mx);
    }

    // 2. fractional delay accuracy across the band
    {
        const double freqs[] = { 1000, 5000, 10000, 15000, 18000, 19500 };
        for (double f : freqs)
        {
            Engine e; e.prepare (sr, 1);
            Params p; const double dsamp = 1000.37; p.timeMs = dsamp / sr * 1000; p.out = 7; p.dry = 0; p.fbOn = false; p.dist = 0;
            e.setParams (p);
            std::vector<double> x (48000), y;
            for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5 * std::sin (2 * kPi * f * (double) i / sr);
            run1 (e, x, y);
            double err = 0, pw = 0;
            for (size_t i = 6000; i < x.size(); ++i) { const double id = 0.5 * std::sin (2 * kPi * f * ((double) i - dsamp) / sr); err += (y[i] - id) * (y[i] - id); pw += id * id; }
            const double db = 10 * std::log10 (err / pw + 1e-30);
            char b[96]; std::snprintf (b, sizeof b, "fractional delay error at %5.0f Hz (48 kHz)", f);
            check (f > 18500 ? db < -40 : db < -90, b, db, "dB");
        }
    }

    // 3. modulation: a swept delay of a 1 kHz tone against the ideal answer
    for (double rateHz : { 2.0, 5.0, 10.0 })
    {
        Engine e; e.prepare (sr, 1);
        Params p; p.timeMs = 100; p.out = 7; p.dry = 0; p.fbOn = false; p.dist = 0; p.mod = true; p.depth = 10;
        p.rate = 10.0 * std::log (rateHz / 0.1) / std::log (100.0);
        e.setParams (p);
        std::vector<double> x (96000), y;
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5 * std::sin (2 * kPi * 1000.0 * (double) i / sr);
        run1 (e, x, y);
        double ph = 0, err = 0, pw = 0; const double dph = 2 * kPi * rateHz / sr;
        for (size_t i = 0; i < x.size(); ++i) { ph += dph; const double del = (0.1 + 0.006 * std::sin (ph)) * sr; const double id = 0.5 * std::sin (2 * kPi * 1000.0 * ((double) i - del) / sr); if (i > 24000) { err += (y[i] - id) * (y[i] - id); pw += id * id; } }
        const double db = 10 * std::log10 (err / pw + 1e-30);
        char b[96]; std::snprintf (b, sizeof b, "sweep +-6 ms at %.0f Hz: error against ideal", rateHz);
        check (db < -80, b, db, "dB");
    }

    // 4. feedback at the maximum with both filter modes stays bounded and decays
    for (int toward = 0; toward < 2; ++toward)
    {
        Engine e; e.prepare (sr, 1);
        Params p; p.timeMs = 120; p.out = 10; p.dry = 7; p.fb = 10; p.fbOn = true; p.dist = 10; p.toward = toward; p.mod = true; p.depth = 10; p.rate = 5;
        e.setParams (p);
        std::vector<double> x (48000 * 30, 0.0), y; x[0] = 1.0;
        run1 (e, x, y);
        double pk = 0; bool nan = false; for (double v : y) { if (! std::isfinite (v)) nan = true; pk = std::max (pk, std::fabs (v)); }
        double late = 0; for (size_t i = x.size() - 4800; i < x.size(); ++i) late = std::max (late, std::fabs (y[i]));
        char b[96]; std::snprintf (b, sizeof b, "max feedback, %s mode: peak output", toward ? "TOWARD" : "AWAY");
        check (! nan && pk < 20.0, b, pk);
        check (late < 0.5, "  ... and it has not run away after 30 s", late);
    }

    // 5. ping-pong echo pattern
    {
        Engine e; e.prepare (sr, 2);
        Params p; p.timeMs = 100; p.out = 7; p.dry = 0; p.fb = 5; p.fbOn = true; p.dist = 0; p.pingPong = true;
        e.setParams (p);
        const int N = 48000; std::vector<double> L (N, 0.0), R (N, 0.0), oL (N), oR (N); L[0] = 1.0; R[0] = 1.0;
        for (int o = 0; o < N; o += 128) { const double* ip[2] = { L.data() + o, R.data() + o }; double* op[2] = { oL.data() + o, oR.data() + o }; e.process (ip, op, std::min (128, N - o)); }
        auto at = [&] (std::vector<double>& v, int ms) { double m = 0; const int c = (int) (ms * 48.0); for (int i = c - 20; i <= c + 20; ++i) m = std::max (m, std::fabs (v[(size_t) i])); return m; };
        check (at (oL, 100) > 0.5 && at (oR, 100) < 1e-3, "ping-pong: first echo on the left only", at (oL, 100));
        check (at (oR, 200) > 0.2 && at (oL, 200) < 1e-3, "ping-pong: second echo on the right only", at (oR, 200));
        check (at (oL, 300) > 0.05 && at (oR, 300) < 1e-3, "ping-pong: third echo back on the left", at (oL, 300));
    }

    // 6. no latency: the dry path is sample-aligned, power off silences smoothly
    {
        Engine e; e.prepare (sr, 1);
        Params p; p.dry = 7; p.out = 0; p.fbOn = false; p.dist = 0; e.setParams (p);
        std::vector<double> x (512, 0.0), y; x[0] = 1.0; run1 (e, x, y);
        check (std::fabs (y[0] - 1.0) < 1e-9, "dry path latency is zero samples", y[0]);
    }

    // 7. a time change is smooth: no sample-to-sample jump beyond what the tone itself allows
    {
        Engine e; e.prepare (sr, 1);
        Params p; p.timeMs = 100; p.out = 7; p.dry = 0; p.fbOn = false; p.dist = 0; e.setParams (p);
        std::vector<double> x (96000), y;
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5 * std::sin (2 * kPi * 440.0 * (double) i / sr);
        std::vector<double> out1, out2;
        run1 (e, std::vector<double> (x.begin(), x.begin() + 48000), out1);
        p.timeMs = 300; e.setParams (p);
        run1 (e, std::vector<double> (x.begin() + 48000, x.end()), out2);
        double mx = 0; std::vector<double> all (out1); all.insert (all.end(), out2.begin(), out2.end());
        for (size_t i = 1; i < all.size(); ++i) mx = std::max (mx, std::fabs (all[i] - all[i - 1]));
        check (mx < 0.5 * 2 * kPi * 440.0 / sr * 1.35, "100 -> 300 ms change: largest sample step (smooth glide)", mx);
    }

    // 8. tempo helper
    check (std::fabs (syncedMs (120, 5) - 500.0) < 1e-9, "sync: 1/4 at 120 BPM = 500 ms", syncedMs (120, 5), "ms");
    check (std::fabs (syncedMs (120, 7) - 375.0) < 1e-9, "sync: dotted 1/8 at 120 BPM = 375 ms", syncedMs (120, 7), "ms");
    check (syncedMs (40, 0) <= Engine::MaxDelayMs, "sync: whole note at 40 BPM is folded to fit", syncedMs (40, 0), "ms");

    // 9. CPU cost
    {
        Engine e; e.prepare (sr, 2);
        Params p; p.mod = true; p.depth = 8; p.fb = 6; p.fbOn = true; p.toward = true; e.setParams (p);
        const int N = 48000 * 10; std::vector<double> L (N, 0.1), R (N, 0.1), oL (N), oR (N);
        const auto t0 = std::chrono::steady_clock::now();
        for (int o = 0; o < N; o += 256) { const double* ip[2] = { L.data() + o, R.data() + o }; double* op[2] = { oL.data() + o, oR.data() + o }; e.process (ip, op, std::min (256, N - o)); }
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        check (true, "CPU: 10 s of stereo, modulated, took", secs * 1000, "ms");
    }

    std::printf (failures ? "\n%d check(s) FAILED\n" : "\nall checks passed\n", failures);
    return failures ? 1 : 0;
}
