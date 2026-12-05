#include "MainComponent.h"

#ifndef RA_BUILD_TAG
#define RA_BUILD_TAG "dev"
#endif

namespace
{
const juce::Colour kBg (0xff15161a), kPanel (0xff1e1f24), kInk (0xffdcdcd6), kDim (0xff8c8c88), kGrid (0xff34353b), kRef (0xff3d8bff), kMic (0xffff8a2a),
                   kGreen (0xff35d05a), kYellow (0xffe6c424), kRed (0xffff3b2a), kAmber (0xffffb347), kEqC (0xff52ff8a);
juce::Font sans (float h, bool bold = true) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
juce::Font mono (float h) { return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), h, juce::Font::bold)); }
double toDb (double p) { return 10.0 * std::log10 (std::max (p, 1e-14)); }
juce::String fmtHz (double f) { return f >= 1000 ? juce::String (f / 1000.0, f >= 10000 ? 1 : 2) + " k" : juce::String (juce::roundToInt (f)) + " Hz"; }
const char* kFLabels[] = { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };
const double kFVals[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };

void setupSlider (juce::Slider& s, double lo, double hi, double step, double v, const juce::String& suffix, int w = 60)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, w, 20);
    s.setRange (lo, hi, step);  s.setValue (v, juce::dontSendNotification);  s.setTextValueSuffix (suffix);
    s.setColour (juce::Slider::trackColourId, juce::Colour (0xff5a5d68));  s.setColour (juce::Slider::thumbColourId, kAmber);
    s.setColour (juce::Slider::textBoxTextColourId, kInk);  s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0b0c0f));
    s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff3a3c44));
}
void setupCombo (juce::ComboBox& c, std::initializer_list<const char*> items, int sel)
{
    int id = 1;  for (auto* t : items) c.addItem (t, id++);
    c.setSelectedId (sel, juce::dontSendNotification);
    c.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0b0c0f));  c.setColour (juce::ComboBox::textColourId, kInk);
    c.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff3a3c44));
}
void setupBar (juce::Slider& s, double lo, double hi, double step, double mid, double v)
{
    s.setSliderStyle (juce::Slider::LinearBar);  s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);
    s.setRange (lo, hi, step);  if (mid > 0) s.setSkewFactorFromMidPoint (mid);
    s.setValue (v, juce::dontSendNotification);  s.setTextBoxIsEditable (true);
    s.setColour (juce::Slider::trackColourId, juce::Colour (0xff3b3e48));  s.setColour (juce::Slider::textBoxTextColourId, kInk);
    s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff2a2c33));
    s.setMouseDragSensitivity (250);
}

// the dialog: the audio device and which device channel is which signal
class SettingsPanel : public juce::Component
{
public:
    explicit SettingsPanel (AppEngine& e) : en (e), sel (e.dm, 0, 32, 0, 32, false, false, false, false)
    {
        addAndMakeVisible (sel);
        const char* nm[7] = { "MIC IN", "REFERENCE IN (board)", "L IN (board)", "R IN (board)", "L OUT (to crossover)", "R OUT (to crossover)", "NOISE OUT (to the board)" };
        for (int i = 0; i < 7; ++i)
        {
            lbl[i].setText (nm[i], juce::dontSendNotification);  lbl[i].setColour (juce::Label::textColourId, juce::Colours::white);
            addAndMakeVisible (lbl[i]);  addAndMakeVisible (box[i]);
            box[i].onChange = [this, i] { apply (i); };
        }
        en.dm.addChangeListener (&listener);
        listener.owner = this;
        fill();
        setSize (640, 700);
    }
    ~SettingsPanel() override { en.dm.removeChangeListener (&listener); }
    void resized() override
    {
        sel.setBounds (0, 0, getWidth(), 440);
        for (int i = 0; i < 7; ++i) { lbl[i].setBounds (16, 452 + i * 34, 250, 26);  box[i].setBounds (280, 452 + i * 34, 330, 26); }
    }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff25262b)); }
    void fill()
    {
        auto names = [] (const juce::StringArray& all, const juce::BigInteger& mask)
        {
            juce::StringArray o;  for (int i = 0; i < all.size(); ++i) if (mask[i]) o.add (all[i]);  return o;
        };
        juce::StringArray ins, outs;
        if (auto* d = en.dm.getCurrentAudioDevice()) { ins = names (d->getInputChannelNames(), d->getActiveInputChannels());  outs = names (d->getOutputChannelNames(), d->getActiveOutputChannels()); }
        std::atomic<int>* cur[7] = { &en.mic, &en.ref, &en.inL, &en.inR, &en.outL, &en.outR, &en.nzOut };
        for (int i = 0; i < 7; ++i)
        {
            const bool isIn = i < 4;
            auto& names2 = isIn ? ins : outs;
            box[i].clear (juce::dontSendNotification);
            box[i].addItem ("none", 1);
            for (int k = 0; k < names2.size(); ++k) box[i].addItem (juce::String (k + 1) + ":  " + names2[k], k + 2);
            box[i].setSelectedId (cur[i]->load() + 2, juce::dontSendNotification);
        }
    }
private:
    void apply (int i)
    {
        std::atomic<int>* cur[7] = { &en.mic, &en.ref, &en.inL, &en.inR, &en.outL, &en.outR, &en.nzOut };
        cur[i]->store (box[i].getSelectedId() - 2);
        en.save();
    }
    struct L : juce::ChangeListener { SettingsPanel* owner = nullptr;  void changeListenerCallback (juce::ChangeBroadcaster*) override { if (owner) owner->fill(); } } listener;
    AppEngine& en;
    juce::AudioDeviceSelectorComponent sel;
    juce::Label lbl[7];
    juce::ComboBox box[7];
};
}

// ------------------------------------------------------------------------------------------------------------
MainComponent::MainComponent (AppEngine& e) : en (e)
{
    setSize (W, H);
    auto add = [this] (juce::Component& c, std::vector<juce::Component*>* grp, int x, int y, int w, int h)
    { addAndMakeVisible (c);  c.setBounds (x, y, w, h);  if (grp) grp->push_back (&c); };
    for (auto* b : { &tabMeasure, &tabEq }) { b->setClickingTogglesState (false); }
    tabMeasure.onClick = [this] { setPage (0); };  tabEq.onClick = [this] { setPage (1); };
    add (tabMeasure, nullptr, 170, 12, 120, 30);  add (tabEq, nullptr, 296, 12, 120, 30);  add (settingsBtn, nullptr, 1090, 12, 180, 30);
    settingsBtn.onClick = [this] { openSettings(); };
    // ---- rooms ----
    add (roomBox, nullptr, 440, 12, 240, 30);  roomBox.setEditableText (true);  roomBox.setTextWhenNothingSelected ("type a room name ...");
    roomBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0b0c0f));  roomBox.setColour (juce::ComboBox::textColourId, kInk);  roomBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff3a3c44));
    roomBox.setTooltip ("Rooms: pick a saved room, or type a new name and press SAVE ROOM");
    add (saveRoomBtn, nullptr, 688, 12, 100, 30);  add (loadRoomBtn, nullptr, 794, 12, 100, 30);  add (delRoomBtn, nullptr, 900, 12, 80, 30);
    saveRoomBtn.setTooltip ("Save the EQ, auto-set curve and hold, delay, noise and auto-EQ settings, mic cal file, stored positions and the EMPTY reading under this name");
    loadRoomBtn.setTooltip ("Load the room named in the box (the audio device and channel map are not changed)");
    saveRoomBtn.onClick = [this]
    {
        const auto n = roomBox.getText().trim();
        if (n.isEmpty()) { msg = "Type a room name in the box first.";  return; }
        const bool had = AppEngine::roomExists (n);
        msg = en.saveRoom (n) ? (had ? "Room \"" + n + "\" updated." : "Room \"" + n + "\" saved.") : "Could not save the room (check the name and the Documents folder).";
        refreshRooms (n);
    };
    loadRoomBtn.onClick = [this]
    {
        const auto n = roomBox.getText().trim();
        if (en.eng.rt60State() != 0) { msg = "Wait for the RT60 run to finish.";  return; }
        if (n.isEmpty() || ! AppEngine::roomExists (n)) { msg = "No saved room with that name.";  return; }
        if (en.loadRoom (n)) { syncControlsFromEngine();  msg = "Room \"" + n + "\" loaded. The reading restarts; run the noise again to see it."; } else msg = "That room file could not be read.";
    };
    delRoomBtn.onClick = [this]
    {
        const auto n = roomBox.getText().trim();
        if (n.isEmpty() || ! AppEngine::roomExists (n)) { msg = "No saved room with that name.";  return; }
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle ("Delete room")
                                          .withMessage ("Delete the saved room \"" + n + "\"? This cannot be undone.").withButton ("Delete").withButton ("Cancel"),
                                      [this, n] (int r) { if (r == 1) { en.deleteRoom (n);  msg = "Room \"" + n + "\" deleted.";  refreshRooms(); } });
    };
    refreshRooms();

    // ---- MEASURE controls ----
    add (noiseBtn, &measureComps, 170, 620, 80, 26);  noiseBtn.setClickingTogglesState (true);  noiseBtn.setToggleState (en.noiseOn, juce::dontSendNotification);
    noiseBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffa83a8a));
    noiseBtn.setTooltip ("Pink periodic noise on / off (fades in and out)");
    noiseBtn.onClick = [this] { en.noiseOn = noiseBtn.getToggleState();  en.pushAll(); };
    setupSlider (noiseLevel, -60, 0, 0.5, en.noiseDb, " dB", 62);  add (noiseLevel, &measureComps, 256, 620, 230, 26);
    noiseLevel.setTooltip ("Noise level in the EQ chain, dB re full scale (RMS)");
    noiseLevel.onValueChange = [this] { en.noiseDb = noiseLevel.getValue();  en.pushAll();  en.save(); };
    setupCombo (routeBox, { "chain: OFF", "chain: L", "chain: R", "chain: L+R" }, 1);
    routeBox.setSelectedId (en.noiseRoute == 3 ? 1 : en.noiseRoute + 2, juce::dontSendNotification);
    add (routeBox, &measureComps, 494, 620, 110, 26);
    routeBox.setTooltip ("Put the noise into the EQ chain (before the EQ, so the speakers play it). OFF = only the NOISE OUT jack.");
    routeBox.onChange = [this] { const int id = routeBox.getSelectedId();  en.noiseRoute = id == 1 ? 3 : id - 2;  en.pushAll();  en.save(); };
    setupSlider (noiseOutLevel, -60, 0, 0.5, en.noiseOutDb, " dB", 62);  add (noiseOutLevel, &measureComps, 612, 620, 230, 26);
    noiseOutLevel.setTooltip ("Level on the NOISE OUT jack that goes to the board");
    noiseOutLevel.onValueChange = [this] { en.noiseOutDb = noiseOutLevel.getValue();  en.pushAll();  en.save(); };
    setupCombo (refBox, { "REF: input", "REF: internal" }, en.refInternal ? 2 : 1);  add (refBox, &measureComps, 852, 620, 130, 26);
    refBox.setTooltip ("Reference = the board's signal on the REFERENCE input, or the unit's own noise (the delay finder then also covers the loop through the board).");
    refBox.onChange = [this] { en.refInternal = refBox.getSelectedId() == 2;  en.pushAll();  en.eng.resetAverages();  en.save(); };

    delaySl.setSliderStyle (juce::Slider::IncDecButtons);  delaySl.setRange (0.0, 1000.0, 0.01);  delaySl.setValue (en.delayMs, juce::dontSendNotification);
    delaySl.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 90, 26);  delaySl.setTextValueSuffix (" ms");  delaySl.setIncDecButtonsMode (juce::Slider::incDecButtonsDraggable_AutoDirection);
    delaySl.setColour (juce::Slider::textBoxTextColourId, kInk);  delaySl.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0b0c0f));
    delaySl.setTooltip ("Delay of the reference so it lines up with the mic (drag, or type a value)");
    add (delaySl, &measureComps, 170, 658, 170, 26);
    delaySl.onValueChange = [this] { en.delayMs = delaySl.getValue();  en.pushAll();  en.eng.resetAverages();  en.save(); };
    add (autoDelayBtn, &measureComps, 346, 658, 64, 26);
    autoDelayBtn.setTooltip ("Find the delay automatically (needs the noise running and heard by the mic)");
    autoDelayBtn.onClick = [this] { en.requestDelayFind();  msg = en.findMsg; };
    distLbl.setColour (juce::Label::textColourId, kDim);  distLbl.setFont (sans (12.0f, false));  add (distLbl, &measureComps, 416, 658, 120, 26);
    setupCombo (avgBox, { "avg: FAST", "avg: MEDIUM", "avg: SLOW" }, en.avgMode + 1);  add (avgBox, &measureComps, 540, 658, 120, 26);
    avgBox.onChange = [this] { en.avgMode = avgBox.getSelectedId() - 1;  en.pushAll();  en.save(); };
    add (resetAvgBtn, &measureComps, 666, 658, 110, 26);  resetAvgBtn.onClick = [this] { en.eng.resetAverages(); };
    setupCombo (resBox, { "1/3 oct", "1/6 oct", "1/12 oct" }, en.res == 4 ? 1 : en.res == 2 ? 2 : 3);  add (resBox, &measureComps, 784, 658, 100, 26);
    resBox.onChange = [this] { const int id = resBox.getSelectedId();  en.res = id == 1 ? 4 : id == 2 ? 2 : 1;  en.save(); };
    setupCombo (wBox, { "weighting: FLAT / Z", "weighting: C", "weighting: A" }, en.weighting + 1);  add (wBox, &measureComps, 890, 658, 160, 26);
    wBox.setTooltip ("Applies to the RTA bars only. The transfer function is never weighted.");
    wBox.onChange = [this] { en.weighting = wBox.getSelectedId() - 1;  en.save(); };

    add (calLoadBtn, &measureComps, 170, 696, 64, 26);  add (calClearBtn, &measureComps, 240, 696, 64, 26);
    calLoadBtn.setTooltip ("Load the mic's calibration file (frequency + dB, like the files that come with measurement mics)");
    calLoadBtn.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Mic calibration file", juce::File(), "*.txt;*.cal;*.frd;*.csv");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f.existsAsFile()) { if (en.loadCalFile (f)) msg = "Mic calibration loaded: " + f.getFileName();  else msg = "That file has no frequency / dB list."; en.save(); }
        });
    };
    calClearBtn.onClick = [this] { en.clearCal();  en.save();  msg = "Mic calibration removed."; };
    calLbl.setColour (juce::Label::textColourId, kDim);  calLbl.setFont (sans (12.0f, false));  add (calLbl, &measureComps, 310, 696, 230, 26);
    add (storeBtn, &measureComps, 548, 696, 140, 26);  add (clearPosBtn, &measureComps, 694, 696, 150, 26);  add (avgViewBtn, &measureComps, 850, 696, 130, 26);
    avgViewBtn.setClickingTogglesState (true);
    storeBtn.setTooltip ("Keep the present reading as one mic position (move the mic, wait for it to settle, store again; up to 8)");
    storeBtn.onClick = [this]
    {
        const juce::ScopedLock sl (en.posLock);
        auto s = en.eng.snapshot();
        if (s.frames < 8) { msg = "Let the reading settle first (a few seconds of noise).";  return; }
        if (! en.positions.add (s)) msg = "Positions full (8). Clear them first."; else msg = "Position " + juce::String (en.positions.count()) + " stored.";
    };
    clearPosBtn.onClick = [this] { const juce::ScopedLock sl (en.posLock);  en.positions.clear();  avgViewBtn.setToggleState (false, juce::dontSendNotification); };
    posLbl.setColour (juce::Label::textColourId, kAmber);  posLbl.setFont (sans (13.0f));  add (posLbl, &measureComps, 986, 696, 120, 26);

    // LIVE (program material), empty-room comparison, RT60
    add (liveBtn, &measureComps, 990, 620, 70, 26);  liveBtn.setClickingTogglesState (true);  liveBtn.setToggleState (en.live, juce::dontSendNotification);
    liveBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffb02a2a));
    liveBtn.setTooltip ("Measure on the show itself. Averaging pauses while the board signal is below the gate (silence between songs), and points with weak coherence are not drawn.");
    liveBtn.onClick = [this]
    {
        en.live = liveBtn.getToggleState();
        if (en.live) { en.avgMode = 2;  avgBox.setSelectedId (3, juce::dontSendNotification); }
        en.pushAll();  en.eng.resetAverages();  en.save();
        msg = en.live ? "LIVE: the average is slow and only runs while the board signal is above the gate." : "LIVE off.";
    };
    setupSlider (gateSl, -80, -20, 1, en.gateDb, " dB", 58);  add (gateSl, &measureComps, 1066, 620, 204, 26);
    gateSl.setTooltip ("LIVE gate: the reference level (dB re full scale, RMS) below which the reading is not averaged");
    gateSl.onValueChange = [this] { en.gateDb = gateSl.getValue();  en.pushAll();  en.save(); };
    add (saveEmptyBtn, &measureComps, 1056, 658, 100, 26);
    saveEmptyBtn.setTooltip ("Keep the present reading (and the last RT60) as the EMPTY room, for the comparison later with the audience in");
    saveEmptyBtn.onClick = [this]
    {
        auto sn = en.eng.snapshot();
        if (sn.frames < 8) { msg = "Let the reading settle first, then save it as the EMPTY room.";  return; }
        en.saveEmpty (sn, rtRes);
        msg = rtRes.have ? "Saved as EMPTY (response and RT60)." : "Saved as EMPTY (response only; run MEASURE RT60 first to keep that too).";
    };
    add (compareBtn, &measureComps, 1162, 658, 108, 26);  compareBtn.setClickingTogglesState (true);
    compareBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff1f7fa0));
    compareBtn.setTooltip ("Show the saved EMPTY response (grey) and the change now - empty (cyan)");
    add (rtBtn, &measureComps, 1112, 696, 158, 26);
    rtBtn.setTooltip ("RT60 by interrupted pink noise: 4 x (3 s noise, then 3 s decay). Needs the noise to reach the room (chain L/R or NOISE OUT to the board). Keep the room quiet.");
    rtBtn.onClick = [this]
    {
        if (! en.running()) { msg = "No audio device running.";  return; }
        if (en.noiseRoute == 3 && en.nzOut.load() < 0) { msg = "RT60 needs the noise to reach the room: set chain L / R / L+R, or a NOISE OUT channel that feeds the board.";  return; }
        en.noiseOn = false;  noiseBtn.setToggleState (false, juce::dontSendNotification);  en.pushAll();
        if (en.eng.startRt60 (4)) msg = "RT60 running: 4 x (3 s noise, 3 s decay). Keep the room quiet."; else msg = "RT60 is already running.";
    };

    // ---- EQ controls ----
    add (sideBtn, &eqComps, 170, 592, 90, 26);  add (linkBtn, &eqComps, 266, 592, 120, 26);  add (bypassBtn, &eqComps, 392, 592, 110, 26);
    add (resetEqBtn, &eqComps, 508, 592, 100, 26);  add (undoBtn, &eqComps, 614, 592, 80, 26);
    linkBtn.setClickingTogglesState (true);  linkBtn.setToggleState (en.link, juce::dontSendNotification);
    bypassBtn.setClickingTogglesState (true);  bypassBtn.setToggleState (en.eqBypass, juce::dontSendNotification);
    sideBtn.onClick = [this] { en.selSide ^= 1;  sideBtn.setButtonText (en.selSide ? "EDIT: R" : "EDIT: L");  syncBandSliders(); };
    sideBtn.setTooltip ("Which side the band controls edit (when the sides are not linked)");
    linkBtn.onClick = [this] { en.link = linkBtn.getToggleState();  linkBtn.setButtonText (en.link ? "L/R LINKED" : "L/R SEPARATE");  if (en.link) { en.eq[1 - en.selSide] = en.eq[en.selSide];  applyEq(); }  en.save(); };
    linkBtn.setButtonText (en.link ? "L/R LINKED" : "L/R SEPARATE");
    bypassBtn.onClick = [this] { en.eqBypass = bypassBtn.getToggleState();  en.pushAll(); };
    resetEqBtn.onClick = [this] { en.setEqSets (ra::defaultEq(), ra::defaultEq());  syncBandSliders();  en.save();  msg = "EQ reset to flat."; };
    undoBtn.onClick = [this] { en.undo();  syncBandSliders();  en.save(); };
    add (autoEqBtn, &eqComps, 170, 630, 160, 40);  autoEqBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1c6b3a));  autoEqBtn.onClick = [this] { doAutoEq(); };
    autoEqBtn.setTooltip ("Fit the 10 bands to the measured response. Press again after the new reading settles to refine it.");
    add (holdBtn, &eqComps, 170, 676, 160, 26);  holdBtn.setClickingTogglesState (true);  holdBtn.setToggleState (en.autoHold, juce::dontSendNotification);
    holdBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffa86a1a));
    holdBtn.setTooltip ("On: AUTO EQ is blocked so the curve it set cannot be changed by accident. You can still edit the bands by hand. Switch off to run the auto-set again.");
    holdBtn.onClick = [this] { en.autoHold = holdBtn.getToggleState();  en.save(); };
    add (backAutoBtn, &eqComps, 340, 676, 200, 26);
    backAutoBtn.setTooltip ("Go back to the curve the last auto-set produced (undoes your hand edits)");
    backAutoBtn.onClick = [this] { if (en.haveAuto) { en.backToAuto();  syncBandSliders();  en.save();  msg = "Back to the auto-set curve."; } };
    setupCombo (fromBox, { "from: LIVE reading", "from: POSITION AVERAGE" }, 1);  add (fromBox, &eqComps, 340, 634, 200, 26);
    setupSlider (boostSl, 0, 9, 0.5, en.autoSet.maxBoost, " dB", 60);  add (boostSl, &eqComps, 640, 630, 230, 26);
    setupSlider (cutSl, 3, 18, 0.5, en.autoSet.maxCut, " dB", 60);  add (cutSl, &eqComps, 640, 660, 230, 26);
    setupSlider (loSl, 20, 200, 1, en.autoSet.fMin, " Hz", 62);  add (loSl, &eqComps, 960, 630, 230, 26);
    setupSlider (hiSl, 2000, 20000, 50, en.autoSet.fMax, " Hz", 66);  add (hiSl, &eqComps, 960, 660, 230, 26);
    setupSlider (tiltSl, -3, 0, 0.1, en.autoSet.tiltDbPerOct, " dB/oct", 80);  add (tiltSl, &eqComps, 640, 700, 230, 26);
    boostSl.onValueChange = [this] { en.autoSet.maxBoost = boostSl.getValue(); };  cutSl.onValueChange = [this] { en.autoSet.maxCut = cutSl.getValue(); };
    loSl.onValueChange = [this] { en.autoSet.fMin = loSl.getValue(); };  hiSl.onValueChange = [this] { en.autoSet.fMax = hiSl.getValue(); };
    tiltSl.onValueChange = [this] { en.autoSet.tiltDbPerOct = tiltSl.getValue(); };
    for (int i = 0; i < ra::kBands; ++i)
    {
        const int x = 170 + i * 110;
        setupBar (bandF[i], 20, 20000, 1, 1000, 1000);  setupBar (bandG[i], -18, 12, 0.1, 0, 0);  setupBar (bandQ[i], 0.3, 16, 0.05, 1.5, 1.4);
        bandF[i].textFromValueFunction = [] (double v) { return fmtHz (v); };
        bandG[i].textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String (v, 1) + " dB"; };
        bandQ[i].textFromValueFunction = [] (double v) { return "Q " + juce::String (v, 2); };
        bandF[i].valueFromTextFunction = [] (const juce::String& t) { auto s = t.trim().toLowerCase();  double v = s.getDoubleValue();  if (s.contains ("k")) v *= 1000.0;  return v; };
        bandG[i].setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);
        add (bandF[i], &eqComps, x + 4, 386, 102, 22);  add (bandG[i], &eqComps, x + 4, 410, 102, 22);  add (bandQ[i], &eqComps, x + 4, 434, 102, 22);
        auto push = [this, i] { auto& s = en.eq[en.selSide][(size_t) i];  s.f = bandF[i].getValue();  s.g = bandG[i].getValue();  s.q = bandQ[i].getValue();  selBand = i;  applyEq(); };
        bandF[i].onValueChange = push;  bandG[i].onValueChange = push;  bandQ[i].onValueChange = push;
    }
    syncBandSliders();

    // ---- the key ----
    keyBox.setFont (sans (24.0f));  keyBox.setTextToShowWhenEmpty ("ENTER KEY", kDim);  keyBox.setJustification (juce::Justification::centred);
    keyBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff060606));  keyBox.setColour (juce::TextEditor::textColourId, kInk);
    keyBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff77777a));  keyBox.setColour (juce::TextEditor::focusedOutlineColourId, kAmber);
    keyBox.onReturnKey = [this] { tryUnlock(); };
    add (keyBox, nullptr, 410, 300, 340, 44);  add (unlockBtn, nullptr, 764, 300, 110, 44);  unlockBtn.onClick = [this] { tryUnlock(); };

    en.pushAll();
    setPage (0);
    startTimerHz (30);
}

MainComponent::~MainComponent() { stopTimer(); }

void MainComponent::setPage (int p) { page = p;  updateVisibility();  repaint(); }

void MainComponent::updateVisibility()
{
    locked = ! en.isUnlocked();
    for (auto* c : measureComps) c->setVisible (! locked && page == 0);
    for (auto* c : eqComps) c->setVisible (! locked && page == 1);
    for (auto* c : std::initializer_list<juce::Component*> { &roomBox, &saveRoomBtn, &loadRoomBtn, &delRoomBtn }) c->setVisible (! locked);
    keyBox.setVisible (locked);  unlockBtn.setVisible (locked);
    tabMeasure.setToggleState (page == 0, juce::dontSendNotification);  tabEq.setToggleState (page == 1, juce::dontSendNotification);
    tabMeasure.setColour (juce::TextButton::buttonColourId, page == 0 ? juce::Colour (0xff3a5aa0) : juce::Colour (0xff2a2b30));
    tabEq.setColour (juce::TextButton::buttonColourId, page == 1 ? juce::Colour (0xff3a5aa0) : juce::Colour (0xff2a2b30));
}

void MainComponent::tryUnlock()
{
    if (en.tryKey (keyBox.getText())) { keyMsg.clear();  keyBox.clear();  en.pushAll();  updateVisibility(); }
    else keyMsg = "That key is not right.";
    repaint();
}

void MainComponent::openSettings()
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new SettingsPanel (en));
    o.dialogTitle = "Audio device and channels";  o.dialogBackgroundColour = juce::Colour (0xff25262b);
    o.escapeKeyTriggersCloseButton = true;  o.useNativeTitleBar = true;  o.resizable = false;
    o.launchAsync();
}

void MainComponent::applyEq()
{
    if (en.link) en.eq[1 - en.selSide] = en.eq[en.selSide];
    en.eng.setEq (0, en.eq[0]);  en.eng.setEq (1, en.eq[1]);
}

void MainComponent::refreshRooms (const juce::String& select)
{
    const auto keep = select.isNotEmpty() ? select : roomBox.getText();
    roomBox.clear (juce::dontSendNotification);
    auto names = AppEngine::roomNames();
    for (int i = 0; i < names.size(); ++i) roomBox.addItem (names[i], i + 1);
    roomBox.setText (keep, juce::dontSendNotification);
}

void MainComponent::syncControlsFromEngine()
{
    const auto q = juce::dontSendNotification;
    noiseBtn.setToggleState (en.noiseOn, q);  noiseLevel.setValue (en.noiseDb, q);  noiseOutLevel.setValue (en.noiseOutDb, q);
    routeBox.setSelectedId (en.noiseRoute == 3 ? 1 : en.noiseRoute + 2, q);
    refBox.setSelectedId (en.refInternal ? 2 : 1, q);  delaySl.setValue (en.delayMs, q);  avgBox.setSelectedId (en.avgMode + 1, q);
    boostSl.setValue (en.autoSet.maxBoost, q);  cutSl.setValue (en.autoSet.maxCut, q);  loSl.setValue (en.autoSet.fMin, q);  hiSl.setValue (en.autoSet.fMax, q);  tiltSl.setValue (en.autoSet.tiltDbPerOct, q);
    linkBtn.setToggleState (en.link, q);  linkBtn.setButtonText (en.link ? "L/R LINKED" : "L/R SEPARATE");
    holdBtn.setToggleState (en.autoHold, q);
    avgViewBtn.setToggleState (false, q);
    syncBandSliders();  repaint();
}

void MainComponent::syncBandSliders()
{
    for (int i = 0; i < ra::kBands; ++i)
    {
        const auto& b = en.eq[en.selSide][(size_t) i];
        bandF[i].setValue (b.f, juce::dontSendNotification);  bandG[i].setValue (b.g, juce::dontSendNotification);  bandQ[i].setValue (b.q, juce::dontSendNotification);
    }
}

void MainComponent::doAutoEq()
{
    if (en.autoHold && en.haveAuto) { msg = "The auto-set curve is held. Switch HOLD AUTO off to run AUTO EQ again (your hand edits stay allowed).";  return; }
    std::vector<double> fc, tf, coh;  bool valid = true;
    if (fromBox.getSelectedId() == 2)
    {
        const juce::ScopedLock sl (en.posLock);
        if (en.positions.count() < 1) { msg = "No stored positions yet (MEASURE page: STORE POSITION).";  return; }
        fc = en.positions.centres();  tf = en.positions.averageTfDb();  coh.assign (fc.size(), 1.0);
    }
    else
    {
        auto s = en.eng.snapshot();
        if (s.frames < 8) { msg = "Run the noise and let the reading settle first.";  return; }
        fc = s.fc;  tf = s.tfDb();  coh = s.coh();  valid = s.cohValid;
    }
    const auto next = ra::autoEq (fc, tf, coh, valid, en.eq[en.selSide], en.sampleRate(), en.autoSet);
    en.setEqSets (en.link ? next : (en.selSide == 0 ? next : en.eq[0]), en.link ? next : (en.selSide == 1 ? next : en.eq[1]));
    en.markAuto();  holdBtn.setToggleState (true, juce::dontSendNotification);
    syncBandSliders();  en.save();
    msg = "Auto EQ applied to " + juce::String (en.link ? "L and R" : (en.selSide ? "R" : "L")) + ". The curve is now held. Switch HOLD AUTO off to refine it, or UNDO.";
    en.eng.resetAverages();
}

// ---- display data ------------------------------------------------------------------------------------
void MainComponent::refreshDisplay()
{
    lastSnap = en.eng.snapshot();
    const auto& s = lastSnap;
    dFrames = s.frames;  haveData = s.frames > 0 && ! s.fc.empty();
    if (! haveData) return;
    std::vector<double> pr, pm, num, den, cn, cc;  std::vector<int> idx;
    ra::combineBands (s.refP, en.res, pr, idx);  ra::combineBands (s.micP, en.res, pm, idx);
    ra::combineBands (s.tfNum, en.res, num, idx);  ra::combineBands (s.tfDen, en.res, den, idx);
    ra::combineBands (s.cohNum, en.res, cn, idx);  ra::combineBands (s.cohCnt, en.res, cc, idx);
    const size_t n = idx.size();
    dFc.resize (n);  dRef.resize (n);  dMic.resize (n);  dTf.resize (n);  dCoh.resize (n);
    double mx = -200, tfm = 0;  int tc = 0;
    totRef = totMic = 0;
    for (size_t j = 0; j < n; ++j)
    {
        const double f = s.fc[(size_t) idx[j]], w = ra::weightingDb (en.weighting, f);
        dFc[j] = f;  dRef[j] = toDb (pr[j]) + w;  dMic[j] = toDb (pm[j]) + w;
        dTf[j] = toDb (num[j] / std::max (den[j], 1e-30));  dCoh[j] = cc[j] > 0 ? std::min (1.0, cn[j] / cc[j]) : 0.0;
        mx = std::max ({ mx, dRef[j], dMic[j] });
        if (f >= 400 && f <= 2000) { tfm += dTf[j];  ++tc; }
    }
    for (size_t i = 0; i < s.fc.size(); ++i) { totRef += s.refP[i] * std::pow (10.0, ra::weightingDb (en.weighting, s.fc[i]) / 10.0);  totMic += s.micP[i] * std::pow (10.0, ra::weightingDb (en.weighting, s.fc[i]) / 10.0); }
    totRef = toDb (totRef);  totMic = toDb (totMic);
    tfOffset = tc ? tfm / tc : 0.0;
    for (auto& v : dTf) v -= tfOffset;
    const double target = std::ceil ((mx + 1.0) / 10.0) * 10.0;
    rtaTop += (target - rtaTop) * 0.15;
    // the response on the EQ page (1/6 octave) and the average of stored positions
    std::vector<double> nm, dn;  std::vector<int> ix2;
    ra::combineBands (s.tfNum, 2, nm, ix2);  ra::combineBands (s.tfDen, 2, dn, ix2);
    eqFc.resize (ix2.size());  eqTf.resize (ix2.size());  double m2 = 0;  int c2 = 0;
    for (size_t j = 0; j < ix2.size(); ++j) { eqFc[j] = s.fc[(size_t) ix2[j]];  eqTf[j] = toDb (nm[j] / std::max (dn[j], 1e-30));  if (eqFc[j] >= 400 && eqFc[j] <= 2000) { m2 += eqTf[j];  ++c2; } }
    for (auto& v : eqTf) v -= c2 ? m2 / c2 : 0.0;
    // empty-room comparison on the same display bands
    haveCmp = false;  dEmpty.clear();  dDiff.clear();
    if (en.haveEmpty && en.emptySnap.fc.size() == s.fc.size() && ! s.fc.empty() && std::fabs (en.emptySnap.fc.front() - s.fc.front()) < 1e-6)
    {
        std::vector<double> en2, ed2;  std::vector<int> ixe;
        ra::combineBands (en.emptySnap.tfNum, en.res, en2, ixe);  ra::combineBands (en.emptySnap.tfDen, en.res, ed2, ixe);
        if (ixe.size() == idx.size())
        {
            double em = 0;  int ec = 0;
            dEmpty.resize (n);
            for (size_t j = 0; j < n; ++j) { dEmpty[j] = toDb (en2[j] / std::max (ed2[j], 1e-30));  if (dFc[j] >= 400 && dFc[j] <= 2000) { em += dEmpty[j];  ++ec; } }
            for (auto& v : dEmpty) v -= ec ? em / ec : 0.0;
            dDiff.resize (n);  double h = 0, l = 0;  int hc = 0, lc = 0;
            for (size_t j = 0; j < n; ++j)
            {
                dDiff[j] = dTf[j] - dEmpty[j];
                if (dFc[j] >= 4000 && dFc[j] <= 12000 && dCoh[j] > 0.5) { h += dDiff[j];  ++hc; }
                if (dFc[j] >= 63 && dFc[j] <= 250 && dCoh[j] > 0.5) { l += dDiff[j];  ++lc; }
            }
            hfChange = hc ? h / hc : 0.0;  lfChange = lc ? l / lc : 0.0;  haveCmp = true;
        }
    }
    dAvg.clear();
    {
        const juce::ScopedLock sl (en.posLock);
        if (en.positions.count() > 0)
        {
            const auto a = en.positions.averageTfDb();  double am = 0;  int ac = 0;
            for (size_t i = 0; i < a.size(); ++i) if (s.fc[i] >= 400 && s.fc[i] <= 2000) { am += a[i];  ++ac; }
            for (size_t j = 0; j < idx.size(); ++j) dAvg.push_back (a[(size_t) idx[j]] - (ac ? am / ac : 0.0));
        }
        posLbl.setText (en.positions.count() > 0 ? juce::String (en.positions.count()) + " / 8 positions" : "", juce::dontSendNotification);
    }
}

void MainComponent::timerCallback()
{
    if (locked != ! en.isUnlocked()) updateVisibility();
    refreshDisplay();
    holdBtn.setToggleState (en.autoHold, juce::dontSendNotification);
    autoEqBtn.setEnabled (! (en.autoHold && en.haveAuto));
    backAutoBtn.setEnabled (en.haveAuto && en.eqDiffersFromAuto());
    distLbl.setText ("= " + juce::String (343.0 * en.delayMs / 1000.0, 1) + " m", juce::dontSendNotification);
    calLbl.setText (en.calName.isEmpty() ? "mic cal: none" : "mic cal: " + en.calName, juce::dontSendNotification);
    {
        const int rs = en.eng.rt60State();
        if (rtPrev != 0 && rs == 0)
        {
            rtRes = en.eng.rt60Result();  en.eng.resetAverages();
            int good = 0;  for (int v : rtRes.valid) good += v;
            msg = rtRes.have ? "RT60 done (" + juce::String (good) + " of " + juce::String ((int) rtRes.fc.size()) + " bands have a good decay range). SAVE EMPTY keeps it for the comparison." : "RT60 gave no result.";
        }
        rtPrev = rs;
        rtBtn.setEnabled (rs == 0);
        rtBtn.setButtonText (rs == 0 ? "MEASURE RT60" : "RT60 ... " + juce::String (juce::roundToInt (en.eng.rt60Progress() * 100.0)) + " %");
        compareBtn.setEnabled (haveCmp);
    }
    double ms, q;  bool ok;
    if (en.takeDelayResult (ms, q, ok))
    {
        if (ok) { delaySl.setValue (ms, juce::sendNotification);  msg = "Delay found: " + juce::String (ms, 2) + " ms (" + juce::String (343.0 * ms / 1000.0, 1) + " m), confidence " + juce::String (q, 0) + "."; }
        else msg = "No clear delay peak. Check that the noise is playing, the mic hears it and the REFERENCE input has the same signal.";
    }
    repaint();
}

// ---- painting ----------------------------------------------------------------------------------------
void MainComponent::drawFreqGrid (juce::Graphics& g, juce::Rectangle<float> r) const
{
    g.setColour (kGrid);
    for (int i = 0; i < 10; ++i) { const float x = fx (kFVals[i], r);  g.drawVerticalLine ((int) x, r.getY(), r.getBottom()); }
    g.setColour (kDim);  g.setFont (sans (10.0f, false));
    for (int i = 0; i < 10; ++i) g.drawText (kFLabels[i], juce::Rectangle<float> (40, 12).withCentre ({ fx (kFVals[i], r), r.getBottom() + 8.0f }).toNearestInt(), juce::Justification::centred);
}

void MainComponent::paintMeters (juce::Graphics& g)
{
    const char* nm[6] = { "MIC", "REF", "IN L", "IN R", "OUT L", "OUT R" };
    g.setColour (kDim);  g.setFont (sans (11.0f));  g.drawText ("LEVELS  (dBFS)", 8, 52, 150, 14, juce::Justification::left);
    for (int m = 0; m < 6; ++m)
    {
        const float x = 12.0f + (float) (m % 3) * 48.0f, y0 = m < 3 ? 76.0f : 396.0f;
        const double v = en.level (m);  const double db = v > 1e-5 ? 20 * std::log10 (v) : -100.0;
        meterHold[m] = (float) std::max (db, (double) meterHold[m] - 0.5);
        for (int i = 0; i < 20; ++i)
        {
            const double lvl = -60.0 + 3.0 * (i + 1);
            const bool on = db >= lvl - 3.0 + 0.01;
            const juce::Colour c = lvl > -3.5 ? kRed : lvl > -12.5 ? kYellow : kGreen;
            g.setColour (on ? c : c.withAlpha (0.13f));  g.fillRoundedRectangle (x, y0 + 266.0f - (float) i * 13.0f, 30.0f, 9.0f, 1.5f);
        }
        g.setColour (kInk);  g.setFont (sans (11.0f));  g.drawText (nm[m], (int) x - 6, (int) y0 + 280, 42, 14, juce::Justification::centred);
        g.setColour (meterHold[m] > -3.0f ? kRed : kDim);  g.setFont (mono (10.0f));
        g.drawText (meterHold[m] < -99.0f ? "-inf" : juce::String (meterHold[m], 1), (int) x - 8, (int) y0 + 294, 46, 12, juce::Justification::centred);
    }
}

void MainComponent::paintMeasure (juce::Graphics& g)
{
    const auto r = rtaRect();
    g.setColour (juce::Colour (0xff0d0e11));  g.fillRoundedRectangle (r.expanded (2.0f), 4.0f);
    const double top = rtaTop, span = 60.0;
    // y grid
    g.setFont (sans (10.0f, false));
    for (double d = top; d >= top - span - 0.1; d -= 10.0)
    {
        const float y = r.getY() + (float) ((top - d) / span) * r.getHeight();
        g.setColour (kGrid);  g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
        g.setColour (kDim);  g.drawText (juce::String ((int) d), (int) r.getX() - 34, (int) y - 6, 30, 12, juce::Justification::right);
    }
    drawFreqGrid (g, r);
    // legend and totals
    g.setFont (sans (12.0f));
    g.setColour (kRef);  g.fillRect (r.getX() + 8, r.getY() + 8, 14.0f, 10.0f);  g.setColour (kInk);  g.drawText ("REFERENCE (board)  " + juce::String (totRef, 1) + " dB", (int) r.getX() + 28, (int) r.getY() + 4, 260, 16, juce::Justification::left);
    g.setColour (kMic);  g.fillRect (r.getX() + 300, r.getY() + 8, 14.0f, 10.0f);  g.setColour (kInk);  g.drawText ("MIC  " + juce::String (totMic, 1) + " dB", (int) r.getX() + 320, (int) r.getY() + 4, 200, 16, juce::Justification::left);
    const char* wn[3] = { "FLAT / Z", "C", "A" };
    if (en.live) { g.setColour (en.eng.gated() ? kYellow : kRed);  g.drawText (en.eng.gated() ? "LIVE - holding (below gate)" : "LIVE", (int) r.getX() + 540, (int) r.getY() + 4, 220, 16, juce::Justification::left); }
    g.setColour (kDim);  g.drawText (juce::String ("RTA  ") + wn[en.weighting] + "   60 dB scale   frames " + juce::String (dFrames), (int) r.getRight() - 360, (int) r.getY() + 4, 352, 16, juce::Justification::right);
    if (haveData)
    {
        const int b = en.res == 4 ? 3 : en.res == 2 ? 6 : 12;
        const double half = std::pow (2.0, 1.0 / (2.0 * b));
        auto bars = [&] (const std::vector<double>& v, juce::Colour c)
        {
            for (size_t j = 0; j < dFc.size(); ++j)
            {
                const float x0 = fx (dFc[j] / half, r), x1 = fx (dFc[j] * half, r);
                const float y = r.getY() + (float) juce::jlimit (0.0, 1.0, (top - v[j]) / span) * r.getHeight();
                g.setColour (c.withAlpha (0.50f));  g.fillRect (juce::Rectangle<float> (x0 + 0.5f, y, juce::jmax (1.0f, x1 - x0 - 1.0f), r.getBottom() - y));
                g.setColour (c.withAlpha (0.95f));  g.fillRect (juce::Rectangle<float> (x0 + 0.5f, y, juce::jmax (1.0f, x1 - x0 - 1.0f), 1.5f));
            }
        };
        bars (dRef, kRef);  bars (dMic, kMic);
    }
    else { g.setColour (kDim);  g.setFont (sans (15.0f, false));  g.drawText ("No signal yet. Press NOISE, check AUDIO / CHANNELS, and that the board feeds the REFERENCE input.", r.toNearestInt(), juce::Justification::centred); }

    // transfer function
    const auto t = tfRect();
    g.setColour (juce::Colour (0xff0d0e11));  g.fillRoundedRectangle (t.expanded (2.0f), 4.0f);
    const double tr = 15.0;
    for (double d = -tr; d <= tr + 0.1; d += 5.0)
    {
        const float y = t.getY() + (float) ((tr - d) / (2 * tr)) * (t.getHeight() - 16.0f);
        g.setColour (d == 0 ? juce::Colour (0xff555862) : kGrid);  g.drawHorizontalLine ((int) y, t.getX(), t.getRight());
        g.setColour (kDim);  g.setFont (sans (10.0f, false));  g.drawText ((d > 0 ? "+" : "") + juce::String ((int) d), (int) t.getX() - 34, (int) y - 6, 30, 12, juce::Justification::right);
    }
    drawFreqGrid (g, t.withTrimmedBottom (16.0f));
    g.setColour (kInk);  g.setFont (sans (12.0f));  g.drawText ("MIC / REFERENCE  (0 dB = the level around 400 Hz - 2 kHz)", (int) t.getX() + 8, (int) t.getY() + 3, 520, 16, juce::Justification::left);
    if (haveData)
    {
        auto line = [&] (const std::vector<double>& v, juce::Colour c, float th)
        {
            juce::Path p;  bool first = true;
            for (size_t j = 0; j < dFc.size() && j < v.size(); ++j)
            {
                const float x = fx (dFc[j], t), y = t.getY() + (float) ((tr - juce::jlimit (-tr, tr, v[j])) / (2 * tr)) * (t.getHeight() - 16.0f);
                if (first) { p.startNewSubPath (x, y);  first = false; } else p.lineTo (x, y);
            }
            g.setColour (c);  g.strokePath (p, juce::PathStrokeType (th));
        };
        if (avgViewBtn.getToggleState() && ! dAvg.empty()) { line (dAvg, kYellow, 2.0f);  g.setColour (kYellow);  g.drawText ("AVERAGE OF POSITIONS", (int) t.getRight() - 220, (int) t.getY() + 3, 212, 16, juce::Justification::right); }
        else
        {
            if (compareBtn.getToggleState() && haveCmp)
            {
                line (dEmpty, juce::Colour (0xff9a9aa0), 1.3f);
                line (dDiff, juce::Colour (0xff4cd7ff), 1.8f);
                g.setColour (juce::Colour (0xff4cd7ff));  g.setFont (sans (11.0f));
                g.drawText ("change now - EMPTY (re 400 Hz - 2 kHz):  4 - 12 kHz " + juce::String (hfChange, 1) + " dB    63 - 250 Hz " + juce::String (lfChange, 1) + " dB    (grey = empty room)", (int) t.getX() + 8, (int) t.getY() + 19, 700, 14, juce::Justification::left);
            }
            if (en.live)                                                    // LIVE: draw only the points that are trustworthy
            {
                juce::Path p;  bool pen = false;
                for (size_t j = 0; j < dFc.size(); ++j)
                {
                    if (dCoh[j] < 0.6) { pen = false;  continue; }
                    const float x = fx (dFc[j], t), y = t.getY() + (float) ((tr - juce::jlimit (-tr, tr, dTf[j])) / (2 * tr)) * (t.getHeight() - 16.0f);
                    if (! pen) { p.startNewSubPath (x, y);  pen = true; } else p.lineTo (x, y);
                }
                g.setColour (kGreen);  g.strokePath (p, juce::PathStrokeType (2.0f));
            }
            else line (dTf, kGreen, 2.0f);
        }
        // coherence strip
        const int b = en.res == 4 ? 3 : en.res == 2 ? 6 : 12;
        const double half = std::pow (2.0, 1.0 / (2.0 * b));
        for (size_t j = 0; j < dFc.size(); ++j)
        {
            const float x0 = fx (dFc[j] / half, t), x1 = fx (dFc[j] * half, t);
            const double c = lastSnap.cohValid ? dCoh[j] : 0.0;
            g.setColour (! lastSnap.cohValid ? juce::Colour (0xff444444) : c > 0.9 ? kGreen : c > 0.75 ? kYellow : kRed);
            g.fillRect (juce::Rectangle<float> (x0 + 0.5f, t.getBottom() - 12.0f, juce::jmax (1.0f, x1 - x0 - 1.0f), 6.0f));
        }
        g.setColour (kDim);  g.setFont (sans (9.0f, false));  g.drawText ("coherence", (int) t.getX() + 4, (int) t.getBottom() - 12, 70, 10, juce::Justification::left);
    }
    // RT60 row
    {
        const int y0 = 597;  g.setFont (mono (11.0f));
        const int rs = en.eng.rt60State();
        if (rs != 0) { g.setColour (kAmber);  g.drawText ("RT60 running ... keep the room quiet", 170, y0, 700, 18, juce::Justification::left); }
        else if (rtRes.have)
        {
            for (size_t i = 0; i < rtRes.fc.size(); ++i)
            {
                const int x = 170 + (int) i * 157;
                const bool good = rtRes.valid[i] != 0;
                juce::String tx = fmtHz (rtRes.fc[i]) + (good ? "  " + juce::String (rtRes.t60[i], 2) + " s" : "  low range");
                if (en.haveEmpty && en.emptyRt.have)
                    for (size_t k = 0; k < en.emptyRt.fc.size(); ++k)
                        if (en.emptyRt.fc[k] == rtRes.fc[i] && en.emptyRt.valid[k] && good) { const double d = rtRes.t60[i] - en.emptyRt.t60[k];  tx += " (" + juce::String (d > 0 ? "+" : "") + juce::String (d, 2) + ")"; }
                g.setColour (good ? kInk : kDim);  g.drawText (tx, x, y0, 156, 18, juce::Justification::left);
            }
        }
        else { g.setColour (kDim);  g.drawText ("RT60: not measured yet (MEASURE RT60)", 170, y0, 500, 18, juce::Justification::left); }
    }
}

void MainComponent::paintEq (juce::Graphics& g)
{
    const auto r = eqRect();
    g.setColour (juce::Colour (0xff0d0e11));  g.fillRoundedRectangle (r.expanded (2.0f), 4.0f);
    const double lo = -18, hi = 18;
    auto ay = [&] (double d) { return r.getY() + (float) ((hi - d) / (hi - lo)) * r.getHeight(); };
    for (double d = lo; d <= hi + 0.1; d += 6.0)
    {
        g.setColour (d == 0 ? juce::Colour (0xff555862) : kGrid);  g.drawHorizontalLine ((int) ay (d), r.getX(), r.getRight());
        g.setColour (kDim);  g.setFont (sans (10.0f, false));  g.drawText ((d > 0 ? "+" : "") + juce::String ((int) d), (int) r.getX() - 34, (int) ay (d) - 6, 30, 12, juce::Justification::right);
    }
    drawFreqGrid (g, r);
    const double sr = en.sampleRate();
    if (haveData && ! eqTf.empty())                                         // what the room did (faint), so you see what is being corrected
    {
        juce::Path p;  bool first = true;
        for (size_t j = 0; j < eqFc.size(); ++j) { const float x = fx (eqFc[j], r), y = ay (juce::jlimit (lo, hi, eqTf[j]));  if (first) { p.startNewSubPath (x, y);  first = false; } else p.lineTo (x, y); }
        g.setColour (kMic.withAlpha (0.55f));  g.strokePath (p, juce::PathStrokeType (1.8f));
    }
    for (int side = 0; side < 2; ++side)
    {
        if (en.link && side != en.selSide) continue;
        juce::Path p;  bool first = true;
        for (float x = r.getX(); x <= r.getRight(); x += 3.0f)
        {
            const double d = en.eqBypass ? 0.0 : ra::eqMagDb (en.eq[side], xf (x, r), sr);
            const float y = ay (juce::jlimit (lo, hi, d));
            if (first) { p.startNewSubPath (x, y);  first = false; } else p.lineTo (x, y);
        }
        g.setColour (side == en.selSide ? kEqC : kEqC.withAlpha (0.28f));  g.strokePath (p, juce::PathStrokeType (side == en.selSide ? 2.6f : 1.4f));
    }
    for (int i = 0; i < ra::kBands; ++i)
    {
        const auto& b = en.eq[en.selSide][(size_t) i];
        const float x = fx (b.f, r), y = ay (juce::jlimit (lo, hi, b.g));
        g.setColour (i == selBand ? kAmber : juce::Colour (0xffd8d8d2));  g.fillEllipse (x - 8, y - 8, 16, 16);
        g.setColour (juce::Colours::black);  g.setFont (sans (10.0f));  g.drawText (juce::String (i + 1), (int) x - 8, (int) y - 8, 16, 16, juce::Justification::centred);
    }
    g.setFont (sans (12.0f));  g.setColour (kEqC);  g.drawText (en.link ? "EQ (L and R linked)" : (en.selSide ? "EQ  R" : "EQ  L"), (int) r.getX() + 8, (int) r.getY() + 4, 260, 16, juce::Justification::left);
    g.setColour (kMic);  g.drawText ("measured response (orange)", (int) r.getX() + 270, (int) r.getY() + 4, 260, 16, juce::Justification::left);
    if (en.haveAuto)
    {
        const bool mod = en.eqDiffersFromAuto();
        g.setColour (mod ? kYellow : kGreen);  g.setFont (sans (12.0f));
        g.drawText (mod ? "AUTO-SET + MODIFIED BY HAND" : (en.autoHold ? "AUTO-SET  (held)" : "AUTO-SET"), (int) r.getX() + 8, (int) r.getBottom() - 20, 300, 16, juce::Justification::left);
    }
    g.setColour (kDim);  g.drawText ("drag a dot: frequency and gain (Shift = gain only).  Mouse wheel on a dot: Q.", (int) r.getRight() - 440, (int) r.getY() + 4, 432, 16, juce::Justification::right);
    g.setFont (sans (11.0f));  g.setColour (kDim);
    g.drawText ("band", 170 - 40, 386, 36, 22, juce::Justification::right);
    for (int i = 0; i < ra::kBands; ++i) { g.setColour (i == selBand ? kAmber : kDim);  g.drawText ("BAND " + juce::String (i + 1), 170 + i * 110 + 4, 362, 100, 20, juce::Justification::left); }
    // labels of the auto-EQ controls
    g.setColour (kInk);  g.setFont (sans (11.0f));
    g.drawText ("MAX BOOST", 548, 634, 90, 18, juce::Justification::right);  g.drawText ("MAX CUT", 548, 664, 90, 18, juce::Justification::right);
    g.drawText ("TILT", 548, 704, 90, 18, juce::Justification::right);
    g.drawText ("FROM", 868, 634, 86, 18, juce::Justification::right);   g.drawText ("TO", 868, 664, 86, 18, juce::Justification::right);
    g.setColour (kDim);  g.setFont (sans (10.5f, false));
    g.drawText ("The EQ only works between FROM and TO (Hz). Boost is kept small on purpose, cuts are safer than boosts.", 170, 700, 470, 14, juce::Justification::left);
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (kBg);
    g.setColour (kInk);  g.setFont (sans (22.0f));  g.drawText ("ROOM ANALYZER", 12, 10, 200, 28, juce::Justification::left);
    g.setColour (kDim);  g.setFont (sans (9.5f, false));  g.drawText (RA_BUILD_TAG, 12, 36, 120, 12, juce::Justification::left);
    paintMeters (g);
    if (! locked)
    {
        if (page == 0)
        {
            paintMeasure (g);
            g.setColour (kInk);  g.setFont (sans (11.0f));
            g.drawText ("NOISE LEVEL (chain)", 170, 604, 150, 14, juce::Justification::left);  g.drawText ("NOISE OUT (to board)", 612, 604, 150, 14, juce::Justification::left);
            g.drawText ("REF DELAY", 170, 642, 100, 14, juce::Justification::left);
        }
        else paintEq (g);
        g.setColour (kAmber);  g.setFont (sans (12.5f, false));
        g.drawText (msg, 170, 734, 1100, 20, juce::Justification::left);
    }
    else
    {
        g.setColour (juce::Colour (0xff0d0e11));  g.fillRoundedRectangle (170.0f, 62.0f, 1100.0f, 680.0f, 6.0f);
        g.setColour (kAmber);  g.setFont (mono (26.0f));  g.drawText ("L O C K E D", 170, 240, 1100, 40, juce::Justification::centred);
        g.setFont (sans (13.0f, false));  g.setColour (keyMsg.isEmpty() ? kDim : kRed);
        g.drawText (keyMsg.isEmpty() ? "Type the key and press UNLOCK. Until then the board signal passes straight through." : keyMsg, 170, 360, 1100, 20, juce::Justification::centred);
    }
}

void MainComponent::mouseDown (const juce::MouseEvent& e)
{
    dragBand = -1;
    if (locked || page != 1) return;
    const auto r = eqRect();
    if (! r.expanded (10.0f).contains (e.position)) return;
    float best = 16.0f;
    for (int i = 0; i < ra::kBands; ++i)
    {
        const auto& b = en.eq[en.selSide][(size_t) i];
        const float x = fx (b.f, r), y = r.getY() + (float) ((18.0 - b.g) / 36.0) * r.getHeight();
        const float d = e.position.getDistanceFrom ({ x, y });
        if (d < best) { best = d;  dragBand = i; }
    }
    if (dragBand >= 0) { selBand = dragBand;  repaint(); }
}

void MainComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (dragBand < 0 || page != 1) return;
    const auto r = eqRect();
    auto& b = en.eq[en.selSide][(size_t) dragBand];
    const double f0 = b.f;
    b.f = juce::jlimit (20.0, 20000.0, xf (e.position.x, r));
    b.g = juce::jlimit (-18.0, 12.0, 18.0 - 36.0 * (double) (e.position.y - r.getY()) / (double) r.getHeight());
    if (e.mods.isShiftDown()) b.f = f0;                                   // Shift: gain only
    applyEq();  syncBandSliders();
}

void MainComponent::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (locked || page != 1) return;
    const auto r = eqRect();
    int hit = -1;  float best = 20.0f;
    for (int i = 0; i < ra::kBands; ++i)
    {
        const auto& b = en.eq[en.selSide][(size_t) i];
        const float d = e.position.getDistanceFrom ({ fx (b.f, r), r.getY() + (float) ((18.0 - b.g) / 36.0) * r.getHeight() });
        if (d < best) { best = d;  hit = i; }
    }
    if (hit < 0) return;
    auto& b = en.eq[en.selSide][(size_t) hit];
    b.q = juce::jlimit (0.3, 16.0, b.q * std::pow (1.15, (double) w.deltaY * 4.0));
    selBand = hit;  applyEq();  syncBandSliders();
}
