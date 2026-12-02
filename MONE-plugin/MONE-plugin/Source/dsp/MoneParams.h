// =====================================================================================================
//  MoneParams.h  -  every effect type and every parameter of the TC Electronic M-ONE XL, with the
//  names and ranges printed in its manual (pages 18-37), plus the routings and the tap subdivisions.
//  Pure data: used by the engine, the preset table, the tests and the plugin's user interface.
// =====================================================================================================
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace mone
{
enum Fx : int
{
    FxOff = 0,
    Hall, Room, SmallRoom, Plate1, Plate2, Spring, Live, Ambience,          // reverbs
    Delay1, Delay2, PingPong,                                              // delays
    ChorusClassic, Chorus4, FlangeClassic, Flange4,                        // chorus / flange
    PitchDetune, PitchShift,                                               // pitch
    ParamEQ, Compressor, Limiter, Gate, DeEsser,                           // EQ and dynamics
    TremoloHard, TremoloSoft, PhaserVintage, PhaserSmooth,                 // tremolo / phaser
    NumFx
};

enum Routing : int { DualSR = 0, Parallel, ParSerial, Serial, StereoLinked, DualMono, NumRoutings };

// meaning of a parameter slot (the same id can sit in different slots of different effects)
enum Id : int
{
    Decay, Predelay, Size, HighCut, HighColor, LowColor, ReflectLvl, ReverbLvl, ModMode, ModSpeed, ModDepth, FxLevel,
    Time1, Time2, Offset, FB1, FB2, Lvl1, Lvl2, Pan1, Pan2, LowCut, Width,
    Speed, Depth, DelayMs, Pitch1, Pitch2, Dly1, Dly2,
    LowFreq, LowSlope, LowGain, F1, BW1, G1, F2, BW2, G2, F3, BW3, G3, HighFreq, HighSlope, HighGain,
    Threshold, Ratio, Knee, Attack, Release, MakeGain, Freq, Range,
    NumIds
};

enum Curve : int { Lin = 0, Log, Choice, PanC };     // PanC: -50 (50L) .. +50 (50R)

constexpr int MaxParams = 16;

struct PDef
{
    Id id;
    const char* name;
    const char* unit;
    double lo, hi, def;
    Curve curve;
    const char* choices;      // '|' separated (Choice only)
};

struct FxInfo
{
    const char* name;         // as in the manual
    const char* tag;          // the front panel's algo indicator: Rev, Dly, Cho, Fla, Pit, EQ, Dyn, Trm, Pha
    int n = 0;
    PDef p[MaxParams];
    bool xlOnly = false;
    int slotOf (Id id) const { for (int i = 0; i < n; ++i) if (p[i].id == id) return i; return -1; }
};

namespace tables
{
inline PDef mk (Id id, const char* name, const char* unit, double lo, double hi, double def, Curve c = Lin, const char* ch = nullptr)
{
    return PDef { id, name, unit, lo, hi, def, c, ch };
}
inline void add (FxInfo& f, const PDef& d) { f.p[f.n++] = d; }

inline void reverbCommon (FxInfo& f, double maxDecay, double defDecay, bool hasSize, int modKind)
{
    add (f, mk (Decay, "Decay", "s", 0.02, maxDecay, defDecay, Log));
    add (f, mk (Predelay, "Predelay", "ms", 0, 100, 10));
    if (hasSize) add (f, mk (Size, "Size", "", 0, 3, 1, Choice, "Small|Medium|Large|XL"));
    add (f, mk (HighCut, "High Cut", "Hz", 501.2, 20000, 20000, Log));
    add (f, mk (HighColor, "High Color", "", -50, 50, 0));
    add (f, mk (LowColor, "Low Color", "", -50, 50, 0));
    if (hasSize)
    {
        add (f, mk (ReflectLvl, "Reflect Level", "dB", -100, 0, -6));
        add (f, mk (ReverbLvl, "Reverb Level", "dB", -100, 0, 0));
    }
    // modKind: 0 none (Spring), 1 speed+depth only (Plate 1, Live), 2 Off/On (+ speed, depth), 3 Off/Smooth/Vintage (Hall)
    if (modKind == 2) add (f, mk (ModMode, "Mod", "", 0, 1, 1, Choice, "Off|On"));
    if (modKind == 3) add (f, mk (ModMode, "Mod Type", "", 0, 2, 1, Choice, "Off|Smooth|Vintage"));
    if (modKind >= 1)
    {
        add (f, mk (ModSpeed, "Mod Speed", "", -25, 25, 0));
        add (f, mk (ModDepth, "Mod Depth", "", -25, 25, 0));
    }
    add (f, mk (FxLevel, "FX Level", "%", 0, 100, 100));
}

inline const std::vector<FxInfo>& all()
{
    static const std::vector<FxInfo> t = []
    {
        std::vector<FxInfo> v ((size_t) NumFx);
        auto& O = v[FxOff];  O.name = "Off";  O.tag = "---";

        auto rv = [&] (Fx fx, const char* name, double maxDecay, double defDecay, int modKind, bool xl = false)
        {
            auto& f = v[fx];  f.name = name;  f.tag = "Rev";  f.xlOnly = xl;
            reverbCommon (f, maxDecay, defDecay, true, modKind);
        };
        rv (Hall, "Hall", 20.0, 2.4, 3);
        rv (Room, "Room", 2.5, 0.9, 2);
        rv (SmallRoom, "Small Room", 2.5, 0.5, 2, true);
        rv (Plate1, "Plate 1", 20.0, 1.8, 1);
        rv (Plate2, "Plate 2", 20.0, 1.8, 2);
        rv (Live, "Live", 20.0, 1.6, 1);
        rv (Ambience, "Ambience", 2.5, 0.6, 2);
        { auto& f = v[Spring]; f.name = "Spring"; f.tag = "Rev"; reverbCommon (f, 20.0, 2.0, false, 0); }

        { auto& f = v[Delay1]; f.name = "Delay One Tap"; f.tag = "Dly";
          add (f, mk (Time1, "Delay Time", "ms", 0, 4000, 375));
          add (f, mk (FB1, "Feedback", "%", -100, 100, 30));
          add (f, mk (Pan1, "Pan", "", -50, 50, 0, PanC));
          add (f, mk (HighCut, "High Cut", "Hz", 500, 20000, 8000, Log));
          add (f, mk (LowCut, "Low Cut", "Hz", 19.9, 2000, 19.9, Log));
          add (f, mk (FxLevel, "FX Level", "%", 0, 100, 100)); }
        { auto& f = v[Delay2]; f.name = "Delay Two Tap"; f.tag = "Dly";
          add (f, mk (Time1, "Delay Time 1", "ms", 0, 4000, 375));
          add (f, mk (Time2, "Delay Time 2", "ms", 0, 4000, 750));
          add (f, mk (Offset, "Offset", "ms", 0, 200, 0));
          add (f, mk (FB1, "Feedback 1", "%", -100, 100, 20));
          add (f, mk (FB2, "Feedback 2", "%", -100, 100, 20));
          add (f, mk (Lvl1, "Level 1", "dB", -100, 0, 0));
          add (f, mk (Lvl2, "Level 2", "dB", -100, 0, -3));
          add (f, mk (Pan1, "Pan 1", "", -50, 50, -35, PanC));
          add (f, mk (Pan2, "Pan 2", "", -50, 50, 35, PanC));
          add (f, mk (HighCut, "High Cut", "Hz", 500, 20000, 8000, Log));
          add (f, mk (LowCut, "Low Cut", "Hz", 19.9, 2000, 19.9, Log));
          add (f, mk (FxLevel, "FX Level", "%", 0, 100, 100)); }
        { auto& f = v[PingPong]; f.name = "Delay PingPong"; f.tag = "Dly"; f.xlOnly = true;
          add (f, mk (Time1, "Delay Time", "ms", 0, 1800, 375));
          add (f, mk (FB1, "Feedback", "%", 0, 100, 40));
          add (f, mk (Width, "Width", "%", -100, 100, 100));
          add (f, mk (HighCut, "FB Hi Cut", "Hz", 2000, 20000, 8000, Log));
          add (f, mk (LowCut, "FB Lo Cut", "Hz", 19.95, 2000, 19.95, Log));
          add (f, mk (FxLevel, "FX Level", "%", 0, 100, 100)); }

        auto speedDepth = [&] (FxInfo& f) {
            add (f, mk (Speed, "Speed", "Hz", 0.05, 19.2, 0.8, Log));
            add (f, mk (Depth, "Depth", "%", 0, 100, 50)); };
        { auto& f = v[ChorusClassic]; f.name = "Chorus Classic"; f.tag = "Cho"; speedDepth (f);
          add (f, mk (DelayMs, "Delay", "ms", 0, 100, 10));
          add (f, mk (FxLevel, "FX Lev", "%", 0, 100, 100)); }
        { auto& f = v[Chorus4]; f.name = "Chorus 4-Voice"; f.tag = "Cho"; speedDepth (f);
          add (f, mk (FxLevel, "FX Lev", "%", 0, 100, 100)); }
        { auto& f = v[FlangeClassic]; f.name = "Flange Classic"; f.tag = "Fla"; speedDepth (f);
          add (f, mk (FB1, "Feedback", "%", -100, 100, 50));
          add (f, mk (DelayMs, "Delay", "ms", 0, 100, 5));
          add (f, mk (FxLevel, "FX Lev", "%", 0, 100, 100)); }
        { auto& f = v[Flange4]; f.name = "Flange 4-Voice"; f.tag = "Fla"; speedDepth (f);
          add (f, mk (FB1, "Feedback", "%", -100, 100, 50));
          add (f, mk (FxLevel, "FX Lev", "%", 0, 100, 100)); }

        auto pitch = [&] (Fx fx, const char* name, double lim, double d1, double d2)
        {
            auto& f = v[fx];  f.name = name;  f.tag = "Pit";
            add (f, mk (Pitch1, "Pitch 1", "cent", -lim, lim, d1));
            add (f, mk (Lvl1, "Level 1", "dB", -100, 0, 0));
            add (f, mk (Pan1, "Pan 1", "", -50, 50, -50, PanC));
            add (f, mk (Dly1, "Delay 1", "ms", 0, 100, 0));
            add (f, mk (Pitch2, "Pitch 2", "cent", -lim, lim, d2));
            add (f, mk (Lvl2, "Level 2", "dB", -100, 0, 0));
            add (f, mk (Pan2, "Pan 2", "", -50, 50, 50, PanC));
            add (f, mk (Dly2, "Delay 2", "ms", 0, 100, 0));
            add (f, mk (FxLevel, "FX Level", "%", 0, 100, 100));
        };
        pitch (PitchDetune, "Pitch Detune", 50, -7, 7);
        pitch (PitchShift, "Pitch Shift", 1200, 700, -1200);

        { auto& f = v[ParamEQ]; f.name = "Parametric EQ"; f.tag = "EQ";
          add (f, mk (LowFreq, "Low Freq", "Hz", 19.95, 5010, 100, Log));
          add (f, mk (LowSlope, "Low Slope", "dB/oct", 3, 12, 6));
          add (f, mk (LowGain, "Low Gain", "dB", -12, 12, 0));
          add (f, mk (F1, "Freq 1", "Hz", 19.95, 20000, 250, Log));
          add (f, mk (BW1, "BndWdth 1", "oct", 0.1, 4, 1));
          add (f, mk (G1, "Gain 1", "dB", -12, 12, 0));
          add (f, mk (F2, "Freq 2", "Hz", 19.95, 20000, 1000, Log));
          add (f, mk (BW2, "BndWdth 2", "oct", 0.1, 4, 1));
          add (f, mk (G2, "Gain 2", "dB", -12, 12, 0));
          add (f, mk (F3, "Freq 3", "Hz", 19.95, 20000, 4000, Log));
          add (f, mk (BW3, "BndWdth 3", "oct", 0.1, 4, 1));
          add (f, mk (G3, "Gain 3", "dB", -12, 12, 0));
          add (f, mk (HighFreq, "High Freq", "Hz", 501.2, 20000, 8000, Log));
          add (f, mk (HighSlope, "High Slope", "dB/oct", 3, 12, 6));
          add (f, mk (HighGain, "High Gain", "dB", -12, 12, 0));
          add (f, mk (FxLevel, "FX Level", "%", 0, 100, 100)); }

        { auto& f = v[Compressor]; f.name = "Compressor"; f.tag = "Dyn";
          add (f, mk (Threshold, "Threshold", "dB", -60, 0, -20));
          add (f, mk (Ratio, "Ratio", ":1", 1, 100, 4, Log));
          add (f, mk (Knee, "Knee Mode", "", 0, 1, 0, Choice, "Soft|Hard"));
          add (f, mk (Release, "Release", "dB/s", 10, 100, 40));
          add (f, mk (MakeGain, "Gain", "dB", -100, 30, 0));
          add (f, mk (FxLevel, "FX Level", "%", 0, 100, 100)); }
        { auto& f = v[Limiter]; f.name = "Limiter"; f.tag = "Dyn";
          add (f, mk (Threshold, "Threshold", "dB", -60, 0, -6));
          add (f, mk (Ratio, "Ratio", ":1", 1, 100, 100, Log));
          add (f, mk (Attack, "Attack", "ms", 0.3, 100, 0.5, Log));
          add (f, mk (Release, "Release", "ms", 20, 7000, 200, Log));
          add (f, mk (MakeGain, "Gain", "dB", -100, 30, 0));
          add (f, mk (FxLevel, "FX Level", "%", 0, 100, 100)); }
        { auto& f = v[Gate]; f.name = "Gate / Expander"; f.tag = "Dyn";
          add (f, mk (Threshold, "Threshold", "dB", -60, 0, -45));
          add (f, mk (Ratio, "Ratio", ":1", 1, 100, 100, Log));
          add (f, mk (Attack, "Attack", "ms", 0.5, 100, 5, Log));
          add (f, mk (Release, "Release", "ms", 20, 7000, 250, Log));
          add (f, mk (FxLevel, "FX Lev", "%", 0, 100, 100)); }
        { auto& f = v[DeEsser]; f.name = "De-esser"; f.tag = "Dyn";
          add (f, mk (Threshold, "Threshold", "dB", -60, 0, -24));
          add (f, mk (Ratio, "Ratio", ":1", 1, 100, 4, Log));
          add (f, mk (Freq, "Frequency", "Hz", 1000, 20000, 6500, Log));
          add (f, mk (Attack, "Attack", "ms", 0.5, 50, 2, Log));
          add (f, mk (Release, "Release", "ms", 20, 7000, 80, Log));
          add (f, mk (FxLevel, "FX Lev", "dB", -100, 0, 0)); }

        auto trem = [&] (Fx fx, const char* name)
        {
            auto& f = v[fx];  f.name = name;  f.tag = "Trm";  speedDepth (f);
            add (f, mk (FxLevel, "FX Lev", "%", 0, 100, 100));
        };
        trem (TremoloHard, "Tremolo Hard");
        trem (TremoloSoft, "Tremolo Soft");
        { auto& f = v[PhaserVintage]; f.name = "Phaser Vintage"; f.tag = "Pha"; speedDepth (f);
          add (f, mk (Range, "Range", "", 0, 1, 0, Choice, "Low|Mid"));
          add (f, mk (FB1, "Feedback", "%", -100, 100, 40));
          add (f, mk (FxLevel, "FX Lev", "%", 0, 100, 100)); }
        { auto& f = v[PhaserSmooth]; f.name = "Phaser Smooth"; f.tag = "Pha"; speedDepth (f);
          add (f, mk (Range, "Range", "", 0, 1, 0, Choice, "Low|High"));
          add (f, mk (FB1, "Feedback", "%", -100, 100, 40));
          add (f, mk (FxLevel, "FX Lev", "%", 0, 100, 100)); }
        return v;
    }();
    return t;
}
} // namespace tables

inline const FxInfo& fxInfo (int fx) { return tables::all()[(size_t) (fx < 0 || fx >= NumFx ? 0 : fx)]; }

inline const char* routingName (int r)
{
    static const char* n[NumRoutings] = { "Dual Send/Return", "Parallel", "Parallel/Serial", "Serial", "Stereo Linked", "Dual Mono" };
    return n[r < 0 || r >= NumRoutings ? 0 : r];
}

// ---- tap tempo subdivisions (manual p.17) -----------------------------------------------------------------
constexpr int NumSubdiv = 17;
inline const char* subdivName (int i)
{
    static const char* n[NumSubdiv] = { "Ignored", "1", "1/2D", "1/2", "1/2T", "1/4D", "1/4", "1/4T", "1/8D", "1/8", "1/8T",
                                        "1/16D", "1/16", "1/16T", "1/32D", "1/32", "1/32T" };
    return n[i < 0 || i >= NumSubdiv ? 0 : i];
}
// length of the subdivision in quarter notes (0 = ignored)
inline double subdivQuarters (int i)
{
    static const double q[NumSubdiv] = { 0.0, 4.0, 3.0, 2.0, 4.0 / 3.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0,
                                         0.375, 0.25, 1.0 / 6.0, 0.1875, 0.125, 1.0 / 12.0 };
    return q[i < 0 || i >= NumSubdiv ? 0 : i];
}

// ---- value <-> text ---------------------------------------------------------------------------------------
inline double clampParam (const PDef& d, double v) { return v < d.lo ? d.lo : (v > d.hi ? d.hi : v); }

inline double toNorm (const PDef& d, double v)
{
    v = clampParam (d, v);
    if (d.curve == Log) return std::log (v / d.lo) / std::log (d.hi / d.lo);
    return (v - d.lo) / (d.hi - d.lo);
}
inline double fromNorm (const PDef& d, double n)
{
    n = n < 0 ? 0 : (n > 1 ? 1 : n);
    double v = d.curve == Log ? d.lo * std::pow (d.hi / d.lo, n) : d.lo + n * (d.hi - d.lo);
    if (d.curve == Choice) v = std::floor (v + 0.5);
    return v;
}
inline int choiceCount (const PDef& d) { return (int) (d.hi - d.lo + 0.5) + 1; }
inline std::string choiceName (const PDef& d, int i)
{
    if (! d.choices) return {};
    std::string s (d.choices);
    size_t pos = 0;
    for (int k = 0; k < i; ++k) { pos = s.find ('|', pos); if (pos == std::string::npos) return {}; ++pos; }
    const size_t e = s.find ('|', pos);
    return s.substr (pos, e == std::string::npos ? std::string::npos : e - pos);
}
inline std::string formatValue (const PDef& d, double v)
{
    char b[48];
    v = clampParam (d, v);
    if (d.curve == Choice) return choiceName (d, (int) (v + 0.5));
    if (d.curve == PanC) { const int p = (int) std::lround (v); if (p == 0) std::snprintf (b, sizeof b, "Center"); else std::snprintf (b, sizeof b, p < 0 ? "%dL" : "%dR", std::abs (p)); return b; }
    if (d.id == Ratio) { if (v <= 1.02) return "Off"; if (v >= 98.0) return "inf:1"; std::snprintf (b, sizeof b, "%.1f:1", v); return b; }
    if ((d.id == ReflectLvl || d.id == ReverbLvl) && v <= -99.5) return "-inf";
    const std::string u = d.unit;
    if (u == "Hz")   { if (v >= 1000) std::snprintf (b, sizeof b, "%.2f kHz", v / 1000.0); else std::snprintf (b, sizeof b, "%.1f Hz", v); return b; }
    if (u == "s")    { std::snprintf (b, sizeof b, "%.2f s", v); return b; }
    if (u == "ms")   { if (v >= 1000 && d.id != Predelay) std::snprintf (b, sizeof b, "%.2f s", v / 1000.0); else std::snprintf (b, sizeof b, "%.1f ms", v); return b; }
    if (u == "cent") { std::snprintf (b, sizeof b, "%+.0f cent", v); return b; }
    if (u == "dB" || u == "dB/s" || u == "dB/oct" || u == "oct") { std::snprintf (b, sizeof b, "%.1f %s", v, d.unit); return b; }
    if (u == "%")    { std::snprintf (b, sizeof b, "%.0f %%", v); return b; }
    if (d.id == HighColor || d.id == LowColor || d.id == ModSpeed || d.id == ModDepth) { std::snprintf (b, sizeof b, "%+.0f", v); return b; }
    std::snprintf (b, sizeof b, "%.2f", v);
    return b;
}
} // namespace mone
