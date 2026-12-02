// =====================================================================================================
//  core_test.cpp  -  tests for the M-ONE XL engine (no JUCE needed).   core_test [-v]
//  Measures what can be measured: reverb time against Decay, colour, high cut, predelay, levels, delay times,
//  feedback, pitch accuracy, EQ response, compressor / gate curves, tremolo depth, phaser notches, routings,
//  stability at extreme settings, block-size independence, sample rates, speed.
// =====================================================================================================
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include "../Source/dsp/MoneCore.h"
#if __has_include("../Source/dsp/MonePresets.h")
 #include "../Source/dsp/MonePresets.h"
 #define HAVE_PRESETS 1
#endif
#if defined(__SSE__)
 #include <xmmintrin.h>
#endif
#if defined(__SSE3__)
 #include <pmmintrin.h>
#endif

using namespace mone;
static int nChecks = 0, nFail = 0;
static bool verbose = false;
#define CHECK(cond, ...) do { ++nChecks; if (! (cond)) { ++nFail; std::printf ("  FAIL: "); std::printf (__VA_ARGS__); std::printf ("   [%s:%d]\n", __FILE__, __LINE__); } } while (0)
#define SHOW(...) do { if (verbose) { std::printf (__VA_ARGS__); } } while (0)
static void section (const char* s) { std::printf ("%s\n", s); }

using Buf = std::vector<Real>;
static double SR = 48000.0;

// ---- helpers ---------------------------------------------------------------------------------------------
struct Run { Buf l, r; };

static Run runSlot (EngineState st, const Run& in, Tempo t = {}, int block = 256)
{
    Slot s; s.prepare (SR, 512);
    s.set (st, t);
    Run out; out.l.assign (in.l.size(), 0); out.r.assign (in.l.size(), 0);
    for (size_t p = 0; p < in.l.size(); p += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, in.l.size() - p);
        s.process (&in.l[p], &in.r[p], &out.l[p], &out.r[p], n);
    }
    return out;
}
static Run impulse (size_t n, double amp = 1.0) { Run r; r.l.assign (n, 0); r.r.assign (n, 0); r.l[0] = r.r[0] = (Real) amp; return r; }
static Run noise (size_t n, double amp, uint32_t seed = 7)
{
    Run r; r.l.resize (n); r.r.resize (n);
    for (size_t i = 0; i < n; ++i) { r.l[i] = (Real) ((detail::rand01 (seed) * 2 - 1) * 1.7320508 * amp); r.r[i] = (Real) ((detail::rand01 (seed) * 2 - 1) * 1.7320508 * amp); }
    return r;
}
static Run sine (size_t n, double hz, double amp)
{
    Run r; r.l.resize (n); r.r.resize (n);
    for (size_t i = 0; i < n; ++i) r.l[i] = r.r[i] = (Real) (amp * std::sin (2 * kPi * hz * (double) i / SR));
    return r;
}
static double rms (const Buf& b, size_t a, size_t e) { double s = 0; for (size_t i = a; i < e; ++i) s += (double) b[i] * b[i]; return std::sqrt (s / (double) std::max<size_t> (e - a, 1)); }
static double db (double g) { return 20.0 * std::log10 (std::max (g, 1e-12)); }
static bool finite (const Buf& b) { for (auto v : b) if (! std::isfinite (v)) return false; return true; }
static double peak (const Buf& b, size_t a = 0, size_t e = (size_t) -1) { double p = 0; for (size_t i = a; i < std::min (e, b.size()); ++i) p = std::max (p, std::fabs ((double) b[i])); return p; }

// reverb time by Schroeder backward integration in an octave band (T20 extrapolated to 60 dB)
static double rt60Band (const Buf& ir, double fc, double sr, double minDecayDb = 25.0)
{
    Buf x = ir;
    if (fc > 0)
    {
        detail::Biquad a, b, c, d;
        a.bandpass (fc, 1.41, sr);  b.bandpass (fc, 1.41, sr);  c.bandpass (fc, 1.41, sr);  d.bandpass (fc, 1.41, sr);
        for (auto& v : x) v = d.process (c.process (b.process (a.process (v))));
    }
    // find the end of useful signal: trim the noise floor
    const size_t n = x.size();
    std::vector<double> e (n);
    double acc = 0;
    for (size_t i = n; i-- > 0;) { acc += (double) x[i] * x[i]; e[i] = acc; }
    // use only the part before the energy falls below -45 dB (avoid the floor)
    const double e0 = e[0];
    size_t i5 = 0, i25 = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double d = 10.0 * std::log10 (e[i] / e0 + 1e-30);
        if (! i5 && d <= -5.0) i5 = i;
        if (! i25 && d <= -5.0 - minDecayDb) { i25 = i; break; }
    }
    if (! i5 || ! i25 || i25 <= i5) return -1.0;
    return (double) (i25 - i5) / sr * (60.0 / minDecayDb);
}

static EngineState rvState (int fx, double decay, int size = 1)
{
    EngineState s; s.setDefaults (fx);
    s.set (Decay, decay).set (Size, size).set (ReflectLvl, -100).set (ReverbLvl, 0).set (Predelay, 0).set (FxLevel, 100);
    return s;
}

// =====================================================================================================
static void testTables()
{
    section ("tables / manual ranges");
    for (int fx = 1; fx < NumFx; ++fx)
    {
        const FxInfo& I = fxInfo (fx);
        CHECK (I.n > 0 && I.n <= MaxParams, "%s has %d params", I.name, I.n);
        bool ok = true;
        for (int i = 0; i < I.n; ++i)
        {
            const PDef& d = I.p[i];
            if (d.def < d.lo || d.def > d.hi || d.lo >= d.hi) ok = false;
            for (int j = i + 1; j < I.n; ++j) if (I.p[j].id == d.id) ok = false;
            if (std::fabs (fromNorm (d, toNorm (d, d.def)) - d.def) > 1e-6 * std::max (1.0, std::fabs (d.def))) ok = false;
        }
        CHECK (ok, "%s: defaults/ranges/ids", I.name);
    }
    auto rng = [] (int fx, Id id, double lo, double hi) { const FxInfo& I = fxInfo (fx); const int s = I.slotOf (id); return s >= 0 && I.p[s].lo == lo && I.p[s].hi == hi; };
    CHECK (rng (Hall, Decay, 0.02, 20) && rng (Plate1, Decay, 0.02, 20) && rng (Live, Decay, 0.02, 20) && rng (Spring, Decay, 0.02, 20), "20 s decay types");
    CHECK (rng (Room, Decay, 0.02, 2.5) && rng (SmallRoom, Decay, 0.02, 2.5) && rng (Ambience, Decay, 0.02, 2.5), "2.5 s decay types");
    CHECK (rng (Hall, Predelay, 0, 100) && rng (Hall, HighCut, 501.2, 20000) && rng (Hall, HighColor, -50, 50) && rng (Hall, ReflectLvl, -100, 0), "reverb ranges");
    CHECK (rng (Hall, ModSpeed, -25, 25) && rng (Hall, ModDepth, -25, 25) && rng (Hall, FxLevel, 0, 100), "mod ranges");
    CHECK (fxInfo (Hall).n == 12 && fxInfo (Room).n == 12 && fxInfo (SmallRoom).n == 12 && fxInfo (Plate1).n == 11 && fxInfo (Plate2).n == 12
           && fxInfo (Live).n == 11 && fxInfo (Ambience).n == 12 && fxInfo (Spring).n == 6, "reverb parameter counts as in the manual");
    CHECK (rng (Delay1, Time1, 0, 4000) && rng (Delay1, FB1, -100, 100) && rng (Delay1, HighCut, 500, 20000) && rng (Delay1, LowCut, 19.9, 2000), "delay ranges");
    CHECK (rng (Delay2, Offset, 0, 200) && fxInfo (Delay2).n == 12 && rng (PingPong, Time1, 0, 1800) && rng (PingPong, Width, -100, 100)
           && rng (PingPong, HighCut, 2000, 20000) && rng (PingPong, LowCut, 19.95, 2000), "two tap / pingpong ranges");
    CHECK (rng (ChorusClassic, Speed, 0.05, 19.2) && rng (ChorusClassic, DelayMs, 0, 100) && rng (FlangeClassic, FB1, -100, 100) && fxInfo (Chorus4).n == 3, "chorus/flange");
    CHECK (rng (PitchDetune, Pitch1, -50, 50) && rng (PitchShift, Pitch1, -1200, 1200) && fxInfo (PitchShift).n == 9, "pitch");
    CHECK (fxInfo (ParamEQ).n == 16 && rng (ParamEQ, LowFreq, 19.95, 5010) && rng (ParamEQ, HighFreq, 501.2, 20000) && rng (ParamEQ, BW1, 0.1, 4) && rng (ParamEQ, G2, -12, 12)
           && rng (ParamEQ, LowSlope, 3, 12), "EQ");
    CHECK (rng (Compressor, Threshold, -60, 0) && rng (Compressor, Release, 10, 100) && rng (Compressor, MakeGain, -100, 30) && rng (Limiter, Attack, 0.3, 100)
           && rng (Limiter, Release, 20, 7000) && rng (Gate, Attack, 0.5, 100) && rng (DeEsser, Freq, 1000, 20000) && rng (DeEsser, Attack, 0.5, 50), "dynamics");
    CHECK (rng (TremoloHard, Speed, 0.05, 19.2) && rng (PhaserVintage, FB1, -100, 100) && fxInfo (PhaserVintage).n == 5, "tremolo / phaser");
    CHECK (std::string (formatValue (fxInfo (Delay1).p[2], -25)) == "25L" && std::string (formatValue (fxInfo (Hall).p[2], 3)) == "XL", "formatting");
    CHECK (std::fabs (subdivQuarters (6) - 1.0) < 1e-12 && std::fabs (subdivQuarters (9) - 0.5) < 1e-12 && std::fabs (subdivQuarters (8) - 0.75) < 1e-12 && subdivQuarters (0) == 0, "subdivisions");
}

// =====================================================================================================
static void testReverbTimes()
{
    section ("reverb time against Decay (octave band 1 kHz, impulse response)");
    struct Case { int fx; const char* name; };
    const Case types[] = { { Hall, "Hall" }, { Room, "Room" }, { SmallRoom, "SmallRoom" }, { Plate1, "Plate1" }, { Plate2, "Plate2" }, { Live, "Live" }, { Ambience, "Ambience" } };
    int worstFx = 0; double worst = 0;
    for (auto& c : types)
    {
        const double maxD = fxInfo (c.fx).p[0].hi;
        const double decays[] = { 0.3, 0.8, 1.5, 2.5, 6.0 };
        for (double d : decays)
        {
            if (d > maxD) continue;
            for (int size = 0; size < 4; size += 3)
            {
                const size_t n = (size_t) (SR * std::min (d * 1.8 + 1.0, 14.0));
                auto out = runSlot (rvState (c.fx, d, size), impulse (n, 0.5));
                Buf mix (n);
                for (size_t i = 0; i < n; ++i) mix[i] = (out.l[i] + out.r[i]) * (Real) 0.5;
                const double rt = rt60Band (mix, 1000.0, SR);
                const double err = rt / d - 1.0;
                SHOW ("  %-9s size %d decay %.1f -> %.2f s (%+.0f %%)\n", c.name, size, d, rt, err * 100);
                CHECK (rt > 0 && std::fabs (err) < 0.18, "%s size %d decay %.2f measured %.2f", c.name, size, d, rt);
                if (std::fabs (err) > worst) { worst = std::fabs (err); worstFx = c.fx; }
            }
        }
    }
    SHOW ("  worst error %.0f %% (%s)\n", worst * 100, fxInfo (worstFx).name);
    // Spring
    {
        EngineState s; s.setDefaults (Spring); s.set (Decay, 2.0).set (Predelay, 0);
        const size_t n = (size_t) (SR * 5);
        auto out = runSlot (s, impulse (n, 0.5));
        const double rt = rt60Band (out.l, 1000.0, SR);
        SHOW ("  Spring decay 2.0 -> %.2f s\n", rt);
        CHECK (rt > 1.2 && rt < 3.0, "spring decay 2.0 measured %.2f", rt);
    }
}

static void testReverbControls()
{
    section ("reverb controls: colour, high cut, predelay, levels, FX level, size");
    const size_t n = (size_t) (SR * 6);
    auto ir = [&] (EngineState s) { auto o = runSlot (s, impulse (n, 0.5)); Buf m (n); for (size_t i = 0; i < n; ++i) m[i] = (o.l[i] + o.r[i]) * (Real) 0.5; return m; };
    // low colour
    {
        auto base = rt60Band (ir (rvState (Hall, 2.0, 2)), 125.0, SR), up = rt60Band (ir ([&] { auto s = rvState (Hall, 2.0, 2); s.set (LowColor, 50); return s; }()), 125.0, SR),
             dn = rt60Band (ir ([&] { auto s = rvState (Hall, 2.0, 2); s.set (LowColor, -50); return s; }()), 125.0, SR);
        SHOW ("  Low Color 125 Hz: %.2f / %.2f / %.2f s\n", dn, base, up);
        CHECK (up > base * 1.4 && dn < base * 0.7, "low colour moves the 125 Hz decay (%.2f %.2f %.2f)", dn, base, up);
        auto mid = rt60Band (ir ([&] { auto s = rvState (Hall, 2.0, 2); s.set (LowColor, 50); return s; }()), 1000.0, SR);
        auto mid0 = rt60Band (ir (rvState (Hall, 2.0, 2)), 1000.0, SR);
        CHECK (std::fabs (mid / mid0 - 1.0) < 0.12, "low colour leaves the mid band alone (%.2f vs %.2f)", mid, mid0);
    }
    // high colour
    {
        auto base = rt60Band (ir (rvState (Hall, 2.0, 2)), 8000.0, SR);
        auto up = rt60Band (ir ([&] { auto s = rvState (Hall, 2.0, 2); s.set (HighColor, 50); return s; }()), 8000.0, SR);
        auto dn = rt60Band (ir ([&] { auto s = rvState (Hall, 2.0, 2); s.set (HighColor, -50); return s; }()), 8000.0, SR);
        SHOW ("  High Color 8 kHz: %.2f / %.2f / %.2f s\n", dn, base, up);
        CHECK (up > base * 1.3 && dn < base * 0.7, "high colour moves the 8 kHz decay (%.2f %.2f %.2f)", dn, base, up);
    }
    // high cut (6 dB/oct): energy above 8 kHz falls with the cutoff
    {
        auto bright = ir (rvState (Plate1, 1.5, 1));
        auto cut = ir ([&] { auto s = rvState (Plate1, 1.5, 1); s.set (HighCut, 1000); return s; }());
        auto band = [&] (const Buf& b, double fc) { detail::Biquad h1, h2; h1.highpass (fc, 0.7071, SR); h2.highpass (fc, 0.7071, SR); double e = 0; for (auto v : b) { const double y = h2.process (h1.process (v)); e += y * y; } return e; };
        const double ratio = db (std::sqrt (band (cut, 8000) / band (bright, 8000)));
        SHOW ("  High Cut 1 kHz: energy above 8 kHz %.1f dB\n", ratio);
        CHECK (ratio < -12.0, "high cut 1 kHz removes 8 kHz+ energy (%.1f dB)", ratio);
        auto flat = ir ([&] { auto s = rvState (Plate1, 1.5, 1); s.set (HighCut, 20000); return s; }());
        CHECK (std::fabs (db (rms (flat, 0, n) / rms (bright, 0, n))) < 0.01, "high cut 20 kHz is off");
    }
    // predelay
    for (double pd : { 0.0, 20.0, 50.0, 100.0 })
    {
        auto s = rvState (Room, 1.0, 1);  s.set (Predelay, pd).set (ReflectLvl, -100);
        auto o = runSlot (s, impulse ((size_t) (SR * 0.5), 1.0));
        // onset of the tail: first sample above -50 dB of the peak
        const double pk = peak (o.l); size_t on = 0; while (on < o.l.size() && std::fabs ((double) o.l[on]) < pk * 0.003) ++on;
        const double ms = (double) on / SR * 1000.0;
        SHOW ("  predelay %.0f ms -> onset %.1f ms\n", pd, ms);
        CHECK (ms >= pd * 0.92 && ms < pd + 12.0, "predelay %.0f ms onset %.1f ms", pd, ms);
    }
    // reflect level / reverb level
    {
        auto energy = [&] (EngineState s, size_t a, size_t e) { auto o = runSlot (s, impulse ((size_t) (SR * 0.6), 0.5)); return rms (o.l, a, e); };
        auto s0 = rvState (Room, 1.0, 2);  s0.set (ReflectLvl, 0);  s0.set (ReverbLvl, -100);
        auto s1 = s0;  s1.set (ReflectLvl, -12);
        const double a = energy (s0, 0, (size_t) (SR * 0.05)), b = energy (s1, 0, (size_t) (SR * 0.05));
        CHECK (std::fabs (db (b / a) + 12.0) < 0.3, "reflect level -12 dB gives %.2f dB", db (b / a));
        auto t0 = rvState (Room, 1.0, 2);  t0.set (ReverbLvl, 0);
        auto t1 = t0;  t1.set (ReverbLvl, -20);
        const double c = energy (t0, 0, (size_t) (SR * 0.5)), d = energy (t1, 0, (size_t) (SR * 0.5));
        CHECK (std::fabs (db (d / c) + 20.0) < 0.3, "reverb level -20 dB gives %.2f dB", db (d / c));
        auto t2 = t0; t2.set (ReverbLvl, -100);
        CHECK (energy (t2, 0, (size_t) (SR * 0.5)) < 1e-6, "reverb level -inf is silent (reflect -inf too)");
    }
    // FX level
    {
        auto s = rvState (Hall, 2.0, 1);  s.set (FxLevel, 100);
        auto s2 = s; s2.set (FxLevel, 50);
        auto n1 = noise ((size_t) (SR * 2), 0.2), n2 = n1;
        const double a = rms (runSlot (s, n1).l, (size_t) SR, (size_t) (SR * 2)), b = rms (runSlot (s2, n2).l, (size_t) SR, (size_t) (SR * 2));
        CHECK (std::fabs (db (b / a) + 6.02) < 0.3, "FX level 50%% gives %.2f dB", db (b / a));
    }
    // size: bigger early reflection span
    {
        auto last = [&] (int size) { auto s = rvState (Room, 0.05, size); s.set (ReflectLvl, 0).set (ReverbLvl, -100);
            auto o = runSlot (s, impulse ((size_t) (SR * 0.3), 1.0)); size_t e = 0; const double pk = peak (o.l); for (size_t i = 0; i < o.l.size(); ++i) if (std::fabs ((double) o.l[i]) > pk * 0.03) e = i; return (double) e / SR * 1000.0; };
        const double a = last (0), b = last (1), c = last (2), d = last (3);
        SHOW ("  early reflection span (ms): %.1f %.1f %.1f %.1f\n", a, b, c, d);
        CHECK (a < b && b < c && c < d, "size grows the reflection pattern");
    }
    // modulation
    {
        auto s = rvState (Hall, 3.0, 2); s.set (ModMode, 0);
        auto s1 = s; s1.set (ModMode, 1);
        auto s2 = s; s2.set (ModMode, 2);
        auto in = sine ((size_t) (SR * 4), 1000.0, 0.3);
        auto o0 = runSlot (s, in), o1 = runSlot (s1, in), o2 = runSlot (s2, in);
        // spectral spread of a pure tone in the tail: modulation broadens the line
        auto spread = [&] (const Run& o) { // energy outside +-3 Hz of 1 kHz relative to total, estimated via a narrow bandpass
            detail::Biquad bp1, bp2; bp1.bandpass (1000.0, 1000.0 / 3.0, SR); bp2.bandpass (1000.0, 1000.0 / 3.0, SR);
            double ein = 0, etot = 0;
            for (size_t i = (size_t) (SR * 2); i < o.l.size(); ++i) { const double y = bp2.process (bp1.process (o.l[i])); ein += y * y; etot += (double) o.l[i] * o.l[i]; }
            return ein / etot; };
        SHOW ("  tone kept within +-3 Hz: off %.2f smooth %.2f vintage %.2f\n", spread (o0), spread (o1), spread (o2));
        CHECK (spread (o0) > spread (o1) && spread (o1) > spread (o2) - 1e-3, "modulation spreads a held tone (off %.2f smooth %.2f vintage %.2f)", spread (o0), spread (o1), spread (o2));
        CHECK (finite (o2.l) && finite (o1.l), "mod finite");
    }
}

static void testReverbLevels()
{
    section ("reverb level calibration (white noise in, tail at 0 dB)");
    double lo = 99, hi = -99;
    for (int fx : { Hall, Room, SmallRoom, Plate1, Plate2, Live, Ambience })
        for (double d : { 0.1, 0.5, 1.5, 4.0 })
            for (int size = 0; size < 4; size += 1)
            {
                if (d > fxInfo (fx).p[0].hi) continue;
                auto in = noise ((size_t) (SR * 4), 0.2, 11);
                auto o = runSlot (rvState (fx, d, size), in);
                const double g = db (rms (o.l, (size_t) (SR * 2), (size_t) (SR * 4)) / rms (in.l, (size_t) (SR * 2), (size_t) (SR * 4)));
                lo = std::min (lo, g); hi = std::max (hi, g);
                SHOW ("  %-9s size %d decay %.1f: %+.1f dB\n", fxInfo (fx).name, size, d, g);
            }
    SHOW ("  spread %.1f .. %.1f dB\n", lo, hi);
    CHECK (hi - lo < 4.0, "wet level spread %.1f dB", hi - lo);
    CHECK (lo > -6.0 && hi < 2.0, "wet level around unity: %.1f .. %.1f dB", lo, hi);
}

static void testDensityAndStereo()
{
    section ("tail density and stereo");
    for (int fx : { Hall, Room, Plate1, Plate2, Live, Ambience })
    {
        auto s = rvState (fx, fx == Hall || fx == Plate1 || fx == Plate2 || fx == Live ? 2.0 : 1.0, 2);
        auto o = runSlot (s, impulse ((size_t) (SR * 3), 0.5));
        const size_t a = (size_t) (SR * 0.4), e = (size_t) (SR * 1.2);
        double sl = 0, sr_ = 0, slr = 0;
        for (size_t i = a; i < e; ++i) { sl += (double) o.l[i] * o.l[i]; sr_ += (double) o.r[i] * o.r[i]; slr += (double) o.l[i] * o.r[i]; }
        const double corr = slr / std::sqrt (sl * sr_ + 1e-30);
        // spectral ripple of the tail magnitude via a Hann windowed DFT on a few bins
        const int N = 4096; std::vector<double> mag;
        for (int k = 20; k < 1500; k += 3)
        {
            double re = 0, im = 0;
            for (int i = 0; i < N; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * kPi * i / N); const double x = o.l[a + (size_t) i] * w; re += x * std::cos (2 * kPi * k * i / N); im -= x * std::sin (2 * kPi * k * i / N); }
            mag.push_back (std::sqrt (re * re + im * im));
        }
        // fine-structure ripple: remove the smooth spectral tilt (moving average over 41 bins) first
        std::vector<double> dbm; for (auto x : mag) dbm.push_back (db (x));
        double v = 0; int cnt = 0;
        for (size_t i = 20; i + 20 < dbm.size(); ++i) { double m = 0; for (int j = -20; j <= 20; ++j) m += dbm[(size_t) ((int) i + j)]; m /= 41.0; v += (dbm[i] - m) * (dbm[i] - m); ++cnt; }
        v = std::sqrt (v / cnt);
        SHOW ("  %-9s L/R correlation %+.2f, spectral ripple %.1f dB\n", fxInfo (fx).name, corr, v);
        CHECK (std::fabs (corr) < 0.25, "%s L/R correlation %.2f", fxInfo (fx).name, corr);
        CHECK (v < 7.5, "%s spectral ripple %.1f dB (ideal 5.6)", fxInfo (fx).name, v);
    }
}

// =====================================================================================================
static double firstPeakMs (const Buf& b, double thr) { for (size_t i = 0; i < b.size(); ++i) if (std::fabs ((double) b[i]) > thr) return (double) i / SR * 1000.0; return -1; }
static std::vector<double> peaksMs (const Buf& b, double thr)
{
    std::vector<double> p; size_t gap = (size_t) (0.004 * SR), last = 0; bool any = false;
    for (size_t i = 0; i < b.size(); ++i)
        if (std::fabs ((double) b[i]) > thr && (! any || i - last > gap)) { p.push_back ((double) i / SR * 1000.0); last = i; any = true; }
        else if (std::fabs ((double) b[i]) > thr) last = i;
    return p;
}

static void testDelays()
{
    section ("delays");
    auto st = [] (int fx) { EngineState s; s.setDefaults (fx); s.set (FxLevel, 100); s.set (HighCut, 20000); s.set (LowCut, 19.9); return s; };
    {
        auto s = st (Delay1); s.set (Time1, 300).set (FB1, 50).set (Pan1, 0);
        auto o = runSlot (s, impulse ((size_t) (SR * 2.5), 1.0));
        const auto pk = peaksMs (o.l, 0.01);
        SHOW ("  one tap peaks:"); for (auto p : pk) SHOW (" %.1f", p); SHOW ("\n");
        CHECK (pk.size() >= 4 && std::fabs (pk[0] - 300) < 0.6 && std::fabs (pk[1] - 600) < 1.2 && std::fabs (pk[2] - 900) < 1.8, "one tap times 300/600/900 ms");
        double a1 = std::fabs ((double) o.l[(size_t) std::lround (pk[0] * SR / 1000.0)]), a2 = std::fabs ((double) o.l[(size_t) std::lround (pk[1] * SR / 1000.0)]);
        CHECK (std::fabs (a2 / a1 - 0.5) < 0.03, "feedback 50%% repeat ratio %.3f", a2 / a1);
        CHECK (std::fabs (a1 - 0.7071) < 0.01, "centre pan equal-power: %.3f", a1);
        s.set (FB1, -50);
        auto o2 = runSlot (s, impulse ((size_t) (SR * 1.5), 1.0));
        const size_t i1 = (size_t) std::lround (0.3 * SR), i2 = (size_t) std::lround (0.6 * SR);
        CHECK (o2.l[i1] * o2.l[i2] < 0, "negative feedback inverts every second repeat");
        s.set (FB1, 0);
        auto o3 = runSlot (s, impulse ((size_t) (SR * 1.5), 1.0));
        CHECK (peaksMs (o3.l, 0.01).size() == 1, "feedback 0 gives a single repeat");
        s.set (Time1, 4000);
        auto o4 = runSlot (s, impulse ((size_t) (SR * 4.3), 1.0));
        CHECK (std::fabs (firstPeakMs (o4.l, 0.1) - 4000) < 1.0, "4000 ms delay: %.1f", firstPeakMs (o4.l, 0.1));
        s.set (Pan1, -50).set (Time1, 300);
        auto o5 = runSlot (s, impulse ((size_t) (SR * 0.6), 1.0));
        CHECK (peak (o5.r) < 1e-3 && peak (o5.l) > 0.9, "pan 50L is hard left");
    }
    {   // high cut / low cut on a delay tap
        auto s = st (Delay1); s.set (Time1, 50).set (FB1, 0).set (HighCut, 1000);
        auto hi = sine ((size_t) (SR * 1), 8000, 0.5), lo = sine ((size_t) (SR * 1), 200, 0.5);
        const double a = db (rms (runSlot (s, hi).l, (size_t) (SR * 0.5), (size_t) SR) / rms (hi.l, (size_t) (SR * 0.5), (size_t) SR) * 1.4142);
        const double b = db (rms (runSlot (s, lo).l, (size_t) (SR * 0.5), (size_t) SR) / rms (lo.l, (size_t) (SR * 0.5), (size_t) SR) * 1.4142);
        CHECK (a < -30.0 && std::fabs (b) < 0.6, "high cut 1 kHz: 8 kHz %.1f dB, 200 Hz %.1f dB", a, b);
        auto t = st (Delay1); t.set (Time1, 50).set (FB1, 0).set (LowCut, 1000);
        const double c = db (rms (runSlot (t, lo).l, (size_t) (SR * 0.5), (size_t) SR) / rms (lo.l, (size_t) (SR * 0.5), (size_t) SR) * 1.4142);
        CHECK (c < -20.0, "low cut 1 kHz: 200 Hz %.1f dB", c);
    }
    {   // two tap
        auto s = st (Delay2); s.set (Time1, 200).set (Time2, 350).set (Offset, 40).set (FB1, 0).set (FB2, 0).set (Pan1, -50).set (Pan2, 50).set (Lvl1, 0).set (Lvl2, -6);
        auto o = runSlot (s, impulse ((size_t) (SR * 1.0), 1.0));
        CHECK (std::fabs (firstPeakMs (o.l, 0.05) - 200) < 0.6, "tap 1 left at 200 ms (%.1f)", firstPeakMs (o.l, 0.05));
        // right channel tap 1 is panned out; tap 2 right with offset 40 -> 390 ms
        CHECK (std::fabs (firstPeakMs (o.r, 0.05) - 390) < 0.8, "tap 2 right at 350+40 ms (%.1f)", firstPeakMs (o.r, 0.05));
        const size_t i2 = (size_t) std::lround (0.390 * SR);
        CHECK (std::fabs (std::fabs ((double) o.r[i2]) - 0.501) < 0.02, "tap 2 level -6 dB (%.3f)", std::fabs ((double) o.r[i2]));
        s.set (Lvl2, -100);
        auto o2 = runSlot (s, impulse ((size_t) (SR * 1.0), 1.0));
        CHECK (peak (o2.r) < 1e-3, "level -inf mutes tap 2");
    }
    {   // pingpong
        auto s = st (PingPong); s.set (Time1, 250).set (FB1, 80).set (Width, 100);
        auto o = runSlot (s, impulse ((size_t) (SR * 2.2), 1.0));
        const size_t i1 = (size_t) std::lround (0.25 * SR), i2 = (size_t) std::lround (0.5 * SR), i3 = (size_t) std::lround (0.75 * SR);
        CHECK (std::fabs ((double) o.l[i1]) > 0.5 && std::fabs ((double) o.r[i1]) < 0.02, "first repeat on the left");
        CHECK (std::fabs ((double) o.r[i2]) > 0.3 && std::fabs ((double) o.l[i2]) < 0.02, "second repeat on the right");
        CHECK (std::fabs ((double) o.l[i3]) > 0.2 && std::fabs ((double) o.r[i3]) < 0.02, "third repeat on the left again");
        CHECK (std::fabs (std::fabs ((double) o.r[i2]) / std::fabs ((double) o.l[i1]) - 0.8) < 0.05, "feedback 80%% ratio");
        s.set (Width, -100);
        auto o2 = runSlot (s, impulse ((size_t) (SR * 1.0), 1.0));
        CHECK (std::fabs ((double) o2.r[i1]) > 0.5 && std::fabs ((double) o2.l[i1]) < 0.02, "negative width swaps the sides");
        s.set (Width, 0);
        auto o3 = runSlot (s, impulse ((size_t) (SR * 1.0), 1.0));
        CHECK (std::fabs (std::fabs ((double) o3.l[i1]) - std::fabs ((double) o3.r[i1])) < 0.01, "width 0 is centred");
    }
    {   // tap tempo
        auto s = st (Delay1); s.set (Time1, 999).set (FB1, 0);
        Tempo t; t.periodMs = 250.0;
        auto o = runSlot (s, impulse ((size_t) (SR * 1.0), 1.0), t);
        CHECK (std::fabs (firstPeakMs (o.l, 0.1) - 250) < 0.6, "tap tempo overrides the delay time (%.1f)", firstPeakMs (o.l, 0.1));
    }
}

// =====================================================================================================
static double toneFreq (const Buf& b, size_t a, size_t e)     // frequency by zero crossings
{
    int cr = 0; size_t first = 0, last = 0;
    for (size_t i = a + 1; i < e; ++i) if (b[i - 1] < 0 && b[i] >= 0) { if (! cr) first = i; last = i; ++cr; }
    return cr > 2 ? (double) (cr - 1) * SR / (double) (last - first) : 0.0;
}

// frequency of a tone by a fine DFT scan (Hann window, parabolic interpolation)
static double peakFreq (const Buf& b, size_t a, size_t n, double f0, double lo, double hi)
{
    std::vector<double> w (n); for (size_t i = 0; i < n; ++i) w[i] = 0.5 - 0.5 * std::cos (2 * kPi * (double) i / (double) n);
    double best = 0, bf = f0; std::vector<double> mags; std::vector<double> fs;
    const double step = 0.5;
    for (double f = lo; f <= hi; f += step)
    {
        double re = 0, im = 0; const double wd = 2 * kPi * f / SR; double c = 1, s_ = 0; const double cw = std::cos (wd), sw = std::sin (wd);
        for (size_t i = 0; i < n; ++i) { const double x = (double) b[a + i] * w[i]; re += x * c; im += x * s_; const double nc = c * cw - s_ * sw; s_ = s_ * cw + c * sw; c = nc; }
        const double m = re * re + im * im; mags.push_back (m); fs.push_back (f);
        if (m > best) { best = m; bf = f; }
    }
    const size_t k = (size_t) std::lround ((bf - lo) / step);
    if (k > 0 && k + 1 < mags.size()) { const double y0 = std::log (mags[k - 1] + 1e-30), y1 = std::log (mags[k] + 1e-30), y2 = std::log (mags[k + 1] + 1e-30); const double d = 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2); bf += d * step; }
    return bf;
}

static void testModulation()
{
    section ("chorus, flanger, pitch");
    {   // chorus depth 0 -> a static delay; depth > 0 -> sidebands
        EngineState s; s.setDefaults (ChorusClassic); s.set (Speed, 2).set (Depth, 0).set (DelayMs, 12);
        auto o = runSlot (s, impulse ((size_t) (SR * 0.1), 1.0));
        CHECK (std::fabs (firstPeakMs (o.l, 0.3) - 12) < 0.2, "chorus delay 12 ms (%.2f)", firstPeakMs (o.l, 0.3));
        s.set (Depth, 100);
        auto in = sine ((size_t) (SR * 2), 1000, 0.3);
        auto o2 = runSlot (s, in);
        const double f = toneFreq (o2.l, (size_t) SR, (size_t) (SR * 2));
        const double a = rms (o2.l, (size_t) (SR * 0.5), (size_t) (SR * 2));
        CHECK (std::fabs (a / rms (in.l, 0, (size_t) SR) - 1.0) < 0.25 && f > 950 && f < 1050, "chorus keeps level and pitch (%.0f Hz, %.2f)", f, a);
        // pitch wobble: instantaneous frequency varies
        double fmin = 1e9, fmax = 0;
        for (size_t a0 = (size_t) SR; a0 + 2400 < o2.l.size(); a0 += 2400) { const double ff = toneFreq (o2.l, a0, a0 + 2400); if (ff > 0) { fmin = std::min (fmin, ff); fmax = std::max (fmax, ff); } }
        CHECK (fmax - fmin > 8.0, "chorus detunes cyclically (%.0f..%.0f Hz)", fmin, fmax);
    }
    {   // flanger comb notch: delay 2 ms, feedback 0, depth 0 -> notch at 250 Hz when mixed with dry
        EngineState s; s.setDefaults (FlangeClassic); s.set (Depth, 0).set (DelayMs, 2).set (FB1, 0);
        auto n = noise ((size_t) (SR * 2), 0.2, 3);
        auto o = runSlot (s, n);
        // dry + wet comb: |1 + e^{-jwT}| zero at f = 1/(2T) = 250 Hz
        auto gainAt = [&] (double f) { double re = 0, im = 0, re0 = 0, im0 = 0; const size_t a = (size_t) SR;
            for (size_t i = a; i < n.l.size(); ++i) { const double w = 2 * kPi * f * (double) i / SR; const double y = o.l[i] + n.l[i], x = n.l[i];
                re += y * std::cos (w); im += y * std::sin (w); re0 += x * std::cos (w); im0 += x * std::sin (w); }
            return std::sqrt ((re * re + im * im) / (re0 * re0 + im0 * im0)); };
        CHECK (gainAt (250) < 0.1 && gainAt (500) > 1.8, "flanger comb: 250 Hz notch %.3f, 500 Hz peak %.2f", gainAt (250), gainAt (500));
        // feedback sharpens the comb
        s.set (FB1, 80);
        auto o2 = runSlot (s, n);
        double e0 = 0, e1 = 0; for (size_t i = (size_t) SR; i < n.l.size(); ++i) { e0 += (double) o.l[i] * o.l[i]; e1 += (double) o2.l[i] * o2.l[i]; }
        CHECK (e1 > e0 * 1.3 && finite (o2.l), "flanger feedback adds resonance");
    }
    {   // four-voice versions are finite and thicker
        for (int fx : { Chorus4, Flange4 })
        {
            EngineState s; s.setDefaults (fx);
            auto o = runSlot (s, noise ((size_t) (SR * 2), 0.2));
            CHECK (finite (o.l) && finite (o.r) && rms (o.l, 0, (size_t) (2 * SR)) > 0.05, "%s runs", fxInfo (fx).name);
        }
    }
    // pitch accuracy
    for (double cents : { 7.0, -10.0, 50.0 })
    {
        EngineState s; s.setDefaults (PitchDetune); s.set (Pitch1, cents).set (Lvl1, 0).set (Pan1, 0).set (Lvl2, -100).set (Dly1, 0);
        auto in = sine ((size_t) (SR * 2), 1000, 0.3);
        auto o = runSlot (s, in);
        const double f = toneFreq (o.l, (size_t) (SR * 0.8), (size_t) (SR * 2));
        const double err = 1200.0 * std::log2 (f / (1000.0 * std::pow (2.0, cents / 1200.0)));
        SHOW ("  detune %+.0f cent -> %.2f Hz (error %+.2f cent)\n", cents, f, err);
        CHECK (std::fabs (err) < 1.5, "detune %+.0f cent measured error %.2f cent", cents, err);
    }
    for (double cents : { 700.0, -1200.0, 1200.0, -500.0 })
    {
        EngineState s; s.setDefaults (PitchShift); s.set (Pitch1, cents).set (Lvl1, 0).set (Pan1, 0).set (Lvl2, -100);
        auto in = sine ((size_t) (SR * 2), 500, 0.3);
        auto o = runSlot (s, in);
        const double target = 500.0 * std::pow (2.0, cents / 1200.0);
        const double f = peakFreq (o.l, (size_t) (SR * 0.8), 32768, target, target * 0.85, target * 1.18);
        const double err = 1200.0 * std::log2 (f / (500.0 * std::pow (2.0, cents / 1200.0)));
        SHOW ("  shift %+.0f cent -> %.1f Hz (error %+.1f cent)\n", cents, f, err);
        CHECK (std::fabs (err) < 6.0, "pitch shift %+.0f cent measured error %.1f cent", cents, err);
        const double lvl = rms (o.l, (size_t) (SR * 0.8), o.l.size()) / (0.3 / 1.4142) * 1.4142;
        CHECK (lvl > 0.55 && lvl < 1.3, "pitch shift keeps its level (%.2f)", lvl);
    }
    {   // voice level, delay and pan
        EngineState s; s.setDefaults (PitchDetune); s.set (Pitch1, 0).set (Lvl1, -6).set (Pan1, 50).set (Dly1, 30).set (Lvl2, -100);
        auto o = runSlot (s, impulse ((size_t) (SR * 0.3), 1.0));
        CHECK (peak (o.l) < 1e-3, "pan 50R silent on the left");
        const double dl = firstPeakMs (o.r, 0.05);
        CHECK (dl > 30.0 && dl < 110.0, "voice delay includes the 30 ms setting (%.1f ms)", dl);
    }
}

// =====================================================================================================
static double responseDb (EngineState st, double f)
{
    auto in = sine ((size_t) (SR * 0.7), f, 0.2);
    auto o = runSlot (st, in);
    return db (rms (o.l, (size_t) (SR * 0.4), (size_t) (SR * 0.7)) / rms (in.l, (size_t) (SR * 0.4), (size_t) (SR * 0.7)));
}

static void testEq()
{
    section ("parametric EQ");
    EngineState s; s.setDefaults (ParamEQ);
    CHECK (std::fabs (responseDb (s, 1000)) < 0.05 && std::fabs (responseDb (s, 100)) < 0.05, "flat EQ is transparent");
    s.set (F2, 1000).set (BW2, 1.0).set (G2, 9.0);
    CHECK (std::fabs (responseDb (s, 1000) - 9.0) < 0.2 && std::fabs (responseDb (s, 100)) < 0.5 && std::fabs (responseDb (s, 10000)) < 0.5, "band 2: +9 dB at 1 kHz (%.2f)", responseDb (s, 1000));
    // bandwidth: -3 dB points of a narrow vs wide band
    auto width = [&] (double bw) { EngineState e; e.setDefaults (ParamEQ); e.set (F2, 1000).set (BW2, bw).set (G2, 12.0);
        const double half = 6.0; double lo = 1000, hi = 1000;
        for (double f = 1000; f > 100; f /= 1.02) if (responseDb (e, f) < half) { lo = f; break; }
        for (double f = 1000; f < 9000; f *= 1.02) if (responseDb (e, f) < half) { hi = f; break; }
        return std::log2 (hi / lo); };
    const double w1 = width (0.5), w2 = width (2.0);
    SHOW ("  half-gain width: bw 0.5 -> %.2f oct, bw 2.0 -> %.2f oct\n", w1, w2);
    CHECK (w2 > w1 * 2.5 && std::fabs (w1 - 0.5) < 0.2 && std::fabs (w2 - 2.0) < 0.5, "bandwidth in octaves");
    s.setDefaults (ParamEQ); s.set (G2, -12).set (F2, 3000);
    CHECK (std::fabs (responseDb (s, 3000) + 12.0) < 0.3, "cut -12 dB");
    s.setDefaults (ParamEQ); s.set (LowFreq, 200).set (LowGain, 10).set (LowSlope, 12);
    CHECK (std::fabs (responseDb (s, 30) - 10.0) < 0.6 && std::fabs (responseDb (s, 5000)) < 0.3 && std::fabs (responseDb (s, 200) - 5.0) < 1.2, "low shelf +10 dB (30 Hz %.1f, 200 Hz %.1f)", responseDb (s, 30), responseDb (s, 200));
    const double steep = responseDb (s, 100) - responseDb (s, 400);
    s.set (LowSlope, 3);
    const double gentle = responseDb (s, 100) - responseDb (s, 400);
    CHECK (steep > gentle, "low slope 12 dB/oct is steeper than 3 dB/oct (%.1f vs %.1f)", steep, gentle);
    s.setDefaults (ParamEQ); s.set (HighFreq, 4000).set (HighGain, -8).set (HighSlope, 12);
    CHECK (std::fabs (responseDb (s, 16000) + 8.0) < 0.8 && std::fabs (responseDb (s, 200)) < 0.2, "high shelf -8 dB (%.1f)", responseDb (s, 16000));
    s.setDefaults (ParamEQ); s.set (FxLevel, 50);
    CHECK (std::fabs (responseDb (s, 1000) + 6.02) < 0.2, "EQ FX level 50%%");
    // extreme settings stay finite
    s.setDefaults (ParamEQ); s.set (LowFreq, 5000).set (LowGain, 12).set (F1, 20).set (BW1, 4).set (G1, 12).set (F2, 20000).set (BW2, 0.1).set (G2, 12).set (F3, 20000).set (BW3, 4).set (G3, -12);
    auto o = runSlot (s, noise ((size_t) (SR * 1), 0.2));
    CHECK (finite (o.l) && peak (o.l) < 100, "extreme EQ finite");
}

static void testDynamics()
{
    section ("dynamics");
    auto level = [&] (EngineState st, double inDb, double hz = 1000.0, double secs = 1.5)
    {
        auto in = sine ((size_t) (SR * secs), hz, detail::dbToGain (inDb));
        auto o = runSlot (st, in);
        return db (rms (o.l, (size_t) (SR * secs * 0.6), (size_t) (SR * secs)) / rms (in.l, (size_t) (SR * secs * 0.6), (size_t) (SR * secs)));
    };
    {   // compressor static curve
        EngineState c; c.setDefaults (Compressor); c.set (Threshold, -20).set (Ratio, 4).set (Knee, 1).set (MakeGain, 0);
        const double g1 = level (c, -10);     // 10 dB over: output over = 2.5 dB -> gain change -7.5
        const double g0 = level (c, -30);     // below threshold: unity
        SHOW ("  compressor 4:1 hard knee: -10 dB in -> %+.2f dB gain, -30 dB in -> %+.2f dB\n", g1, g0);
        CHECK (std::fabs (g1 + 7.5) < 0.8 && std::fabs (g0) < 0.15, "compressor static curve (%.2f, %.2f)", g1, g0);
        c.set (Ratio, 100);
        CHECK (level (c, -10) < -8.5, "ratio inf:1 limits to the threshold (%.2f)", level (c, -10));
        c.set (Ratio, 1);
        CHECK (std::fabs (level (c, -10)) < 0.15, "ratio Off does nothing");
        c.set (Ratio, 4).set (Knee, 0);
        const double soft = level (c, -21), hard = [&] { auto h = c; h.set (Knee, 1); return level (h, -21); }();
        CHECK (soft < hard - 0.05, "soft knee starts compressing before the threshold (soft %.2f hard %.2f)", soft, hard);
        c.set (Ratio, 4).set (Knee, 1).set (MakeGain, 6);
        CHECK (std::fabs (level (c, -30) - 6.0) < 0.15, "makeup gain +6 dB");
        // release rate: time to recover from 12 dB of gain reduction ~ 12/rate
        EngineState r; r.setDefaults (Compressor); r.set (Threshold, -30).set (Ratio, 100).set (Knee, 1).set (Release, 30);
        const size_t nn = (size_t) (SR * 3);
        auto in = sine (nn, 1000, 0.5);
        for (size_t i = (size_t) (SR * 1.0); i < nn; ++i) in.l[i] = in.r[i] = in.l[i] * (Real) 0.1;        // drop by 20 dB at 1 s
        auto o = runSlot (r, in);
        auto g = [&] (double t) { const size_t a = (size_t) (SR * t); return db (rms (o.l, a, a + 480) / rms (in.l, a, a + 480)); };
        const double g1s = g (1.05), g2 = g (1.45);
        SHOW ("  release test: gain %.1f dB at 50 ms after the drop, %.1f dB at 450 ms\n", g1s, g2);
        CHECK (g2 > g1s + 7.0 && g2 < g1s + 16.0, "release rate about 30 dB/s (recovered %.1f dB in 0.4 s)", g2 - g1s);
    }
    {   // limiter
        EngineState l; l.setDefaults (Limiter); l.set (Threshold, -6).set (Ratio, 100).set (Attack, 0.3).set (Release, 100);
        const double over = level (l, 6.0);
        SHOW ("  limiter: +6 dB in -> %+.2f dB gain\n", over);
        CHECK (std::fabs ((6.0 + over) - (-6.0)) < 1.0, "limiter holds the threshold (output %.2f dB)", 6.0 + over);
        CHECK (std::fabs (level (l, -20)) < 0.2, "limiter is transparent below the threshold");
        // a fast step: peaks above threshold are limited within the attack time + a little
        auto in = sine ((size_t) (SR * 0.5), 1000, 0.05);
        for (size_t i = (size_t) (SR * 0.2); i < in.l.size(); ++i) in.l[i] = in.r[i] = (Real) (1.0 * std::sin (2 * kPi * 1000 * (double) i / SR));
        auto o = runSlot (l, in);
        CHECK (peak (o.l, (size_t) (SR * 0.3), o.l.size()) < 0.55, "limiter settles at the threshold after the step (%.2f)", peak (o.l, (size_t) (SR * 0.3), o.l.size()));
    }
    {   // gate / expander
        EngineState g; g.setDefaults (Gate); g.set (Threshold, -30).set (Ratio, 100).set (Attack, 2).set (Release, 50);
        const double hi = level (g, -10), lo = level (g, -50);
        SHOW ("  gate: -10 dB in -> %+.1f dB, -50 dB in -> %+.1f dB\n", hi, lo);
        CHECK (std::fabs (hi) < 0.2 && lo < -40.0, "gate opens above and closes below the threshold (%.1f / %.1f)", hi, lo);
        g.set (Ratio, 2);
        CHECK (std::fabs (level (g, -40) + 10.0) < 1.5, "expander 2:1: 10 dB below threshold -> 10 dB more reduction (%.1f)", level (g, -40));
        g.set (Ratio, 1);
        CHECK (std::fabs (level (g, -50)) < 0.2, "ratio Off: gate does nothing");
        // opening speed follows Release, closing follows Attack
        g.set (Ratio, 100).set (Attack, 100).set (Release, 20);
        auto in = sine ((size_t) (SR * 1.0), 1000, 0.3);
        for (size_t i = 0; i < (size_t) (SR * 0.5); ++i) in.l[i] = in.r[i] = in.l[i] * (Real) 0.001;
        auto o = runSlot (g, in);
        const size_t a = (size_t) (SR * 0.5);
        CHECK (rms (o.l, a + (size_t) (SR * 0.1), a + (size_t) (SR * 0.2)) / rms (in.l, a + (size_t) (SR * 0.1), a + (size_t) (SR * 0.2)) > 0.9, "gate has opened 100 ms after the signal returns");
    }
    {   // de-esser
        EngineState d; d.setDefaults (DeEsser); d.set (Threshold, -30).set (Ratio, 100).set (Freq, 6500).set (FxLevel, 0);
        const double at6 = level (d, -10, 6500.0), at300 = level (d, -10, 300.0);
        SHOW ("  de-esser: 6.5 kHz %+.1f dB, 300 Hz %+.1f dB\n", at6, at300);
        CHECK (at6 < -6.0 && std::fabs (at300) < 1.0, "de-esser only acts around its frequency (%.1f / %.1f)", at6, at300);
        d.set (Threshold, 0);
        CHECK (std::fabs (level (d, -10, 6500.0)) < 0.5, "below the threshold the de-esser is transparent");
        d.set (Threshold, -30).set (FxLevel, -6);
        CHECK (std::fabs (level (d, -50, 300.0) + 6.0) < 0.3, "FX level -6 dB");
    }
    {   // gain reduction meter
        EngineState c; c.setDefaults (Compressor); c.set (Threshold, -30).set (Ratio, 4).set (Knee, 1);
        Slot s; s.prepare (SR, 512); s.set (c, Tempo{});
        auto in = sine ((size_t) (SR * 0.5), 1000, 0.5);
        Run o; o.l.assign (in.l.size(), 0); o.r = o.l;
        for (size_t p = 0; p + 256 <= in.l.size(); p += 256) s.process (&in.l[p], &in.r[p], &o.l[p], &o.r[p], 256);
        const double gr = s.gainReductionDb();
        // level -6 dBFS peak = over threshold by 24 dB: reduction = 24*(1-1/4) = 18 dB
        CHECK (std::fabs (gr + 18.0) < 3.0, "gain reduction meter reads %.1f dB (expected about -18)", gr);
    }
}

static void testTremoloPhaser()
{
    section ("tremolo and phaser");
    for (int fx : { TremoloHard, TremoloSoft })
    {
        EngineState t; t.setDefaults (fx); t.set (Speed, 5).set (Depth, 100).set (FxLevel, 100);
        auto in = sine ((size_t) (SR * 2), 1000, 0.5);
        auto o = runSlot (t, in);
        // envelope min and max
        double mn = 1e9, mx = 0; const size_t w = 96;
        for (size_t a = (size_t) SR; a + w < o.l.size(); a += w) { const double r = rms (o.l, a, a + w); mn = std::min (mn, r); mx = std::max (mx, r); }
        SHOW ("  %s depth 100%%: envelope %.3f .. %.3f\n", fxInfo (fx).name, mn, mx);
        CHECK (mn < 0.03 * mx && mx > 0.3, "%s depth 100%% reaches silence", fxInfo (fx).name);
        // rate: count envelope maxima in 1 s
        int peaks = 0; double prev2 = 0, prev1 = 0;
        for (size_t a = (size_t) SR; a + w < o.l.size(); a += w) { const double r = rms (o.l, a, a + w); if (prev1 > prev2 && prev1 > r && prev1 > 0.8 * mx) ++peaks; prev2 = prev1; prev1 = r; }
        CHECK (peaks >= 4 && peaks <= 6, "%s rate 5 Hz: %d peaks in 1 s", fxInfo (fx).name, peaks);
        t.set (Depth, 50);
        auto o2 = runSlot (t, in);
        double mn2 = 1e9, mx2 = 0;
        for (size_t a = (size_t) SR; a + w < o2.l.size(); a += w) { const double r = rms (o2.l, a, a + w); mn2 = std::min (mn2, r); mx2 = std::max (mx2, r); }
        CHECK (std::fabs (mn2 / mx2 - 0.5) < 0.07, "%s depth 50%% min/max %.2f", fxInfo (fx).name, mn2 / mx2);
    }
    {   // hard is squarer: time spent near the extremes
        auto frac = [&] (int fx) { EngineState t; t.setDefaults (fx); t.set (Speed, 2).set (Depth, 100);
            auto o = runSlot (t, sine ((size_t) (SR * 3), 1000, 0.5)); int near = 0, tot = 0; const size_t w = 48;
            for (size_t a = (size_t) SR; a + w < o.l.size(); a += w) { const double r = rms (o.l, a, a + w) / 0.3536; ++tot; if (r > 0.9 || r < 0.1) ++near; } return (double) near / tot; };
        const double h = frac (TremoloHard), s = frac (TremoloSoft);
        CHECK (h > s + 0.15, "hard tremolo spends more time at the extremes (%.2f vs %.2f)", h, s);
    }
    // phaser: all-pass (flat magnitude) and notch count when mixed with the dry signal
    for (int fx : { PhaserVintage, PhaserSmooth })
    {
        EngineState p; p.setDefaults (fx); p.set (Speed, 0.05).set (Depth, 0).set (FB1, 0).set (FxLevel, 100);
        const int range = 0; p.set (Range, range);
        auto n = noise ((size_t) (SR * 3), 0.2, 5);
        auto o = runSlot (p, n);
        auto spec = [&] (const Buf& x, const Buf& d, bool addDry) {
            const int N = 8192; std::vector<double> m;
            for (int k = 10; k < 1200; ++k) { double re = 0, im = 0; for (int i = 0; i < N; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * kPi * i / N); const double v = (double) x[(size_t) SR + (size_t) i] + (addDry ? (double) d[(size_t) SR + (size_t) i] : 0.0);
                re += v * w * std::cos (2 * kPi * k * i / N); im -= v * w * std::sin (2 * kPi * k * i / N); } m.push_back (std::sqrt (re * re + im * im)); }
            return m; };
        // magnitude of all-pass output equals input magnitude (averaged over a band)
        double eo = 0, ei = 0; for (size_t i = (size_t) SR; i < n.l.size(); ++i) { eo += (double) o.l[i] * o.l[i]; ei += (double) n.l[i] * n.l[i]; }
        CHECK (std::fabs (db (std::sqrt (eo / ei))) < 0.5, "%s: the all-pass chain has unit gain (%.2f dB)", fxInfo (fx).name, db (std::sqrt (eo / ei)));
        // notch count in the dry + wet sum
        auto mixed = spec (o.l, n.l, true), dry = spec (n.l, n.l, false);
        std::vector<double> r; for (size_t i = 0; i < mixed.size(); ++i) r.push_back (db (mixed[i] / (dry[i] + 1e-12)));
        // smooth
        std::vector<double> sm (r.size()); for (size_t i = 0; i < r.size(); ++i) { double a = 0; int c = 0; for (int j = -3; j <= 3; ++j) if (i + j < r.size() && (int) i + j >= 0) { a += r[(size_t) ((int) i + j)]; ++c; } sm[i] = a / c; }
        int notches = 0; for (size_t i = 2; i + 2 < sm.size(); ++i) if (sm[i] < -9.0 && sm[i] <= sm[i - 1] && sm[i] < sm[i + 1] && sm[i] < sm[i - 2] + 0.01) ++notches;
        SHOW ("  %s notches in 0..1.2 kHz band: %d\n", fxInfo (fx).name, notches);
        CHECK (notches >= 1, "%s makes notches when mixed with the dry signal (%d)", fxInfo (fx).name, notches);
    }
    {   // sweep moves with LFO and feedback is stable at the extremes
        for (double fb : { -100.0, 100.0 })
            for (int fx : { PhaserVintage, PhaserSmooth })
            {
                EngineState p; p.setDefaults (fx); p.set (FB1, fb).set (Depth, 100).set (Speed, 19.2);
                auto o = runSlot (p, noise ((size_t) (SR * 2), 0.3, 9));
                CHECK (finite (o.l) && peak (o.l) < 100, "%s feedback %.0f stable (peak %.1f)", fxInfo (fx).name, fb, peak (o.l));
            }
    }
}

// =====================================================================================================
static Run runUnit (const UnitParams& p, const Run& in, int block = 256, Unit* keep = nullptr)
{
    Unit u; u.prepare (SR, 512); u.setParams (p);
    Run o; o.l.assign (in.l.size(), 0); o.r.assign (in.l.size(), 0);
    for (size_t a = 0; a < in.l.size(); a += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, in.l.size() - a);
        u.process (&in.l[a], &in.r[a], &o.l[a], &o.r[a], n);
    }
    (void) keep;
    return o;
}

static void testRouting()
{
    section ("routings, mix, balance, bypass");
    const size_t N = (size_t) (SR * 1.5);
    // a trivial effect pair that is easy to identify: Delay One Tap 100 ms (E1) and Delay One Tap 200 ms (E2), no feedback, centre pan
    auto dly = [] (EngineState& e, double ms) { e.setDefaults (Delay1); e.set (Time1, ms).set (FB1, 0).set (Pan1, 0).set (HighCut, 20000); };
    {
        UnitParams p; p.routing = Parallel; p.mix = 1.0; dly (p.e[0], 100); dly (p.e[1], 200);
        auto o = runUnit (p, impulse (N, 1.0));
        const size_t i1 = (size_t) std::lround (0.1 * SR), i2 = (size_t) std::lround (0.2 * SR);
        // mono sum feeds both engines: impulse (L=R=1) -> m = 1 ; each tap centre pan 0.7071
        CHECK (std::fabs ((double) o.l[i1] - 0.7071) < 0.01 && std::fabs ((double) o.l[i2] - 0.7071) < 0.01, "Parallel: both engines hear the same signal (%.3f %.3f)", (double) o.l[i1], (double) o.l[i2]);
        p.mix = 0.0;
        auto o0 = runUnit (p, impulse (N, 1.0));
        CHECK (std::fabs ((double) o0.l[0] - 1.0) < 1e-6 && peak (o0.l, 10) < 1e-9, "mix 0 passes only the dry signal");
        p.mix = 1.0; p.bal = -1.0;
        auto ob = runUnit (p, impulse (N, 1.0));
        CHECK (peak (ob.l, i2 - 5, i2 + 5) < 1e-6 && std::fabs ((double) ob.l[i1]) > 0.5, "balance fully to Engine 1 silences Engine 2");
        p.bal = 1.0;
        auto ob2 = runUnit (p, impulse (N, 1.0));
        CHECK (peak (ob2.l, i1 - 5, i1 + 5) < 1e-6 && std::fabs ((double) ob2.l[i2]) > 0.5, "balance fully to Engine 2 silences Engine 1");
    }
    {   // Dual Send/Return: left -> engine 1, right -> engine 2
        UnitParams p; p.routing = DualSR; p.mix = 1.0; dly (p.e[0], 100); dly (p.e[1], 200);
        Run in = impulse (N, 1.0); in.r[0] = 0;                  // left only
        auto o = runUnit (p, in);
        const size_t i1 = (size_t) std::lround (0.1 * SR), i2 = (size_t) std::lround (0.2 * SR);
        CHECK (std::fabs ((double) o.l[i1]) > 0.5 && peak (o.l, i2 - 5, i2 + 5) < 1e-6, "Dual Send/Return: left input only reaches engine 1");
        Run in2 = impulse (N, 1.0); in2.l[0] = 0;
        auto o2 = runUnit (p, in2);
        CHECK (std::fabs ((double) o2.l[i2]) > 0.5 && peak (o2.l, i1 - 5, i1 + 5) < 1e-6, "Dual Send/Return: right input only reaches engine 2");
        p.inputMode = 1;
        auto o3 = runUnit (p, in);
        CHECK (std::fabs ((double) o3.l[i1]) > 0.2 && std::fabs ((double) o3.l[i2]) > 0.2, "sum input mode feeds both engines");
    }
    {   // Parallel/Serial: engine 1 output into engine 2 by Eng 2 Feed
        UnitParams p; p.routing = ParSerial; p.mix = 1.0; dly (p.e[0], 100); dly (p.e[1], 200); p.eng2Feed = 0.0;
        Run in = impulse (N, 1.0); in.r[0] = 0;
        auto o = runUnit (p, in);
        const size_t i12 = (size_t) std::lround (0.3 * SR);
        CHECK (peak (o.l, i12 - 5, i12 + 5) < 1e-6, "Eng 2 Feed 0: nothing reaches engine 2");
        p.eng2Feed = 1.0;
        auto o2 = runUnit (p, in);
        CHECK (peak (o2.l, i12 - 5, i12 + 5) > 0.3, "Eng 2 Feed 100%%: engine 1 repeats are delayed again by engine 2 (%.3f)", peak (o2.l, i12 - 5, i12 + 5));
    }
    {   // Serial
        UnitParams p; p.routing = Serial; p.mix = 1.0; dly (p.e[0], 100); dly (p.e[1], 200);
        auto o = runUnit (p, impulse (N, 1.0));
        const size_t i300 = (size_t) std::lround (0.3 * SR), i100 = (size_t) std::lround (0.1 * SR), i200 = (size_t) std::lround (0.2 * SR);
        SHOW ("  serial: 100 %.3f  200 %.3f  300 %.3f\n", (double) o.l[i100], (double) o.l[i200], (double) o.l[i300]);
        CHECK (peak (o.l, i300 - 5, i300 + 5) > 0.2, "Serial: the two delays add (300 ms)");
        CHECK (peak (o.l, i100 - 3, i100 + 3) > 0.6, "Serial with balance centred: the engine 1 signal also passes around engine 2 (%.2f)", peak (o.l, i100 - 3, i100 + 3));
        p.bal = 1.0;
        auto o2 = runUnit (p, impulse (N, 1.0));
        CHECK (peak (o2.l, i100 - 3, i100 + 3) < 1e-9 && peak (o2.l, i300 - 5, i300 + 5) > 0.2, "Serial, balance to Engine 2: only the engine 2 output remains");
    }
    {   // Stereo Linked: both channels get the same effect, mirrored
        UnitParams p; p.routing = StereoLinked; p.mix = 1.0; p.e[0].setDefaults (Compressor); p.e[0].set (Threshold, -30).set (Ratio, 8).set (Knee, 1);
        auto in = sine ((size_t) (SR * 1), 1000, 0.5); for (auto& v : in.r) v *= (Real) 0.5;
        auto o = runUnit (p, in);
        // linked detection: the same gain on both channels
        const double gl = rms (o.l, (size_t) (SR * 0.5), (size_t) SR) / rms (in.l, (size_t) (SR * 0.5), (size_t) SR), gr = rms (o.r, (size_t) (SR * 0.5), (size_t) SR) / rms (in.r, (size_t) (SR * 0.5), (size_t) SR);
        CHECK (std::fabs (gl / gr - 1.0) < 0.02 && gl < 0.5, "Stereo Linked compressor applies the same gain to both sides (%.3f %.3f)", gl, gr);
    }
    {   // Dual Mono: left only affects left; independent effects
        UnitParams p; p.routing = DualMono; p.mix = 1.0; dly (p.e[0], 100); dly (p.e[1], 200);
        Run in = impulse (N, 1.0); in.r[0] = 0;
        auto o = runUnit (p, in);
        const size_t i1 = (size_t) std::lround (0.1 * SR);
        CHECK (std::fabs ((double) o.l[i1]) > 0.3 && peak (o.r, 0, o.r.size()) < 1e-9, "Dual Mono: left in -> left out only");
        Run in2 = impulse (N, 1.0); in2.l[0] = 0;
        auto o2 = runUnit (p, in2);
        const size_t i2 = (size_t) std::lround (0.2 * SR);
        CHECK (std::fabs ((double) o2.r[i2]) > 0.3 && peak (o2.l, 0, o2.l.size()) < 1e-9, "Dual Mono: right in -> right out only");
    }
    {   // bypass modes
        UnitParams p; p.routing = Parallel; p.mix = 0.5; dly (p.e[0], 100); dly (p.e[1], 100);
        p.bypass[0] = p.bypass[1] = true; p.bypassMode = 0;
        auto o = runUnit (p, impulse (N, 1.0));
        CHECK (std::fabs ((double) o.l[0] - 1.0) < 1e-6 && peak (o.l, 10) < 1e-6, "0%% Mix bypass passes the input directly (dry %.3f)", (double) o.l[0]);
        p.bypassMode = 1;       // FX Input: the engine input is shut, dry stays at its mix level
        auto o1 = runUnit (p, impulse (N, 1.0));
        CHECK (std::fabs ((double) o1.l[0] - std::cos (0.25 * kPi)) < 1e-6 && peak (o1.l, 10) < 0.02, "FX Input bypass keeps the dry level and shuts the input (%.3f)", (double) o1.l[0]);
        p.bypassMode = 2;
        auto o2 = runUnit (p, impulse (N, 1.0));
        CHECK (std::fabs ((double) o2.l[0] - std::cos (0.25 * kPi)) < 1e-6 && peak (o2.l, (size_t) (0.05 * SR), N) < 0.02, "FX Output bypass keeps the dry level and kills the effect");
        // ring out: a reverb tail keeps going in FX Input mode but not in FX Output mode
        UnitParams q; q.routing = Parallel; q.mix = 1.0; q.e[0].setDefaults (Hall); q.e[0].set (Decay, 3.0); q.e[1].setDefaults (FxOff);
        Unit u; u.prepare (SR, 512); u.setParams (q);
        auto ring = [&] (int mode) {
            Unit u2; u2.prepare (SR, 512); u2.setParams (q);
            Run in = noise ((size_t) (SR * 2), 0.3, 77); for (size_t i = (size_t) (SR * 0.5); i < in.l.size(); ++i) in.l[i] = in.r[i] = 0;
            Run o3; o3.l.assign (in.l.size(), 0); o3.r = o3.l;
            UnitParams qq = q;
            for (size_t a = 0; a + 256 <= in.l.size(); a += 256)
            {
                if (a == 256 * 94) { qq.bypass[0] = true; qq.bypassMode = mode; u2.setParams (qq); }
                u2.process (&in.l[a], &in.r[a], &o3.l[a], &o3.r[a], 256);
            }
            return rms (o3.l, (size_t) (SR * 1.0), (size_t) (SR * 1.5)); };
        const double ringIn = ring (1), ringOut = ring (2);
        SHOW ("  tail 1.0-1.5 s after bypass: FX Input %.4f, FX Output %.5f\n", ringIn, ringOut);
        CHECK (ringIn > 0.02 && ringOut < 0.002, "FX Input bypass lets the tail ring out (%.4f), FX Output kills it (%.5f)", ringIn, ringOut);
    }
    {   // input / output level
        UnitParams p; p.routing = Parallel; p.mix = 0.0; p.inDb = 6; p.outDb = -12;
        auto in = sine ((size_t) (SR * 0.5), 1000, 0.1);
        auto o = runUnit (p, in);
        CHECK (std::fabs (db (rms (o.l, (size_t) (SR * 0.25), (size_t) (SR * 0.5)) / rms (in.l, (size_t) (SR * 0.25), (size_t) (SR * 0.5))) + 6.0) < 0.1, "input +6 dB, output -12 dB gives -6 dB");
    }
    {   // switching the effect during playback does not click
        UnitParams p; p.routing = Parallel; p.mix = 1.0; p.e[0].setDefaults (Hall); p.e[1].setDefaults (Delay1);
        Unit u; u.prepare (SR, 512); u.setParams (p);
        auto in = sine ((size_t) (SR * 2), 300, 0.3); Run o; o.l.assign (in.l.size(), 0); o.r = o.l;
        double maxJump = 0;
        for (size_t a = 0; a + 128 <= in.l.size(); a += 128)
        {
            if (a == 128 * 200) { p.e[0].setDefaults (Plate1); u.setParams (p); }
            if (a == 128 * 400) { p.e[0].setDefaults (Chorus4); u.setParams (p); }
            u.process (&in.l[a], &in.r[a], &o.l[a], &o.r[a], 128);
        }
        for (size_t i = 1; i < o.l.size(); ++i) maxJump = std::max (maxJump, std::fabs ((double) o.l[i] - o.l[i - 1]));
        CHECK (maxJump < 0.35 && finite (o.l), "effect changes during playback are smooth (largest step %.3f)", maxJump);
    }
}

// =====================================================================================================
static void testRobustness()
{
    section ("stability at extreme settings, block independence, sample rates");
    // every effect, every parameter at min / max / default (one at a time and all at the extremes)
    uint32_t seed = 99;
    int runs = 0; bool ok = true; double worstPeak = 0; int worstFx = 0;
    for (int fx = 1; fx < NumFx; ++fx)
    {
        const FxInfo& I = fxInfo (fx);
        for (int trial = 0; trial < 14; ++trial)
        {
            EngineState s; s.setDefaults (fx);
            for (int i = 0; i < I.n; ++i)
            {
                const PDef& d = I.p[i];
                double v;
                if (trial == 0) v = d.lo; else if (trial == 1) v = d.hi; else if (trial < 4) v = (trial & 1) ? d.hi : d.lo;
                else v = fromNorm (d, detail::rand01 (seed));
                s.v[i] = (float) v;
            }
            auto in = noise ((size_t) (SR * 1.5), 0.5, 100 + (uint32_t) trial);
            for (size_t i = 0; i < in.l.size(); i += 17000) in.l[i] = in.r[i] = (Real) 0.95;
            auto o = runSlot (s, in, Tempo{}, 193);
            ++runs;
            const bool f = finite (o.l) && finite (o.r);
            const double pk = std::max (peak (o.l), peak (o.r));
            if (! f || pk > (fx == ParamEQ ? 1500.0 : 60.0)) { ok = false; std::printf ("  FAIL %s trial %d: finite %d peak %.1f\n", I.name, trial, f, pk); }
            if (pk > worstPeak) { worstPeak = pk; worstFx = fx; }
        }
    }
    SHOW ("  %d runs, largest peak %.2f (%s)\n", runs, worstPeak, fxInfo (worstFx).name);
    CHECK (ok, "all %d extreme-setting runs finite and bounded", runs);
    // silence stays silent / decays to silence for reverbs (no denormal growth)
    for (int fx : { Hall, Room, Plate1, Plate2, Live, Ambience, Spring })
    {
        EngineState s; s.setDefaults (fx); s.set (Decay, 1.0);
        auto in = impulse ((size_t) (SR * 25), 1.0);
        auto o = runSlot (s, in);
        const double late = rms (o.l, (size_t) (SR * 20), (size_t) (SR * 25));
        CHECK (late < 1e-6, "%s tail dies away (%.2e)", fxInfo (fx).name, late);
    }
    // 20 s decay at maximum modulation and High Color stays stable
    {
        EngineState s; s.setDefaults (Hall); s.set (Decay, 20).set (Size, 3).set (HighColor, 50).set (LowColor, 50).set (ModDepth, 25).set (ModSpeed, 25).set (ModMode, 2).set (ReflectLvl, 0).set (ReverbLvl, 0);
        auto in = noise ((size_t) (SR * 20), 0.3, 21);
        auto o = runSlot (s, in);
        CHECK (finite (o.l) && peak (o.l) < 20.0, "20 s hall with every colour at +50 stays bounded (peak %.2f)", peak (o.l));
    }
    // block size independence (whole unit, with moving modulation)
    {
        UnitParams p; p.routing = Parallel; p.mix = 0.6; p.e[0].setDefaults (Hall); p.e[1].setDefaults (ChorusClassic);
        auto in = noise ((size_t) (SR * 2), 0.3, 5);
        auto a = runUnit (p, in, 512), b = runUnit (p, in, 37), c = runUnit (p, in, 1);
        double d1 = 0, d2 = 0; for (size_t i = 0; i < a.l.size(); ++i) { d1 = std::max (d1, std::fabs ((double) a.l[i] - b.l[i])); d2 = std::max (d2, std::fabs ((double) a.r[i] - c.r[i])); }
        CHECK (d1 < 1e-9 && d2 < 1e-9, "output identical for block sizes 512, 37, 1 (%.1e %.1e)", d1, d2);
    }
    // sample rates: same decay
    {
        const double saved = SR; double first = 0;
        for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        {
            SR = sr;
            const size_t n = (size_t) (SR * 5);
            auto o = runSlot (rvState (Hall, 2.0, 2), impulse (n, 0.5));
            Buf m (n); for (size_t i = 0; i < n; ++i) m[i] = (o.l[i] + o.r[i]) * (Real) 0.5;
            const double rt = rt60Band (m, 1000.0, SR);
            if (sr == 44100.0) first = rt;
            SHOW ("  %.0f Hz: decay %.2f s\n", sr, rt);
            CHECK (std::fabs (rt / first - 1.0) < 0.08 && std::fabs (rt / 2.0 - 1.0) < 0.15, "%.0f Hz decay %.2f", sr, rt);
            // a delay at this rate
            EngineState d; d.setDefaults (Delay1); d.set (Time1, 123).set (FB1, 0).set (Pan1, 0).set (HighCut, 20000);
            auto od = runSlot (d, impulse ((size_t) (SR * 0.3), 1.0));
            CHECK (std::fabs (firstPeakMs (od.l, 0.1) - 123) < 0.4, "%.0f Hz delay 123 ms (%.2f)", sr, firstPeakMs (od.l, 0.1));
        }
        SR = saved;
    }
}

static void testSpeed()
{
    section ("speed");
    auto cost = [&] (int fx1, int fx2, const char* name)
    {
        UnitParams p; p.routing = Parallel; p.e[0].setDefaults (fx1); p.e[1].setDefaults (fx2); p.mix = 0.5;
        Unit u; u.prepare (SR, 512); u.setParams (p);
        const size_t N = (size_t) (SR * 4);
        auto in = noise (N, 0.2); Run o; o.l.assign (N, 0); o.r = o.l;
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t a = 0; a + 512 <= N; a += 512) u.process (&in.l[a], &in.r[a], &o.l[a], &o.r[a], 512);
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        const double load = secs / ((double) N / SR) * 100.0;
        SHOW ("  %-26s %.1f %% of one core (48 kHz)\n", name, load);
        CHECK (load < 25.0, "%s uses %.1f %% of a core", name, load);
    };
    cost (Hall, Hall, "Hall + Hall");
    cost (Spring, Plate2, "Spring + Plate 2");
    cost (Delay2, PitchShift, "Two Tap + Pitch Shift");
    cost (Flange4, PhaserSmooth, "4-Voice Flange + Smooth Phaser");
}

#ifdef HAVE_PRESETS
static void testPresets()
{
    section ("the 200 factory presets");
    CHECK (presetCount() == 200, "preset count %d", presetCount());
    int bad = 0;
    for (int i = 0; i < presetCount(); ++i)
    {
        const Preset& P = preset (i);
        bool ok = P.name && P.name[0] && P.routing >= 0 && P.routing < NumRoutings;
        for (int e = 0; e < 2; ++e)
        {
            const FxInfo& I = fxInfo (P.e[e].fx);
            for (int k = 0; k < I.n; ++k) if (P.e[e].v[k] < I.p[k].lo - 1e-4 || P.e[e].v[k] > I.p[k].hi + 1e-4) { ok = false; std::printf ("  preset %d (%s) engine %d %s = %g out of range\n", i + 1, P.name, e + 1, I.p[k].name, P.e[e].v[k]); }
        }
        if (! ok) ++bad;
    }
    CHECK (bad == 0, "%d presets with bad data", bad);
    // names exactly as printed in the manual (spot checks incl. its typos)
    CHECK (std::string (preset (0).name) == "M-One XL Halls" && std::string (preset (99).name) == "Stone Chorus" && std::string (preset (100).name) == "M-One halls"
           && std::string (preset (199).name) == "Stereo Hall" && std::string (preset (157).name) == "Sound Check" && std::string (preset (112).name) == "Share/Tom Live/Plate", "names as printed");
    // every preset renders finite audio at a sane level
    int quiet = 0, loud = 0;
    for (int i = 0; i < presetCount(); ++i)
    {
        UnitParams p = presetToParams (i);
        auto in = noise ((size_t) (SR * 2.0), 0.2, 40 + (uint32_t) i);
        auto o = runUnit (p, in, 512);
        const bool f = finite (o.l) && finite (o.r);
        const double pk = std::max (peak (o.l), peak (o.r)), r = rms (o.l, (size_t) SR, (size_t) (SR * 2));
        if (! f || pk > 12.0) { ++loud; std::printf ("  preset %d (%s): finite %d peak %.2f\n", i + 1, preset (i).name, f, pk); }
        if (r < 0.01) { ++quiet; std::printf ("  preset %d (%s) is nearly silent (rms %.4f)\n", i + 1, preset (i).name, r); }
    }
    CHECK (loud == 0 && quiet == 0, "%d loud / %d quiet presets", loud, quiet);
}
#endif

int main (int argc, char** argv)
{
#if defined(__SSE__)
    _mm_setcsr (_mm_getcsr() | 0x8040);                           // flush denormals to zero like the plugin host does
#endif
    for (int i = 1; i < argc; ++i) if (std::string (argv[i]) == "-v") verbose = true;
    testTables();
    testReverbTimes();
    testReverbControls();
    testReverbLevels();
    testDensityAndStereo();
    testDelays();
    testModulation();
    testEq();
    testDynamics();
    testTremoloPhaser();
    testRouting();
    testRobustness();
    testSpeed();
#ifdef HAVE_PRESETS
    testPresets();
#endif
    std::printf ("\n%d checks, %d failed\n", nChecks, nFail);
    return nFail ? 1 : 0;
}
