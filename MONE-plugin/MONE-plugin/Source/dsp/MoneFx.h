// =====================================================================================================
//  MoneFx.h  -  delays, chorus / flanger, pitch, parametric EQ, dynamics, tremolo and phaser of the
//  M-ONE XL.  Parameter names and ranges follow the manual; the algorithms are my own.
// =====================================================================================================
#pragma once
#include "MoneFxBase.h"

namespace mone
{
// -----------------------------------------------------------------------------------------------------
//  Delays: One Tap, Two Tap (each tap stereo, with an offset for the right channel), PingPong
// -----------------------------------------------------------------------------------------------------
class DelayFx : public FxBase
{
public:
    void prepare (double sampleRate) override
    {
        sr = sampleRate;
        const size_t len = (size_t) (4.05 * sr) + 64;
        for (auto& r : ring) r.init (len);
        for (int i = 0; i < 4; ++i) { hc[i].reset(); lc[i].reset(); }
        kT = detail::smoothCoef (0.050, sr);
        kG = detail::smoothCoef (0.015, sr);
        reset();
        first = true;
    }
    void reset() override { for (auto& r : ring) r.clear(); for (int i = 0; i < 4; ++i) { hc[i].reset(); lc[i].reset(); } first = true; }
    void configure (int fx) override { mode = fx; }

    void set (const View& v, const Tempo& t) override
    {
        const double maxMs = mode == PingPong ? 1800.0 : 4000.0;
        double t1 = detail::clampd (v.get (Time1, 375), 0, maxMs), t2 = detail::clampd (v.get (Time2, 750), 0, maxMs);
        if (t.periodMs > 0.0)
        {
            const double ratio = t1 > 1.0 ? t2 / t1 : 2.0;
            t1 = std::min (t.periodMs, maxMs);
            t2 = std::min (t.periodMs * ratio, maxMs);
        }
        tgt.t[0] = t1;  tgt.t[1] = t2;
        tgt.offs = detail::clampd (v.get (Offset, 0), 0, 200);
        tgt.fb[0] = detail::clampd (v.get (FB1, 30), -100, 100) * 0.01;
        tgt.fb[1] = detail::clampd (v.get (FB2, 20), -100, 100) * 0.01;
        tgt.lv[0] = detail::dbToGain (detail::clampd (v.get (Lvl1, 0), -100, 0));
        tgt.lv[1] = detail::dbToGain (detail::clampd (v.get (Lvl2, 0), -100, 0));
        if (v.get (Lvl1, 0) <= -99.5) tgt.lv[0] = 0;
        if (v.get (Lvl2, 0) <= -99.5) tgt.lv[1] = 0;
        tgt.pan[0] = v.get (Pan1, 0);  tgt.pan[1] = v.get (Pan2, 0);
        tgt.width = detail::clampd (v.get (Width, 100), -100, 100) * 0.01;
        tgt.fx = detail::clampd (v.get (FxLevel, 100), 0, 100) * 0.01;
        const double hcF = detail::clampd (v.get (HighCut, 20000), 500, 20000), lcF = detail::clampd (v.get (LowCut, 19.9), 19.9, 2000);
        if (std::fabs (hcF - curHc) > 1e-6) { for (auto& b : hc) b.lowpass (std::min (hcF, sr * 0.45), 0.70710678, sr); hcOn = hcF < 19500.0; curHc = hcF; }
        if (std::fabs (lcF - curLc) > 1e-6) { for (auto& b : lc) b.highpass (lcF, 0.70710678, sr); lcOn = lcF > 20.5; curLc = lcF; }
        if (first)
        {
            for (int i = 0; i < 4; ++i) curT[i] = tgt.t[i & 1] * 0.001 * sr;
            curT[1] = (tgt.t[0] + tgt.offs) * 0.001 * sr;  curT[3] = (tgt.t[1] + tgt.offs) * 0.001 * sr;
            fx = tgt.fx;  first = false;
            for (int i = 0; i < 2; ++i) { lv[i] = tgt.lv[i]; fbS[i] = tgt.fb[i]; }
        }
    }

    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n) override
    {
        for (int i = 0; i < n; ++i)
        {
            fx += (tgt.fx - fx) * kG;
            for (int k = 0; k < 2; ++k) { lv[k] += (tgt.lv[k] - lv[k]) * kG; fbS[k] += (tgt.fb[k] - fbS[k]) * kG; }
            const Real m = (inL[i] + inR[i]) * (Real) 0.5;
            Real l = 0, r = 0;
            if (mode == Delay1)
            {
                curT[0] += (tgt.t[0] * 0.001 * sr - curT[0]) * kT;
                Real d = ring[0].cubic (std::max (curT[0], 3.0));
                d = filt (0, d);
                ring[0].push (m + (Real) fbS[0] * d + (Real) 1e-20);
                const double a = (tgt.pan[0] + 50.0) * 0.01 * 0.5 * kPi;
                l = d * (Real) std::cos (a);  r = d * (Real) std::sin (a);
            }
            else if (mode == Delay2)
            {
                for (int k = 0; k < 2; ++k)
                {
                    const int iL = k * 2, iR = k * 2 + 1;
                    curT[iL] += (tgt.t[k] * 0.001 * sr - curT[iL]) * kT;
                    curT[iR] += ((tgt.t[k] + tgt.offs) * 0.001 * sr - curT[iR]) * kT;
                    Real dl = filt (iL, ring[iL].cubic (std::max (curT[iL], 3.0)));
                    Real dr = filt (iR, ring[iR].cubic (std::max (curT[iR], 3.0)));
                    ring[iL].push (m + (Real) fbS[k] * dl + (Real) 1e-20);
                    ring[iR].push (m + (Real) fbS[k] * dr + (Real) 1e-20);
                    const double a = (tgt.pan[k] + 50.0) * 0.01 * 0.5 * kPi;
                    l += (Real) (lv[k] * std::cos (a)) * dl;
                    r += (Real) (lv[k] * std::sin (a)) * dr;
                }
            }
            else   // PingPong: A (left line) is fed by the input and by B's feedback, B is fed by A
            {
                curT[0] += (tgt.t[0] * 0.001 * sr - curT[0]) * kT;
                const double dT = std::max (curT[0], 3.0);
                const Real a = ring[0].cubic (dT), b = filt (1, ring[1].cubic (dT));
                ring[0].push (m + (Real) fbS[0] * b + (Real) 1e-20);
                ring[1].push ((Real) fbS[0] * a + (Real) 1e-20);              // every repeat is fb times the one before
                const Real af = filt (0, a);
                const double pa = -tgt.width, pb = tgt.width;                // -1 = left .. +1 = right
                const double aa = (pa + 1.0) * 0.25 * kPi, ab = (pb + 1.0) * 0.25 * kPi;
                l = af * (Real) std::cos (aa) + b * (Real) std::cos (ab);
                r = af * (Real) std::sin (aa) + b * (Real) std::sin (ab);
            }
            outL[i] = l * (Real) fx;
            outR[i] = r * (Real) fx;
        }
    }
    double tailSeconds() const override { return 4.2 + 0.5; }

private:
    inline Real filt (int k, Real x) { if (hcOn) x = hc[k].process (x); if (lcOn) x = lc[k].process (x); return detail::flush (x); }

    double sr = 48000.0, kT = 0.001, kG = 0.001;
    int mode = Delay1;
    detail::Ring ring[4];
    detail::Biquad hc[4], lc[4];
    bool hcOn = false, lcOn = false, first = true;
    double curHc = -1, curLc = -1;
    struct Targets { double t[2] = { 375, 750 }, offs = 0, fb[2] = { 0.3, 0.2 }, lv[2] = { 1, 1 }, pan[2] = { 0, 0 }, width = 1, fx = 1; } tgt;
    double curT[4] = { 18000, 18000, 36000, 36000 }, lv[2] = { 1, 1 }, fbS[2] = { 0.3, 0.2 }, fx = 1;
};

// -----------------------------------------------------------------------------------------------------
//  Chorus and Flanger, Classic (2 voices) and 4-Voice
// -----------------------------------------------------------------------------------------------------
class ModFx : public FxBase
{
public:
    void prepare (double sampleRate) override
    {
        sr = sampleRate;
        for (int c = 0; c < 2; ++c) for (int s = 0; s < 2; ++s) ring[c][s].init ((size_t) (0.125 * sr));
        kG = detail::smoothCoef (0.015, sr);
        reset();
    }
    void reset() override
    {
        for (auto& c : ring) for (auto& r : c) r.clear();
        for (int c = 0; c < 2; ++c) for (int s = 0; s < 2; ++s) fbState[c][s] = 0;
        initPhase();
        first = true;
    }
    void configure (int fx) override { mode = fx; initPhase(); }

    void set (const View& v, const Tempo& t) override
    {
        double hz = detail::clampd (v.get (Speed, 0.8), 0.05, 19.2);
        if (t.periodMs > 0.0) hz = detail::clampd (1000.0 / t.periodMs, 0.05, 19.2);
        tgt.hz = hz;
        tgt.depth = detail::clampd (v.get (Depth, 50), 0, 100) * 0.01;
        tgt.delay = detail::clampd (v.get (DelayMs, mode == FlangeClassic ? 5 : 10), 0, 100);
        tgt.fb = detail::clampd (v.get (FB1, 0), -100, 100) * 0.0095;
        tgt.fx = detail::clampd (v.get (FxLevel, 100), 0, 100) * 0.01;
        if (first) { hzS = tgt.hz; depthS = tgt.depth; delayS = tgt.delay; fbS = tgt.fb; fx = tgt.fx; first = false; }
        updateRate();
    }

    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n) override
    {
        const bool chorus = (mode == ChorusClassic || mode == Chorus4), four = (mode == Chorus4 || mode == Flange4);
        for (int i = 0; i < n; ++i)
        {
            const double k = kG * 0.25;
            hzS += (tgt.hz - hzS) * k;  depthS += (tgt.depth - depthS) * k;  delayS += (tgt.delay - delayS) * k;
            fbS += (tgt.fb - fbS) * k;  fx += (tgt.fx - fx) * kG;
            if ((++cnt & 63) == 0) updateRate();
            const Real x[2] = { inL[i], inR[i] };
            double lfo[4];
            for (int j = 0; j < 4; ++j) lfo[j] = ph[j].step();
            Real o[2] = { 0, 0 };
            for (int c = 0; c < 2; ++c)
            {
                if (chorus)
                {
                    const double base = std::max (delayS, 0.3) * (four ? 1.0 : 1.0);
                    const double exc = depthS * std::min (0.45 * base, 6.0);
                    // voice A
                    const double dA = (four ? 8.5 : base) + (four ? depthS * 3.4 : exc) * lfo[c];
                    Real y = ring[c][0].cubic (std::max (dA * 0.001 * sr, 2.5));
                    if (four)
                    {
                        const double dB = 12.8 + depthS * 4.6 * lfo[c + 2];
                        y = (y + ring[c][0].cubic (std::max (dB * 0.001 * sr, 2.5))) * (Real) 0.70710678;
                    }
                    ring[c][0].push (x[c]);
                    o[c] = y;
                }
                else
                {
                    if (! four)
                    {
                        const double base = std::max (delayS, 0.15);
                        const double exc = depthS * std::min (0.85 * base, 12.0);
                        const double d = base + exc * lfo[c];
                        const Real y = ring[c][0].cubic (std::max (d * 0.001 * sr, 2.5));
                        ring[c][0].push (x[c] + (Real) fbS * fbState[c][0]);
                        fbState[c][0] = detail::flush (y);
                        o[c] = y;
                    }
                    else   // two serial blocks, the second with a reversed LFO and a fixed, longer delay
                    {
                        const double d1 = 2.6 + depthS * 2.2 * lfo[c], d2 = 4.4 - depthS * 3.0 * lfo[c + 2];
                        const Real y1 = ring[c][0].cubic (std::max (d1 * 0.001 * sr, 2.5));
                        ring[c][0].push (x[c] + (Real) (fbS * 0.7) * fbState[c][0]);
                        fbState[c][0] = detail::flush (y1);
                        const Real y2 = ring[c][1].cubic (std::max (d2 * 0.001 * sr, 2.5));
                        ring[c][1].push (y1 + (Real) (fbS * 0.7) * fbState[c][1]);
                        fbState[c][1] = detail::flush (y2);
                        o[c] = y2 * (Real) 0.8;
                    }
                }
            }
            outL[i] = o[0] * (Real) fx;
            outR[i] = o[1] * (Real) fx;
        }
    }
    double tailSeconds() const override { return 0.5; }

private:
    void initPhase() { for (int j = 0; j < 4; ++j) ph[j].setPhase ((double) j * kPi * 0.5 + (j >= 2 ? kPi * 0.0 : 0.0)); }
    void updateRate() { for (int j = 0; j < 4; ++j) { ph[j].setRate (hzS, sr); if ((cnt & 4095) == 0) ph[j].renorm(); } }

    double sr = 48000.0, kG = 0.001;
    int mode = ChorusClassic;
    detail::Ring ring[2][2];
    Real fbState[2][2] = {};
    detail::Phasor ph[4];
    struct Targets { double hz = 0.8, depth = 0.5, delay = 10, fb = 0, fx = 1; } tgt;
    double hzS = 0.8, depthS = 0.5, delayS = 10, fbS = 0, fx = 1;
    unsigned cnt = 0;
    bool first = true;
};

// -----------------------------------------------------------------------------------------------------
//  Pitch Detune (+-50 cent) and Pitch Shift (+-1200 cent): two fixed voices with level, pan and delay
// -----------------------------------------------------------------------------------------------------
class PitchFx : public FxBase
{
public:
    void prepare (double sampleRate) override
    {
        sr = sampleRate;
        ring.init ((size_t) (0.34 * sr));
        kG = detail::smoothCoef (0.015, sr);
        corrLen = (int) (0.008 * sr);
        searchMax = (int) (0.005 * sr);
        reset();
    }
    void reset() override { ring.clear(); for (auto& v : voice) { v.phase = 0.0; v.adj[0] = v.adj[1] = 0; } first = true; }
    void configure (int fx) override { mode = fx; }

    void set (const View& v, const Tempo&) override
    {
        const double lim = mode == PitchDetune ? 50.0 : 1200.0;
        const Id pid[2] = { Pitch1, Pitch2 }, lid[2] = { Lvl1, Lvl2 }, nid[2] = { Pan1, Pan2 }, did[2] = { Dly1, Dly2 };
        for (int k = 0; k < 2; ++k)
        {
            const double cents = detail::clampd (v.get (pid[k], 0), -lim, lim);
            tgt.ratio[k] = std::pow (2.0, cents / 1200.0);
            const double lv = v.get (lid[k], 0);
            tgt.lv[k] = lv <= -99.5 ? 0.0 : detail::dbToGain (lv);
            tgt.pan[k] = v.get (nid[k], 0);
            tgt.dly[k] = detail::clampd (v.get (did[k], 0), 0, 100) * 0.001 * sr;
            tgt.win[k] = (std::fabs (cents) < 100.0 ? 0.070 : 0.050) * sr;
        }
        tgt.fx = detail::clampd (v.get (FxLevel, 100), 0, 100) * 0.01;
        if (first) { for (int k = 0; k < 2; ++k) { lv[k] = tgt.lv[k]; dly[k] = tgt.dly[k]; win[k] = tgt.win[k]; } fx = tgt.fx; first = false; }
    }

    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n) override
    {
        for (int i = 0; i < n; ++i)
        {
            fx += (tgt.fx - fx) * kG;
            const Real m = (inL[i] + inR[i]) * (Real) 0.5;
            ring.push (m);
            Real l = 0, r = 0;
            for (int k = 0; k < 2; ++k)
            {
                lv[k] += (tgt.lv[k] - lv[k]) * kG;
                dly[k] += (tgt.dly[k] - dly[k]) * 0.0005;
                win[k] = tgt.win[k];
                if (lv[k] < 1e-6) continue;
                auto& v = voice[k];
                const double old1 = v.phase;
                v.phase += (1.0 - tgt.ratio[k]) / win[k];                       // per sample, in window fractions
                v.phase -= std::floor (v.phase);
                const double p[2] = { v.phase, v.phase + 0.5 - std::floor (v.phase + 0.5) };
                const double o2 = old1 + 0.5 - std::floor (old1 + 0.5);
                if (std::fabs (p[0] - old1) > 0.5) realign (v, 0, p, k);       // a head has just wrapped (its weight is zero): align it
                if (std::fabs (p[1] - o2) > 0.5) realign (v, 1, p, k);
                Real y = 0;
                for (int h = 0; h < 2; ++h)
                {
                    const double d = p[h] * win[k] + dly[k] + 3.0 + v.adj[h];
                    const double w = std::sin (kPi * p[h]);
                    y += (Real) (w * w) * ring.cubic (std::max (d, 2.5));
                }
                const double a = (tgt.pan[k] + 50.0) * 0.01 * 0.5 * kPi;
                l += y * (Real) (lv[k] * std::cos (a));
                r += y * (Real) (lv[k] * std::sin (a));
            }
            outL[i] = l * (Real) fx;
            outR[i] = r * (Real) fx;
        }
    }
    double tailSeconds() const override { return 0.4; }

private:
    struct Voice { double phase = 0.0; double adj[2] = { 0, 0 }; } voice[2];

    // The head that just wrapped is moved by up to +-5 ms to the position where the recent past of the signal best matches
    // the other head (normalised cross-correlation).  The two crossfaded signals are then in phase and a held note does not
    // beat or warble; it costs nothing between wraps.
    void realign (Voice& v, int h, const double* p, int k)
    {
        const int o = 1 - h;
        const double dOther = p[o] * win[k] + dly[k] + 3.0 + v.adj[o];
        const double dBase = p[h] * win[k] + dly[k] + 3.0;
        const int L = corrLen, S = searchMax;
        if (dOther + L + 2 >= (double) ring.b.size() - 8) return;
        const int d0 = (int) std::lround (dOther);
        double eA = 0;
        for (int j = 0; j < L; ++j) { const double a = (double) ring.at ((size_t) (d0 + j)); eA += a * a; }
        if (eA < 1e-12) { v.adj[h] = 0; return; }
        double best = -2.0; int bestT = 0;
        const int base = (int) std::lround (dBase);
        for (int t = -S; t <= S; ++t)
        {
            const int dn = base + t;
            if (dn < 3 || dn + L + 2 >= (int) ring.b.size() - 8) continue;
            double c = 0, eB = 0;
            for (int j = 0; j < L; ++j) { const double a = (double) ring.at ((size_t) (d0 + j)), b = (double) ring.at ((size_t) (dn + j)); c += a * b; eB += b * b; }
            const double nc = c / std::sqrt (eA * eB + 1e-18);
            if (nc > best) { best = nc; bestT = t; }
        }
        v.adj[h] = (double) bestT;
    }

    double sr = 48000.0, kG = 0.001;
    int mode = PitchDetune, corrLen = 384, searchMax = 240;
    detail::Ring ring;
    struct Targets { double ratio[2] = { 1, 1 }, lv[2] = { 1, 1 }, pan[2] = { -50, 50 }, dly[2] = { 0, 0 }, win[2] = { 3000, 3000 }, fx = 1; } tgt;
    double lv[2] = { 1, 1 }, dly[2] = { 0, 0 }, win[2] = { 3000, 3000 }, fx = 1;
    bool first = true;
};

// -----------------------------------------------------------------------------------------------------
//  Parametric EQ: low shelf, three parametric bands, high shelf
// -----------------------------------------------------------------------------------------------------
class EqFx : public FxBase
{
public:
    void prepare (double sampleRate) override { sr = sampleRate; kG = detail::smoothCoef (0.015, sr); reset(); }
    void reset() override { for (auto& c : bq) for (auto& b : c) b.reset(); first = true; for (auto& v : cache) v = -1e9; }

    void set (const View& v, const Tempo&) override
    {
        double nv[16] = { v.get (LowFreq, 100), v.get (LowSlope, 6), v.get (LowGain, 0), v.get (F1, 250), v.get (BW1, 1), v.get (G1, 0),
                          v.get (F2, 1000), v.get (BW2, 1), v.get (G2, 0), v.get (F3, 4000), v.get (BW3, 1), v.get (G3, 0),
                          v.get (HighFreq, 8000), v.get (HighSlope, 6), v.get (HighGain, 0), 0 };
        bool changed = false;
        for (int i = 0; i < 15; ++i) if (nv[i] != cache[i]) { changed = true; cache[i] = nv[i]; }
        if (changed)
            for (int c = 0; c < 2; ++c)
            {
                bq[c][0].lowShelf (nv[0], nv[2], detail::clampd (nv[1] / 12.0, 0.25, 1.0), sr);
                bq[c][1].peaking (nv[3], nv[5], nv[4], sr);
                bq[c][2].peaking (nv[6], nv[8], nv[7], sr);
                bq[c][3].peaking (nv[9], nv[11], nv[10], sr);
                bq[c][4].highShelf (nv[12], nv[14], detail::clampd (nv[13] / 12.0, 0.25, 1.0), sr);
            }
        tgt = detail::clampd (v.get (FxLevel, 100), 0, 100) * 0.01;
        if (first) { fx = tgt; first = false; }
    }

    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n) override
    {
        for (int i = 0; i < n; ++i)
        {
            fx += (tgt - fx) * kG;
            Real l = inL[i], r = inR[i];
            for (int b = 0; b < 5; ++b) { l = bq[0][b].process (l); r = bq[1][b].process (r); }
            outL[i] = l * (Real) fx;  outR[i] = r * (Real) fx;
        }
    }

private:
    double sr = 48000.0, kG = 0.001, tgt = 1, fx = 1, cache[16] = {};
    detail::Biquad bq[2][5];
    bool first = true;
};

// -----------------------------------------------------------------------------------------------------
//  Dynamics: Compressor, Limiter, Gate / Expander, De-esser.  Stereo linked detection.
// -----------------------------------------------------------------------------------------------------
class DynFx : public FxBase
{
public:
    void prepare (double sampleRate) override { sr = sampleRate; kG = detail::smoothCoef (0.015, sr); reset(); }
    void reset() override { env = 0; gr = 0; for (auto& b : bp) b.reset(); first = true; }
    void configure (int fx) override { mode = fx; }

    void set (const View& v, const Tempo&) override
    {
        thr = detail::clampd (v.get (Threshold, -20), -60, 0);
        ratio = detail::clampd (v.get (Ratio, 4), 1, 100);
        if (ratio > 98.0) ratio = 1e6;                              // "inf:1"
        hard = v.get (Knee, 0) > 0.5;
        const double att = v.get (Attack, mode == Gate ? 5 : (mode == DeEsser ? 2 : 0.5)), rel = v.get (Release, mode == Compressor ? 40 : 200);
        if (mode == Compressor) { relRate = detail::clampd (rel, 10, 100) / sr; aAtt = detail::smoothCoef (0.003, sr); }
        else { aAtt = detail::smoothCoef (att * 0.001 / 2.2, sr); aRel = detail::smoothCoef (rel * 0.001 / 2.2, sr); }
        makeup = detail::dbToGain (detail::clampd (v.get (MakeGain, 0), -100, 30));
        if (mode == DeEsser)
        {
            const double f = detail::clampd (v.get (Freq, 6500), 1000, 20000);
            if (std::fabs (f - curF) > 1e-6) { for (auto& b : bp) b.bandpass (std::min (f, sr * 0.45), 1.3, sr); curF = f; }
            const double db = detail::clampd (v.get (FxLevel, 0), -100, 0);
            tgtFx = db <= -99.5 ? 0.0 : detail::dbToGain (db);
        }
        else tgtFx = detail::clampd (v.get (FxLevel, 100), 0, 100) * 0.01;
        envRel = std::exp (-1.0 / (sr * (mode == Compressor ? 0.040 : 0.010)));
        if (first) { fx = tgtFx; first = false; }
    }

    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n) override
    {
        for (int i = 0; i < n; ++i)
        {
            fx += (tgtFx - fx) * kG;
            const Real l = inL[i], r = inR[i];
            Real sl = l, sr_ = r;                                          // detector input
            if (mode == DeEsser) { sl = bp[0].process (l); sr_ = bp[1].process (r); }
            const double a = std::max (std::fabs ((double) sl), std::fabs ((double) sr_));
            env = a > env ? a : a + (env - a) * envRel;
            env = detail::flush ((Real) env);
            const double lvl = detail::gainToDb (env);
            double target = 0.0;
            if (mode == Gate)
            {
                if (lvl < thr && ratio > 1.001) target = std::max (-(thr - lvl) * (ratio - 1.0), -90.0);
            }
            else
            {
                const double over = lvl - thr, slope = 1.0 / ratio - 1.0;
                if (hard || mode == Limiter || mode == DeEsser) { if (over > 0) target = slope * over; }
                else
                {
                    const double W = 8.0;
                    if (2.0 * over > W) target = slope * over;
                    else if (2.0 * over > -W) target = slope * (over + W * 0.5) * (over + W * 0.5) / (2.0 * W);
                }
            }
            if (mode == Compressor)
            {
                if (target < gr) gr += (target - gr) * aAtt;
                else gr = std::min (target, gr + relRate);
            }
            else if (mode == Gate)      // attack = closing speed, release = opening speed
            {
                if (target < gr) gr += (target - gr) * aAtt; else gr += (target - gr) * aRel;
            }
            else { if (target < gr) gr += (target - gr) * aAtt; else gr += (target - gr) * aRel; }
            const double g = detail::dbToGain (gr);
            if (mode == DeEsser)
            {
                outL[i] = (l - (Real) (1.0 - g) * sl) * (Real) fx;
                outR[i] = (r - (Real) (1.0 - g) * sr_) * (Real) fx;
            }
            else
            {
                const Real gg = (Real) (g * (mode == Gate ? 1.0 : makeup) * fx);
                outL[i] = l * gg;  outR[i] = r * gg;
            }
        }
    }
    double gainReductionDb() const override { return gr; }

private:
    double sr = 48000.0, kG = 0.001, curF = -1;
    int mode = Compressor;
    double thr = -20, ratio = 4, aAtt = 0.01, aRel = 0.001, relRate = 0.0001, makeup = 1, tgtFx = 1, fx = 1, env = 0, envRel = 0.99, gr = 0;
    bool hard = false, first = true;
    detail::Biquad bp[2];
};

// -----------------------------------------------------------------------------------------------------
//  Tremolo (Hard: squarer wave, Soft: sine) - identical level change in both channels
// -----------------------------------------------------------------------------------------------------
class TremoloFx : public FxBase
{
public:
    void prepare (double sampleRate) override { sr = sampleRate; kG = detail::smoothCoef (0.015, sr); reset(); }
    void reset() override { ph.setPhase (-kPi * 0.5); first = true; }
    void configure (int fx) override { mode = fx; }
    void set (const View& v, const Tempo& t) override
    {
        double hz = detail::clampd (v.get (Speed, 4), 0.05, 19.2);
        if (t.periodMs > 0.0) hz = detail::clampd (1000.0 / t.periodMs, 0.05, 19.2);
        tgtHz = hz;  tgtDepth = detail::clampd (v.get (Depth, 50), 0, 100) * 0.01;  tgtFx = detail::clampd (v.get (FxLevel, 100), 0, 100) * 0.01;
        if (first) { hzS = tgtHz; depth = tgtDepth; fx = tgtFx; first = false; }
        ph.setRate (hzS, sr);
    }
    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n) override
    {
        static const double th4 = std::tanh (4.0);
        for (int i = 0; i < n; ++i)
        {
            hzS += (tgtHz - hzS) * kG * 0.1;  depth += (tgtDepth - depth) * kG;  fx += (tgtFx - fx) * kG;
            if ((++cnt & 31) == 0) { ph.setRate (hzS, sr); if ((cnt & 8191) == 0) ph.renorm(); }
            const double s = ph.step();
            const double m = mode == TremoloHard ? 0.5 + 0.5 * std::tanh (4.0 * s) / th4 : 0.5 + 0.5 * s;      // 0 .. 1
            const Real g = (Real) ((1.0 - depth + depth * m) * fx);
            outL[i] = inL[i] * g;  outR[i] = inR[i] * g;
        }
    }
private:
    double sr = 48000.0, kG = 0.001, hzS = 4, tgtHz = 4, depth = 0.5, tgtDepth = 0.5, fx = 1, tgtFx = 1;
    int mode = TremoloSoft;
    detail::Phasor ph;
    unsigned cnt = 0;
    bool first = true;
};

// -----------------------------------------------------------------------------------------------------
//  Phaser: Vintage (4 all-pass stages) and Smooth (12 all-pass stages).  Output is the all-pass signal;
//  the notches appear when it is mixed with the dry signal.
// -----------------------------------------------------------------------------------------------------
class PhaserFx : public FxBase
{
public:
    void prepare (double sampleRate) override { sr = sampleRate; kG = detail::smoothCoef (0.015, sr); reset(); }
    void reset() override { for (auto& c : ap) for (auto& a : c) a.reset(); fbS[0] = fbS[1] = 0; ph[0].setPhase (0); ph[1].setPhase (kPi / 3.0); first = true; }
    void configure (int fx) override { mode = fx; }
    void set (const View& v, const Tempo& t) override
    {
        double hz = detail::clampd (v.get (Speed, 0.5), 0.05, 19.2);
        if (t.periodMs > 0.0) hz = detail::clampd (1000.0 / t.periodMs, 0.05, 19.2);
        tgtHz = hz;  tgtDepth = detail::clampd (v.get (Depth, 60), 0, 100) * 0.01;
        tgtFb = detail::clampd (v.get (FB1, 40), -100, 100) * 0.009;
        tgtFx = detail::clampd (v.get (FxLevel, 100), 0, 100) * 0.01;
        const int range = (int) std::lround (v.get (Range, 0));
        if (mode == PhaserVintage) { centre = range == 0 ? 320.0 : 1300.0; span = 3.0; }
        else                       { centre = range == 0 ? 300.0 : 2600.0; span = 3.6; }
        if (first) { hzS = tgtHz; depth = tgtDepth; fb = tgtFb; fx = tgtFx; first = false; }
        for (auto& p : ph) p.setRate (hzS, sr);
    }
    void process (const Real* inL, const Real* inR, Real* outL, Real* outR, int n) override
    {
        const int stages = mode == PhaserVintage ? 4 : 12;
        for (int i = 0; i < n; ++i)
        {
            hzS += (tgtHz - hzS) * kG * 0.1;  depth += (tgtDepth - depth) * kG;  fb += (tgtFb - fb) * kG;  fx += (tgtFx - fx) * kG;
            if ((++cnt & 31) == 0) { for (auto& p : ph) p.setRate (hzS, sr); if ((cnt & 8191) == 0) for (auto& p : ph) p.renorm(); }
            const Real in[2] = { inL[i], inR[i] };
            Real out[2];
            for (int c = 0; c < 2; ++c)
            {
                const double lfo = ph[c].step();
                const double f = std::min (centre * std::pow (2.0, lfo * depth * span * 0.5), sr * 0.45);
                const double t = std::tan (kPi * f / sr);
                const Real a = (Real) ((1.0 - t) / (1.0 + t));
                Real y = in[c] + (Real) fb * fbS[c];
                for (int s = 0; s < stages; ++s) y = ap[c][s].process (y, a);
                fbS[c] = detail::flush (y);
                out[c] = y;
            }
            outL[i] = out[0] * (Real) fx;  outR[i] = out[1] * (Real) fx;
        }
    }
    double tailSeconds() const override { return 0.5; }
private:
    double sr = 48000.0, kG = 0.001, hzS = 0.5, tgtHz = 0.5, depth = 0.6, tgtDepth = 0.6, fb = 0.4, tgtFb = 0.4, fx = 1, tgtFx = 1, centre = 320, span = 3;
    int mode = PhaserVintage;
    detail::AP1 ap[2][12];
    Real fbS[2] = {};
    detail::Phasor ph[2];
    unsigned cnt = 0;
    bool first = true;
};
} // namespace mone
