// =====================================================================================================
//  MoneReverb.h  -  the M-ONE XL reverbs: Hall, Room, Small Room, Plate 1, Plate 2, Live, Ambience
//  (one lush engine, a different personality for each) and Spring.
//
//  From the manual: Decay (RT60), Predelay (between early reflections and tail), Size (early reflection
//  pattern), High Cut (6 dB/oct), High / Low Color (decay time of upper / lower frequencies), Reflect Level,
//  Reverb Level, Mod (Off / Smooth / Vintage), Mod Speed, Mod Depth (+-25 around an optimum), FX Level.
//  The inside is my own design (the manual does not describe it): a 12 line feedback delay network with
//  modulated lines, a three band decay filter in every line (LR4 splits, passive), input diffusers and
//  stereo early reflections.  It is not a measured copy of the real unit.
// =====================================================================================================
#pragma once
#include "MoneFxBase.h"

namespace mone
{
struct ReverbCfg
{
    double scale[4];      // feedback line length multiplier for Size small .. XL
    double erMs[4];       // early reflection span (ms)
    double erGain;        // early reflection level at 0 dB Reflect Level (relative to a unit-level tail)
    double air;           // reverb time factor above ~4 kHz (natural air absorption)
    double modMs;         // optimal modulation depth (ms)
    double modHz;         // optimal modulation rate (Hz) of the first line
    int    diffusers;     // input all-pass stages (3 .. 6)
    double apG;           // diffuser coefficient
    double erCurve;       // early reflection spacing exponent (larger = more clustered at the start)
};

inline const ReverbCfg& reverbCfg (int fx)
{
    static const ReverbCfg hall  { { 0.55, 0.80, 1.15, 1.65 }, { 18, 32, 55, 90 },  0.55, 0.80, 0.55, 0.11, 4, 0.62, 1.35 };
    static const ReverbCfg room  { { 0.28, 0.42, 0.68, 1.00 }, { 8, 14, 24, 45 },   0.70, 0.78, 0.35, 0.11, 4, 0.62, 1.35 };
    static const ReverbCfg small { { 0.14, 0.20, 0.30, 0.42 }, { 3, 5, 8, 12 },     0.70, 0.72, 0.25, 0.11, 4, 0.60, 1.30 };
    static const ReverbCfg pl1   { { 0.30, 0.38, 0.55, 0.80 }, { 2, 3, 4, 6 },      0.25, 0.95, 0.60, 0.13, 4, 0.64, 1.20 };
    static const ReverbCfg pl2   { { 0.22, 0.30, 0.42, 0.62 }, { 2, 3, 5, 7 },      0.20, 0.85, 0.45, 0.10, 6, 0.66, 1.20 };
    static const ReverbCfg live  { { 0.45, 0.70, 1.00, 1.40 }, { 14, 26, 42, 70 },  0.90, 0.75, 0.40, 0.11, 3, 0.58, 1.50 };
    static const ReverbCfg amb   { { 0.09, 0.13, 0.19, 0.27 }, { 2, 3.5, 6, 10 },   1.00, 0.80, 0.20, 0.11, 4, 0.60, 1.30 };
    switch (fx)
    {
        case Hall: return hall;       case Room: return room;     case SmallRoom: return small;
        case Plate1: return pl1;      case Plate2: return pl2;    case Live: return live;
        default: return amb;
    }
}

class Reverb : public FxBase
{
public:
    static constexpr int ErTaps = 12;
    static constexpr int MaxDiff = 6;

    void prepare (double sampleRate) override
    {
        sr = sampleRate;
        const size_t maxLine = (size_t) (0.0797 * 2.25 * sr + 0.004 * sr) + 16;
        for (auto& l : line) l.init (maxLine);
        pre[0].init ((size_t) (0.11 * sr));  pre[1].init ((size_t) (0.11 * sr));
        er.init ((size_t) (0.13 * sr));

        static const double apMsL[MaxDiff] = { 4.2, 6.7, 9.1, 12.3, 2.9, 15.7 }, apMsR[MaxDiff] = { 4.7, 7.3, 8.3, 11.3, 3.3, 14.9 };
        for (int k = 0; k < MaxDiff; ++k)
        {
            apL[k].init ((size_t) std::lround (apMsL[k] * 0.001 * sr));
            apR[k].init ((size_t) std::lround (apMsR[k] * 0.001 * sr));
        }

        uint32_t seed = 0x5eed1234u;
        for (int s = 0; s < 2; ++s)
            for (int k = 0; k < ErTaps; ++k)
            {
                erU[s][k] = ((double) k + 0.15 + 0.7 * detail::rand01 (seed)) / (double) ErTaps;
                const double sign = (detail::nextRand (seed) & 0x10000u) ? 1.0 : -1.0;
                erR[s][k] = sign * (0.75 + 0.5 * detail::rand01 (seed));
            }

        for (int i = 0; i < NLines; ++i)
        {
            ph[i].setPhase (2.0 * kPi * (double) i / (double) NLines + 0.7 * (double) i);
            pL[i] = (i & 1) ? (Real) -1 : (Real) 1;
            pR[i] = ((i >> 1) & 1) ? (Real) -1 : (Real) 1;
        }
        for (auto& f : lf) f.design (500.0, 4000.0, sr);
        dcR = (Real) (1.0 - 2.0 * kPi * 20.0 / sr);
        kCtl = (Real) detail::smoothCoef (0.080, sr / 32.0);
        kGain = (Real) detail::smoothCoef (0.015, sr);
        maxSlew = 0.25;
        reset();
        first = true;
        configure (Hall);
    }

    void reset() override
    {
        for (auto& l : line) l.clear();
        for (auto& p : pre) p.clear();
        er.clear();
        for (auto& a : apL) a.r.clear();
        for (auto& a : apR) a.r.clear();
        for (auto& f : lf) f.reset();
        for (int c = 0; c < 2; ++c) { dcX[c] = dcY[c] = 0; hcS[c] = 0; }
        ctr = 0;
        pristine = true;
    }

    void configure (int fx) override { type = fx; cfg = &reverbCfg (fx); if (first) pristine = true; }

    void set (const View& v, const Tempo&) override
    {
        const ReverbCfg& c = *cfg;
        const int size = (int) detail::clampd (v.get (Size, 1), 0, 3);
        tgt.rt = detail::clampd (v.get (Decay, 1.5), 0.02, 20.0);
        tgt.preSamples = std::max (2.5, detail::clampd (v.get (Predelay, 0), 0, 100) * 0.001 * sr);
        tgt.lf = std::pow (2.0, detail::clampd (v.get (LowColor, 0), -50, 50) / 40.0);
        tgt.hf = std::pow (2.0, detail::clampd (v.get (HighColor, 0), -50, 50) / 40.0);
        tgt.air = c.air;
        // long decays need a denser network: the total delay length is kept in proportion to the decay time
        tgt.scale = detail::clampd (std::max (c.scale[size], 0.4 * tgt.rt), 0.05, 2.2);
        tgt.erSpan = c.erMs[size] * 0.001 * sr;
        const double reflDb = v.get (ReflectLvl, -6), revDb = v.get (ReverbLvl, 0);
        tgt.erLevel = reflDb <= -99.5 ? 0.0 : detail::dbToGain (reflDb) * c.erGain;
        tgt.tailLevel = revDb <= -99.5 ? 0.0 : detail::dbToGain (revDb);
        const double hc = detail::clampd (v.get (HighCut, 20000), 501.2, 20000);
        tgt.hcOn = hc < 19000.0 ? 1.0 : 0.0;
        hcA = (Real) (1.0 - std::exp (-2.0 * kPi * std::min (hc, sr * 0.45) / sr));
        const int slot = v.info ? v.info->slotOf (ModMode) : -1;
        int mode = 1;                                              // Plate 1 and Live have no switch: always on
        if (slot >= 0) { mode = (int) std::lround (v.v[slot]); if (type != Hall && mode > 1) mode = 1; }
        const double spd = std::pow (2.0, detail::clampd (v.get (ModSpeed, 0), -25, 25) / 25.0);
        const double dep = std::pow (2.0, detail::clampd (v.get (ModDepth, 0), -25, 25) / 25.0);
        tgt.modMode = mode;
        tgt.modMs = mode == 0 ? 0.0 : c.modMs * dep * (mode == 2 ? 2.4 : 1.0);
        tgt.modRate = spd * (mode == 2 ? 4.0 : 1.0);
        tgt.fx = detail::clampd (v.get (FxLevel, 100), 0, 100) / 100.0;
        if (first || pristine) snap();
    }

    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n) override
    {
        pristine = false;
        const Real invSqrtN = (Real) (1.0 / std::sqrt ((double) NLines));
        const Real hh = (Real) (2.0 / (double) NLines);
        const int nd = cfg->diffusers;
        for (int i = 0; i < n; ++i)
        {
            if (ctr == 0) control();
            ctr = (ctr + 1) & 31;
            tail += (T.tailLevel * tailNorm - tail) * (double) kGain;
            erG += (T.erLevel * erNorm - erG) * (double) kGain;
            fx += (T.fx - fx) * (double) kGain;
            hcK += (T.hcOn - hcK) * (double) kGain;

            const Real xl = inL[i], xr = inR[i];

            // early reflections come straight from the input; the tail starts after the predelay
            const Real erIn = (xl + xr) * (Real) 0.5;
            Real eL = 0, eR = 0;
            for (int k = 0; k < ErTaps; ++k)
            {
                eL += (Real) erGl[k] * er.linear (std::max (erDl[k], 2.0));
                eR += (Real) erGr[k] * er.linear (std::max (erDr[k], 2.0));
            }
            er.push (erIn);

            curPre += detail::clampd (T.preSamples - curPre, -maxSlew, maxSlew);
            const Real pl = pre[0].cubic (curPre), pr = pre[1].cubic (curPre);
            pre[0].push (xl);  pre[1].push (xr);

            Real dl = pl, dr = pr;
            for (int k = 0; k < nd; ++k) { dl = apL[k].process (dl); dr = apR[k].process (dr); }

            Real f[NLines];
            Real sum = 0;
            for (int k = 0; k < NLines; ++k)
            {
                curLen[k] += detail::clampd (tgtLen[k] - curLen[k], -maxSlew, maxSlew);
                const double mod = ph[k].step() * modSamples;
                const Real r = lf[k].process (line[k].cubic (curLen[k] + mod));
                f[k] = r;
                sum += r;
            }
            Real oL = 0, oR = 0;
            for (int k = 0; k < NLines; ++k)
            {
                const Real inj = (pL[k] * dl + pR[k] * dr) * invSqrtN + (Real) 1e-20;
                line[k].push (f[k] - hh * sum + inj);
                oL += pR[k] * f[k];
                oR += pL[k] * f[k];
            }
            oL *= invSqrtN;  oR *= invSqrtN;

            Real wl = (Real) tail * oL + (Real) erG * eL;
            Real wr = (Real) tail * oR + (Real) erG * eR;

            // High Cut: 6 dB/octave
            hcS[0] += hcA * (wl - hcS[0]);  hcS[1] += hcA * (wr - hcS[1]);
            hcS[0] = detail::flush (hcS[0]);  hcS[1] = detail::flush (hcS[1]);
            wl += (Real) hcK * (hcS[0] - wl);  wr += (Real) hcK * (hcS[1] - wr);

            { const Real y = wl - dcX[0] + dcR * dcY[0]; dcX[0] = wl; dcY[0] = detail::flush (y); wl = y; }
            { const Real y = wr - dcX[1] + dcR * dcY[1]; dcX[1] = wr; dcY[1] = detail::flush (y); wr = y; }

            outL[i] = wl * (Real) fx;
            outR[i] = wr * (Real) fx;
        }
    }

    double tailSeconds() const override { return tgt.rt * std::max (tgt.lf, 1.0) * 1.3 + 0.2; }

private:
    struct Targets { double rt = 1.5, lf = 1, hf = 1, air = 0.8, scale = 1, erSpan = 100, erLevel = 0.5, tailLevel = 1, hcOn = 0,
                     modMs = 0.35, modRate = 1, preSamples = 100, fx = 1; int modMode = 1; };

    void snap()
    {
        T = tgt;
        rtS = tgt.rt;  lfS = tgt.lf;  hfS = tgt.hf;  scaleS = tgt.scale;  erSpanS = tgt.erSpan;
        modSamples = tgt.modMs * 0.001 * sr;  modRateS = tgt.modRate;
        curPre = tgt.preSamples;
        static const double base[12] = { 19.3, 23.9, 28.1, 31.7, 36.3, 41.9, 46.7, 52.9, 58.3, 64.1, 71.3, 79.7 };
        for (int k = 0; k < NLines; ++k)
        {
            baseMs[k] = (NLines == 12) ? base[k] : base[(k * 11) / (NLines - 1)];
            curLen[k] = tgtLen[k] = baseMs[k] * 0.001 * sr * scaleS;
        }
        for (int k = 0; k < NLines; ++k) lineHz[k] = cfg->modHz + 0.0573 * (double) k;
        first = false;
        control (true);
        tail = T.tailLevel * tailNorm;  erG = T.erLevel * erNorm;  fx = T.fx;  hcK = T.hcOn;
    }

    // every 32 samples: smooth the slow parameters, recompute the decay filters, normalisation, early reflections
    void control (bool force = false)
    {
        if (first) { snap(); return; }
        T = tgt;
        const double k = force ? 1.0 : (double) kCtl;
        rtS += (tgt.rt - rtS) * k;  lfS += (tgt.lf - lfS) * k;  hfS += (tgt.hf - hfS) * k;
        scaleS += (tgt.scale - scaleS) * k * 0.5;
        erSpanS += (tgt.erSpan - erSpanS) * k;
        modSamples += (tgt.modMs * 0.001 * sr - modSamples) * k;
        modRateS += (tgt.modRate - modRateS) * k;
        for (int i = 0; i < NLines; ++i)
        {
            tgtLen[i] = baseMs[i] * 0.001 * sr * tgt.scale;
            ph[i].setRate (lineHz[i] * modRateS, sr);
            ph[i].renorm();
        }

        const double tLo = rtS * lfS, tMid = rtS, tHi = rtS * hfS * tgt.air;
        double accInv = 0.0;
        for (int i = 0; i < NLines; ++i)
        {
            const double d = curLen[i] / sr;
            const double gLo = std::pow (10.0, -3.0 * d / tLo), gMid = std::pow (10.0, -3.0 * d / tMid), gHi = std::pow (10.0, -3.0 * d / tHi);
            lf[i].ga = (Real) gLo;  lf[i].gb = (Real) gMid;
            lf[i].rB = (Real) std::min (1.0, gHi / gMid);
            // rB may not exceed 1 (passivity); a bright High Color is carried by gMid instead
            if (gHi > gMid) lf[i].gb = (Real) gHi, lf[i].rB = (Real) 1;
            accInv += gMid * gMid / (1.0 - gMid * gMid + 1e-9);      // steady-state energy of a line fed by white noise (output is taken after the decay filter)
        }
        // level normalisation: a unit white noise input gives a tail of about unit level whatever the decay and size
        tailNorm = 1.0 / std::sqrt ((2.0 / (double) NLines) * std::max (accInv / (double) NLines, 1e-7)) * 1.73;

        // early reflections: positions in samples, level normalised to unit energy
        double e[2] = { 0, 0 };
        double g[2][ErTaps], d[2][ErTaps];
        for (int s = 0; s < 2; ++s)
            for (int j = 0; j < ErTaps; ++j)
            {
                const double u = erU[s][j];
                d[s][j] = (0.06 + 0.94 * std::pow (u, cfg->erCurve)) * erSpanS;
                g[s][j] = erR[s][j] * std::pow (1.0 - 0.8 * u, 1.6);
                e[s] += g[s][j] * g[s][j];
            }
        for (int j = 0; j < ErTaps; ++j)
        {
            erDl[j] = d[0][j];  erDr[j] = d[1][j];
            erGl[j] = g[0][j] / std::sqrt (e[0]);  erGr[j] = g[1][j] / std::sqrt (e[1]);
        }
        erNorm = 1.0;
    }

    double sr = 48000.0;
    int type = Hall;
    const ReverbCfg* cfg = &reverbCfg (Hall);
    Targets tgt, T;
    bool first = true, pristine = true;
    int ctr = 0;
    double maxSlew = 0.25;

    detail::Ring line[NLines], pre[2], er;
    detail::Allpass apL[MaxDiff], apR[MaxDiff];
    detail::LineFilter lf[NLines];
    detail::Phasor ph[NLines];
    double baseMs[NLines] = {}, curLen[NLines] = {}, tgtLen[NLines] = {}, lineHz[NLines] = {};
    double erU[2][ErTaps] = {}, erR[2][ErTaps] = {};
    double erDl[ErTaps] = {}, erDr[ErTaps] = {}, erGl[ErTaps] = {}, erGr[ErTaps] = {};
    Real pL[NLines] = {}, pR[NLines] = {};

    double rtS = 1.5, lfS = 1, hfS = 1, scaleS = 1, erSpanS = 100, modSamples = 10, modRateS = 1, curPre = 100;
    double tailNorm = 1.0, erNorm = 1.0, tail = 1.0, erG = 0.5, fx = 1.0, hcK = 0.0;
    Real dcR = 1, kCtl = 0, kGain = 0, hcA = 1;
    Real hcS[2] = {}, dcX[2] = {}, dcY[2] = {};
};

// =====================================================================================================
//  Spring: two (left / right) banks of three dispersive springs.  A spring is a delay loop with a long
//  chain of first-order all-passes (the chirp or "boing" of a real spring tank), band-limited like a
//  guitar-amp tank, with the decay filter shared with the other reverbs (Decay, High / Low Color).
// =====================================================================================================
class SpringReverb : public FxBase
{
public:
    static constexpr int Springs = 3, Stages = 44;

    void prepare (double sampleRate) override
    {
        sr = sampleRate;
        static const double ms[2][Springs] = { { 29.0, 37.0, 47.0 }, { 31.5, 41.0, 53.0 } };
        for (int c = 0; c < 2; ++c)
            for (int s = 0; s < Springs; ++s)
            {
                auto& sp = sprg[c][s];
                sp.len = ms[c][s] * 0.001 * sr;
                sp.ring.init ((size_t) (sp.len + 8));
                sp.filt.design (500.0, 4000.0, sr);
                sp.lp.lowpass (4200.0, 0.62, sr);
                sp.hp.highpass (110.0, 0.62, sr);
                for (auto& a : sp.ap) a.reset();
            }
        for (int c = 0; c < 2; ++c) { inHp[c].highpass (140.0, 0.7071, sr); inLp[c].lowpass (5200.0, 0.7071, sr); outHc[c] = 0; }
        pre.init ((size_t) (0.11 * sr));
        kGain = (Real) detail::smoothCoef (0.015, sr);
        kCtl = (Real) detail::smoothCoef (0.080, sr / 32.0);
        reset();
    }

    void reset() override
    {
        for (auto& c : sprg) for (auto& s : c) { s.ring.clear(); s.filt.reset(); s.lp.reset(); s.hp.reset(); for (auto& a : s.ap) a.reset(); s.dc = 0; }
        for (auto& b : inHp) b.reset();
        for (auto& b : inLp) b.reset();
        for (auto& o : outHc) o = 0;
        pre.clear();
        ctr = 0;  first = true;
    }

    void set (const View& v, const Tempo&) override
    {
        tgt.rt = detail::clampd (v.get (Decay, 2.0), 0.02, 20.0);
        tgt.lf = std::pow (2.0, detail::clampd (v.get (LowColor, 0), -50, 50) / 40.0);
        tgt.hf = std::pow (2.0, detail::clampd (v.get (HighColor, 0), -50, 50) / 40.0);
        tgt.pre = detail::clampd (v.get (Predelay, 0), 0, 100) * 0.001 * sr;
        tgt.fx = detail::clampd (v.get (FxLevel, 100), 0, 100) / 100.0;
        const double hc = detail::clampd (v.get (HighCut, 20000), 501.2, 20000);
        tgt.hcOn = hc < 19000.0 ? 1.0 : 0.0;
        hcA = (Real) (1.0 - std::exp (-2.0 * kPi * std::min (hc, sr * 0.45) / sr));
        if (first) { rtS = tgt.rt; lfS = tgt.lf; hfS = tgt.hf; curPre = tgt.pre; fx = tgt.fx; hcK = tgt.hcOn; first = false; update(); }
    }

    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n) override
    {
        for (int i = 0; i < n; ++i)
        {
            if (ctr == 0) { rtS += (tgt.rt - rtS) * (double) kCtl; lfS += (tgt.lf - lfS) * (double) kCtl; hfS += (tgt.hf - hfS) * (double) kCtl; update(); }
            ctr = (ctr + 1) & 31;
            fx += (tgt.fx - fx) * (double) kGain;
            hcK += (tgt.hcOn - hcK) * (double) kGain;
            curPre += detail::clampd (tgt.pre - curPre, -0.25, 0.25);

            const Real m = (inL[i] + inR[i]) * (Real) 0.5;
            const Real pm = curPre < 2.5 ? m : pre.cubic (curPre);
            pre.push (m);

            Real o[2] = { 0, 0 };
            for (int c = 0; c < 2; ++c)
            {
                Real x = inLp[c].process (inHp[c].process (pm));
                x = std::tanh (x * (Real) 1.6) * (Real) 0.625;                    // a little drive: the "twang"
                for (int s = 0; s < Springs; ++s)
                {
                    auto& sp = sprg[c][s];
                    Real y = sp.ring.cubic (std::max (sp.len, 3.0));
                    Real z = y;
                    for (int a = 0; a < Stages; ++a) z = sp.ap[a].process (z, aCoef);   // dispersion
                    z = sp.hp.process (sp.lp.process (sp.filt.process (z)));
                    sp.ring.push (x * (Real) 0.5 + z + (Real) 1e-20);
                    o[c] += y;
                }
            }
            // light cross-coupling between the two sides for width
            Real wl = (o[0] + (Real) 0.25 * o[1]) * (Real) outGain, wr = (o[1] + (Real) 0.25 * o[0]) * (Real) outGain;
            outHc[0] += hcA * (wl - outHc[0]);  outHc[1] += hcA * (wr - outHc[1]);
            outHc[0] = detail::flush (outHc[0]);  outHc[1] = detail::flush (outHc[1]);
            wl += (Real) hcK * (outHc[0] - wl);  wr += (Real) hcK * (outHc[1] - wr);
            outL[i] = wl * (Real) fx;
            outR[i] = wr * (Real) fx;
        }
    }

    double tailSeconds() const override { return tgt.rt * std::max (tgt.lf, 1.0) * 1.3 + 0.2; }

private:
    struct Spring
    {
        double len = 1000;
        detail::Ring ring;
        detail::LineFilter filt;
        detail::Biquad lp, hp;
        detail::AP1 ap[Stages];
        Real dc = 0;
    };

    void update()
    {
        const double tLo = rtS * lfS, tMid = rtS, tHi = rtS * hfS * 0.85;
        double acc = 0;
        for (int c = 0; c < 2; ++c)
            for (int s = 0; s < Springs; ++s)
            {
                auto& sp = sprg[c][s];
                const double d = sp.len / sr;
                const double gLo = std::pow (10.0, -3.0 * d / tLo), gMid = std::pow (10.0, -3.0 * d / tMid), gHi = std::pow (10.0, -3.0 * d / tHi);
                sp.filt.ga = (Real) std::min (gLo, 0.9995);
                sp.filt.gb = (Real) std::min (std::max (gMid, gHi), 0.9995);
                sp.filt.rB = (Real) std::min (1.0, gHi / std::max (gMid, 1e-9));
                acc += 1.0 / (1.0 - gMid * gMid + 1e-9);
            }
        outGain = 0.55 / std::sqrt ((acc / (double) (2 * Springs)) * 1.0) * std::sqrt (2.0);
        outGain = std::min (outGain, 1.2);
    }

    double sr = 48000.0;
    struct Targets { double rt = 2, lf = 1, hf = 1, pre = 0, fx = 1, hcOn = 0; } tgt;
    double rtS = 2, lfS = 1, hfS = 1, curPre = 0, fx = 1, hcK = 0, outGain = 0.3;
    Real aCoef = (Real) 0.62;
    Real kGain = 0, kCtl = 0, hcA = 1;
    Spring sprg[2][Springs];
    detail::Biquad inHp[2], inLp[2];
    detail::Ring pre;
    Real outHc[2] = {};
    int ctr = 0;
    bool first = true;
};
} // namespace mone
