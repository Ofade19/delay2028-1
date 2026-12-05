// =====================================================================================================
//  RaCore.h  -  ROOM ANALYZER engine.  Plain C++17, header only, no framework (Raspberry Pi / Daisy ready).
//
//    * pink periodic noise generator  (period 65536 samples, band limited, crest factor reduced)
//    * dual-channel analyzer: reference (the board) against the measurement mic
//         - RTA of both, 1/3, 1/6 or 1/12 octave, Flat(Z) / C / A weighting
//         - transfer function mic/reference with coherence, reference delay for time alignment
//         - delay finder (GCC-PHAT, sub-sample), mic calibration file, position store and average
//    * stereo 10-band parametric EQ (L and R) with the board signal going through it
//    * auto-EQ: fits the 10 bands to the measured response (limited boost, bigger cut, taper at the ends)
//
//  Audio-thread code (process) and analysis-thread code (analyzeStep) are separate; they talk through
//  lock-free ring buffers.  Analysis maths is double precision; -DRA_REAL=float for the audio samples.
// =====================================================================================================
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

#ifndef RA_REAL
#define RA_REAL double
#endif

namespace ra
{
using Real = RA_REAL;
constexpr double kPi = 3.14159265358979323846;
constexpr int kBands = 10;
constexpr int kNoiseLen = 65536;          // pink periodic noise: one period
constexpr int kFft = 16384;               // analyzer frame
constexpr int kRing = 1 << 18;            // ring buffers (about 5 s)

// ---------------------------------------------------------------------------------------------------
class Fft
{
public:
    void init (int n)
    {
        N = n;  cs.resize ((size_t) n / 2);  sn.resize ((size_t) n / 2);  rev.resize ((size_t) n);
        for (int i = 0; i < n / 2; ++i) { cs[(size_t) i] = std::cos (2 * kPi * i / n);  sn[(size_t) i] = -std::sin (2 * kPi * i / n); }
        int bits = 0;  while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i) { int r = 0;  for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);  rev[(size_t) i] = r; }
    }
    int size() const { return N; }
    void forward (double* re, double* im) const { run (re, im); }
    void inverse (double* re, double* im) const
    {
        run (im, re);
        const double s = 1.0 / N;
        for (int i = 0; i < N; ++i) { re[i] *= s;  im[i] *= s; }
    }
private:
    void run (double* re, double* im) const
    {
        for (int i = 0; i < N; ++i) { const int j = rev[(size_t) i];  if (j > i) { std::swap (re[i], re[j]);  std::swap (im[i], im[j]); } }
        for (int len = 2; len <= N; len <<= 1)
        {
            const int half = len / 2, step = N / len;
            for (int i = 0; i < N; i += len)
                for (int k = 0; k < half; ++k)
                {
                    const double wr = cs[(size_t) (k * step)], wi = sn[(size_t) (k * step)];
                    const int a = i + k, b = a + half;
                    const double tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - tr;  im[b] = im[a] - ti;  re[a] += tr;  im[a] += ti;
                }
        }
    }
    int N = 0;
    std::vector<double> cs, sn;
    std::vector<int> rev;
};

// ---- pink periodic noise ---------------------------------------------------------------------------
class PinkPeriodic
{
public:
    void generate (double sr, uint32_t seed = 12345u, double crestLimit = 3.0)
    {
        const int N = kNoiseLen;
        Fft f;  f.init (N);
        const int kLo = (int) std::ceil (20.0 * N / sr), kHi = (int) std::floor (std::min (20000.0, 0.45 * sr) * N / sr);
        std::vector<double> mag ((size_t) N / 2 + 1, 0.0), re ((size_t) N), im ((size_t) N), ph ((size_t) N / 2 + 1, 0.0);
        for (int k = kLo; k <= kHi; ++k) mag[(size_t) k] = 1.0 / std::sqrt ((double) k);
        uint32_t s = seed;
        for (int k = 1; k < N / 2; ++k) { s = s * 1664525u + 1013904223u;  ph[(size_t) k] = 2 * kPi * ((s >> 8) / 16777216.0); }
        auto synth = [&] ()
        {
            std::fill (re.begin(), re.end(), 0.0);  std::fill (im.begin(), im.end(), 0.0);
            for (int k = 1; k < N / 2; ++k)
            {
                const double a = mag[(size_t) k] * std::cos (ph[(size_t) k]), b = mag[(size_t) k] * std::sin (ph[(size_t) k]);
                re[(size_t) k] = a;  im[(size_t) k] = b;  re[(size_t) (N - k)] = a;  im[(size_t) (N - k)] = -b;
            }
            f.inverse (re.data(), im.data());
        };
        synth();
        for (int it = 0; it < 40; ++it)                                   // crest factor reduction: clip, put the magnitudes back, keep the phases
        {
            double ms = 0;  for (int i = 0; i < N; ++i) ms += re[(size_t) i] * re[(size_t) i];
            const double lim = crestLimit * std::sqrt (ms / N);
            for (int i = 0; i < N; ++i) { im[(size_t) i] = 0;  re[(size_t) i] = std::max (-lim, std::min (lim, re[(size_t) i])); }
            f.forward (re.data(), im.data());
            for (int k = 1; k < N / 2; ++k) ph[(size_t) k] = std::atan2 (im[(size_t) k], re[(size_t) k]);
            synth();
        }
        double ms = 0;  for (int i = 0; i < N; ++i) ms += re[(size_t) i] * re[(size_t) i];
        const double g = 1.0 / std::sqrt (ms / N);
        buf.resize ((size_t) N);
        peak = 0;
        for (int i = 0; i < N; ++i) { buf[(size_t) i] = (float) (re[(size_t) i] * g);  peak = std::max (peak, std::fabs ((double) buf[(size_t) i])); }
        pos = 0;
    }
    double next() { const double v = buf.empty() ? 0.0 : (double) buf[(size_t) pos];  if (++pos >= (int) buf.size()) pos = 0;  return v; }
    double crest() const { return peak; }                                  // peak / RMS (RMS is 1)
    const std::vector<float>& samples() const { return buf; }
private:
    std::vector<float> buf;
    int pos = 0;
    double peak = 0;
};

// ---- the band grid: 1/12-octave master grid, 20 Hz .. 20 kHz, and the display resolutions made from it -------------
struct Grid
{
    int n = 0;
    std::vector<double> fc;
    void init (double sr)
    {
        fc.clear();
        for (int m = -68; m <= 52; ++m) { const double f = 1000.0 * std::pow (2.0, m / 12.0);  if (f <= std::min (20000.5, 0.45 * sr)) fc.push_back (f); }
        n = (int) fc.size();
    }
};

// density array (one value per FFT bin, 0..N/2) -> value per master band
inline void bandIntegrate (const std::vector<double>& bins, int N, double sr, const Grid& g, std::vector<double>& out)
{
    const double bw = sr / N, half = std::pow (2.0, 1.0 / 24.0);
    out.assign ((size_t) g.n, 0.0);
    for (int i = 0; i < g.n; ++i)
    {
        const double lo = g.fc[(size_t) i] / half, hi = g.fc[(size_t) i] * half;
        const int kLo = (int) std::ceil (lo / bw), kHi = (int) std::ceil (hi / bw) - 1;
        if (kHi >= kLo) { double s = 0;  for (int k = kLo; k <= kHi && k < (int) bins.size(); ++k) s += bins[(size_t) k];  out[(size_t) i] = s; }
        else
        {
            const double x = g.fc[(size_t) i] / bw;  const int k = (int) x;  const double fr = x - k;
            const double v = bins[(size_t) std::min (k, (int) bins.size() - 1)] * (1 - fr) + bins[(size_t) std::min (k + 1, (int) bins.size() - 1)] * fr;
            out[(size_t) i] = v * ((hi - lo) / bw);
        }
    }
}

// weights for combining master bands into a display band: step 4 = 1/3 octave, 2 = 1/6, 1 = 1/12
inline void combineBands (const std::vector<double>& master, int step, std::vector<double>& out, std::vector<int>& centreIdx)
{
    out.clear();  centreIdx.clear();
    const int n = (int) master.size();
    for (int c = 0; c < n; c += step)
    {
        double s = 0;
        if (step == 1) s = master[(size_t) c];
        else for (int o = -step / 2; o <= step / 2; ++o)
        {
            const int j = c + o;  if (j < 0 || j >= n) continue;
            s += master[(size_t) j] * ((o == -step / 2 || o == step / 2) ? 0.5 : 1.0);
        }
        out.push_back (s);  centreIdx.push_back (c);
    }
}

// weighting in dB (IEC 61672): 0 = Flat / Z, 1 = C, 2 = A
inline double weightingDb (int type, double f)
{
    if (type == 0) return 0.0;
    const double f2 = f * f, c1 = 20.6 * 20.6, c4 = 12194.0 * 12194.0;
    if (type == 1) return 20 * std::log10 (c4 * f2 / ((f2 + c1) * (f2 + c4))) + 0.0619;
    const double a2 = 107.7 * 107.7, a3 = 737.9 * 737.9;
    return 20 * std::log10 (c4 * f2 * f2 / ((f2 + c1) * std::sqrt ((f2 + a2) * (f2 + a3)) * (f2 + c4))) + 2.0;
}

// ---- parametric EQ ---------------------------------------------------------------------------------
struct EqBand { double f = 1000, g = 0, q = 1.4; };
using EqSet = std::array<EqBand, kBands>;

inline EqSet defaultEq()
{
    const double f[kBands] = { 31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
    EqSet s;  for (int i = 0; i < kBands; ++i) { s[(size_t) i].f = f[i];  s[(size_t) i].g = 0;  s[(size_t) i].q = 1.4; }
    return s;
}
struct BiCoef { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
inline BiCoef peakCoef (const EqBand& b, double sr)
{
    BiCoef c;
    if (std::fabs (b.g) < 1e-4) return c;
    const double f = std::min (b.f, 0.49 * sr), A = std::pow (10.0, b.g / 40.0), w = 2 * kPi * f / sr, al = std::sin (w) / (2 * b.q), cw = std::cos (w);
    const double a0 = 1 + al / A;
    c.b0 = (1 + al * A) / a0;  c.b1 = -2 * cw / a0;  c.b2 = (1 - al * A) / a0;  c.a1 = -2 * cw / a0;  c.a2 = (1 - al / A) / a0;
    return c;
}
inline double coefMagDb (const BiCoef& c, double w)
{
    const double cw = std::cos (w), c2w = std::cos (2 * w);
    const double n = c.b0 * c.b0 + c.b1 * c.b1 + c.b2 * c.b2 + 2 * (c.b0 * c.b1 + c.b1 * c.b2) * cw + 2 * c.b0 * c.b2 * c2w;
    const double d = 1 + c.a1 * c.a1 + c.a2 * c.a2 + 2 * (c.a1 + c.a1 * c.a2) * cw + 2 * c.a2 * c2w;
    return 10 * std::log10 (std::max (n, 1e-30) / std::max (d, 1e-30));
}
inline double bandMagDb (const EqBand& b, double f, double sr) { return coefMagDb (peakCoef (b, sr), 2 * kPi * f / sr); }
inline double eqMagDb (const EqSet& s, double f, double sr) { double t = 0;  for (auto& b : s) t += bandMagDb (b, f, sr);  return t; }

class StereoEq
{
public:
    void prepare (double sampleRate) { sr = sampleRate;  for (int ch = 0; ch < 2; ++ch) { set (ch, defaultEq());  for (auto& s : st[ch]) s = {}; } applied[0] = applied[1] = -1; }
    // any thread
    void set (int ch, const EqSet& s)
    {
        Coefs c;  for (int i = 0; i < kBands; ++i) c.b[(size_t) i] = peakCoef (s[(size_t) i], sr);
        pend[ch].ver.fetch_add (1);  pend[ch].c = c;  pend[ch].ver.fetch_add (1);        // seqlock: odd while writing
    }
    void setBypass (bool b) { byp.store (b); }
    // audio thread
    void refresh()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            const uint32_t v1 = pend[ch].ver.load();
            if ((v1 & 1u) || (int) v1 == applied[ch]) continue;
            const Coefs c = pend[ch].c;
            if (pend[ch].ver.load() != v1) continue;
            cur[ch] = c;  applied[ch] = (int) v1;
        }
    }
    double run (int ch, double x)
    {
        if (byp.load (std::memory_order_relaxed)) return x;
        for (int i = 0; i < kBands; ++i)
        {
            const BiCoef& c = cur[ch].b[(size_t) i];
            if (c.b0 == 1 && c.b1 == 0 && c.b2 == 0 && c.a1 == 0 && c.a2 == 0) continue;
            S& s = st[ch][(size_t) i];
            const double y = c.b0 * x + s.z1;
            s.z1 = c.b1 * x - c.a1 * y + s.z2;  s.z2 = c.b2 * x - c.a2 * y;
            x = y;
        }
        return x;
    }
private:
    struct Coefs { std::array<BiCoef, kBands> b; };
    struct S { double z1 = 0, z2 = 0; };
    struct Pend { std::atomic<uint32_t> ver { 0 };  Coefs c; };
    double sr = 48000;
    Pend pend[2];
    Coefs cur[2];
    std::array<S, kBands> st[2];
    int applied[2] = { -1, -1 };
    std::atomic<bool> byp { false };
};

// ---- auto-EQ ---------------------------------------------------------------------------------------
struct AutoEqSettings
{
    double maxBoost = 3.0, maxCut = 12.0;     // dB, for the whole EQ
    double fMin = 25.0, fMax = 16000.0;       // the EQ only corrects inside this range (tapers to nothing at the ends)
    double tiltDbPerOct = 0.0;                // target curve: 0 = flat; negative = high end falls (a "house curve")
    double cohMin = 0.75;                     // points with less coherence than this are not trusted
    int smoothSteps = 2;                      // +- 1/12-octave steps of smoothing (2 = about 1/6 octave)
};

inline EqSet autoEq (const std::vector<double>& fc, const std::vector<double>& tfDb, const std::vector<double>& coh, bool cohValid,
                     const EqSet& current, double sr, const AutoEqSettings& st)
{
    const int n = (int) fc.size();
    EqSet out = current;
    if (n < 8 || (int) tfDb.size() != n) return out;
    std::vector<char> ok ((size_t) n, 1);
    int good = 0;
    for (int i = 0; i < n; ++i) { ok[(size_t) i] = (! cohValid || coh[(size_t) i] >= st.cohMin) && std::isfinite (tfDb[(size_t) i]);  good += ok[(size_t) i]; }
    if (good < n / 3) return out;                                          // not enough trustworthy data
    std::vector<double> t (tfDb);
    for (int i = 0; i < n; ++i)                                            // fill the untrusted points from their trusted neighbours
        if (! ok[(size_t) i])
        {
            int a = i - 1, b = i + 1;  while (a >= 0 && ! ok[(size_t) a]) --a;  while (b < n && ! ok[(size_t) b]) ++b;
            if (a >= 0 && b < n) t[(size_t) i] = tfDb[(size_t) a] + (tfDb[(size_t) b] - tfDb[(size_t) a]) * (i - a) / (double) (b - a);
            else t[(size_t) i] = a >= 0 ? tfDb[(size_t) a] : tfDb[(size_t) b];
        }
    double l0 = 0;  int cnt = 0;                                           // overall level: the mean from 400 Hz to 2 kHz is left alone
    for (int i = 0; i < n; ++i) if (fc[(size_t) i] >= 400 && fc[(size_t) i] <= 2000) { l0 += t[(size_t) i];  ++cnt; }
    if (cnt == 0) return out;
    l0 /= cnt;
    std::vector<double> sm ((size_t) n);                                   // smooth, then the error against the target
    for (int i = 0; i < n; ++i)
    {
        double s = 0, w = 0;
        for (int o = -st.smoothSteps; o <= st.smoothSteps; ++o) { const int j = i + o;  if (j < 0 || j >= n) continue;  const double wt = st.smoothSteps + 1 - std::abs (o);  s += wt * t[(size_t) j];  w += wt; }
        sm[(size_t) i] = s / w;
    }
    std::vector<double> want ((size_t) n), cur ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const double f = fc[(size_t) i];
        const double target = st.tiltDbPerOct * std::log2 (f / 1000.0);
        double c = -((sm[(size_t) i] - l0) - target);
        // taper: full inside [fMin, fMax], falling to nothing over one octave outside
        double tp = 1.0;
        if (f < st.fMin) tp = std::max (0.0, 1.0 - std::log2 (st.fMin / f));
        if (f > st.fMax) tp = std::max (0.0, 1.0 - std::log2 (f / st.fMax));
        c *= tp;
        c = std::min (st.maxBoost, std::max (-st.maxCut, c));
        cur[(size_t) i] = eqMagDb (current, f, sr);
        want[(size_t) i] = std::min (st.maxBoost, std::max (-st.maxCut, cur[(size_t) i] + c));
    }
    // fit: greedy, then coordinate refinement
    std::vector<double> res (want);
    EqSet set;  for (int i = 0; i < kBands; ++i) { set[(size_t) i].f = 1000;  set[(size_t) i].g = 0;  set[(size_t) i].q = 1.4; }
    const double ln2 = std::log (2.0);
    int used = 0;
    for (int b = 0; b < kBands; ++b)
    {
        int idx = 0;  double best = 0;
        for (int i = 0; i < n; ++i) if (std::fabs (res[(size_t) i]) > best) { best = std::fabs (res[(size_t) i]);  idx = i; }
        if (best < 0.6) break;
        const double g = std::min (st.maxBoost, std::max (-st.maxCut, res[(size_t) idx]));
        int l = idx, r = idx;
        while (l > 0 && res[(size_t) (l - 1)] * g > 0 && std::fabs (res[(size_t) (l - 1)]) >= std::fabs (g) * 0.5) --l;
        while (r < n - 1 && res[(size_t) (r + 1)] * g > 0 && std::fabs (res[(size_t) (r + 1)]) >= std::fabs (g) * 0.5) ++r;
        const double bwOct = std::max (1.0 / 3.0, (r - l + 1) / 12.0);
        const double q = std::min (10.0, std::max (0.5, 1.0 / (2.0 * std::sinh (ln2 * 0.5 * bwOct))));
        set[(size_t) b].f = fc[(size_t) idx];  set[(size_t) b].g = g;  set[(size_t) b].q = q;  used = b + 1;
        for (int i = 0; i < n; ++i) res[(size_t) i] -= bandMagDb (set[(size_t) b], fc[(size_t) i], sr);
    }
    auto cost = [&] (const EqSet& s)
    {
        double e = 0;
        for (int i = 0; i < n; ++i) { const double d = want[(size_t) i] - eqMagDb (s, fc[(size_t) i], sr);  e += d * d; }
        return e;
    };
    double cbest = cost (set);
    double stepF = 0.25, stepG = 1.0, stepQ = 0.25;
    for (int pass = 0; pass < 7; ++pass, stepF *= 0.6, stepG *= 0.6, stepQ *= 0.6)
        for (int b = 0; b < used; ++b)
            for (int k = 0; k < 6; ++k)
            {
                EqSet t = set;  EqBand& x = t[(size_t) b];
                switch (k)
                {
                    case 0: x.f *= std::pow (2.0, stepF); break;   case 1: x.f /= std::pow (2.0, stepF); break;
                    case 2: x.g += stepG; break;                   case 3: x.g -= stepG; break;
                    case 4: x.q *= 1 + stepQ; break;               default: x.q /= 1 + stepQ; break;
                }
                x.f = std::min (20000.0, std::max (20.0, x.f));  x.g = std::min (st.maxBoost, std::max (-st.maxCut, x.g));  x.q = std::min (10.0, std::max (0.5, x.q));
                const double c = cost (t);
                if (c < cbest) { cbest = c;  set = t; }
            }
    // bands that ended up with almost no gain are parked at 0 dB; the rest sorted by frequency
    for (int b = 0; b < used; ++b) if (std::fabs (set[(size_t) b].g) < 0.3) set[(size_t) b].g = 0;
    std::sort (set.begin(), set.begin() + used, [] (const EqBand& a, const EqBand& b) { return a.f < b.f; });
    return set;
}

// ---- snapshot of what the analyzer knows (copied to the window) -----------------------------------
struct Snapshot
{
    std::vector<double> fc;                 // master grid centres (1/12 octave)
    std::vector<double> refP, micP;         // band power (mean square), reference and mic
    std::vector<double> tfNum, tfDen;       // |H|^2 = tfNum / tfDen   (mic / reference)
    std::vector<double> cohNum, cohCnt;     // coherence = cohNum / cohCnt
    int frames = 0;
    bool cohValid = false;
    double sr = 48000;
    double tfDbAt (int i) const { return 10 * std::log10 (std::max (tfNum[(size_t) i], 1e-30) / std::max (tfDen[(size_t) i], 1e-30)); }
    double cohAt (int i) const { return cohCnt[(size_t) i] > 0 ? std::min (1.0, cohNum[(size_t) i] / cohCnt[(size_t) i]) : 0.0; }
    std::vector<double> tfDb() const { std::vector<double> v (fc.size());  for (size_t i = 0; i < v.size(); ++i) v[i] = tfDbAt ((int) i);  return v; }
    std::vector<double> coh() const { std::vector<double> v (fc.size());  for (size_t i = 0; i < v.size(); ++i) v[i] = cohAt ((int) i);  return v; }
};

// the stored mic positions (spatial average): the transfer function and the mic spectrum of each
class PositionStore
{
public:
    static constexpr int kMax = 8;
    bool add (const Snapshot& s)
    {
        if ((int) pos.size() >= kMax || s.frames < 1) return false;
        Pos p;  p.tf = s.tfDb();  p.mic = s.micP;  pos.push_back (p);  fc = s.fc;  return true;
    }
    void clear() { pos.clear(); }
    int count() const { return (int) pos.size(); }
    std::vector<double> averageTfDb() const                                // energy average of |H|^2 over the positions
    {
        std::vector<double> o (fc.size(), 0.0);
        if (pos.empty()) return o;
        for (size_t i = 0; i < o.size(); ++i) { double s = 0;  for (auto& p : pos) s += std::pow (10.0, p.tf[i] / 10.0);  o[i] = 10 * std::log10 (s / pos.size()); }
        return o;
    }
    std::vector<double> averageMic() const
    {
        std::vector<double> o (fc.size(), 0.0);
        for (size_t i = 0; i < o.size(); ++i) { double s = 0;  for (auto& p : pos) s += p.mic[i];  o[i] = pos.empty() ? 0.0 : s / pos.size(); }
        return o;
    }
    // spread: largest minus smallest position (dB) at each band, to see how much the positions disagree
    std::vector<double> spreadDb() const
    {
        std::vector<double> o (fc.size(), 0.0);
        for (size_t i = 0; i < o.size(); ++i)
        {
            double lo = 1e9, hi = -1e9;  for (auto& p : pos) { lo = std::min (lo, p.tf[i]);  hi = std::max (hi, p.tf[i]); }
            o[i] = pos.empty() ? 0.0 : hi - lo;
        }
        return o;
    }
    const std::vector<double>& centres() const { return fc; }
    // for saving a room: the stored positions as plain vectors, and back
    void exportAll (std::vector<double>& fcOut, std::vector<std::vector<double>>& tfs, std::vector<std::vector<double>>& mics) const
    {
        fcOut = fc;  tfs.clear();  mics.clear();
        for (auto& p : pos) { tfs.push_back (p.tf);  mics.push_back (p.mic); }
    }
    bool importAll (const std::vector<double>& fcIn, const std::vector<std::vector<double>>& tfs, const std::vector<std::vector<double>>& mics)
    {
        if (tfs.size() != mics.size() || (int) tfs.size() > kMax) return false;
        for (size_t i = 0; i < tfs.size(); ++i) if (tfs[i].size() != fcIn.size() || mics[i].size() != fcIn.size()) return false;
        pos.clear();  fc = fcIn;
        for (size_t i = 0; i < tfs.size(); ++i) { Pos q;  q.tf = tfs[i];  q.mic = mics[i];  pos.push_back (q); }
        return true;
    }
private:
    struct Pos { std::vector<double> tf, mic; };
    std::vector<Pos> pos;
    std::vector<double> fc;
};

// ---- the engine ------------------------------------------------------------------------------------
// RT60 per octave band from interrupted pink noise
struct Rt60Result
{
    std::vector<double> fc, t60, range;      // centre (Hz), RT60 (s), usable decay range (dB)
    std::vector<int> valid;                  // 1 = the fit is trustworthy (range >= 30 dB)
    bool have = false;
};

class RoomAnalyzer
{
public:
    // ---- set-up and controls (message thread) ----
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        fft.init (kFft);  fftBig.init (kNoiseLen);
        grid.init (sr);
        win.resize (kFft);  double sw2 = 0;  rtState.store (0);
        for (int i = 0; i < kFft; ++i) { win[(size_t) i] = 0.5 - 0.5 * std::cos (2 * kPi * (i + 0.5) / kFft);  sw2 += win[(size_t) i] * win[(size_t) i]; }
        scale = 2.0 / ((double) kFft * sw2);  sumW2 = sw2;
        noise.generate (sr);
        ringRef.assign ((size_t) kRing, 0);  ringMic.assign ((size_t) kRing, 0);  wIdx.store (0);
        lastEnd = 0;  frames = 0;
        const size_t nb = (size_t) kFft / 2 + 1;
        aRR.assign (nb, 0);  aMM.assign (nb, 0);  aRMre.assign (nb, 0);  aRMim.assign (nb, 0);
        calFactor.assign (nb, 1.0);
        eq.prepare (sr);
        setNoise (false, -20.0, 2);
        noiseGain = 0;  noiseTarget = 0;
        rampStep = 1.0 / (0.010 * sr);
        {
            std::lock_guard<std::mutex> lk (mtx);
            snap = Snapshot();  snap.fc = grid.fc;  snap.sr = sr;
            const size_t n = grid.fc.size();
            snap.refP.assign (n, 0);  snap.micP.assign (n, 0);  snap.tfNum.assign (n, 0);  snap.tfDen.assign (n, 1);  snap.cohNum.assign (n, 0);  snap.cohCnt.assign (n, 1);
        }
    }
    void setNoise (bool on, double levelDbRms, int chainRoute)              // chainRoute: 0 = L, 1 = R, 2 = both, 3 = not into the chain (only the NOISE OUT)
    {
        nzOn.store (on);  nzLevel.store (std::pow (10.0, levelDbRms / 20.0));  nzRoute.store (chainRoute);
    }
    void setNoiseOutLevelDb (double db) { nzOutLevel.store (std::pow (10.0, db / 20.0)); }
    void setRefInternal (bool b) { refInternal.store (b); }
    void setDelayMs (double ms) { delaySamples.store (std::max (0.0, ms * 0.001 * sr)); }
    double delayMs() const { return delaySamples.load() / sr * 1000.0; }
    void setAveraging (int mode) { avgMode.store (mode); }                 // 0 fast, 1 medium, 2 slow
    void resetAverages() { resetFlag.store (true); }
    void setEq (int ch, const EqSet& s) { eq.set (ch, s); }
    void setEqBypass (bool b) { eq.setBypass (b); }
    void setMicCal (const std::vector<double>& freq, const std::vector<double>& db)    // the mic's own response (the file); it is divided out
    {
        std::lock_guard<std::mutex> lk (calMtx);
        calFreq = freq;  calDb = db;  calDirty.store (true);
    }
    // LIVE mode: frames whose reference level is below the gate are not averaged (silence between songs does not spoil the reading)
    void setLive (bool on, double gateDbRms) { liveOn.store (on);  gateLin.store (std::pow (10.0, gateDbRms / 10.0)); }
    bool gated() const { return gatedFlag.load(); }
    // RT60 by interrupted noise: noise on 3 s, off, record 3 s of decay; repeated 'reps' times and averaged.  Uses the noise level and routing set above.
    bool startRt60 (int reps = 4)
    {
        if (rtState.load() != 0 || sr <= 0) return false;
        rtReps = std::max (1, std::min (8, reps));
        rtSteadyN = (int) (3.0 * sr);  rtPreN = (int) (0.5 * sr);  rtDecN = (int) (3.0 * sr);
        rtBuf.assign ((size_t) rtReps, std::vector<float> ((size_t) (rtPreN + rtDecN), 0.0f));
        rtRep = 0;  rtCount = 0;  rtPos = 0;
        rtState.store (1, std::memory_order_release);
        return true;
    }
    // 0 idle, 1 noise on, 2 recording the decay, 3/4 computing
    int rt60State() const { return rtState.load(); }
    double rt60Progress() const { return rtReps > 0 ? std::min (1.0, ((double) rtRep.load() + (rtState.load() == 2 ? 0.7 : (double) rtCount.load() / std::max (1, rtSteadyN) * 0.7)) / rtReps) : 0.0; }
    Rt60Result rt60Result() const { std::lock_guard<std::mutex> lk (rtMtx);  return rtRes; }
    double sampleRate() const { return sr; }
    const Grid& gridRef() const { return grid; }
    double noiseCrest() const { return noise.crest(); }

    // ---- audio thread ----
    // any pointer may be null.  noiseOut = the dedicated pink noise output for the board.
    void process (const Real* mic, const Real* ref, const Real* inL, const Real* inR, Real* outL, Real* outR, Real* noiseOut, int n)
    {
        eq.refresh();
        int st = rtState.load (std::memory_order_acquire);
        const bool on = (st == 1 || st == 2) ? (st == 1) : nzOn.load ();        // during an RT60 run the measurement owns the noise
        noiseTarget = on ? 1.0 : 0.0;
        const double lv = nzLevel.load (), lvOut = nzOutLevel.load ();
        const int route = nzRoute.load ();
        const bool intRef = refInternal.load ();
        uint64_t w = wIdx.load (std::memory_order_relaxed);
        double pm = 0, pr = 0, pl = 0, prr = 0, ol = 0, orr = 0;
        for (int i = 0; i < n; ++i)
        {
            noiseGain += std::max (-rampStep, std::min (rampStep, noiseTarget - noiseGain));
            const double nz = (noiseGain > 0 || on) ? noise.next() * noiseGain : 0.0;
            const double m = mic ? (double) mic[i] : 0.0;
            const double r = intRef ? nz * lv : (ref ? (double) ref[i] : 0.0);
            if (st == 1 || st == 2)
            {
                auto& buf = rtBuf[(size_t) rtRep.load()];
                if (st == 1)
                {
                    if (rtCount >= rtSteadyN - rtPreN && rtPos < (int) buf.size()) buf[(size_t) rtPos++] = (float) m;
                    if (++rtCount >= rtSteadyN) { st = 2;  noiseTarget = 0.0;  rtState.store (2, std::memory_order_release); }
                }
                else
                {
                    if (rtPos < (int) buf.size()) buf[(size_t) rtPos++] = (float) m;
                    if (rtPos >= (int) buf.size())
                    {
                        if (rtRep.load() + 1 < rtReps) { rtRep.store (rtRep.load() + 1);  rtCount = 0;  rtPos = 0;  st = 1;  noiseTarget = 1.0;  rtState.store (1, std::memory_order_release); }
                        else { st = 3;  noiseTarget = nzOn.load() ? 1.0 : 0.0;  rtState.store (3, std::memory_order_release); }
                    }
                }
            }
            ringMic[(size_t) (w & (kRing - 1))] = (Real) m;  ringRef[(size_t) (w & (kRing - 1))] = (Real) r;  ++w;
            double l = inL ? (double) inL[i] : 0.0, rr = inR ? (double) inR[i] : 0.0;
            const double inj = nz * lv;
            if (route == 0 || route == 2) l += inj;
            if (route == 1 || route == 2) rr += inj;
            const double yl = eq.run (0, l), yr = eq.run (1, rr);
            if (outL) outL[i] = (Real) yl;
            if (outR) outR[i] = (Real) yr;
            if (noiseOut) noiseOut[i] = (Real) (nz * lvOut);
            pm = std::max (pm, std::fabs (m));  pr = std::max (pr, std::fabs (r));
            pl = std::max (pl, std::fabs (inL ? (double) inL[i] : 0.0));  prr = std::max (prr, std::fabs (inR ? (double) inR[i] : 0.0));
            ol = std::max (ol, std::fabs (yl));  orr = std::max (orr, std::fabs (yr));
        }
        wIdx.store (w, std::memory_order_release);
        auto upd = [] (std::atomic<float>& a, double v) { const float o = a.load() * 0.9f;  a.store ((float) std::max (v, (double) o)); };
        upd (mMic, pm);  upd (mRef, pr);  upd (mInL, pl);  upd (mInR, prr);  upd (mOutL, ol);  upd (mOutR, orr);
    }
    // peak levels (linear) for the meters; they decay each block
    float levelMic() const { return mMic.load(); }   float levelRef() const { return mRef.load(); }
    float levelInL() const { return mInL.load(); }   float levelInR() const { return mInR.load(); }
    float levelOutL() const { return mOutL.load(); } float levelOutR() const { return mOutR.load(); }

    // ---- analysis thread ----
    // returns true when a new frame was analysed
    bool analyzeStep()
    {
        if (resetFlag.exchange (false)) { std::fill (aRR.begin(), aRR.end(), 0.0);  std::fill (aMM.begin(), aMM.end(), 0.0);  std::fill (aRMre.begin(), aRMre.end(), 0.0);  std::fill (aRMim.begin(), aRMim.end(), 0.0);  frames = 0; }
        if (calDirty.exchange (false)) buildCal();
        if (rtState.load (std::memory_order_acquire) == 3) { rtState.store (4);  computeRt60();  rtState.store (0); }
        const uint64_t w = wIdx.load (std::memory_order_acquire);
        const uint64_t hop = kFft / 2;
        const double dTot = delaySamples.load ();
        const uint64_t dInt = (uint64_t) std::floor (dTot);
        const double dFrac = dTot - (double) dInt;
        if (w < (uint64_t) kFft + dInt + 8) return false;
        if (lastEnd == 0 || w - lastEnd > 6 * hop) lastEnd = w - (uint64_t) kFft;       // fell behind or first time: start from the latest data
        if (w < lastEnd + hop) return false;
        lastEnd += hop;
        if (w - lastEnd > (uint64_t) kRing - 2 * kFft) lastEnd = w;
        frame (lastEnd, dInt, dFrac);
        return true;
    }
    Snapshot snapshot() const { std::lock_guard<std::mutex> lk (mtx);  return snap; }

    // GCC-PHAT on the last 65536 samples of raw reference and mic: how many samples the mic lags the reference.
    // returns false when there is not enough data or no clear peak.
    bool findDelay (double& delaySamplesOut, double& quality)
    {
        const uint64_t w = wIdx.load (std::memory_order_acquire);
        const int N = kNoiseLen;
        if (w < (uint64_t) N + 8) return false;
        std::vector<double> re ((size_t) N), im ((size_t) N);
        const uint64_t s0 = w - (uint64_t) N;
        double mr = 0, mm = 0;
        for (int i = 0; i < N; ++i) { mr += ringRef[(size_t) ((s0 + i) & (kRing - 1))];  mm += ringMic[(size_t) ((s0 + i) & (kRing - 1))]; }
        mr /= N;  mm /= N;
        for (int i = 0; i < N; ++i)
        {
            const double wv = 0.5 - 0.5 * std::cos (2 * kPi * (i + 0.5) / N);
            re[(size_t) i] = (ringRef[(size_t) ((s0 + i) & (kRing - 1))] - mr) * wv;  im[(size_t) i] = (ringMic[(size_t) ((s0 + i) & (kRing - 1))] - mm) * wv;
        }
        fftBig.forward (re.data(), im.data());
        std::vector<double> gr ((size_t) N, 0.0), gi ((size_t) N, 0.0);
        const int kLo = (int) std::ceil (150.0 * N / sr), kHi = (int) std::floor (std::min (8000.0, 0.45 * sr) * N / sr);
        for (int k = kLo; k <= kHi; ++k)
        {
            const int k2 = N - k;
            const double zr = re[(size_t) k], zi = im[(size_t) k], nr = re[(size_t) k2], ni = -im[(size_t) k2];
            const double Rr = 0.5 * (zr + nr), Ri = 0.5 * (zi + ni);                // reference spectrum
            const double dr = zr - nr, di = zi - ni;
            const double Mr = 0.5 * di, Mi = -0.5 * dr;                              // mic spectrum
            double cr = Rr * Mr + Ri * Mi, ci = Rr * Mi - Ri * Mr;                   // conj(R) * M
            const double mag = std::sqrt (cr * cr + ci * ci) + 1e-30;
            cr /= mag;  ci /= mag;                                                    // PHAT
            gr[(size_t) k] = cr;  gi[(size_t) k] = ci;  gr[(size_t) k2] = cr;  gi[(size_t) k2] = -ci;
        }
        fftBig.inverse (gr.data(), gi.data());
        const int maxLag = (int) std::min ((double) N / 2 - 8, 0.8 * sr);
        int best = 0;  double bv = -1e30;
        for (int t = 0; t <= maxLag; ++t) if (gr[(size_t) t] > bv) { bv = gr[(size_t) t];  best = t; }
        if (best < 1 || best >= N - 1) return false;
        double sum = 0;  int c = 0;
        for (int t = 0; t <= maxLag; ++t) if (std::abs (t - best) > 40) { sum += std::fabs (gr[(size_t) t]);  ++c; }
        const double floorAbs = c ? sum / c : 1.0;
        quality = bv / std::max (floorAbs, 1e-12);
        const double y0 = gr[(size_t) (best - 1)], y1 = gr[(size_t) best], y2 = gr[(size_t) (best + 1)];
        const double den = y0 - 2 * y1 + y2;
        const double off = std::fabs (den) > 1e-18 ? 0.5 * (y0 - y2) / den : 0.0;
        delaySamplesOut = best + std::max (-0.5, std::min (0.5, off));
        return quality > 6.0;
    }

private:
    struct Bq
    {
        double b0 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void bandpass (double f, double fs, double q)
        {
            const double w = 2 * kPi * f / fs, al = std::sin (w) / (2 * q), a0 = 1 + al;
            b0 = al / a0;  b2 = -al / a0;  a1 = -2 * std::cos (w) / a0;  a2 = (1 - al) / a0;
        }
        double run (double x) { const double y = b0 * x + z1;  z1 = -a1 * y + z2;  z2 = b2 * x - a2 * y;  return y; }
    };
    void computeRt60()
    {
        static const double bands[7] = { 125, 250, 500, 1000, 2000, 4000, 8000 };
        Rt60Result res;
        const int pre = rtPreN, N = pre + rtDecN;
        const int smoothN = std::max (1, (int) (0.010 * sr));
        for (double fcb : bands)
        {
            if (fcb * 1.4142 > 0.45 * sr) continue;
            std::vector<double> E ((size_t) N, 0.0);
            for (auto& b : rtBuf)
            {
                Bq f1, f2;  f1.bandpass (fcb, sr, 1.2);  f2.bandpass (fcb, sr, 1.2);
                for (int i = 0; i < N; ++i) { const double y = f2.run (f1.run ((double) b[(size_t) i]));  E[(size_t) i] += y * y; }
            }
            for (auto& e : E) e /= (double) rtBuf.size();
            // 10 ms moving average (centred), via prefix sums
            std::vector<double> cs ((size_t) N + 1, 0.0), Es ((size_t) N, 0.0);
            for (int i = 0; i < N; ++i) cs[(size_t) i + 1] = cs[(size_t) i] + E[(size_t) i];
            for (int i = 0; i < N; ++i)
            {
                const int a = std::max (0, i - smoothN / 2), b = std::min (N, i + smoothN / 2 + 1);
                Es[(size_t) i] = (cs[(size_t) b] - cs[(size_t) a]) / (double) (b - a);
            }
            double S = 0;  int cnt = 0;
            for (int i = (int) (0.1 * sr); i < pre; ++i) { S += E[(size_t) i];  ++cnt; }
            S = cnt ? S / cnt : 0.0;
            double fl = 0;  cnt = 0;
            for (int i = N - rtDecN / 10; i < N; ++i) { fl += E[(size_t) i];  ++cnt; }
            fl = cnt ? fl / cnt : 0.0;
            const double range = (S > 0 && fl > 0) ? 10.0 * std::log10 (S / fl) : 0.0;
            const bool sub = range >= 30.0;                                           // only take the floor out when the decay really reached it
            std::vector<double> L ((size_t) N);
            for (int i = 0; i < N; ++i) L[(size_t) i] = 10.0 * std::log10 (std::max (Es[(size_t) i] - (sub ? fl : 0.0), 1e-30 * std::max (S, 1e-30)) / std::max (S, 1e-30));
            int i1 = -1, i2 = -1;
            for (int i = pre; i < N; ++i) { if (i1 < 0 && L[(size_t) i] <= -5.0) i1 = i;  if (i1 >= 0 && L[(size_t) i] <= -25.0) { i2 = i;  break; } }
            double t60 = 0;  bool ok = false;
            if (i1 >= 0 && i2 > i1 + (int) (0.01 * sr))
            {
                double sx = 0, sy = 0, sxx = 0, sxy = 0;  const int n = i2 - i1 + 1;
                for (int i = i1; i <= i2; ++i) { const double x = (double) (i - i1) / sr, y = L[(size_t) i];  sx += x;  sy += y;  sxx += x * x;  sxy += x * y; }
                const double den = n * sxx - sx * sx;
                const double slope = std::fabs (den) > 1e-18 ? (n * sxy - sx * sy) / den : 0.0;        // dB per second
                if (slope < -1e-6) { t60 = -60.0 / slope;  ok = range >= 30.0; }
            }
            res.fc.push_back (fcb);  res.t60.push_back (t60);  res.range.push_back (range);  res.valid.push_back (ok ? 1 : 0);
        }
        res.have = ! res.fc.empty();
        std::lock_guard<std::mutex> lk (rtMtx);
        rtRes = std::move (res);
    }
    void buildCal()
    {
        std::lock_guard<std::mutex> lk (calMtx);
        const size_t nb = (size_t) kFft / 2 + 1;
        calFactor.assign (nb, 1.0);
        if (calFreq.size() < 2) return;
        for (size_t k = 1; k < nb; ++k)
        {
            const double f = (double) k * sr / kFft;
            double db;
            if (f <= calFreq.front()) db = calDb.front();
            else if (f >= calFreq.back()) db = calDb.back();
            else
            {
                size_t j = 1;  while (j < calFreq.size() - 1 && calFreq[j] < f) ++j;
                const double t = std::log (f / calFreq[j - 1]) / std::log (calFreq[j] / calFreq[j - 1]);
                db = calDb[j - 1] + (calDb[j] - calDb[j - 1]) * t;
            }
            calFactor[k] = std::pow (10.0, -db / 20.0);                           // divide the mic's own response out
        }
    }
    void frame (uint64_t end, uint64_t dInt, double dFrac)
    {
        const int N = kFft;
        std::vector<double>& re = tRe;  std::vector<double>& im = tIm;
        re.resize ((size_t) N);  im.resize ((size_t) N);
        const uint64_t sm = end - (uint64_t) N, sr0 = sm - dInt;
        for (int i = 0; i < N; ++i)
        {
            re[(size_t) i] = (double) ringRef[(size_t) ((sr0 + i) & (kRing - 1))] * win[(size_t) i];
            im[(size_t) i] = (double) ringMic[(size_t) ((sm + i) & (kRing - 1))] * win[(size_t) i];
        }
        if (liveOn.load())
        {
            double pw = 0;  for (int i = 0; i < N; ++i) pw += re[(size_t) i] * re[(size_t) i];
            pw /= std::max (sumW2, 1e-12);
            const bool g = pw < gateLin.load();  gatedFlag.store (g);
            if (g) return;
        }
        else gatedFlag.store (false);
        fft.forward (re.data(), im.data());
        const double avgTau[3] = { 0.5, 2.0, 8.0 };
        const double hopT = (double) (N / 2) / sr;
        double alpha = 1.0 - std::exp (-hopT / avgTau[std::min (2, std::max (0, avgMode.load()))]);
        alpha = std::max (alpha, 1.0 / (frames + 1));
        for (int k = 1; k < N / 2; ++k)
        {
            const int k2 = N - k;
            const double zr = re[(size_t) k], zi = im[(size_t) k], nr = re[(size_t) k2], ni = -im[(size_t) k2];
            double Rr = 0.5 * (zr + nr), Ri = 0.5 * (zi + ni);
            const double dr = zr - nr, di = zi - ni;
            double Mr = 0.5 * di, Mi = -0.5 * dr;
            if (dFrac != 0.0)                                                       // fractional part of the reference delay, in the frequency domain
            {
                const double a = -2 * kPi * k * dFrac / N, c = std::cos (a), s = std::sin (a);
                const double r2 = Rr * c - Ri * s, i2 = Rr * s + Ri * c;  Rr = r2;  Ri = i2;
            }
            const double cf = calFactor[(size_t) k];
            Mr *= cf;  Mi *= cf;
            const double prr = scale * (Rr * Rr + Ri * Ri), pmm = scale * (Mr * Mr + Mi * Mi);
            const double pre = scale * (Rr * Mr + Ri * Mi), pim = scale * (Rr * Mi - Ri * Mr);
            const size_t u = (size_t) k;
            aRR[u] += alpha * (prr - aRR[u]);  aMM[u] += alpha * (pmm - aMM[u]);
            aRMre[u] += alpha * (pre - aRMre[u]);  aRMim[u] += alpha * (pim - aRMim[u]);
        }
        ++frames;
        publish();
    }
    void publish()
    {
        const size_t nb = (size_t) kFft / 2 + 1;
        std::vector<double> num (nb, 0.0), den (nb, 0.0), cn (nb, 0.0), cc (nb, 0.0);
        for (size_t k = 1; k < nb - 1; ++k)
        {
            const double xr = aRMre[k] * aRMre[k] + aRMim[k] * aRMim[k];
            if (aRR[k] > 1e-30) { num[k] = xr / aRR[k];  den[k] = aRR[k]; }
            if (aRR[k] > 1e-30 && aMM[k] > 1e-30) cn[k] = std::min (1.0, xr / (aRR[k] * aMM[k]));
            cc[k] = 1.0;
        }
        Snapshot s;  s.fc = grid.fc;  s.sr = sr;
        bandIntegrate (aRR, kFft, sr, grid, s.refP);  bandIntegrate (aMM, kFft, sr, grid, s.micP);
        bandIntegrate (num, kFft, sr, grid, s.tfNum);  bandIntegrate (den, kFft, sr, grid, s.tfDen);
        bandIntegrate (cn, kFft, sr, grid, s.cohNum);  bandIntegrate (cc, kFft, sr, grid, s.cohCnt);
        s.frames = frames;  s.cohValid = frames >= 6;
        std::lock_guard<std::mutex> lk (mtx);
        snap = std::move (s);
    }

    double sr = 48000, scale = 1, sumW2 = 1;
    Fft fft, fftBig;
    Grid grid;
    std::vector<double> win, tRe, tIm;
    PinkPeriodic noise;
    StereoEq eq;
    std::vector<Real> ringRef, ringMic;
    std::atomic<uint64_t> wIdx { 0 };
    uint64_t lastEnd = 0;
    int frames = 0;
    std::vector<double> aRR, aMM, aRMre, aRMim, calFactor, calFreq, calDb;
    std::atomic<bool> nzOn { false }, refInternal { false }, resetFlag { false }, calDirty { false };
    std::atomic<double> nzLevel { 0.1 }, nzOutLevel { 0.1 }, delaySamples { 0.0 };
    std::atomic<int> nzRoute { 2 }, avgMode { 1 };
    double noiseGain = 0, noiseTarget = 0, rampStep = 0.001;
    std::atomic<float> mMic { 0 }, mRef { 0 }, mInL { 0 }, mInR { 0 }, mOutL { 0 }, mOutR { 0 };
    std::atomic<bool> liveOn { false }, gatedFlag { false };
    std::atomic<double> gateLin { 1e-5 };
    std::atomic<int> rtState { 0 }, rtRep { 0 }, rtCount { 0 };
    int rtReps = 4, rtSteadyN = 0, rtPreN = 0, rtDecN = 0, rtPos = 0;
    std::vector<std::vector<float>> rtBuf;
    Rt60Result rtRes;  mutable std::mutex rtMtx;
    mutable std::mutex mtx;
    std::mutex calMtx;
    Snapshot snap;
};
} // namespace ra
