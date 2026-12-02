#include "PluginEditor.h"

using namespace juce;

static Font mkFont (float h, bool bold = false) { return Font (FontOptions (h, bold ? Font::bold : Font::plain)); }

// =================================================================================================
//  look and small widgets
// =================================================================================================
sdeui::Look::Look()
{
    setColourScheme (LookAndFeel_V4::getMidnightColourScheme());
    setColour (ComboBox::backgroundColourId, Colour (0xff0b0c10));
    setColour (ComboBox::textColourId, Colour (0xff9ad0ff));
    setColour (ComboBox::outlineColourId, Colour (0xff333333));
    setColour (TextButton::buttonColourId, Colour (0xff22242a));
    setColour (TextButton::textColourOffId, Colours::white);
    setColour (Slider::textBoxTextColourId, Colour (0xffffd24a));
    setColour (Slider::textBoxBackgroundColourId, Colour (0xff0b0c10));
    setColour (Slider::textBoxOutlineColourId, Colour (0xff333333));
    setColour (TooltipWindow::backgroundColourId, Colour (0xff101626));
    setColour (TooltipWindow::textColourId, Colours::white);
}

void sdeui::Look::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.0f);
    const auto c = b.getCentre();
    const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f;
    g.setColour (Colour (0xff777777));
    for (int i = 0; i < 11; ++i)
    {
        const float ang = a0 + (a1 - a0) * (float) i / 10.0f;
        g.drawLine (Line<float> (c.getPointOnCircumference (r, ang), c.getPointOnCircumference (r - 5.0f, ang)), 1.5f);
    }
    const float kr = r * 0.74f;
    g.setGradientFill (ColourGradient (Colour (0xff50545c), c.x - kr * 0.4f, c.y - kr * 0.5f, Colour (0xff1b1c20), c.x + kr, c.y + kr, true));
    g.fillEllipse (c.x - kr, c.y - kr, kr * 2.0f, kr * 2.0f);
    g.setColour (Colours::black);
    g.drawEllipse (c.x - kr, c.y - kr, kr * 2.0f, kr * 2.0f, 2.0f);
    const float cr = kr * 0.56f;
    g.setColour (s.findColour (Slider::thumbColourId));
    g.fillEllipse (c.x - cr, c.y - cr, cr * 2.0f, cr * 2.0f);
    const float ang = a0 + pos * (a1 - a0);
    g.setColour (Colours::white);
    g.drawLine (Line<float> (c.getPointOnCircumference (kr * 0.15f, ang), c.getPointOnCircumference (kr * 0.96f, ang)), 3.0f);
}

void sdeui::SegDisplay::paint (Graphics& g)
{
    g.fillAll (Colour (0xff050000));
    g.setColour (Colours::black);
    g.drawRect (getLocalBounds(), 3);
    g.setColour (Colour (0xffff6a5a));
    g.setFont (mkFont (11.0f, true));
    g.drawText ("TIME", 10, 3, 60, 14, Justification::left);
    g.drawText ("ms", getWidth() - 40, getHeight() - 17, 30, 14, Justification::right);

    // segment polygons (same shapes as the web version), 32 x 46 per digit
    static const float poly[7][12] = { { 3, 2, 23, 2, 19, 6, 7, 6, 0, 0, 0, 0 },        // a
                                       { 24, 3, 24, 20, 20, 18, 20, 7, 0, 0, 0, 0 },    // b
                                       { 24, 24, 24, 41, 20, 37, 20, 26, 0, 0, 0, 0 },  // c
                                       { 3, 42, 23, 42, 19, 38, 7, 38, 0, 0, 0, 0 },    // d
                                       { 2, 24, 2, 41, 6, 37, 6, 26, 0, 0, 0, 0 },      // e
                                       { 2, 3, 2, 20, 6, 18, 6, 7, 0, 0, 0, 0 },        // f
                                       { 4, 22, 8, 20, 18, 20, 22, 22, 18, 24, 8, 24 } };// g
    static const int nPts[7] = { 4, 4, 4, 4, 4, 4, 6 };
    static const char* const digits[10] = { "abcdef", "bc", "abdeg", "abcdg", "bcfg", "acdfg", "acdefg", "abc", "abcdefg", "abcdfg" };

    const String txt = String (jlimit (0.0f, 9999.9f, value), 1).replace (".", "");
    const String padded = txt.paddedLeft (' ', 5);
    const float dw = (float) (getWidth() - 30) / 5.0f, dh = (float) getHeight() - 34.0f;
    const float sc = jmin (dw / 32.0f, dh / 46.0f);
    for (int i = 0; i < 5; ++i)
    {
        const float ox = 15.0f + (float) i * dw + (dw - 32.0f * sc) * 0.5f, oy = 18.0f;
        const juce::juce_wchar ch = padded[i];
        const String on = (ch >= '0' && ch <= '9') ? String (digits[ch - '0']) : String();
        for (int sIdx = 0; sIdx < 7; ++sIdx)
        {
            Path p;
            p.startNewSubPath (ox + poly[sIdx][0] * sc, oy + poly[sIdx][1] * sc);
            for (int k = 1; k < nPts[sIdx]; ++k) p.lineTo (ox + poly[sIdx][k * 2] * sc, oy + poly[sIdx][k * 2 + 1] * sc);
            p.closeSubPath();
            g.setColour (on.containsChar ((juce_wchar) ('a' + sIdx)) ? Colour (0xffff3322) : Colour (0xff2c0606));
            g.fillPath (p);
        }
        g.setColour (i == 3 ? Colour (0xffff3322) : Colour (0xff2c0606));
        g.fillEllipse (ox + 29.0f * sc - 2.6f * sc, oy + 42.0f * sc - 2.6f * sc, 5.2f * sc, 5.2f * sc);
    }
}

void sdeui::LedButton::paintButton (Graphics& g, bool over, bool down)
{
    auto b = getLocalBounds().toFloat().reduced (1.0f);
    g.setGradientFill (ColourGradient (Colour (down ? 0xff3a3a40 : 0xff2a2a2e), 0, b.getY(), Colour (0xff141416), 0, b.getBottom(), false));
    g.fillRoundedRectangle (b, 4.0f);
    g.setColour (over ? Colour (0xff8899bb) : Colour (0xff555555));
    g.drawRoundedRectangle (b, 4.0f, 1.0f);
    const bool on = getToggleState();
    auto led = Rectangle<float> (b.getCentreX() - 9.0f, b.getY() + 5.0f, 18.0f, 5.0f);
    g.setColour (on ? Colour (0xffff3322) : Colour (0xff3a1010));
    g.fillRect (led);
    g.setColour (text);
    g.setFont (mkFont (10.5f, true));
    const String t = (onText.isNotEmpty() && offText.isNotEmpty()) ? (on ? onText : offText) : getButtonText();
    g.drawFittedText (t, getLocalBounds().withTrimmedTop (13).reduced (2, 0), Justification::centred, 2);
}

void sdeui::MemButton::mouseDown (const MouseEvent& e) { TextButton::mouseDown (e); startTimer (3000); }
void sdeui::MemButton::mouseUp (const MouseEvent& e)
{
    const bool pending = isTimerRunning();
    stopTimer();
    TextButton::mouseUp (e);
    if (pending && contains (e.getPosition()) && onRecall) onRecall();
}
void sdeui::MemButton::timerCallback() { stopTimer(); if (onStore) onStore(); }

// =================================================================================================
//  the panel
// =================================================================================================
void SdePanel::setParam (const String& id, double v)
{
    if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 ((float) v));
}
double SdePanel::getParam (const String& id) const
{
    if (auto* a = proc.apvts.getRawParameterValue (id)) return (double) a->load();
    return 0.0;
}

void SdePanel::addKnob (Knob& k, const String& id, const String& label, int x, int y, Colour cap, std::function<String (double)> fmt, double def)
{
    k.s.setSliderStyle (Slider::RotaryVerticalDrag);
    k.s.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
    k.s.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
    k.s.setColour (Slider::thumbColourId, cap);
    k.s.setBounds (x, y, 60, 60);
    k.s.setPopupDisplayEnabled (false, false, nullptr);
    k.s.setTooltip (label + " (double-click: reset)");
    addAndMakeVisible (k.s);
    k.att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k.s);
    k.s.setDoubleClickReturnValue (true, def);

    k.name.setText (label, dontSendNotification);
    k.name.setJustificationType (Justification::centred);
    k.name.setFont (mkFont (10.5f));
    k.name.setColour (Label::textColourId, Colour (0xffdddddd));
    k.name.setBounds (x - 8, y + 60, 76, 14);
    k.name.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (k.name);

    k.val.setJustificationType (Justification::centred);
    k.val.setFont (mkFont (11.0f, true));
    k.val.setColour (Label::textColourId, Colour (0xffffd24a));
    k.val.setBounds (x - 8, y + 74, 76, 14);
    k.val.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (k.val);

    auto upd = [&k, fmt] { k.val.setText (fmt (k.s.getValue()), dontSendNotification); };
    k.s.onValueChange = upd;
    upd();
}

SdePanel::SdePanel (SdeProcessor& p) : proc (p)
{
    setSize (W, H);
    setLookAndFeel (&look);
    auto f1 = [] (double v) { return String (v, 1); };

    // --- left block: readout, time, tempo
    nameLbl.setText ("SDE2028", dontSendNotification);
    nameLbl.setFont (mkFont (20.0f, true));
    nameLbl.setColour (Label::textColourId, Colour (0xffff7a2a));
    nameLbl.setBounds (44, 8, 200, 28);
    addAndMakeVisible (nameLbl);

    disp.setBounds (44, 40, 262, 96);
    addAndMakeVisible (disp);

    sweepBar.setBounds (44, 144, 262, 10);
    sweepBar.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (sweepBar);
    sweepText.setBounds (44, 156, 262, 16);
    sweepText.setJustificationType (Justification::centred);
    sweepText.setFont (mkFont (11.0f, true));
    sweepText.setColour (Label::textColourId, Colour (0xffff8f80));
    addAndMakeVisible (sweepText);

    bUp.setBounds (44, 182, 44, 32);  bDn.setBounds (94, 182, 44, 32);
    for (auto* b : { &bUp, &bDn }) { b->setConnectedEdges (0); b->setTooltip ("Nudge the time (hold to repeat)"); addAndMakeVisible (*b); }
    bUp.setButtonText (juce::String::fromUTF8 ("\xe2\x96\xb2"));  bDn.setButtonText (juce::String::fromUTF8 ("\xe2\x96\xbc"));
    for (auto* b : { &bUp, &bDn }) { b->setTriggeredOnMouseDown (true); b->setRepeatSpeed (400, 100); }
    auto doNudge = [this] (int dir) { const double step = nudge++ > 8 ? 10.0 : 1.0; setParam ("time", jlimit (0.0, 562.5, getParam ("time") + dir * step)); };
    bUp.onClick = [doNudge] { doNudge (1); };   bDn.onClick = [doNudge] { doNudge (-1); };
    bUp.onStateChange = [this] { if (! bUp.isDown()) nudge = 0; };
    bDn.onStateChange = [this] { if (! bDn.isDown()) nudge = 0; };

    bX2.setBounds (148, 182, 70, 34);   addAndMakeVisible (bX2);
    bX2.setTooltip ("Doubles the time (up to 1125 ms)");

    bSync.setBounds (44, 224, 76, 36);  bHost.setBounds (126, 224, 76, 36);  bTap.setBounds (208, 224, 98, 36);
    bSync.setTooltip ("Delay time follows a tempo and a note value (set below)");
    bHost.setTooltip ("Take the tempo from the host program when it provides one; otherwise the BPM box is used");
    for (auto* b : { &bSync, &bHost }) addAndMakeVisible (*b);
    bTap.setTooltip ("Tap the beat to set the BPM box");
    addAndMakeVisible (bTap);
    bTap.onClick = [this]
    {
        const double now = Time::getMillisecondCounterHiRes();
        if (! taps.empty() && now - taps.back() > 2500.0) taps.clear();
        taps.push_back (now);
        if (taps.size() > 8) taps.erase (taps.begin());
        if (taps.size() >= 2) setParam ("bpm", jlimit (30.0, 300.0, 60000.0 / ((taps.back() - taps.front()) / (double) (taps.size() - 1))));
    };

    bpm.setSliderStyle (Slider::IncDecButtons);
    bpm.setTextBoxStyle (Slider::TextBoxLeft, false, 74, 28);
    bpm.setIncDecButtonsMode (Slider::incDecButtonsNotDraggable);
    bpm.setTextValueSuffix (" BPM");
    bpm.setNumDecimalPlacesToDisplay (1);
    bpm.setBounds (44, 268, 160, 28);
    bpm.setTooltip ("Manual tempo (used when the host gives none, or when USE HOST is off)");
    addAndMakeVisible (bpm);
    aBpm = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "bpm", bpm);
    bpm.setIncDecButtonsMode (Slider::incDecButtonsNotDraggable);

    note.setBounds (210, 268, 96, 28);
    note.setTooltip ("Note value for tempo sync");
    for (int i = 0; i < (int) sde::noteTable().size(); ++i) note.addItem (sde::noteTable()[(size_t) i].name, i + 1);
    addAndMakeVisible (note);
    aNote = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "note", note);

    status.setBounds (44, 302, 262, 18);
    status.setFont (mkFont (11.0f));
    status.setColour (Label::textColourId, Colour (0xff8fb4e0));
    status.setJustificationType (Justification::centred);
    addAndMakeVisible (status);

    // --- knobs
    addKnob (kAtt,   "att",   "INPUT ATT", 340, 44, Colour (0xfff0a020), [] (double v) { return String (v, 0) + " dB"; }, 0.0);
    addKnob (kFb,    "fb",    "FEEDBACK",  406, 44, Colour (0xffe9d84a), f1, 0.0);
    addKnob (kOut,   "out",   "DELAY OUT", 472, 44, Colour (0xff2fc46a), f1, 4.0);
    addKnob (kDry,   "dry",   "DRY",       538, 44, Colour (0xffc8ccd4), f1, 7.0);
    addKnob (kRate,  "rate",  "RATE",      626, 44, Colour (0xff2aa5df), [] (double v) { return String (0.1 * std::pow (100.0, v / 10.0), 1) + " Hz"; }, 3.0);
    addKnob (kDepth, "depth", "DEPTH",     692, 44, Colour (0xff2aa5df), f1, 3.0);
    addKnob (kDist,  "dist",  "DISTANCE",  780, 44, Colour (0xffb07cff), f1, 5.0);
    addKnob (kTime,  "time",  "TIME",      340, 196, Colour (0xffff7a2a), [] (double v) { return String (v, 1) + " ms"; }, 250.0);

    bDir.onText = "REPEATS: TOWARD";  bDir.offText = "REPEATS: AWAY";
    bDir.setTooltip ("Do the repeats move away from you (darker, thinner) or toward you (fuller)?");
    bDby.setTooltip ("On = the distance effect is bypassed");
    bDir.setBounds (424, 206, 140, 40);  bDby.setBounds (572, 206, 100, 40);
    addAndMakeVisible (bDir); addAndMakeVisible (bDby);
    mode.addItem ("Dual Mono", 1); mode.addItem ("Ping-Pong", 2);
    mode.setBounds (690, 214, 110, 26);
    mode.setTooltip ("Stereo tracks only: two independent delays, or echoes bouncing left and right");
    addAndMakeVisible (mode);
    aMode = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "mode", mode);

    for (int i = 0; i < 4; ++i)
    {
        auto& m = mem[i];
        m.setButtonText (String (i + 1));
        m.setBounds (424 + i * 62, 268, 56, 34);
        m.setTooltip ("Click: recall. Hold 3 seconds: store the current settings");
        m.onRecall = [this, i] { proc.recallMemory (i); };
        m.onStore = [this, i, &m] { proc.storeMemory (i); m.setColour (TextButton::textColourOffId, Colour (0xffffd24a)); };
        if (proc.hasMemory (i)) m.setColour (TextButton::textColourOffId, Colour (0xffffd24a));
        addAndMakeVisible (m);
    }

    // --- switches
    bOn.setBounds (848, 44, 84, 50);  bPh.setBounds (938, 44, 84, 50);  bMod.setBounds (1028, 44, 84, 50);
    bFb.setBounds (848, 102, 84, 50); bPwr.setBounds (938, 102, 84, 50);
    bOn.setTooltip ("Off = the input passes straight through, no echoes");
    bPh.setTooltip ("Inverts the polarity of the echoes");
    bMod.setTooltip ("Off = rate and depth are bypassed");
    bPwr.setTooltip ("Off = the plugin outputs nothing");
    for (auto* b : { &bOn, &bPh, &bMod, &bFb, &bPwr }) addAndMakeVisible (*b);

    auto& st = proc.apvts;
    aOn = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (st, "on", bOn);
    aPh = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (st, "ph", bPh);
    aMod = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (st, "mod", bMod);
    aFb = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (st, "fbOn", bFb);
    aPwr = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (st, "pwr", bPwr);
    aX2 = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (st, "x2", bX2);
    aSync = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (st, "sync", bSync);
    aHost = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (st, "useHost", bHost);
    aDby = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (st, "dby", bDby);
    aDir = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (st, "dir", bDir);

    startTimerHz (30);
    timerCallback();
}

SdePanel::~SdePanel()
{
    setLookAndFeel (nullptr);
}

void SdePanel::timerCallback()
{
    const bool modOn = getParam ("mod") > 0.5;
    const float centre = proc.timeUsedMs.load();
    const float live = proc.liveMs.load();
    const float sweep = modOn ? proc.sweepMs.load() : 0.0f;
    disp.setValue (modOn ? live : centre);
    sweepPos = (sweep > 0.01f) ? jlimit (0.0f, 1.0f, 0.5f + 0.5f * (live - proc.centerMs.load()) / sweep) : 0.5f;
    sweepBar.repaint();
    sweepText.setText (modOn ? String::fromUTF8 ("MOD \xc2\xb1") + String (sweep, 1) + " ms  " + String::fromUTF8 ("\xc2\xb7") + "  " + String (0.1 * std::pow (100.0, getParam ("rate") / 10.0), 2) + " Hz"
                             : String ("MOD off"), dontSendNotification);

    const int src = proc.tempoSource.load();
    status.setText (src == 0 ? String ("tempo sync off: time knob") : String (src == 2 ? "HOST " : "MANUAL ") + String (proc.bpmUsed.load(), 1) + " BPM  =  " + String (centre, 1) + " ms",
                    dontSendNotification);
    for (int i = 0; i < 4; ++i)
        mem[i].setColour (TextButton::textColourOffId, proc.hasMemory (i) ? Colour (0xffffd24a) : Colours::white);
    repaint (sweepBar.getBounds());
}

void SdePanel::paint (Graphics& g)
{
    // rack ears and brushed panel
    g.setGradientFill (ColourGradient (Colour (0xff34363d), 0, 0, Colour (0xff141519), 0, (float) H, false));
    g.fillAll();
    for (int side = 0; side < 2; ++side)
    {
        const int x = side == 0 ? 0 : W - 34;
        g.setGradientFill (ColourGradient (Colour (0xff3d3f46), (float) x, 0, Colour (0xff25262b), (float) x + 34, 0, false));
        g.fillRect (x, 0, 34, H);
        for (int k = 0; k < 2; ++k)
        {
            const float cy = k == 0 ? 24.0f : (float) H - 24.0f;
            g.setColour (Colours::black);
            g.fillEllipse ((float) x + 10.0f, cy - 7.0f, 14.0f, 14.0f);
            g.setColour (Colour (0xff555555));
            g.drawEllipse ((float) x + 10.0f, cy - 7.0f, 14.0f, 14.0f, 1.0f);
        }
    }
    g.setColour (Colours::black);
    for (int x : { 326, 832 }) g.fillRect (x, 12, 1, H - 24);

    g.setFont (mkFont (11.0f, true));
    g.setColour (Colour (0xff7fd8ff));
    g.drawText ("LEVELS", 340, 16, 262, 16, Justification::centred);
    g.drawText ("MODULATION", 626, 16, 126, 16, Justification::centred);
    g.drawText ("SPACE", 780, 16, 60, 16, Justification::centred);
    g.drawText ("SWITCHES", 848, 16, 264, 16, Justification::centredLeft);
    g.drawText ("MEMORY  (click = recall, hold 3 s = store)", 424, 250, 330, 14, Justification::centredLeft);
    g.setColour (Colour (0xff8fb4e0));
    g.setFont (mkFont (11.0f));
    g.drawFittedText ("Insert on a track: leave DRY up.\nAux send or return: set DRY to 0.", 848, 170, 264, 34, Justification::topLeft, 3);

    // sweep bar
    const auto r = sweepBar.getBounds().toFloat();
    g.setColour (Colour (0xff0b0c10));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (Colour (0xff333333));
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
    g.drawLine (r.getCentreX(), r.getY(), r.getCentreX(), r.getBottom(), 1.0f);
    const float mx = r.getX() + 5.0f + sweepPos * (r.getWidth() - 10.0f);
    g.setColour (Colour (0xffff3322));
    g.fillRoundedRectangle (mx - 4.0f, r.getY() - 2.0f, 8.0f, r.getHeight() + 4.0f, 3.0f);
}

// =================================================================================================
SdeEditor::SdeEditor (SdeProcessor& p) : AudioProcessorEditor (&p), panel (p)
{
    addAndMakeVisible (panel);
    setResizable (true, true);
    setResizeLimits (590, 165, SdePanel::W * 2, SdePanel::H * 2);
    getConstrainer()->setFixedAspectRatio ((double) SdePanel::W / (double) SdePanel::H);
    setSize (SdePanel::W, SdePanel::H);
}

void SdeEditor::resized()
{
    panel.setTransform (AffineTransform::scale ((float) getWidth() / (float) SdePanel::W));
}
