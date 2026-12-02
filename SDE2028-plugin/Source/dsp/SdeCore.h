// SDE2028 delay engine: plain C++17, no plugin framework, no allocation while processing.
// Used by the VST3 plugin now and meant to be reused unchanged in the Raspberry Pi program.
//
// Sound-quality choices
//  * all processing in 64-bit floating point
//  * 64-tap Kaiser-windowed sinc fractional delay (512 phases, linearly interpolated between phases),
//    exact (bit-transparent) at whole-sample delays
//  * delay time, levels and the distance filters are smoothed per sample / every 32 samples (no zipper noise)
//  * zero latency, no look-ahead
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace sde
{
constexpr double kPi = 3.14159265358979323846;

// ---------------------------------------------------------------------------------------------
// Fractional-delay table
// ---------------------------------------------------------------------------------------------
class SincTable
{
public:
    static constexpr int Taps = 64;          // even
    static constexpr int Phases = 512;
    static constexpr int First = -(Taps / 2 - 1);   // first tap offset m = -31 .. +32

    static const SincTable& get() { static const SincTable t; return t; }
    const double* row (int p) const { return h.data() + (size_t) p * Taps; }

private:
    std::vector<double> h;

    static double bessel0 (double x)
    {
        double s = 1.0, t = 1.0;
        for (int k = 1; k < 60; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; if (t < 1e-18 * s) break; }
        return s;
    }

    SincTable() : h ((size_t) (Phases + 1) * Taps)
    {
        const double beta = 9.5, half = Taps / 2.0, i0b = bessel0 (beta);
        for (int p = 0; p <= Phases; ++p)
        {
            const double df = (double) p / Phases;
            double sum = 0.0;
            double* r = h.data() + (size_t) p * Taps;
            for (int j = 0; j < Taps; ++j)
            {
                const double u = (First + j) + df;
                const double s = std::fabs (u) < 1e-12 ? 1.0 : std::sin (kPi * u) / (kPi * u);
                const double q = u / half;
                const double w = std::fabs (q) >= 1.0 ? 0.0 : bessel0 (beta * std::sqrt (1.0 - q * q)) / i0b;
                r[j] = s * w;
                sum += r[j];
            }
            for (int j = 0; j < Taps; ++j) r[j] /= sum;   // unity gain at DC
        }
    }
};

// ---------------------------------------------------------------------------------------------
// Biquad (transposed direct form II, double)
// ---------------------------------------------------------------------------------------------
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    bool identity = true;

    void reset() { z1 = z2 = 0; }
    void lowpass (double f, double Q, double sr) { coeffs (0, f, 0.0, Q, sr); }
    void highpass (double f, double Q, double sr) { coeffs (1, f, 0.0, Q, sr); }
    void peaking (double f, double gDb, double Q, double sr) { if (std::fabs (gDb) < 0.01) { identity = true; return; } coeffs (2, f, gDb, Q, sr); }
    void lowshelf (double f, double gDb, double sr) { if (std::fabs (gDb) < 0.01) { identity = true; return; } coeffs (3, f, gDb, 1.0, sr); }

    inline double process (double x)
    {
        if (identity) return x;
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

private:
    void coeffs (int type, double f, double g, double Q, double sr)
    {
        f = std::min (f, sr * 0.45);
        const double w = 2.0 * kPi * f / sr, c = std::cos (w), s = std::sin (w);
        double B0, B1, B2, A0, A1, A2;
        if (type == 0) { const double al = s / (2 * Q); B0 = (1 - c) / 2; B1 = 1 - c; B2 = B0; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; }
        else if (type == 1) { const double al = s / (2 * Q); B0 = (1 + c) / 2; B1 = -(1 + c); B2 = B0; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; }
        else if (type == 2) { const double A = std::pow (10.0, g / 40), al = s / (2 * Q); B0 = 1 + al * A; B1 = -2 * c; B2 = 1 - al * A; A0 = 1 + al / A; A1 = -2 * c; A2 = 1 - al / A; }
        else { const double A = std::pow (10.0, g / 40), sq = 2 * std::sqrt (A) * (s / std::sqrt (2.0));
               B0 = A * ((A + 1) - (A - 1) * c + sq); B1 = 2 * A * ((A - 1) - (A + 1) * c); B2 = A * ((A + 1) - (A - 1) * c - sq);
               A0 = (A + 1) + (A - 1) * c + sq; A1 = -2 * ((A - 1) + (A + 1) * c); A2 = (A + 1) + (A - 1) * c - sq; }
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0; identity = false;
    }
};

// ---------------------------------------------------------------------------------------------
// Delay line with sinc interpolation
// ---------------------------------------------------------------------------------------------
class DelayLine
{
public:
    static constexpr double MinDelaySamples = SincTable::Taps / 2 + 2;   // the interpolator needs 32 newer samples

    void prepare (int maxSamples)
    {
        int n = 1; while (n < maxSamples + SincTable::Taps + 8) n <<= 1;
        buf.assign ((size_t) n, 0.0); mask = n - 1; w = 0;
    }
    void reset() { std::fill (buf.begin(), buf.end(), 0.0); w = 0; }
    inline void write (double v) { buf[(size_t) w] = v; w = (w + 1) & mask; }

    // y(now) = x(now - d), d in samples (clamped to the usable range)
    inline double read (double d) const
    {
        const double maxD = (double) mask - SincTable::Taps - 2;
        d = d < MinDelaySamples ? MinDelaySamples : (d > maxD ? maxD : d);
        const int di = (int) d;
        const double q = (d - di) * SincTable::Phases;
        const int p = (int) q;
        const double a = q - p;
        const double* h0 = tab.row (p);
        const double* h1 = tab.row (p + 1);
        const int c = w - di + SincTable::First;
        double acc = 0.0;
        for (int j = 0; j < SincTable::Taps; ++j)
            acc += (h0[j] + a * (h1[j] - h0[j])) * buf[(size_t) ((c + j) & mask)];
        return acc;
    }

private:
    const SincTable& tab = SincTable::get();
    std::vector<double> buf;
    int mask = 0, w = 0;
};

// ---------------------------------------------------------------------------------------------
// The unit
// ---------------------------------------------------------------------------------------------
struct Params
{
    // same meaning and ranges as the SDE2028 web app
    double timeMs = 250.0;        // final delay time in ms (the host/tempo logic decides what goes here)
    double attDb = 0.0;           // input attenuation, -30 .. 0
    double fb = 0.0;              // feedback knob 0 .. 10
    double out = 4.0;             // delay out 0 .. 10 (7 = unity)
    double dry = 7.0;             // dry 0 .. 10 (7 = unity)
    double rate = 3.0;            // 0 .. 10  -> 0.1 .. 10 Hz
    double depth = 3.0;           // 0 .. 10  -> up to +-6 ms
    double dist = 5.0;            // distance 0 .. 10
    bool fbOn = true, mod = false, phase = false, delayOn = true, power = true, toward = false, distBypass = false;
    bool pingPong = false;        // stereo only
};

class Engine
{
public:
    static constexpr double MaxDelayMs = 4500.0;
    static constexpr double MinDelayMs = 3.0;
    static constexpr double MaxGlide = 0.3;   // largest pitch change while the time glides (0.3 = about +-30 %)

    void prepare (double sampleRate, int channels)
    {
        sr = sampleRate; nch = channels < 2 ? 1 : 2;
        const int maxS = (int) std::ceil (MaxDelayMs * 0.001 * sr * 1.1) + 64;
        for (auto& l : line) l.prepare (maxS);
        kt = 1.0 - std::exp (-1.0 / (sr * 0.05));
        kf = 1.0 - std::exp (-1.0 / (sr * 0.01));
        reset();
    }

    void reset()
    {
        for (auto& l : line) l.reset();
        for (auto& c : ch) { c.fl = {}; c.fh = {}; c.fs = {}; c.fm = {}; c.ps = {}; c.pm = {}; }
        phase = 0.0; first = true;
    }

    void setParams (const Params& p) { P = p; }
    double liveDelayMs() const { return live * 1000.0; }
    double sweepMs() const { return s.lg * 1000.0; }
    double centerMs() const { return s.t * 1000.0; }

    // in/out: arrays of nch pointers. In-place processing is allowed (in == out).
    void process (const double* const* in, double** out, int n)
    {
        const double sec = std::max (P.timeMs, MinDelayMs) * 0.001;
        const double fa = P.fbOn ? P.fb / 10.0 * 0.97 : 0.0;
        const double hz = 0.1 * std::pow (100.0, P.rate / 10.0);
        const double lgT = P.mod ? std::min (P.depth / 10.0 * 0.006, sec * 0.45) : 0.0;
        const double wetT = P.delayOn ? (P.phase ? -1.0 : 1.0) * P.out / 7.0 : 0.0;
        const double dryT = P.delayOn ? P.dry / 7.0 : 1.0;
        const double q[7] = { sec, std::pow (10.0, P.attDb / 20.0), fa, lgT, wetT, dryT, P.power ? 1.0 : 0.0 };
        if (first) { s.t = q[0]; s.att = q[1]; s.fb = q[2]; s.lg = q[3]; s.wet = q[4]; s.dry = q[5]; s.pw = q[6]; s.dist = P.dist; first = false; updateFilters(); }
        const double dph = 2.0 * kPi * hz / sr;
        const double maxD = MaxDelayMs * 0.001 * sr;

        for (int i = 0; i < n; ++i)
        {
            if ((i & 31) == 0) { s.dist += (P.dist - s.dist) * (1.0 - std::pow (1.0 - kf, 32)); updateFilters(); }
            { double st = (q[0] - s.t) * kt;                       // delay-time glide: exponential, but the read speed
              const double lim = MaxGlide / sr;                    // never differs from normal by more than +-MaxGlide
              s.t += st > lim ? lim : (st < -lim ? -lim : st); }
            s.att += (q[1] - s.att) * kf;  s.fb += (q[2] - s.fb) * kf;
            s.lg += (q[3] - s.lg) * kf; s.wet += (q[4] - s.wet) * kf; s.dry += (q[5] - s.dry) * kf; s.pw += (q[6] - s.pw) * kf;

            phase += dph; if (phase > 2.0 * kPi) phase -= 2.0 * kPi;
            double d = (s.t + s.lg * std::sin (phase)) * sr;
            d = std::min (std::max (d, DelayLine::MinDelaySamples), maxD);
            live = d / sr;

            if (nch == 1)
            {
                const double xr = in[0][i], xa = xr * s.att;
                const double y = line[0].read (d);
                double v = ch[0].pm.process (ch[0].ps.process (xa)) + feedback (0, y) * s.fb;
                line[0].write (clampSafe (v));
                out[0][i] = (y * s.wet + xa * s.dry) * s.pw;
            }
            else
            {
                const double xl = in[0][i] * s.att, xr = in[1][i] * s.att;
                const double yl = line[0].read (d), yr = line[1].read (d);
                double vl, vr;
                if (P.pingPong)
                {
                    const double m = 0.5 * (xl + xr);
                    vl = ch[0].pm.process (ch[0].ps.process (m)) + feedback (1, yr) * s.fb;   // right echo feeds the left line
                    vr = feedback (0, yl) * s.fb;                                              // left echo feeds the right line
                }
                else
                {
                    vl = ch[0].pm.process (ch[0].ps.process (xl)) + feedback (0, yl) * s.fb;
                    vr = ch[1].pm.process (ch[1].ps.process (xr)) + feedback (1, yr) * s.fb;
                }
                line[0].write (clampSafe (vl));
                line[1].write (clampSafe (vr));
                out[0][i] = (yl * s.wet + xl * s.dry) * s.pw;
                out[1][i] = (yr * s.wet + xr * s.dry) * s.pw;
            }
        }
    }

    // How long the echoes keep ringing (to -60 dB), in seconds. Used for the host's tail length.
    static double tailSeconds (double timeMs, double fbKnob, bool fbOn)
    {
        const double t = std::max (timeMs, MinDelayMs) * 0.001;
        const double g = fbOn ? fbKnob / 10.0 * 0.97 : 0.0;
        if (g < 0.001) return t + 0.05;
        return std::min (60.0, t * (1.0 + 3.0 / -std::log10 (g)) + 0.05);
    }

private:
    struct Chan { Biquad fl, fh, fs, fm, ps, pm; };
    struct Smooth { double t = .25, att = 1, fb = 0, lg = 0, wet = 0, dry = 1, pw = 1, dist = 5; };

    double sr = 44100.0, kt = 0, kf = 0, phase = 0, live = 0.25;
    int nch = 1;
    bool first = true;
    Params P;
    Smooth s;
    DelayLine line[2];
    Chan ch[2];

    static inline double clampSafe (double v)
    {
        if (v > 8.0) return 8.0;
        if (v < -8.0) return -8.0;
        return (v < 1e-25 && v > -1e-25) ? 0.0 : v;
    }
    inline double feedback (int c, double y)
    {
        return ch[c].fm.process (ch[c].fs.process (ch[c].fh.process (ch[c].fl.process (y))));
    }

    void updateFilters()
    {
        const double t = s.t * 1000.0;
        const double a = P.distBypass ? 0.0 : std::min (std::max (s.dist / 10.0 * std::min (std::max (t / 250.0, 0.4), 2.0), 0.0), 1.2);
        const double fa = s.fb;
        for (int c = 0; c < nch; ++c)
        {
            auto& k = ch[c];
            if (!P.toward)
            {
                k.fl.lowpass (18000.0 * std::pow (1500.0 / 18000.0, a), 0.707, sr);
                k.fh.highpass (20.0 * std::pow (150.0 / 20.0, a), 0.707, sr);
                k.fs.lowshelf (200.0, -4.0 * a, sr);
                k.fm.peaking (1000.0, -3.5 * a, 0.7, sr);
                k.ps.identity = true; k.pm.identity = true;
            }
            else
            {
                const double bm = fa > 0.05 ? std::max (0.0, 20.0 * std::log10 (0.9 / fa)) : 12.0;
                const double sm = std::min (3.5 * a, bm), sl = std::min (4.0 * a, bm);
                k.fl.lowpass (18000.0, 0.707, sr);
                k.fh.highpass (20.0, 0.707, sr);
                k.fs.lowshelf (200.0, sl, sr);
                k.fm.peaking (1000.0, sm, 0.7, sr);
                k.ps.lowshelf (200.0, -std::min (4.0 * sl, 18.0), sr);
                k.pm.peaking (1000.0, -std::min (4.0 * sm, 18.0), 0.7, sr);
            }
        }
    }
};

// ---------------------------------------------------------------------------------------------
// Tempo sync helpers
// ---------------------------------------------------------------------------------------------
struct NoteDef { const char* name; double beats; };    // beats = quarter notes
inline const std::array<NoteDef, 14>& noteTable()
{
    static const std::array<NoteDef, 14> t = {{
        { "1/1", 4.0 }, { "1/2 dotted", 3.0 }, { "1/2", 2.0 }, { "1/2 triplet", 4.0 / 3.0 },
        { "1/4 dotted", 1.5 }, { "1/4", 1.0 }, { "1/4 triplet", 2.0 / 3.0 },
        { "1/8 dotted", 0.75 }, { "1/8", 0.5 }, { "1/8 triplet", 1.0 / 3.0 },
        { "1/16 dotted", 0.375 }, { "1/16", 0.25 }, { "1/16 triplet", 1.0 / 6.0 }, { "1/32", 0.125 } }};
    return t;
}
// Delay time in ms from a tempo and a note. Too-long times are halved until they fit.
inline double syncedMs (double bpm, int noteIndex)
{
    bpm = std::min (std::max (bpm, 20.0), 400.0);
    noteIndex = std::min (std::max (noteIndex, 0), (int) noteTable().size() - 1);
    double t = 60000.0 / bpm * noteTable()[(size_t) noteIndex].beats;
    int guard = 0;
    while (t > Engine::MaxDelayMs && guard++ < 8) t *= 0.5;
    while (t < Engine::MinDelayMs && guard++ < 16) t *= 2.0;
    return t;
}
} // namespace sde
