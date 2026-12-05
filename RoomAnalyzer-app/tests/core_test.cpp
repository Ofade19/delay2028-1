#include "../Source/dsp/RaCore.h"
#include <cstdio>
using namespace ra;
static int fails = 0, checks = 0;
#define CHECK(c, msg) do { ++checks; if (!(c)) { ++fails; std::printf ("FAIL: %s (line %d)\n", msg, __LINE__); } } while (0)
static const double SR = 48000;

struct Room                                     // a test "room + speaker": peaking filters in cascade
{
    std::vector<EqBand> b;  std::vector<BiCoef> c;  std::vector<std::array<double, 2>> z;
    void add (double f, double g, double q) { EqBand e;  e.f = f;  e.g = g;  e.q = q;  b.push_back (e);  c.push_back (peakCoef (e, SR));  z.push_back ({ 0, 0 }); }
    double run (double x)
    {
        for (size_t i = 0; i < c.size(); ++i)
        {
            const double y = c[i].b0 * x + z[i][0];
            z[i][0] = c[i].b1 * x - c[i].a1 * y + z[i][1];  z[i][1] = c[i].b2 * x - c[i].a2 * y;  x = y;
        }
        return x;
    }
    double magDb (double f) const { double t = 0;  for (auto& e : b) t += bandMagDb (e, f, SR);  return t; }
};

// one closed loop: board feed (ref) -> engine (EQ) -> room (+ delay) -> mic -> engine
struct Loop
{
    RoomAnalyzer ra;  Room room;  PinkPeriodic src;  std::vector<double> hist;  size_t t = 0;  int D = 2113;  double micGain = 1.0;
    Room micResp;  bool useMicResp = false;
    Loop() { ra.prepare (SR);  src.generate (SR, 777u);  hist.assign (1 << 20, 0.0); }
    void run (double seconds, double level = 0.1)
    {
        const int B = 256, nb = (int) (seconds * SR / B);
        std::vector<Real> ref (B), mic (B), oL (B), oR (B), nz (B);
        for (int b = 0; b < nb; ++b)
        {
            for (int i = 0; i < B; ++i)
            {
                ref[(size_t) i] = (Real) (src.next() * level);
                const double v = hist[(t + i + hist.size() - (size_t) D) % hist.size()];
                double m = room.run (v) * micGain;  if (useMicResp) m = micResp.run (m);
                mic[(size_t) i] = (Real) m;
            }
            ra.process (mic.data(), ref.data(), ref.data(), ref.data(), oL.data(), oR.data(), nullptr, B);
            for (int i = 0; i < B; ++i) hist[(t + i) % hist.size()] = oL[(size_t) i];
            t += B;
            while (ra.analyzeStep()) {}
        }
    }
};
static double bandDevDb (const Snapshot& s, double f0, double f1)         // RMS deviation of the 1/3-octave response from its mean
{
    std::vector<double> v;
    for (size_t i = 0; i < s.fc.size(); i += 4) if (s.fc[i] >= f0 && s.fc[i] <= f1) v.push_back (s.tfDbAt ((int) i));
    double m = 0;  for (double x : v) m += x;  m /= v.size();
    double e = 0;  for (double x : v) e += (x - m) * (x - m);
    return std::sqrt (e / v.size());
}

int main()
{
    // 1. FFT against a plain DFT
    {
        Fft f;  f.init (64);  std::vector<double> re (64), im (64, 0.0), r0, i0 (64, 0.0);
        for (int i = 0; i < 64; ++i) re[(size_t) i] = std::sin (0.3 * i) + 0.2 * std::cos (1.1 * i * i);
        r0 = re;
        f.forward (re.data(), im.data());
        double e = 0;
        for (int k = 0; k < 64; ++k)
        {
            double sr = 0, si = 0;  for (int n = 0; n < 64; ++n) { sr += r0[(size_t) n] * std::cos (2 * kPi * k * n / 64);  si -= r0[(size_t) n] * std::sin (2 * kPi * k * n / 64); }
            e = std::max (e, std::hypot (sr - re[(size_t) k], si - im[(size_t) k]));
        }
        CHECK (e < 1e-9, "fft matches dft");
        f.inverse (re.data(), im.data());
        double e2 = 0;  for (int i = 0; i < 64; ++i) e2 = std::max (e2, std::fabs (re[(size_t) i] - r0[(size_t) i]));
        CHECK (e2 < 1e-9, "fft inverse");
    }
    // 2. pink periodic noise: slope, crest factor, RMS
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        PinkPeriodic p;  p.generate (sr);
        const auto& s = p.samples();
        double ms = 0;  for (float v : s) ms += (double) v * v;
        CHECK (std::fabs (std::sqrt (ms / s.size()) - 1.0) < 1e-3, "noise RMS 1");
        CHECK (p.crest() < 4.6, "crest factor below 13.2 dB");
        Fft f;  f.init (kNoiseLen);  std::vector<double> re (s.begin(), s.end()), im (kNoiseLen, 0.0);
        f.forward (re.data(), im.data());
        std::vector<double> pw ((size_t) kNoiseLen / 2 + 1);
        for (size_t k = 0; k < pw.size(); ++k) pw[k] = (re[k] * re[k] + im[k] * im[k]);
        Grid g;  g.init (sr);  std::vector<double> m, d;  std::vector<int> idx;
        bandIntegrate (pw, kNoiseLen, sr, g, m);  combineBands (m, 4, d, idx);
        double lo = 1e9, hi = -1e9;
        for (size_t i = 0; i < d.size(); ++i) { const double fc = g.fc[(size_t) idx[i]];  if (fc >= 100 && fc <= 10000) { const double db = 10 * std::log10 (d[i]) ;  lo = std::min (lo, db);  hi = std::max (hi, db); } }
        CHECK (hi - lo < 0.8, "pink: equal energy per octave within 0.8 dB");        // the band power itself must be flat
    }
    // 3. weighting curves (IEC 61672)
    CHECK (std::fabs (weightingDb (2, 1000.0)) < 0.1, "A at 1 kHz");
    CHECK (std::fabs (weightingDb (2, 100.0) + 19.1) < 0.2, "A at 100 Hz");
    CHECK (std::fabs (weightingDb (2, 10000.0) + 2.5) < 0.2, "A at 10 kHz");
    CHECK (std::fabs (weightingDb (1, 100.0) + 0.3) < 0.15, "C at 100 Hz");
    CHECK (std::fabs (weightingDb (1, 1000.0)) < 0.1, "C at 1 kHz");
    CHECK (weightingDb (0, 123.0) == 0.0, "flat is flat");
    // 4. EQ band: the formula and the running filter agree
    {
        EqBand b;  b.f = 1000;  b.g = 6;  b.q = 1.4;
        CHECK (std::fabs (bandMagDb (b, 1000.0, SR) - 6.0) < 0.01, "EQ gain at centre");
        StereoEq e;  e.prepare (SR);  EqSet s = defaultEq();  s[5] = b;  e.set (0, s);  e.refresh();
        double pk = 0;
        for (int i = 0; i < 48000; ++i) { const double y = e.run (0, std::sin (2 * kPi * 1000.0 * i / SR));  if (i > 24000) pk = std::max (pk, std::fabs (y)); }
        CHECK (std::fabs (20 * std::log10 (pk) - 6.0) < 0.05, "EQ filter gain 6 dB");
        e.setBypass (true);  CHECK (e.run (0, 0.5) == 0.5, "EQ bypass");
    }
    // 5. levels and the transfer function of a plain gain, coherence 1
    {
        Loop L;  L.D = 1000;  L.micGain = 0.5;  L.ra.setDelayMs (1000.0 / SR * 1000.0);  L.ra.setAveraging (0);
        L.run (6.0, 0.1);
        Snapshot s = L.ra.snapshot();
        double tp = 0, mp = 0;  for (size_t i = 0; i < s.fc.size(); ++i) { tp += s.refP[i];  mp += s.micP[i]; }
        CHECK (std::fabs (10 * std::log10 (tp / 0.01)) < 0.4, "reference total level reads -20 dB");
        CHECK (std::fabs (10 * std::log10 (mp / tp) + 6.02) < 0.2, "mic is 6 dB lower");
        double worst = 0, wc = 1;  for (size_t i = 0; i < s.fc.size(); ++i) { worst = std::max (worst, std::fabs (s.tfDbAt ((int) i) + 6.02));  wc = std::min (wc, s.cohAt ((int) i)); }
        CHECK (worst < 0.3, "transfer function flat -6 dB");
        CHECK (wc > 0.98 && s.cohValid, "coherence near 1");
    }
    // 6. a sine reads its level
    {
        RoomAnalyzer a;  a.prepare (SR);  a.setDelayMs (0);  a.setAveraging (0);
        std::vector<Real> x (256), o (256), o2 (256);
        for (int b = 0; b < 300; ++b) { for (int i = 0; i < 256; ++i) x[(size_t) i] = (Real) (0.316228 * std::sin (2 * kPi * 1000.0 * (b * 256 + i) / SR));  a.process (x.data(), x.data(), nullptr, nullptr, o.data(), o2.data(), nullptr, 256);  while (a.analyzeStep()) {} }
        Snapshot s = a.snapshot();  double t = 0;  for (double v : s.micP) t += v;
        CHECK (std::fabs (10 * std::log10 (t / 0.05)) < 0.4, "sine -10 dBFS reads 0.05 mean square");
    }
    // 7. delay finder, whole and fractional (the noise is periodic, so a circular shift is exact)
    for (double want : { 2113.0, 480.37, 9000.5 })
    {
        RoomAnalyzer a;  a.prepare (SR);
        PinkPeriodic p;  p.generate (SR, 31u);  const auto& s = p.samples();
        std::vector<double> re (s.begin(), s.end()), im (kNoiseLen, 0.0);
        Fft f;  f.init (kNoiseLen);  f.forward (re.data(), im.data());
        for (int k = 0; k < kNoiseLen; ++k) { const int kk = k <= kNoiseLen / 2 ? k : k - kNoiseLen;  const double ph = -2 * kPi * kk * want / kNoiseLen;  const double c = std::cos (ph), sn = std::sin (ph);  const double r = re[(size_t) k] * c - im[(size_t) k] * sn, i2 = re[(size_t) k] * sn + im[(size_t) k] * c;  re[(size_t) k] = r;  im[(size_t) k] = i2; }
        f.inverse (re.data(), im.data());
        std::vector<Real> ref (s.size()), mic (s.size()), o (s.size()), o2 (s.size());
        for (size_t i = 0; i < s.size(); ++i) { ref[i] = (Real) (0.1 * (double) s[i]);  mic[i] = (Real) (0.05 * re[i] + 1e-4 * std::sin ((double) i)); }
        for (int rep = 0; rep < 2; ++rep) a.process (mic.data(), ref.data(), nullptr, nullptr, o.data(), o2.data(), nullptr, (int) s.size());
        double d = 0, q = 0;  const bool ok = a.findDelay (d, q);
        CHECK (ok, "delay found");
        CHECK (std::fabs (d - want) < 0.25, "delay within a quarter sample");
    }
    // 8. mic calibration file is divided out
    {
        Loop L;  L.D = 600;  L.ra.setDelayMs (600.0 / SR * 1000.0);  L.ra.setAveraging (0);
        L.micResp.add (8000, 6, 2.0);  L.useMicResp = true;
        L.run (6.0);
        double with = 0;  { Snapshot s = L.ra.snapshot();  for (size_t i = 0; i < s.fc.size(); ++i) if (std::fabs (s.fc[i] - 8000) < 300) with = std::max (with, s.tfDbAt ((int) i)); }
        CHECK (with > 5.0, "mic bump visible without the calibration");
        std::vector<double> fr, db;  for (int i = 0; i < 60; ++i) { const double f = 20 * std::pow (1000.0, i / 59.0);  fr.push_back (f);  db.push_back (L.micResp.magDb (f)); }
        L.ra.setMicCal (fr, db);  L.ra.resetAverages();  L.run (6.0);
        Snapshot s = L.ra.snapshot();  double worst = 0;
        for (size_t i = 0; i < s.fc.size(); ++i) worst = std::max (worst, std::fabs (s.tfDbAt ((int) i)));
        CHECK (worst < 0.8, "calibrated response is flat");
    }
    // 9. position store: the average of two positions
    {
        Snapshot a;  a.fc = { 100, 200 };  a.frames = 5;  a.micP = { 1, 1 };  a.tfNum = { 4.0, 1.0 };  a.tfDen = { 1, 1 };
        Snapshot b = a;  b.tfNum = { 1.0, 1.0 };
        PositionStore ps;  CHECK (ps.add (a) && ps.add (b), "store two positions");
        const auto avg = ps.averageTfDb();
        CHECK (std::fabs (avg[0] - 10 * std::log10 (2.5)) < 1e-6 && std::fabs (avg[1]) < 1e-9, "energy average");
        CHECK (std::fabs (ps.spreadDb()[0] - 10 * std::log10 (4.0)) < 1e-6, "spread");
        for (int i = 0; i < 10; ++i) ps.add (a);
        CHECK (ps.count() == 8, "at most 8 positions");
    }
    // 10. the whole loop: find the delay, measure, auto-EQ, measure again
    {
        Loop L;  L.D = 2113;
        L.room.add (63, 6, 4.0);  L.room.add (250, 4, 3.0);  L.room.add (2000, -5, 2.0);  L.room.add (12000, -4, 0.7);
        L.ra.setAveraging (0);
        L.run (3.0);
        double d = 0, q = 0;  const bool ok = L.ra.findDelay (d, q);
        CHECK (ok && std::fabs (d - 2113.0) < 0.6, "loop: delay found");
        L.ra.setDelayMs (d / SR * 1000.0);  L.ra.resetAverages();  L.run (8.0);
        Snapshot s0 = L.ra.snapshot();
        double meas = 0;  for (size_t i = 0; i < s0.fc.size(); ++i) { const double e = s0.tfDbAt ((int) i) - L.room.magDb (s0.fc[i]);  meas = std::max (meas, std::fabs (e)); }
        // the level of the whole curve is arbitrary; compare shapes
        double off = 0;  int cnt = 0;  for (size_t i = 0; i < s0.fc.size(); ++i) { off += s0.tfDbAt ((int) i) - L.room.magDb (s0.fc[i]);  ++cnt; }  off /= cnt;
        double shape = 0;  for (size_t i = 0; i < s0.fc.size(); ++i) shape = std::max (shape, std::fabs (s0.tfDbAt ((int) i) - off - L.room.magDb (s0.fc[i])));
        CHECK (shape < 1.0, "loop: the measured response matches the room");
        const double before = bandDevDb (s0, 31.5, 16000);
        AutoEqSettings st;
        EqSet eq = autoEq (s0.fc, s0.tfDb(), s0.coh(), s0.cohValid, defaultEq(), SR, st);
        double gmax = -99, gmin = 99;  for (auto& b : eq) { gmax = std::max (gmax, b.g);  gmin = std::min (gmin, b.g); CHECK (b.f >= 20 && b.f <= 20000 && b.q >= 0.5 && b.q <= 10.0, "band within limits"); }
        CHECK (gmax <= st.maxBoost + 1e-9 && gmin >= -st.maxCut - 1e-9, "gain limits respected");
        L.ra.setEq (0, eq);  L.ra.resetAverages();  L.run (8.0);
        Snapshot s1 = L.ra.snapshot();
        const double after = bandDevDb (s1, 31.5, 16000);
        std::printf ("auto-EQ: deviation before %.2f dB, after %.2f dB\n", before, after);
        CHECK (after < 0.5 * before, "auto-EQ cuts the deviation by half");
        // a second pass improves or holds
        EqSet eq2 = autoEq (s1.fc, s1.tfDb(), s1.coh(), s1.cohValid, eq, SR, st);
        L.ra.setEq (0, eq2);  L.ra.resetAverages();  L.run (8.0);
        const double after2 = bandDevDb (L.ra.snapshot(), 31.5, 16000);
        std::printf ("second pass: %.2f dB\n", after2);
        CHECK (after2 < after + 0.3, "second pass does not make it worse");
    }
    // 11. noise output and chain injection
    {
        RoomAnalyzer a;  a.prepare (SR);  a.setNoise (true, -20.0, 0);  a.setNoiseOutLevelDb (-10.0);
        std::vector<Real> l (4800), r (4800), nz (4800);
        for (int b = 0; b < 40; ++b) a.process (nullptr, nullptr, nullptr, nullptr, l.data(), r.data(), nz.data(), 4800);
        double ml = 0, mr = 0, mn = 0;  for (int i = 0; i < 4800; ++i) { ml += (double) l[i] * l[i];  mr += (double) r[i] * r[i];  mn += (double) nz[i] * nz[i]; }
        CHECK (std::fabs (10 * std::log10 (ml / 4800) + 20.0) < 0.6, "noise in the chain at -20 dB");
        CHECK (mr == 0.0, "right channel silent when routed left");
        CHECK (std::fabs (10 * std::log10 (mn / 4800) + 10.0) < 0.6, "noise output at -10 dB");
        a.setNoise (false, -20.0, 0);
        for (int b = 0; b < 5; ++b) a.process (nullptr, nullptr, nullptr, nullptr, l.data(), r.data(), nz.data(), 4800);
        double e = 0;  for (int i = 0; i < 4800; ++i) e += std::fabs ((double) nz[i]);
        CHECK (e == 0.0, "noise off ramps to silence");
    }
    // 12. LIVE mode: frames below the gate are not averaged
    {
        RoomAnalyzer a;  a.prepare (SR);  a.setLive (true, -50.0);
        PinkPeriodic src;  src.generate (SR, 5u);
        std::vector<Real> ref (256), mic (256), l (256), r (256);
        auto run = [&] (double sec, double lvl)
        {
            for (int b = 0; b < (int) (sec * SR / 256); ++b)
            {
                for (int i = 0; i < 256; ++i) { ref[(size_t) i] = (Real) (src.next() * lvl);  mic[(size_t) i] = ref[(size_t) i]; }
                a.process (mic.data(), ref.data(), nullptr, nullptr, l.data(), r.data(), nullptr, 256);
                while (a.analyzeStep()) {}
            }
        };
        run (3.0, 0.00003);                                    // about -90 dB: silence between songs
        CHECK (a.snapshot().frames == 0 && a.gated(), "gate holds the average on silence");
        run (3.0, 0.1);                                        // music
        const int f1 = a.snapshot().frames;
        CHECK (f1 > 4 && ! a.gated(), "frames are averaged again when the level returns");
        run (3.0, 0.00003);
        CHECK (a.snapshot().frames <= f1 + 3 && a.gated(), "silence afterwards is gated (only frames that still hold music pass)");
        a.setLive (false, -50.0);  run (2.0, 0.00003);
        CHECK (a.snapshot().frames > f1, "live off: everything is averaged");
    }
    // 13. RT60 by interrupted noise against a synthetic room (RT60 1.2 s low, 0.5 s high)
    {
        const double fs = 24000.0;
        std::vector<Real> nzOut, zeros;
        const int B = 240;
        auto runEngine = [&] (const std::vector<double>* mic, std::vector<Real>* grab, Rt60Result& res)
        {
            RoomAnalyzer a;  a.prepare (fs);  a.setNoise (false, -20.0, 3);  a.setNoiseOutLevelDb (-10.0);
            if (! a.startRt60 (4)) { CHECK (false, "rt60 start");  return; }
            std::vector<Real> m (B), nz (B), l (B), r (B);
            size_t t = 0;  int guard = 0;
            while (a.rt60State() != 0 && guard++ < 4000)
            {
                for (int i = 0; i < B; ++i) m[(size_t) i] = mic ? (Real) (*mic)[std::min (t + (size_t) i, mic->size() - 1)] : 0.0f;
                a.process (m.data(), nullptr, nullptr, nullptr, l.data(), r.data(), nz.data(), B);
                if (grab) for (int i = 0; i < B; ++i) grab->push_back (nz[(size_t) i]);
                t += B;
                while (a.analyzeStep()) {}
            }
            res = a.rt60Result();
        };
        Rt60Result dummy;  runEngine (nullptr, &nzOut, dummy);               // pass 1: what the noise output does (it does not depend on the mic)
        const int L2 = 1 << 20;
        std::vector<double> sigRe ((size_t) L2, 0.0), sigIm ((size_t) L2, 0.0), irRe ((size_t) L2, 0.0), irIm ((size_t) L2, 0.0);
        const size_t n = std::min (nzOut.size(), (size_t) (L2 / 2));
        for (size_t i = 0; i < n; ++i) sigRe[i] = nzOut[i];
        // impulse response: noise, split into low and high parts with their own decays
        unsigned seed = 12345u;  auto rnd = [&] { seed = seed * 1664525u + 1013904223u;  return ((seed >> 8) / 8388608.0) - 1.0; };
        const int irN = (int) (1.4 * fs);  double lp1 = 0, lp2 = 0, lp3 = 0, lp4 = 0;
        const double a1 = 1.0 - std::exp (-2 * kPi * 500.0 / fs);
        for (int i = 0; i < irN; ++i)
        {
            const double g = rnd(), tt = i / fs;
            lp1 += a1 * (g - lp1);  lp2 += a1 * (lp1 - lp2);  lp3 += a1 * (lp2 - lp3);  lp4 += a1 * (lp3 - lp4);
            const double lowP = lp4 * 3.0, highP = g - lp4;
            irRe[(size_t) i] = lowP * std::exp (-6.9078 * tt / 1.2) + highP * 0.4 * std::exp (-6.9078 * tt / 0.5);
        }
        Fft f;  f.init (L2);  f.forward (sigRe.data(), sigIm.data());  f.forward (irRe.data(), irIm.data());
        for (int k = 0; k < L2; ++k) { const double a = sigRe[(size_t) k], b = sigIm[(size_t) k], c = irRe[(size_t) k], d = irIm[(size_t) k];  sigRe[(size_t) k] = a * c - b * d;  sigIm[(size_t) k] = a * d + b * c; }
        f.inverse (sigRe.data(), sigIm.data());
        double pk = 0;  for (size_t i = 0; i < n; ++i) pk += sigRe[i] * sigRe[i];  pk = std::sqrt (pk / (double) n);
        std::vector<double> mic (n);
        unsigned s2 = 99u;  auto rn2 = [&] { s2 = s2 * 1664525u + 1013904223u;  return ((s2 >> 8) / 8388608.0) - 1.0; };
        for (size_t i = 0; i < n; ++i) mic[i] = sigRe[i] / pk * 0.1 + 1e-5 * rn2();     // room noise floor about -90 dB
        Rt60Result res;  runEngine (&mic, nullptr, res);
        CHECK (res.have && res.fc.size() >= 6, "rt60: bands reported");
        auto at = [&] (double f0) { for (size_t i = 0; i < res.fc.size(); ++i) if (res.fc[i] == f0) return (int) i;  return -1; };
        const int i250 = at (250), i4k = at (4000);
        CHECK (i250 >= 0 && i4k >= 0, "rt60: 250 Hz and 4 kHz present");
        if (i250 >= 0 && i4k >= 0)
        {
            std::printf ("RT60 250 Hz %.2f s (true 1.20), 4 kHz %.2f s (true 0.50)\n", res.t60[(size_t) i250], res.t60[(size_t) i4k]);
            CHECK (res.valid[(size_t) i250] && res.valid[(size_t) i4k], "rt60: fits valid");
            CHECK (std::fabs (res.t60[(size_t) i250] - 1.2) < 0.25, "rt60 at 250 Hz within 0.25 s");
            CHECK (std::fabs (res.t60[(size_t) i4k] - 0.5) < 0.12, "rt60 at 4 kHz within 0.12 s");
        }
    }
    std::printf ("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
