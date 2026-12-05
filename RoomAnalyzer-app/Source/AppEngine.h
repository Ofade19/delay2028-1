#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include "dsp/RaCore.h"
#include "KeyCheck.h"

// audio device, the analyzer engine, the analysis thread, and everything that is remembered
class AppEngine : public juce::AudioIODeviceCallback, private juce::Thread
{
public:
    AppEngine() : juce::Thread ("analysis")
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "RoomAnalyzer";  o.filenameSuffix = ".settings";  o.folderName = "MIASS";  o.osxLibrarySubFolder = "Application Support";
        props = std::make_unique<juce::PropertiesFile> (o);
        eq[0] = eq[1] = autoSnap[0] = autoSnap[1] = ra::defaultEq();
        load();
        juce::String err = dm.initialise (32, 32, savedDevice.get(), true);
        juce::ignoreUnused (err);
        dm.addAudioCallback (this);
        startThread();
    }
    ~AppEngine() override
    {
        save();
        dm.removeAudioCallback (this);
        stopThread (2000);
        dm.closeAudioDevice();
    }

    juce::AudioDeviceManager dm;
    ra::RoomAnalyzer eng;
    ra::PositionStore positions;
    juce::CriticalSection posLock;

    // channel map: index into the ACTIVE channels of the device, -1 = not used
    std::atomic<int> mic { 0 }, ref { 1 }, inL { 2 }, inR { 3 }, outL { 0 }, outR { 1 }, nzOut { 2 };

    // ---- state the window edits (message thread) ----
    ra::EqSet eq[2];
    ra::EqSet undoEq[2];
    bool canUndo = false, link = true, eqBypass = false;
    ra::EqSet autoSnap[2];                  // what the last auto-set produced
    bool haveAuto = false, autoHold = false; // hold = AUTO EQ is blocked until the hold is switched off
    int selSide = 0;
    ra::AutoEqSettings autoSet;
    bool noiseOn = false, refInternal = false;
    double noiseDb = -20.0, noiseOutDb = -10.0, delayMs = 0.0;
    int noiseRoute = 3, avgMode = 1, res = 4, weighting = 0;        // res: 4 = 1/3, 2 = 1/6, 1 = 1/12
    juce::String calName, calPath;
    bool live = false;                      // LIVE mode: average only while the board signal is above the gate
    double gateDb = -50.0;
    ra::Snapshot emptySnap;  bool haveEmpty = false;     // the empty-room reading (transfer function), kept for the comparison
    ra::Rt60Result emptyRt;                              // and the empty-room RT60 when there was one

    bool isUnlocked() const { return unlocked.load(); }
    bool tryKey (const juce::String& k)
    {
        if (! rakey::isValid (k)) return false;
        key = k.trim();  unlocked.store (true);  save();  return true;
    }
    double sampleRate() const { return ready.load() ? eng.sampleRate() : 48000.0; }

    void pushAll()
    {
        eng.setNoise (noiseOn && unlocked.load(), noiseDb, noiseRoute);
        eng.setNoiseOutLevelDb (noiseOutDb);
        eng.setRefInternal (refInternal);
        eng.setDelayMs (delayMs);
        eng.setAveraging (avgMode);
        eng.setLive (live, gateDb);
        eng.setEq (0, eq[0]);  eng.setEq (1, eq[1]);
        eng.setEqBypass (eqBypass);
    }
    void setEqSets (const ra::EqSet& l, const ra::EqSet& r, bool keepUndo = true)
    {
        if (keepUndo) { undoEq[0] = eq[0];  undoEq[1] = eq[1];  canUndo = true; }
        eq[0] = l;  eq[1] = r;  eng.setEq (0, eq[0]);  eng.setEq (1, eq[1]);
    }
    bool eqDiffersFromAuto() const
    {
        if (! haveAuto) return false;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < ra::kBands; ++i)
        { const auto &a = eq[c][(size_t) i], &b = autoSnap[c][(size_t) i];  if (std::fabs (a.f - b.f) > 1e-6 || std::fabs (a.g - b.g) > 1e-6 || std::fabs (a.q - b.q) > 1e-6) return true; }
        return false;
    }
    void markAuto() { autoSnap[0] = eq[0];  autoSnap[1] = eq[1];  haveAuto = true;  autoHold = true; }
    void backToAuto() { if (haveAuto) { setEqSets (autoSnap[0], autoSnap[1]); } }
    void undo() { if (canUndo) { eq[0] = undoEq[0];  eq[1] = undoEq[1];  canUndo = false;  eng.setEq (0, eq[0]);  eng.setEq (1, eq[1]); } }

    // delay finder runs on the analysis thread
    void requestDelayFind() { findReq.store (true);  findMsg = "Looking for the delay ...";  findDone.store (false); }
    bool takeDelayResult (double& ms, double& quality, bool& ok)
    {
        if (! findDone.exchange (false)) return false;
        ms = foundMs.load();  quality = foundQ.load();  ok = foundOk.load();  return true;
    }
    juce::String findMsg;

    bool loadCalFile (const juce::File& f)
    {
        std::vector<double> fr, db;
        for (auto& line : juce::StringArray::fromLines (f.loadFileAsString()))
        {
            auto t = line.trim();
            if (t.isEmpty() || ! (juce::CharacterFunctions::isDigit (t[0]) || t[0] == '-' || t[0] == '.')) continue;
            auto tok = juce::StringArray::fromTokens (t.replaceCharacters (",;\t", "   "), " ", "");
            tok.removeEmptyStrings();
            if (tok.size() >= 2) { const double a = tok[0].getDoubleValue(), b = tok[1].getDoubleValue();  if (a > 0) { fr.push_back (a);  db.push_back (b); } }
        }
        if (fr.size() < 2) return false;
        eng.setMicCal (fr, db);  calName = f.getFileName();  calPath = f.getFullPathName();  eng.resetAverages();
        return true;
    }
    void clearCal() { eng.setMicCal ({}, {});  calName.clear();  calPath.clear();  eng.resetAverages(); }

    // the empty-room reading: only the transfer function's power numerator / denominator on the master grid, scaled by one constant
    void saveEmpty (const ra::Snapshot& sn, const ra::Rt60Result& rt)
    {
        emptySnap.fc = sn.fc;  emptySnap.tfNum = sn.tfNum;  emptySnap.tfDen = sn.tfDen;  emptySnap.sr = sn.sr;  emptySnap.frames = sn.frames;
        double mx = 1e-30;  for (double v : emptySnap.tfDen) mx = std::max (mx, v);
        for (auto& v : emptySnap.tfNum) v /= mx;  for (auto& v : emptySnap.tfDen) v /= mx;
        haveEmpty = true;  emptyRt = rt;  save();
    }
    static juce::String packVec (const std::vector<double>& v)
    {
        juce::StringArray a;  char b[40];
        for (double x : v) { std::snprintf (b, sizeof b, "%.8g", x);  a.add (juce::String (b)); }
        return a.joinIntoString (" ");
    }
    static std::vector<double> unpackVec (const juce::String& t)
    {
        std::vector<double> v;  auto tok = juce::StringArray::fromTokens (t, " ", "");
        for (auto& x : tok) if (x.isNotEmpty()) v.push_back (std::strtod (x.toRawUTF8(), nullptr));
        return v;
    }

    // ---- rooms: named files holding everything about one room and its PA (not the audio device or the channel map) ----
    static juce::File roomsDir()
    {
        auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("MIASS").getChildFile ("RoomAnalyzer Rooms");
        d.createDirectory();  return d;
    }
    static juce::String roomFileName (const juce::String& n) { return juce::File::createLegalFileName (n.trim()).substring (0, 60); }
    static juce::StringArray roomNames()
    {
        juce::StringArray a;
        for (auto& f : roomsDir().findChildFiles (juce::File::findFiles, false, "*.room")) a.add (f.getFileNameWithoutExtension());
        a.sort (true);  return a;
    }
    static bool roomExists (const juce::String& n) { return roomsDir().getChildFile (roomFileName (n) + ".room").existsAsFile(); }
    static juce::String packEq (const ra::EqSet& e)
    {
        juce::StringArray a;  for (auto& b : e) a.add (juce::String (b.f) + " " + juce::String (b.g) + " " + juce::String (b.q));  return a.joinIntoString (";");
    }
    static void unpackEq (const juce::String& t, ra::EqSet& e)
    {
        auto bs = juce::StringArray::fromTokens (t, ";", "");
        if (bs.size() != ra::kBands) return;
        for (int i = 0; i < ra::kBands; ++i)
        {
            auto v = juce::StringArray::fromTokens (bs[i], " ", "");
            if (v.size() == 3) { e[(size_t) i].f = juce::jlimit (20.0, 20000.0, v[0].getDoubleValue());  e[(size_t) i].g = juce::jlimit (-18.0, 12.0, v[1].getDoubleValue());  e[(size_t) i].q = juce::jlimit (0.3, 16.0, v[2].getDoubleValue()); }
        }
    }
    bool saveRoom (const juce::String& name)
    {
        const auto fn = roomFileName (name);
        if (fn.isEmpty()) return false;
        juce::XmlElement x ("ROOM");
        x.setAttribute ("name", name.trim());  x.setAttribute ("version", 1);  x.setAttribute ("saved", juce::Time::getCurrentTime().toISO8601 (true));
        x.setAttribute ("eq0", packEq (eq[0]));  x.setAttribute ("eq1", packEq (eq[1]));
        x.setAttribute ("auto0", packEq (autoSnap[0]));  x.setAttribute ("auto1", packEq (autoSnap[1]));
        x.setAttribute ("haveAuto", haveAuto ? 1 : 0);  x.setAttribute ("autoHold", autoHold ? 1 : 0);
        x.setAttribute ("link", link ? 1 : 0);  x.setAttribute ("noiseDb", noiseDb);  x.setAttribute ("noiseOutDb", noiseOutDb);  x.setAttribute ("noiseRoute", noiseRoute);
        x.setAttribute ("avgMode", avgMode);  x.setAttribute ("delayMs", delayMs);  x.setAttribute ("refInternal", refInternal ? 1 : 0);
        x.setAttribute ("maxBoost", autoSet.maxBoost);  x.setAttribute ("maxCut", autoSet.maxCut);  x.setAttribute ("fMin", autoSet.fMin);  x.setAttribute ("fMax", autoSet.fMax);  x.setAttribute ("tilt", autoSet.tiltDbPerOct);
        x.setAttribute ("calPath", calPath);
        {
            const juce::ScopedLock sl (posLock);
            std::vector<double> pfc;  std::vector<std::vector<double>> tfs, mics;  positions.exportAll (pfc, tfs, mics);
            if (! tfs.empty())
            {
                auto* pe = x.createNewChildElement ("POSITIONS");  pe->setAttribute ("fc", packVec (pfc));
                for (size_t i = 0; i < tfs.size(); ++i) { auto* q = pe->createNewChildElement ("POS");  q->setAttribute ("tf", packVec (tfs[i]));  q->setAttribute ("mic", packVec (mics[i])); }
            }
        }
        if (haveEmpty)
        {
            auto* e = x.createNewChildElement ("EMPTY");
            e->setAttribute ("fc", packVec (emptySnap.fc));  e->setAttribute ("num", packVec (emptySnap.tfNum));  e->setAttribute ("den", packVec (emptySnap.tfDen));  e->setAttribute ("sr", emptySnap.sr);
            e->setAttribute ("rtFc", packVec (emptyRt.fc));  e->setAttribute ("rtT", packVec (emptyRt.t60));
            std::vector<double> vv;  for (int v : emptyRt.valid) vv.push_back (v);  e->setAttribute ("rtV", packVec (vv));
        }
        return x.writeTo (roomsDir().getChildFile (fn + ".room"));
    }
    bool loadRoom (const juce::String& name)
    {
        std::unique_ptr<juce::XmlElement> x (juce::XmlDocument::parse (roomsDir().getChildFile (roomFileName (name) + ".room")));
        if (x == nullptr || ! x->hasTagName ("ROOM")) return false;
        unpackEq (x->getStringAttribute ("eq0"), eq[0]);  unpackEq (x->getStringAttribute ("eq1"), eq[1]);
        unpackEq (x->getStringAttribute ("auto0"), autoSnap[0]);  unpackEq (x->getStringAttribute ("auto1"), autoSnap[1]);
        haveAuto = x->getIntAttribute ("haveAuto") != 0;  autoHold = x->getIntAttribute ("autoHold") != 0;
        link = x->getIntAttribute ("link", 1) != 0;  noiseDb = x->getDoubleAttribute ("noiseDb", -20.0);  noiseOutDb = x->getDoubleAttribute ("noiseOutDb", -10.0);
        noiseRoute = juce::jlimit (0, 3, x->getIntAttribute ("noiseRoute", 3));  avgMode = juce::jlimit (0, 2, x->getIntAttribute ("avgMode", 1));
        delayMs = juce::jlimit (0.0, 1000.0, x->getDoubleAttribute ("delayMs", 0.0));  refInternal = x->getIntAttribute ("refInternal") != 0;
        autoSet.maxBoost = x->getDoubleAttribute ("maxBoost", 3.0);  autoSet.maxCut = x->getDoubleAttribute ("maxCut", 12.0);
        autoSet.fMin = x->getDoubleAttribute ("fMin", 25.0);  autoSet.fMax = x->getDoubleAttribute ("fMax", 16000.0);  autoSet.tiltDbPerOct = x->getDoubleAttribute ("tilt", 0.0);
        canUndo = false;  noiseOn = false;
        {
            const juce::ScopedLock sl (posLock);
            positions.clear();
            if (auto* pe = x->getChildByName ("POSITIONS"))
            {
                std::vector<std::vector<double>> tfs, mics;
                for (auto* q : pe->getChildWithTagNameIterator ("POS")) { tfs.push_back (unpackVec (q->getStringAttribute ("tf")));  mics.push_back (unpackVec (q->getStringAttribute ("mic"))); }
                positions.importAll (unpackVec (pe->getStringAttribute ("fc")), tfs, mics);
            }
        }
        haveEmpty = false;  emptyRt = ra::Rt60Result();  emptySnap = ra::Snapshot();
        if (auto* e = x->getChildByName ("EMPTY"))
        {
            emptySnap.fc = unpackVec (e->getStringAttribute ("fc"));  emptySnap.tfNum = unpackVec (e->getStringAttribute ("num"));  emptySnap.tfDen = unpackVec (e->getStringAttribute ("den"));
            emptySnap.sr = e->getDoubleAttribute ("sr", 48000.0);
            haveEmpty = ! emptySnap.fc.empty() && emptySnap.fc.size() == emptySnap.tfNum.size() && emptySnap.fc.size() == emptySnap.tfDen.size();
            emptyRt.fc = unpackVec (e->getStringAttribute ("rtFc"));  emptyRt.t60 = unpackVec (e->getStringAttribute ("rtT"));
            for (double v : unpackVec (e->getStringAttribute ("rtV"))) emptyRt.valid.push_back ((int) v);
            emptyRt.range.assign (emptyRt.fc.size(), 0.0);
            emptyRt.have = ! emptyRt.fc.empty() && emptyRt.t60.size() == emptyRt.fc.size() && emptyRt.valid.size() == emptyRt.fc.size();
        }
        const auto cp = x->getStringAttribute ("calPath");
        if (cp.isNotEmpty() && juce::File (cp).existsAsFile()) loadCalFile (juce::File (cp)); else clearCal();
        pushAll();  eng.resetAverages();  save();
        return true;
    }
    bool deleteRoom (const juce::String& name) { return roomsDir().getChildFile (roomFileName (name) + ".room").deleteFile(); }
    void save()
    {
        if (! props) return;
        if (auto x = dm.createStateXml()) props->setValue ("device", x.get());
        props->setValue ("key", key);
        props->setValue ("map", juce::String (mic.load()) + "," + juce::String (ref.load()) + "," + juce::String (inL.load()) + "," + juce::String (inR.load()) + "," + juce::String (outL.load()) + "," + juce::String (outR.load()) + "," + juce::String (nzOut.load()));
        for (int c = 0; c < 2; ++c)
        {
            juce::StringArray s;  for (auto& b : eq[c]) s.add (juce::String (b.f) + " " + juce::String (b.g) + " " + juce::String (b.q));
            props->setValue ("eq" + juce::String (c), s.joinIntoString (";"));
        }
        props->setValue ("misc", juce::String (link ? 1 : 0) + "," + juce::String (noiseDb) + "," + juce::String (noiseOutDb) + "," + juce::String (noiseRoute) + "," + juce::String (avgMode) + "," + juce::String (res) + "," + juce::String (weighting) + "," + juce::String (delayMs) + "," + juce::String (refInternal ? 1 : 0) + "," + juce::String (autoSet.maxBoost) + "," + juce::String (autoSet.maxCut) + "," + juce::String (autoSet.fMin) + "," + juce::String (autoSet.fMax) + "," + juce::String (autoSet.tiltDbPerOct));
        props->setValue ("calPath", calPath);
        for (int c = 0; c < 2; ++c) { juce::StringArray a;  for (auto& b : autoSnap[c]) a.add (juce::String (b.f) + " " + juce::String (b.g) + " " + juce::String (b.q));  props->setValue ("auto" + juce::String (c), a.joinIntoString (";")); }
        props->setValue ("autoFlags", juce::String (haveAuto ? 1 : 0) + "," + juce::String (autoHold ? 1 : 0));
        props->setValue ("gateDb", gateDb);
        props->setValue ("haveEmpty", haveEmpty ? 1 : 0);
        if (haveEmpty)
        {
            props->setValue ("emptyFc", packVec (emptySnap.fc));  props->setValue ("emptyNum", packVec (emptySnap.tfNum));  props->setValue ("emptyDen", packVec (emptySnap.tfDen));
            props->setValue ("emptySr", emptySnap.sr);
            props->setValue ("emptyRtFc", packVec (emptyRt.fc));  props->setValue ("emptyRtT", packVec (emptyRt.t60));
            std::vector<double> vv;  for (int x : emptyRt.valid) vv.push_back (x);  props->setValue ("emptyRtV", packVec (vv));
        }
        props->saveIfNeeded();
    }

    // ---- audio ----
    void audioDeviceAboutToStart (juce::AudioIODevice* d) override
    {
        ready.store (false);
        { std::lock_guard<std::mutex> lk (anaMx);  eng.prepare (d->getCurrentSampleRate()); }
        pushAll();
        if (calPath.isNotEmpty()) loadCalFile (juce::File (calPath));
        ready.store (true);
    }
    void audioDeviceStopped() override { ready.store (false); }
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n, const juce::AudioIODeviceCallbackContext&) override
    {
        for (int c = 0; c < numOut; ++c) if (out[c]) juce::FloatVectorOperations::clear (out[c], n);
        if (! ready.load()) return;
        auto inp = [&] (int idx) -> const float* { return (idx >= 0 && idx < numIn) ? in[idx] : nullptr; };
        auto outp = [&] (int idx) -> float* { return (idx >= 0 && idx < numOut) ? out[idx] : nullptr; };
        const float *pm = inp (mic.load()), *pr = inp (ref.load()), *pl = inp (inL.load()), *prr = inp (inR.load());
        float *ol = outp (outL.load()), *orr = outp (outR.load()), *on = outp (nzOut.load());
        if (ol == orr) orr = nullptr;
        if (on == ol || on == orr) on = nullptr;
        if (! unlocked.load())                                         // locked: the board signal passes untouched
        {
            if (ol && pl) juce::FloatVectorOperations::copy (ol, pl, n);
            if (orr && prr) juce::FloatVectorOperations::copy (orr, prr, n);
            return;
        }
        eng.process (pm, pr, pl, prr, ol, orr, on, n);
    }

    // peak levels for the meters (0..1+)
    float level (int which) const
    {
        switch (which) { case 0: return eng.levelMic();  case 1: return eng.levelRef();  case 2: return eng.levelInL();  case 3: return eng.levelInR();  case 4: return eng.levelOutL();  default: return eng.levelOutR(); }
    }
    bool running() const { return ready.load(); }

private:
    void load()
    {
        if (! props) return;
        if (auto x = props->getXmlValue ("device")) savedDevice = std::move (x);
        key = props->getValue ("key");
        unlocked.store (rakey::isValid (key));
        auto m = juce::StringArray::fromTokens (props->getValue ("map"), ",", "");
        if (m.size() == 7) { mic = m[0].getIntValue();  ref = m[1].getIntValue();  inL = m[2].getIntValue();  inR = m[3].getIntValue();  outL = m[4].getIntValue();  outR = m[5].getIntValue();  nzOut = m[6].getIntValue(); }
        for (int c = 0; c < 2; ++c)
        {
            auto bs = juce::StringArray::fromTokens (props->getValue ("eq" + juce::String (c)), ";", "");
            if (bs.size() == ra::kBands)
                for (int i = 0; i < ra::kBands; ++i)
                {
                    auto t = juce::StringArray::fromTokens (bs[i], " ", "");
                    if (t.size() == 3) { eq[c][(size_t) i].f = juce::jlimit (20.0, 20000.0, t[0].getDoubleValue());  eq[c][(size_t) i].g = juce::jlimit (-18.0, 12.0, t[1].getDoubleValue());  eq[c][(size_t) i].q = juce::jlimit (0.3, 16.0, t[2].getDoubleValue()); }
                }
        }
        auto s = juce::StringArray::fromTokens (props->getValue ("misc"), ",", "");
        if (s.size() >= 14)
        {
            link = s[0].getIntValue() != 0;  noiseDb = s[1].getDoubleValue();  noiseOutDb = s[2].getDoubleValue();  noiseRoute = s[3].getIntValue();  avgMode = s[4].getIntValue();
            res = s[5].getIntValue();  weighting = s[6].getIntValue();  delayMs = s[7].getDoubleValue();  refInternal = s[8].getIntValue() != 0;
            autoSet.maxBoost = s[9].getDoubleValue();  autoSet.maxCut = s[10].getDoubleValue();  autoSet.fMin = s[11].getDoubleValue();  autoSet.fMax = s[12].getDoubleValue();  autoSet.tiltDbPerOct = s[13].getDoubleValue();
            if (res != 1 && res != 2 && res != 4) res = 4;
        }
        for (int c = 0; c < 2; ++c)
        {
            auto bs = juce::StringArray::fromTokens (props->getValue ("auto" + juce::String (c)), ";", "");
            if (bs.size() == ra::kBands)
                for (int i = 0; i < ra::kBands; ++i)
                {
                    auto t = juce::StringArray::fromTokens (bs[i], " ", "");
                    if (t.size() == 3) { autoSnap[c][(size_t) i].f = t[0].getDoubleValue();  autoSnap[c][(size_t) i].g = t[1].getDoubleValue();  autoSnap[c][(size_t) i].q = t[2].getDoubleValue(); }
                }
        }
        { auto fl = juce::StringArray::fromTokens (props->getValue ("autoFlags"), ",", "");  if (fl.size() == 2) { haveAuto = fl[0].getIntValue() != 0;  autoHold = fl[1].getIntValue() != 0; } }
        gateDb = props->getDoubleValue ("gateDb", -50.0);
        if (props->getIntValue ("haveEmpty", 0) != 0)
        {
            emptySnap.fc = unpackVec (props->getValue ("emptyFc"));  emptySnap.tfNum = unpackVec (props->getValue ("emptyNum"));  emptySnap.tfDen = unpackVec (props->getValue ("emptyDen"));
            emptySnap.sr = props->getDoubleValue ("emptySr", 48000.0);
            haveEmpty = ! emptySnap.fc.empty() && emptySnap.fc.size() == emptySnap.tfNum.size() && emptySnap.fc.size() == emptySnap.tfDen.size();
            emptyRt.fc = unpackVec (props->getValue ("emptyRtFc"));  emptyRt.t60 = unpackVec (props->getValue ("emptyRtT"));
            for (double x : unpackVec (props->getValue ("emptyRtV"))) emptyRt.valid.push_back ((int) x);
            emptyRt.range.assign (emptyRt.fc.size(), 0.0);
            emptyRt.have = ! emptyRt.fc.empty() && emptyRt.t60.size() == emptyRt.fc.size() && emptyRt.valid.size() == emptyRt.fc.size();
        }
        calPath = props->getValue ("calPath");  if (calPath.isNotEmpty()) calName = juce::File (calPath).getFileName();
    }

    void run() override
    {
        while (! threadShouldExit())
        {
            bool did = false;
            if (ready.load())
            {
                std::lock_guard<std::mutex> lk (anaMx);
                if (findReq.exchange (false))
                {
                    double d = 0, q = 0;  const bool ok = eng.findDelay (d, q);
                    foundMs.store (d / eng.sampleRate() * 1000.0);  foundQ.store (q);  foundOk.store (ok);  findDone.store (true);
                }
                did = eng.analyzeStep();
            }
            if (! did) wait (6);
        }
    }

    std::mutex anaMx;
    std::unique_ptr<juce::PropertiesFile> props;
    std::unique_ptr<juce::XmlElement> savedDevice;
    juce::String key;
    std::atomic<bool> unlocked { false }, ready { false }, findReq { false }, findDone { false }, foundOk { false };
    std::atomic<double> foundMs { 0 }, foundQ { 0 };
};
