#!/usr/bin/env python3
"""
gen_presets.py - writes Source/dsp/MonePresets.h: the 200 factory presets of the M-ONE XL.

The NAMES come from the manual's preset list (tools/xl_preset_names.txt, exactly as printed, typos included).
The VALUES are my own: the manual lists names only, not parameter values.  Each preset is built from
the manual's parameters with settings chosen to fit its name, so the structure (which algorithms, which routing)
is a reconstruction.  Edit the designs below and run:   python3 tools/gen_presets.py
Presets 101-200 are the standard M-ONE's list (they use no XL-only algorithm); 1-100 are the XL list.
"""
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
NAMES = [l.rstrip('\n') for l in open(os.path.join(HERE, 'xl_preset_names.txt'), encoding='utf-8')]
assert len(NAMES) == 200

# ---- builders: each returns (fx, {parameter id: value}) --------------------------------------------------
def rv(fx, dec, size=1, pre=12, refl=-6, rev=0, hc=20000, hic=0, loc=0, mod=None, spd=0, dep=0, fxl=100):
    d = dict(Decay=dec, Size=size, Predelay=pre, ReflectLvl=refl, ReverbLvl=rev, HighCut=hc, HighColor=hic, LowColor=loc, FxLevel=fxl)
    if mod is not None: d['ModMode'] = mod
    if spd: d['ModSpeed'] = spd
    if dep: d['ModDepth'] = dep
    return (fx, d)
def H(*a, **k):  return rv('Hall', *a, **k)
def R(*a, **k):  return rv('Room', *a, **k)
def SRm(*a, **k): return rv('SmallRoom', *a, **k)
def P1(*a, **k): return rv('Plate1', *a, **k)
def P2(*a, **k): return rv('Plate2', *a, **k)
def LV(*a, **k): return rv('Live', *a, **k)
def AM(*a, **k): return rv('Ambience', *a, **k)
def SP(dec, pre=0, hc=20000, hic=0, loc=0, fxl=100):
    return ('Spring', dict(Decay=dec, Predelay=pre, HighCut=hc, HighColor=hic, LowColor=loc, FxLevel=fxl))
def D1(t, fb, pan=0, hc=8000, lc=20, fxl=100):
    return ('Delay1', dict(Time1=t, FB1=fb, Pan1=pan, HighCut=hc, LowCut=lc, FxLevel=fxl))
def D2(t1, t2, fb1=20, fb2=20, l1=0, l2=-3, p1=-35, p2=35, off=0, hc=8000, lc=20, fxl=100):
    return ('Delay2', dict(Time1=t1, Time2=t2, Offset=off, FB1=fb1, FB2=fb2, Lvl1=l1, Lvl2=l2, Pan1=p1, Pan2=p2, HighCut=hc, LowCut=lc, FxLevel=fxl))
def PP(t, fb, w=100, hc=8000, lc=20, fxl=100):
    return ('PingPong', dict(Time1=t, FB1=fb, Width=w, HighCut=hc, LowCut=lc, FxLevel=fxl))
def CH(sp, dep, dly=10, fxl=100):  return ('ChorusClassic', dict(Speed=sp, Depth=dep, DelayMs=dly, FxLevel=fxl))
def CH4(sp, dep, fxl=100):         return ('Chorus4', dict(Speed=sp, Depth=dep, FxLevel=fxl))
def FL(sp, dep, fb, dly=5, fxl=100): return ('FlangeClassic', dict(Speed=sp, Depth=dep, FB1=fb, DelayMs=dly, FxLevel=fxl))
def FL4(sp, dep, fb, fxl=100):     return ('Flange4', dict(Speed=sp, Depth=dep, FB1=fb, FxLevel=fxl))
def PD(p1=7, l1=0, n1=-50, d1=12, p2=-7, l2=0, n2=50, d2=18, fxl=100):
    return ('PitchDetune', dict(Pitch1=p1, Lvl1=l1, Pan1=n1, Dly1=d1, Pitch2=p2, Lvl2=l2, Pan2=n2, Dly2=d2, FxLevel=fxl))
def PS(p1=1200, l1=0, n1=-30, d1=0, p2=700, l2=-100, n2=30, d2=0, fxl=100):
    return ('PitchShift', dict(Pitch1=p1, Lvl1=l1, Pan1=n1, Dly1=d1, Pitch2=p2, Lvl2=l2, Pan2=n2, Dly2=d2, FxLevel=fxl))
def EQ(**k): return ('ParamEQ', k)
def CP(thr=-20, ratio=4, knee=0, rel=40, gain=0, fxl=100): return ('Compressor', dict(Threshold=thr, Ratio=ratio, Knee=knee, Release=rel, MakeGain=gain, FxLevel=fxl))
def LM(thr=-6, ratio=100, att=0.5, rel=150, gain=0, fxl=100): return ('Limiter', dict(Threshold=thr, Ratio=ratio, Attack=att, Release=rel, MakeGain=gain, FxLevel=fxl))
def GT(thr=-40, ratio=100, att=2, rel=150, fxl=100): return ('Gate', dict(Threshold=thr, Ratio=ratio, Attack=att, Release=rel, FxLevel=fxl))
def DE(thr=-28, ratio=4, freq=6500, att=2, rel=80, fxl=0): return ('DeEsser', dict(Threshold=thr, Ratio=ratio, Freq=freq, Attack=att, Release=rel, FxLevel=fxl))
def TR(hard, sp, dep, fxl=100): return ('TremoloHard' if hard else 'TremoloSoft', dict(Speed=sp, Depth=dep, FxLevel=fxl))
def PH(vint, sp, dep, rng, fb, fxl=100): return ('PhaserVintage' if vint else 'PhaserSmooth', dict(Speed=sp, Depth=dep, Range=rng, FB1=fb, FxLevel=fxl))
OFF = ('Off', {})

# ---- preset record ----------------------------------------------------------------------------------------
def pr(routing, e1, e2=OFF, mix=0.35, bal=0.0, feed=0.5, sub=0, tapf=2):
    return dict(routing=routing, e=[e1, e2], mix=mix, bal=bal, feed=feed, sub=sub, tapf=tapf)
def dsr(a, b, **k):  return pr('DualSR', a, b, **k)
def par(a, b, **k):  return pr('Parallel', a, b, **k)
def pas(a, b, **k):  return pr('ParSerial', a, b, **k)
def ser(a, b, **k):  return pr('Serial', a, b, **k)
def lnk(a, **k):     return pr('StereoLinked', a, a, **k)
def dmn(a, b, **k):  return pr('DualMono', a, b, **k)

# =========================================================================================================
#  Presets 1..100 (the XL list)
# =========================================================================================================
XL = [
 dsr(H(3.2, 3, 25), H(1.8, 2, 15)),                                                                        # 1  M-One XL Halls
 dsr(P2(1.6, 2, 15, hic=10), H(2.2, 1, 25)),                                                               # 2  Pop Vocals
 dsr(SRm(0.5, 1), H(3.8, 3, 20)),                                                                          # 3  Small'n'Big
 dsr(H(3.4, 3, 35), H(2.4, 2, 20)),                                                                        # 4  Concert Halls
 par(P1(1.2, 1, 10, hic=20), PP(375, 40, 80, 7000), mix=0.4),                                              # 5  Dance Vocals
 par(P2(1.8, 2, 12, loc=15), PD(6, 0, -50, 10, -6, 0, 50, 18)),                                            # 6  Fat Vocal
 dsr(SRm(0.5, 1), SRm(0.8, 2)),                                                                            # 7  Two Small Rooms
 par(H(3.0, 3, 40), D1(375, 25, 0, 5500, 150), mix=0.4),                                                   # 8  Big Vocal Lead
 dsr(R(1.0, 2), H(3.8, 3, 20)),                                                                            # 9  Medium Room/Big Hall
 dsr(R(1.6, 3, hic=10), SRm(0.6, 1, hic=10)),                                                              # 10 CountryRoom Big/Smal
 par(R(0.8, 1, hic=30), D1(250, 20, 0, 9000), mix=0.4),                                                    # 11 Crispy Room & Delay
 par(H(2.6, 2), D2(375, 750, 25, 25), mix=0.4),                                                            # 12 M-One Hall & Delay
 dsr(P1(1.7, 2, hic=10), H(2.6, 2, hic=-20, hc=7000)),                                                     # 13 Vox Plate/Warm Hall
 dsr(R(0.9, 2, hic=-20, hc=6500), P1(1.0, 1)),                                                             # 14 Warm Club & Sn Plate
 par(P1(1.8, 2, hic=-25, hc=8000), P2(2.4, 3, hic=-25, hc=7000)),                                          # 15 Warm Plates
 par(H(2.8, 2, 30), AM(0.6, 2)),                                                                           # 16 Vocal Ensemble
 dsr(LV(2.6, 3), H(4.4, 3)),                                                                               # 17 Small Arena/Lrg Hall
 par(SRm(0.3, 1), PD(10, 0, -50, 15, -10, 0, 50, 25)),                                                     # 18 Dry FAT/Double
 dsr(SRm(0.25, 0), AM(0.3, 1)),                                                                            # 19 Dry Feel 1&2
 dsr(SRm(0.3, 1), H(1.2, 2, fxl=60)),                                                                      # 20 Dry Feel /Background
 par(R(1.4, 3, hic=-10, loc=-10), D1(330, 25), mix=0.4),                                                   # 21 Empty Room & Delay
 par(R(0.9, 2), H(2.4, 2)),                                                                                # 22 Rock'n Room'n Hall
 par(SP(1.2), D1(125, 25, 0, 6000), mix=0.4),                                                              # 23 Rock'a Billy Rev/Del
 dsr(R(1.2, 2, hic=-15), R(1.8, 3, hic=-15)),                                                              # 24 Wood Room Large/Big
 dsr(SRm(0.6, 1, hic=-15), R(0.9, 1, hic=-15)),                                                            # 25 Wood Room Small/Mid
 par(H(3.4, 3, 30, hic=30), AM(0.5, 2, hic=20)),                                                           # 26 Female Air Big Hall
 pas(D1(115, 0, 0, 7000), R(1.0, 2), feed=0.6, mix=0.4),                                                   # 27 Vox Bleed+Slap Room
 par(H(4.2, 3, 40), AM(0.8, 3)),                                                                           # 28 Big Choir
 par(H(2.4, 2, hic=25), D1(375, 30, 0, 12000), mix=0.4),                                                   # 29 Bright Hall & Delay
 par(AM(0.7, 2, 10), P1(1.0, 1, fxl=40)),                                                                  # 30 Vocal Ambience
 dsr(H(3.0, 3, 30), CH(0.6, 45, 11), mix=0.45),                                                            # 31 Big Vocal & Gtr. Cho
 dsr(AM(0.6, 3, hic=25), SRm(0.5, 1, hic=15)),                                                             # 32 Air/Small Guitar Rev.
 par(P1(1.6, 2, hic=50), H(2.0, 1, hic=40)),                                                               # 33 Super Bright
 par(CH(0.4, 35, 12), PD(8, 0, -50, 12, -8, 0, 50, 20), mix=0.5),                                          # 34 Acc. Gtr. Cho&Detune
 ser(CH(0.5, 40, 12), AM(0.7, 2, fxl=60), mix=0.5),                                                        # 35 Acc. Gtr Ambi & Cho
 par(P2(1.4, 2, hic=10), D1(440, 30, 15, 6000), mix=0.4),                                                  # 36 Guitar Hero
 dsr(R(1.0, 2), H(2.6, 3)),                                                                                # 37 Guitar Reverb Mid/Large
 par(SP(1.4), AM(0.5, 2)),                                                                                 # 38 For Guitar
 par(D2(125, 250, 20, 20, 0, -4, -40, 40, hc=7000), SP(1.0), mix=0.4),                                     # 39 Jumping-Cat Guitar
 par(P1(1.5, 1, hic=25), CH(0.5, 30, 11), mix=0.4),                                                        # 40 Steel Strings
 par(R(1.2, 2, hic=-5), H(2.2, 2, fxl=50)),                                                                # 41 Jazzy Saxes
 dsr(R(0.7, 2, hic=10), P1(0.9, 1)),                                                                       # 42 Drums & Perc
 par(AM(0.5, 3, hic=15), R(0.4, 1)),                                                                       # 43 Drum Ambience
 dsr(P2(1.9, 3, 8), R(1.1, 3, loc=10)),                                                                    # 44 Large Snare/Tom
 dsr(H(3.0, 2, 12), P2(2.2, 3)),                                                                           # 45 Long Snare/Tom Hall
 ser(P1(1.6, 1, 0, refl=-3), GT(-32, 100, 0.5, 120), mix=1.0, bal=1.0),                                    # 46 Sn Gate Reverb
 dsr(P1(1.2, 1), P2(2.4, 3)),                                                                              # 47 Sn Plate/Ballad Sn
 dsr(P2(1.0, 2, loc=20), R(0.4, 1, hic=25)),                                                               # 48 Snare FAT/Hard
 dsr(P1(1.1, 1), P2(1.8, 2, 15)),                                                                          # 49 Snare + Lead Vocal
 dsr(R(0.6, 1), P1(0.7, 1, hic=30)),                                                                       # 50 Snare Natural/Crisp
 dsr(SRm(0.25, 0), AM(0.35, 1, hic=30)),                                                                   # 51 Snare Tight/InYrFace
 dsr(P1(0.8, 0), H(1.6, 1)),                                                                               # 52 Small Plate/Sn Hall
 dsr(H(2.0, 2), P1(0.9, 1)),                                                                               # 53 Horn Rev - Perc Rev
 ser(CH(0.5, 40, 12), P1(1.8, 2, fxl=45), mix=0.5),                                                        # 54 El Piano Verb&Chorus
 ser(PH(True, 0.5, 60, 1, 30), R(0.8, 1, fxl=40), mix=0.5),                                                # 55 Clavinet Pha & Rev
 ser(TR(False, 4.5, 55), CH(0.6, 40, 11), mix=1.0),                                                        # 56 Wurly Trem & Chorus
 dsr(R(0.6, 0), R(1.3, 2)),                                                                                # 57 Roomsssssss 1/2
 par(P2(1.9, 3, 20), D1(440, 35, 0, 4500, 120), mix=0.4, sub=6, tapf=1),                                   # 58 Careless Whisper
 par(H(7.0, 3, 60, hic=-20, loc=15), D2(625, 1250, 30, 30), mix=0.4),                                      # 59 Big Viking Hall
 par(AM(0.6, 2), H(2.8, 3)),                                                                               # 60 Ambience & Hall
 par(AM(0.5, 2), R(1.0, 2)),                                                                               # 61 Ambience & Room
 ser(H(1.8, 2, refl=-3), GT(-30, 100, 0.5, 150), mix=1.0, bal=1.0),                                        # 62 NonLin
 par(PP(375, 45, 100, 7000), H(2.6, 2), mix=0.4),                                                          # 63 PingPong & Hall
 ser(PS(1200, 0, -30, 0, 700, -12, 30, 0), P1(1.4, 1, fxl=50), mix=0.4),                                   # 64 Play Them Noseflutes
 dsr(R(0.7, 1, hic=10), P1(1.6, 2)),                                                                       # 65 Pop Dr./Vocal
 par(SRm(0.5, 1), D1(250, 25), mix=0.4),                                                                   # 66 Small Room & Delay
 dsr(P2(2.0, 2, hic=-10), P2(2.8, 3, hic=-10)),                                                            # 67 Smooth Plate L/XL
 dsr(SRm(0.3, 0), H(3.2, 3, hic=30)),                                                                      # 68 Tight or BigBright
 par(R(0.9, 1, hic=40), D1(140, 20, 0, 9000), mix=0.4),                                                    # 69 Tiles & Delay
 par(H(2.2, 2, hc=9000, mod=2), D1(350, 30, 0, 4000, 120), mix=0.4),                                       # 70 Vintage Lead Vocals
 par(P2(1.8, 2, hc=9000, hic=-15), SP(1.5)),                                                               # 71 Vintage Plate+Spring
 par(R(1.0, 2, spd=15, dep=25), D1(90, 55, 0, 7000), mix=0.4),                                             # 72 Flutter Room & Delay
 dsr(R(1.4, 3, 5, loc=20), H(3.2, 3, 20)),                                                                 # 73 Hold Me Now Drm/Voc
 ser(CH(0.8, 30, 10), H(3.0, 3, hic=15, fxl=45), mix=0.4),                                                 # 74 80's Hall and Chorus
 ser(CP(-22, 3, 0, 35, 4), P1(1.6, 2, fxl=40), mix=1.0),                                                   # 75 Vocal-Dynamic
 dmn(CP(-20, 6, 1, 50, 3), CP(-26, 3, 0, 30, 4), mix=1.0),                                                 # 76 VocComps Hard/Soft
 dsr(P1(0.6, 1), P1(0.4, 0)),                                                                              # 77 Short Reverb Voc/Sn
 dsr(P2(1.6, 2), R(0.8, 2)),                                                                               # 78 Vox Plate/Drum Room
 dsr(R(0.5, 0, hic=-40, hc=3000), H(3.2, 3, hic=-35, hc=3500)),                                            # 79 Eggbox & Dark Hall
 par(AM(0.8, 3, dep=10), AM(0.35, 1, spd=10)),                                                             # 80 Complex Ambience
 par(R(2.2, 3, 4, hic=15, loc=15), SRm(0.9, 0, hic=25)),                                                   # 81 Concrete Basement
 par(SRm(0.25, 0, hic=-40, hc=5000), R(0.9, 1, hic=35)),                                                   # 82 Closet + Locker Room
 par(H(9.0, 3, 55, loc=30, hic=-25), D1(700, 35, 0, 3500), mix=0.4),                                       # 83 Gothic Cave
 par(R(1.2, 0, hic=40), SRm(0.8, 0, hic=40)),                                                              # 84 Bathroom
 pas(SRm(0.4, 1), H(2.0, 2), feed=0.5),                                                                    # 85 Small With Open Door
 par(H(6.0, 3, 80, hic=10), D1(560, 25, 0, 6000), mix=0.4),                                                # 86 Empty Train Station
 par(CH4(0.35, 70), FL4(0.2, 60, 40), mix=0.5),                                                            # 87 Wide Chorus&Flanger
 ser(H(4.0, 3, dep=25), FL(0.1, 85, 65, 4), mix=0.5),                                                      # 88 Windy Reverb
 dsr(H(5.0, 3, 100, hic=-45, hc=2500), H(12.0, 3, 80, hic=-30, loc=40)),                                   # 89 Far Away / Volcano
 pas(H(3.4, 3, hic=25), PS(1200, -8, -40, 0, 700, -14, 40, 0), feed=0.5),                                  # 90 XL Bright Hall/Pitch
 dsr(P2(1.8, 3), SP(1.8)),                                                                                 # 91 XL-Plate Voc/Spring
 ser(R(1.6, 2), GT(-40, 8, 5, 200), mix=0.6),                                                              # 92 Reverb & Gate
 ser(PH(True, 0.3, 50, 1, 30), SP(1.4), mix=0.5),                                                          # 93 TweedSpring & Phaser
 par(PP(280, 60, 100, 6000), PP(420, 50, -100, 5000), mix=0.4),                                            # 94 Double-Boomerang
 pas(PS(-1200, -2, -20, 0, -1100, -4, 20, 0), P1(1.6, 2), feed=0.5, mix=0.5),                              # 95 Classic Devils Voice
 ser(PS(-1200, 0, 0, 0, 0, -100, 0, 0), EQ(LowFreq=90, LowGain=6, LowSlope=12, HighFreq=800, HighGain=-12, HighSlope=12), mix=0.5),   # 96 BassBoomer
 ser(PH(False, 1.2, 100, 1, 70), TR(True, 6, 80), mix=0.5),                                                # 97 SFX:Phaser&Tremolo
 par(FL(7, 100, -85, 2), D1(55, 80, 0, 5000), mix=0.5),                                                    # 98 Space Invaders
 pas(PS(-700, 0, -20, 0, -1200, -4, 20, 0), H(6.0, 3, 40, hic=-30), feed=0.8, mix=0.5),                    # 99 Spookey Voice
 ser(CH4(0.25, 80), H(2.6, 2, hic=10, fxl=45), mix=0.5),                                                   # 100 Stone Chorus
]

# =========================================================================================================
#  Presets 101..200 (the standard M-ONE list: no XL-only algorithm)
# =========================================================================================================
STD = [
 dsr(H(3.0, 2, 20), H(1.6, 1, 15)),                                                                        # 101 M-One halls
 par(H(2.2, 1, hc=9000, mod=2), R(0.8, 1, hc=8000, loc=-10)),                                              # 102 Vintage Hall & Room
 par(H(2.5, 2), AM(0.5, 1)),                                                                               # 103 Natural Hall + Ambient
 dsr(H(1.9, 1, 25, hic=-10), H(3.6, 3, 30)),                                                               # 104 Vocal/Choir Halls
 par(AM(0.6, 2), H(2.2, 2, 20)),                                                                           # 105 Vocal ambient & Hall
 par(D1(375, 25, 0, 6000, 150), SP(1.8), mix=0.4),                                                         # 106 Vocal Delay & Spring
 dsr(H(2.0, 1, 20), R(0.5, 0)),                                                                            # 107 Vocal Hall/Ahort SN
 dsr(P1(2.4, 2, 15), P1(1.5, 1, 15)),                                                                      # 108 VOC Large/Med plate
 par(AM(0.5, 1), LV(1.8, 2)),                                                                              # 109 VOC Amb &Liveverb
 dsr(H(3.0, 3), R(1.1, 2)),                                                                                # 110 Large VOC Hall/Room
 par(AM(0.7, 1), R(0.5, 0)),                                                                               # 111 Vocal Amb+ small Room
 dsr(R(0.9, 2, hc=12000), R(0.5, 1)),                                                                      # 112 Drum &Perc Room
 dsr(LV(1.2, 1), P1(1.4, 2)),                                                                              # 113 Share/Tom Live/Plate
 dsr(P2(2.0, 3, 10), R(0.7, 2)),                                                                           # 114 Big Snare/ Real Room
 dsr(R(1.0, 3, loc=15), P2(2.6, 3)),                                                                       # 115 Toms & a Big Share
 dsr(R(1.2, 3), P1(0.4, 1)),                                                                               # 116 Toms & a Short snare
 dsr(AM(0.6, 2), P1(0.5, 0)),                                                                              # 117 Drum Amb+Short Snare
 dsr(P1(1.0, 1), R(0.4, 0)),                                                                               # 118 Perc Plate +S Room
 dsr(P1(0.6, 1), R(1.5, 3)),                                                                               # 119 Short Plate + L Room
 par(AM(0.5, 2), LV(1.6, 2)),                                                                              # 120 Ambience & Liveverb
 dsr(D1(500, 35, 0, 7000), H(1.4, 0), mix=0.4, sub=6, tapf=0),                                             # 121 Tap Delay/Small Hall
 dsr(H(1.4, 0), H(4.0, 3)),                                                                                # 122 Small/Large Halls
 dsr(P1(2.0, 2, hic=10), H(2.6, 2, hic=-15, hc=7000)),                                                     # 123 Gold Plate/Warm Hall
 par(P1(1.6, 2), SP(1.5)),                                                                                 # 124 Plate & Spring
 par(H(2.2, 2, hic=20), R(0.9, 1, hic=15)),                                                                # 125 Bright Hall & Room
 dsr(R(1.1, 3), R(0.5, 0)),                                                                                # 126 Wide/ Narrow Room
 dsr(R(0.9, 2), R(0.4, 0)),                                                                                # 127 Medium/Small Room
 dsr(R(1.8, 3), R(1.0, 2)),                                                                                # 128 Large /Medium Room
 dsr(R(2.2, 3, hic=-20, loc=10), R(1.0, 1, hic=-20)),                                                      # 129 Large/Small Chamber
 par(D1(120, 0, 0, 6000), R(0.9, 2), mix=0.4),                                                             # 130 Slap Dly + Med Room
 par(PD(8, 0, -50, 12, -8, 0, 50, 18), R(0.9, 2), mix=0.4),                                                # 131 Detune and Med Room
 dsr(H(2.0, 2), SP(1.6)),                                                                                  # 132 Genericl Hall/Spring
 dsr(AM(0.7, 2), LV(1.8, 2)),                                                                              # 133 Generic2 Amb/Live
 par(LV(2.2, 2), D1(110, 0, 0, 6000), mix=0.4),                                                            # 134 Live Hall +Slapbak
 par(R(1.3, 2, 12, hic=-10), H(2.4, 1, fxl=50)),                                                           # 135 Saxophone Room
 par(P2(1.2, 2, hic=10), D1(160, 15, 0, 7000), mix=0.4),                                                   # 136 Horns Hit Me
 dsr(R(1.1, 2), R(1.8, 3)),                                                                                # 137 Horns Med/Large Room
 par(H(3.5, 3, hic=-5, dep=10), AM(0.6, 2)),                                                               # 138 Synth Hall+Ambience
 par(D1(450, 40, 0, 5000, 100), D1(105, 0, 0, 6000), mix=0.4),                                             # 139 Repeats & Slapback
 dsr(P1(0.8, 1, 0), H(2.0, 1)),                                                                            # 140 The Pack 1SN 2VOX
 pas(D1(375, 30, 0, 6000), H(2.6, 2), feed=0.5, mix=0.4),                                                  # 141 Delay bleed-Hall
 pas(PD(9, 0, -50, 12, -9, 0, 50, 20), AM(0.8, 2), feed=0.6, mix=0.45),                                    # 142 Detune bleed- Ambient
 pas(PS(1200, -12, -40, 0, 700, -16, 40, 0), H(4.0, 3, hic=-10), feed=1.0, mix=0.4),                       # 143 M-one Magic
 pas(D1(300, 40, 0, 3500, 120), SP(1.8), feed=0.7, mix=0.4),                                               # 144 Tape Delay - Spring
 ser(PH(True, 0.4, 60, 1, 40), P1(1.6, 2, fxl=45), mix=0.5),                                               # 145 Phaser - Plate
 pas(D1(300, 25, 0, 6000), R(1.0, 2), feed=0.5, mix=0.4),                                                  # 146 Delay bleed-Room
 pas(H(2.4, 2), CH(0.6, 40, 12), feed=0.6, mix=0.45),                                                      # 147 Hall bleed - Chorus
 pas(H(1.6, 1), H(4.0, 3), feed=0.6),                                                                      # 148 Hall bleed -Hall
 pas(R(0.9, 2), H(3.0, 3), feed=0.5),                                                                      # 149 Room bleed -Hall
 ser(H(1.3, 0), H(3.2, 3, fxl=45), mix=0.5),                                                               # 150 Small Hall - Hall
 ser(DE(-28, 4, 6500), H(2.4, 2, 20, fxl=45), mix=1.0),                                                    # 151 De-Essed Hall
 ser(DE(-28, 4, 6500), P1(1.8, 2, fxl=45), mix=1.0),                                                       # 152 De-Essed Plate
 ser(CH(0.5, 35, 10), H(2.8, 2, fxl=45), mix=0.5),                                                         # 153 Chorused Hall
 ser(CP(-24, 3, 0, 40, 3), LV(1.8, 2, fxl=40), mix=1.0),                                                   # 154 Compresed Live verb
 ser(CP(-24, 3, 0, 40, 3), R(1.0, 2, fxl=40), mix=1.0),                                                    # 155 Compresed Room verb
 ser(CH(0.7, 60, 12), PH(False, 0.3, 50, 1, 30), mix=0.7),                                                 # 156 Wet Chorus-Phaser
 ser(EQ(LowFreq=150, LowGain=4, LowSlope=6, F2=1000, BW2=2, G2=-3, HighFreq=2000, HighGain=-12, HighSlope=12), R(0.8, 1, hc=3000, fxl=50), mix=1.0),   # 157 Party Next Door
 dsr(H(2.4, 2), P1(1.4, 1)),                                                                               # 158 Sound Check
 par(D1(350, 45, -20, 2800, 180), D1(525, 40, 20, 2800, 180), mix=0.4),                                    # 159 Analog Style Delay
 pas(D1(420, 45, 0, 3500, 150), PD(12, 0, -50, 8, -12, 0, 50, 14), feed=0.8, mix=0.45),                    # 160 Detuned Tape Delay
 ser(PS(-1200, -2, -20, 0, 0, -100, 20, 0), EQ(LowFreq=120, LowGain=6, LowSlope=6, HighFreq=1200, HighGain=-12, HighSlope=12, F2=800, BW2=1.5, G2=4), mix=0.5),   # 161 Filtered Octaver
 ser(PH(True, 0.35, 55, 1, 45), P2(2.0, 2, 25, hic=-10, fxl=45), mix=0.5),                                 # 162 70´s Style
 ser(R(0.8, 1), H(3.0, 3, fxl=45), mix=0.5),                                                               # 163 Room- Large Hall
 ser(D1(375, 40, 0, 6000), PH(False, 0.25, 70, 1, 50), mix=0.5),                                           # 164 Delay Phased
 ser(CH(0.5, 35, 10), AM(0.7, 2, fxl=60), mix=0.5),                                                        # 165 Chorused Ambience
 par(H(2.8, 2, 60), H(4.0, 3, 80, fxl=60)),                                                                # 166 Predelayed Hall
 ser(CH4(0.4, 55), H(3.0, 2, hic=-20, fxl=45), mix=0.5),                                                   # 167 Chorused Warm Hall
 ser(CP(-22, 6, 1, 50, 3), P2(1.4, 2, fxl=50), mix=1.0),                                                   # 168 Compresed Share Verb
 ser(CH(0.5, 35, 10), SP(1.8, fxl=55), mix=0.5),                                                           # 169 Chorused Spring Verb
 ser(LV(2.0, 2, refl=-3), GT(-32, 100, 0.5, 80), mix=1.0, bal=1.0),                                        # 170 Gated Live Reverb
 par(D2(375, 750, 25, 25), H(2.6, 2), mix=0.4),                                                            # 171 Delays and Hall
 par(H(5.0, 3), D1(4000, 30, 0, 6000), mix=0.4),                                                           # 172 Five seconds Later
 par(P2(1.4, 1), D1(280, 25, 0, 5000), mix=0.4),                                                           # 173 Wurlitzer Verb+Delay
 par(P2(2.4, 3), PD(15, 0, -50, 14, -15, 0, 50, 24), mix=0.4),                                             # 174 Spread out Verb
 par(P1(1.4, 1, hic=10), AM(0.5, 2)),                                                                      # 175 Acoustic GTR
 par(H(2.4, 2), PD(10, 0, -50, 14, -10, 0, 50, 22), mix=0.4),                                              # 176 BG´s Spread
 par(SP(1.6), D1(330, 30, 0, 5500), mix=0.4),                                                              # 177 GTR Spring & Delay
 ser(CH(0.6, 40, 11), SP(1.6, fxl=55), mix=0.5),                                                           # 178 GTR Spring & Chorus
 par(P1(1.3, 2), PD(7, 0, -50, 12, -7, 0, 50, 18), mix=0.4),                                               # 179 GTR Spread
 ser(CH4(0.4, 50), P1(1.8, 2, fxl=45), mix=0.5),                                                           # 180 Rhodes Verb & Chorus
 dmn(CP(-20, 4, 0, 40, 2), CP(-20, 4, 0, 40, 2), mix=1.0),                                                 # 181 Dual Compressor
 dmn(GT(-45, 100, 2, 150), GT(-45, 2, 5, 250), mix=1.0),                                                   # 182 Dual Gate/ Expander
 ser(PH(True, 0.5, 60, 1, 40), TR(False, 4, 60), mix=0.5),                                                 # 183 Phaser + Termolo
 dmn(EQ(LowFreq=100, LowGain=-4, LowSlope=6, F1=300, BW1=1.5, G1=-3, F2=3000, BW2=1.5, G2=3, HighFreq=9000, HighGain=3), EQ(LowFreq=80, LowGain=-6, LowSlope=12, F2=2500, BW2=1, G2=4, HighFreq=10000, HighGain=4), mix=1.0),   # 184 Dual EQ
 dmn(D1(375, 30, 0, 6000), D1(500, 30, 0, 6000), mix=0.4),                                                 # 185 Dual Delays
 par(D1(375, 30, 0, 6000), CH(0.6, 40, 11), mix=0.45),                                                     # 186 Delay and Chorus
 par(FL(0.3, 60, 40, 5), CH(0.6, 40, 11), mix=0.5),                                                        # 187 Flanger & Chorus
 ser(CP(-22, 4, 0, 40, 3), TR(False, 4.5, 60), mix=1.0, bal=1.0),                                          # 188 Tremolo & Compressor
 par(D1(120, 0, 0, 6000), SP(1.8), mix=0.4),                                                               # 189 Slap Dly+Spring Verb
 ser(PH(True, 0.3, 55, 1, 35), SP(1.6, fxl=55), mix=0.5),                                                  # 190 Phaser & Spring Verb
 lnk(CP(-18, 3, 0, 40, 2), mix=1.0),                                                                       # 191 Stereo Compressor
 lnk(LM(-6, 100, 0.5, 120, 0), mix=1.0),                                                                   # 192 Stereo Limiter
 lnk(GT(-42, 4, 5, 200), mix=1.0),                                                                         # 193 Stereo Gate / Expander
 lnk(EQ(LowFreq=100, LowGain=6, LowSlope=6, F2=1000, BW2=2, G2=-2, HighFreq=8000, HighGain=5, HighSlope=6), mix=1.0),   # 194 Stereo EQ-Loudness
 lnk(EQ(LowFreq=120, LowGain=8, LowSlope=6), mix=1.0),                                                     # 195 Stereo EQ-Low Boost
 lnk(EQ(HighFreq=6000, HighGain=8, HighSlope=6), mix=1.0),                                                 # 196 Stereo EQ-HighBoost
 lnk(PH(False, 0.3, 70, 1, 40), mix=0.5),                                                                  # 197 Stereo Phaser
 lnk(H(2.6, 2, 25), mix=0.3),                                                                              # 198 Stereo Real Hall
 lnk(R(1.0, 2, 8), mix=0.3),                                                                               # 199 Stereo Real Room
 lnk(H(2.0, 1, 15), mix=0.3),                                                                              # 200 Stereo Hall
]
assert len(XL) == 100 and len(STD) == 100, (len(XL), len(STD))
PRESETS = XL + STD

# ---- C++ writer ---------------------------------------------------------------------------------------------
def cstr(s):
    out = []
    for ch in s:
        if ch in '"\\': out.append('\\' + ch)
        elif ord(ch) < 128: out.append(ch)
        else: out.extend('\\%03o' % b for b in ch.encode('utf-8'))
    return '"' + ''.join(out) + '"'

def num(v):
    s = ('%.4f' % float(v)).rstrip('0').rstrip('.')
    return s if s not in ('', '-0') else '0'

def eng(e):
    fx, d = e
    if fx == 'Off': return 'E(FxOff, {})'
    return 'E(%s, {%s})' % (fx, ', '.join('{%s, %s}' % (k, num(v)) for k, v in d.items()))

lines = []
for i, p in enumerate(PRESETS):
    lines.append('        P(%s, %s, %s, %s, %s, %d, %d,\n          %s,\n          %s),   // %d' % (
        cstr(NAMES[i]), p['routing'], num(p['feed']), num(p['mix']), num(p['bal']), p['sub'], p['tapf'], eng(p['e'][0]), eng(p['e'][1]), i + 1))

OUT = os.path.join(HERE, '..', 'Source', 'dsp', 'MonePresets.h')
with open(OUT, 'w', encoding='utf-8', newline='\n') as f:
    f.write('''// =====================================================================================================
//  MonePresets.h  -  GENERATED by tools/gen_presets.py - edit the designs there, not here.
//
//  The 200 factory presets of the M-ONE XL.  The NAMES are exactly as printed in the manual (typos included).
//  The VALUES are my reconstruction: the manual lists names only.  Every value can be changed in the plugin.
//  1..100 = the XL list, 101..200 = the standard M-ONE list (no XL-only algorithms).
// =====================================================================================================
#pragma once
#include <initializer_list>
#include <utility>
#include <vector>
#include "MoneCore.h"

namespace mone
{
struct Preset
{
    const char* name = "";
    int routing = Parallel;
    double eng2Feed = 0.5;
    double mix = 0.35, bal = 0.0;       // suggested front panel positions (the real unit does not store them)
    int subdiv = 0, tapFunc = 2;        // tap subdivision (0 = ignored) and the engine(s) it drives
    EngineState e[2];
};

namespace presetdata
{
inline EngineState E (int fx, std::initializer_list<std::pair<int, double>> kv)
{
    EngineState s;  s.setDefaults (fx);
    for (auto& p : kv) s.set ((Id) p.first, p.second);
    return s;
}
inline Preset P (const char* name, int routing, double feed, double mix, double bal, int sub, int tapf, const EngineState& a, const EngineState& b)
{
    Preset p;  p.name = name;  p.routing = routing;  p.eng2Feed = feed;  p.mix = mix;  p.bal = bal;  p.subdiv = sub;  p.tapFunc = tapf;  p.e[0] = a;  p.e[1] = b;
    return p;
}
inline const std::vector<Preset>& all()
{
    static const std::vector<Preset> v = {
''')
    f.write('\n'.join(lines))
    f.write('''
    };
    return v;
}
} // namespace presetdata

inline int presetCount() { return (int) presetdata::all().size(); }
inline const Preset& preset (int i) { const auto& a = presetdata::all(); return a[(size_t) (i < 0 ? 0 : (i >= (int) a.size() ? (int) a.size() - 1 : i))]; }

// the front panel as a preset would set it
inline UnitParams presetToParams (int i, const UnitParams* base = nullptr)
{
    const Preset& p = preset (i);
    UnitParams u;
    if (base) u = *base;
    u.routing = p.routing;  u.eng2Feed = p.eng2Feed;  u.e[0] = p.e[0];  u.e[1] = p.e[1];
    u.mix = p.mix;  u.bal = p.bal;  u.subdiv = p.subdiv;  u.tapFunc = p.tapFunc;
    return u;
}
} // namespace mone
''')
print('wrote', os.path.abspath(OUT), len(PRESETS), 'presets')
