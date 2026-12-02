#include "PluginEditor.h"

using namespace juce;

static Font mkFont (float h, bool bold = false) { return Font (FontOptions (h, bold ? Font::bold : Font::plain)); }
static String slotId (int e, int s) { return "e" + String (e + 1) + "p" + String (s); }

static const Colour kEng[2] = { Colour (0xff4fb4ff), Colour (0xffffa23a) };    // engine 1 blue, engine 2 amber
static const Colour kLcdOn (0xff8bff9f), kLcdDim (0xff3f9a55), kLcdBack (0xff04100a);

// =================================================================================================
//  look and small widgets
// =================================================================================================
moneui::Look::Look()
{
    setColourScheme (LookAndFeel_V4::getMidnightColourScheme());
    setColour (ComboBox::backgroundColourId, Colour (0xff0b0c10));
    setColour (ComboBox::textColourId, Colour (0xffbfe6ff));
    setColour (ComboBox::outlineColourId, Colour (0xff3a3d46));
    setColour (PopupMenu::backgroundColourId, Colour (0xff0e1016));
    setColour (PopupMenu::textColourId, Colour (0xffdde6f5));
    setColour (PopupMenu::headerTextColourId, Colour (0xff8bff9f));
    setColour (TextButton::buttonColourId, Colour (0xff22242a));
    setColour (TextButton::buttonOnColourId, Colour (0xffd6892a));
    setColour (TextButton::textColourOffId, Colours::white);
    setColour (TextButton::textColourOnId, Colours::black);
    setColour (TooltipWindow::backgroundColourId, Colour (0xff101626));
    setColour (TooltipWindow::textColourId, Colours::white);
}

void moneui::Look::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.0f);
    const auto c = b.getCentre();
    const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f;
    g.setColour (Colour (0xff7a7d86));
    for (int i = 0; i < 11; ++i)
    {
        const float ang = a0 + (a1 - a0) * (float) i / 10.0f;
        g.drawLine (Line<float> (c.getPointOnCircumference (r, ang), c.getPointOnCircumference (r - 4.0f, ang)), 1.2f);
    }
    // value arc
    Path arc;
    arc.addCentredArc (c.x, c.y, r - 1.0f, r - 1.0f, 0.0f, a0, a0 + pos * (a1 - a0), true);
    g.setColour (s.findColour (Slider::thumbColourId).withAlpha (0.55f));
    g.strokePath (arc, PathStrokeType (2.0f));

    const float kr = r * 0.74f;
    g.setGradientFill (ColourGradient (Colour (0xff3a3b40), c.x - kr * 0.4f, c.y - kr * 0.5f, Colour (0xff0d0d10), c.x + kr, c.y + kr, true));
    g.fillEllipse (c.x - kr, c.y - kr, kr * 2.0f, kr * 2.0f);
    g.setColour (Colours::black);
    g.drawEllipse (c.x - kr, c.y - kr, kr * 2.0f, kr * 2.0f, 2.0f);
    const float ang = a0 + pos * (a1 - a0);
    g.setColour (s.findColour (Slider::thumbColourId));
    const auto tip = c.getPointOnCircumference (kr * 0.76f, ang);
    g.fillEllipse (tip.x - 3.5f, tip.y - 3.5f, 7.0f, 7.0f);
}

void moneui::LedButton::paintButton (Graphics& g, bool over, bool down)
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
    g.setFont (mkFont (11.0f, true));
    g.drawFittedText (getButtonText(), getLocalBounds().withTrimmedTop (13).reduced (2, 0), Justification::centred, 2);
}

void moneui::MemButton::mouseDown (const MouseEvent& e) { TextButton::mouseDown (e); startTimer (3000); }
void moneui::MemButton::mouseUp (const MouseEvent& e)
{
    const bool pending = isTimerRunning();
    stopTimer();
    TextButton::mouseUp (e);
    if (pending && contains (e.getPosition()) && onRecall) onRecall();
}
void moneui::MemButton::timerCallback() { stopTimer(); if (onStore) onStore(); }

void moneui::SlotSlider::mouseDoubleClick (const MouseEvent&)
{
    if (par == nullptr) return;
    par->beginChangeGesture();
    par->setValueNotifyingHost (par->typeDefaultNorm());
    par->endChangeGesture();
}

double moneui::SlotSlider::snapValue (double attempted, DragMode)
{
    if (par != nullptr)
        if (const mone::PDef* d = par->def())
            if (d->curve == mone::Choice)
            {
                const int n = mone::choiceCount (*d);
                if (n > 1) return std::round (attempted * (n - 1)) / (double) (n - 1);
            }
    return attempted;
}

// =================================================================================================
//  the panel
// =================================================================================================
void MonePanel::addGKnob (GKnob& k, const String& id, const String& label, int x, int y, Colour cap, const String& tip)
{
    k.s.setSliderStyle (Slider::RotaryVerticalDrag);
    k.s.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
    k.s.setRotaryParameters (MathConstants<float>::pi * 1.17f, MathConstants<float>::pi * 2.83f, true);
    k.s.setColour (Slider::thumbColourId, cap);
    k.s.setBounds (x + 16, y + 15, 56, 56);
    k.s.setPopupDisplayEnabled (false, false, nullptr);
    k.s.setTooltip (tip + " (double-click: reset)");
    addAndMakeVisible (k.s);
    k.att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k.s);
    if (auto* par = dynamic_cast<RangedAudioParameter*> (proc.apvts.getParameter (id)))
    {
        k.s.setDoubleClickReturnValue (true, par->convertFrom0to1 (par->getDefaultValue()));
        gks.push_back ({ &k, par });
    }

    k.name.setText (label, dontSendNotification);
    k.name.setJustificationType (Justification::centred);
    k.name.setFont (mkFont (11.0f, true));
    k.name.setColour (Label::textColourId, Colour (0xffdddddd));
    k.name.setBounds (x, y, 88, 14);
    k.name.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (k.name);

    k.val.setJustificationType (Justification::centred);
    k.val.setFont (mkFont (11.0f, true));
    k.val.setColour (Label::textColourId, Colour (0xffffd24a));
    k.val.setBounds (x, y + 72, 88, 14);
    k.val.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (k.val);
}

void MonePanel::addSKnob (SKnob& k, int e, int slot, int x, int y, Colour cap)
{
    k.s.par = proc.slotParam (e, slot);
    k.s.setSliderStyle (Slider::RotaryVerticalDrag);
    k.s.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
    k.s.setRotaryParameters (MathConstants<float>::pi * 1.17f, MathConstants<float>::pi * 2.83f, true);
    k.s.setColour (Slider::thumbColourId, cap);
    k.s.setBounds (x + 38, y + 15, 56, 56);
    k.s.setPopupDisplayEnabled (false, false, nullptr);
    k.s.setTooltip ("Double-click: back to the default of this effect");
    addAndMakeVisible (k.s);
    k.att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, slotId (e, slot), k.s);

    k.name.setJustificationType (Justification::centred);
    k.name.setFont (mkFont (11.0f, true));
    k.name.setColour (Label::textColourId, Colour (0xffdddddd));
    k.name.setBounds (x, y, 132, 14);
    k.name.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (k.name);

    k.val.setJustificationType (Justification::centred);
    k.val.setFont (mkFont (11.0f, true));
    k.val.setColour (Label::textColourId, cap.brighter (0.4f));
    k.val.setBounds (x, y + 72, 132, 14);
    k.val.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (k.val);
}

void MonePanel::fillTypeMenu (ComboBox& box)
{
    box.clear (dontSendNotification);
    auto section = [&box] (const char* title, int first, int last)
    {
        box.addSectionHeading (title);
        for (int fx = first; fx <= last; ++fx)
            box.addItem (String (mone::fxInfo (fx).name) + (mone::fxInfo (fx).xlOnly ? "  (XL)" : ""), fx + 1);
    };
    box.addItem (mone::fxInfo (mone::FxOff).name, mone::FxOff + 1);
    section ("REVERB", mone::Hall, mone::Ambience);
    section ("DELAY", mone::Delay1, mone::PingPong);
    section ("CHORUS / FLANGE", mone::ChorusClassic, mone::Flange4);
    section ("PITCH", mone::PitchDetune, mone::PitchShift);
    section ("EQ / DYNAMICS", mone::ParamEQ, mone::DeEsser);
    section ("TREMOLO / PHASER", mone::TremoloHard, mone::PhaserSmooth);
}

void MonePanel::tapPressed()
{
    const double now = Time::getMillisecondCounterHiRes();
    if (taps.size() > 0 && now - taps.getLast() > 2500.0) taps.clear();
    taps.add (now);
    while (taps.size() > 5) taps.remove (0);
    if (taps.size() >= 2)
    {
        const double ms = (taps.getLast() - taps.getFirst()) / (double) (taps.size() - 1);
        proc.setParamValue ("hostTempo", 0.0f);                       // a tapped tempo wins over the host's
        proc.setParamValue ("tapMs", (float) jlimit (30.0, 4000.0, ms));
    }
}

MonePanel::MonePanel (MoneProcessor& p) : proc (p)
{
    setSize (W, H);
    setLookAndFeel (&look);

    // ---------------------------------------------------------------- engines
    for (int e = 0; e < 2; ++e)
    {
        const int x0 = e == 0 ? 20 : 600;
        fillTypeMenu (typeBox[e]);
        typeBox[e].setBounds (x0 + 100, 76, 240, 26);
        typeBox[e].setTooltip ("Effect of this engine. Choosing a type loads that effect's default values; every parameter can then be set.");
        typeBox[e].onChange = [this, e] { const int fx = typeBox[e].getSelectedId() - 1; if (fx >= 0 && fx != proc.engineType (e)) proc.setEngineType (e, fx); };
        addAndMakeVisible (typeBox[e]);

        bypBtn[e].setButtonText ("BYPASS");
        bypBtn[e].setClickingTogglesState (true);
        bypBtn[e].setBounds (x0 + 352, 76, 70, 26);
        bypBtn[e].setTooltip ("Bypass this engine (the way it bypasses is set by Bypass Mode below)");
        addAndMakeVisible (bypBtn[e]);
        aByp[e] = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, e == 0 ? "bypass1" : "bypass2", bypBtn[e]);

        for (int s = 0; s < mone::MaxParams; ++s)
            addSKnob (sk[e][s], e, s, x0 + 8 + (s % 4) * 138, 112 + (s / 4) * 88, kEng[e]);
    }

    // ---------------------------------------------------------------- preset browser
    presetBox.addSectionHeading ("M-ONE XL PRESETS  1 - 100");
    for (int i = 0; i < mone::presetCount(); ++i)
    {
        if (i == 100) presetBox.addSectionHeading ("M-ONE PRESETS  101 - 200");
        presetBox.addItem (MoneProcessor::presetTitle (i), i + 1);
    }
    presetBox.setBounds (834, 10, 316, 26);
    presetBox.setTooltip ("The 200 factory presets, with the names printed in the manual. Every value can be changed afterwards.");
    presetBox.onChange = [this] { const int i = presetBox.getSelectedId() - 1; if (i >= 0 && i != proc.getCurrentProgram()) proc.applyPreset (i); };
    addAndMakeVisible (presetBox);

    prevBtn.setBounds (764, 10, 30, 26);   nextBtn.setBounds (798, 10, 30, 26);
    prevBtn.setTooltip ("Previous preset");  nextBtn.setTooltip ("Next preset");
    prevBtn.onClick = [this] { const int n = mone::presetCount(); proc.applyPreset ((proc.getCurrentProgram() + n - 1) % n); };
    nextBtn.onClick = [this] { proc.applyPreset ((proc.getCurrentProgram() + 1) % mone::presetCount()); };
    addAndMakeVisible (prevBtn);  addAndMakeVisible (nextBtn);

    for (int i = 0; i < mone::NumRoutings; ++i) routingBox.addItem (mone::routingName (i), i + 1);
    routingBox.setBounds (764, 40, 190, 24);
    routingBox.setTooltip ("Routing of the two engines (stored with each preset on the real unit)");
    addAndMakeVisible (routingBox);
    aRouting = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "routing", routingBox);

    lockBtn.setClickingTogglesState (true);  holdBtn.setClickingTogglesState (true);
    lockBtn.setBounds (962, 40, 90, 24);     holdBtn.setBounds (1060, 40, 90, 24);
    lockBtn.setTooltip ("Routing Lock: recalling a preset keeps the routing you have set");
    holdBtn.setTooltip ("Hold MIX / BAL: recalling a preset keeps the MIX and EFFECT BAL knob positions (the real unit does not store them)");
    addAndMakeVisible (lockBtn);  addAndMakeVisible (holdBtn);
    aLock = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "routingLock", lockBtn);
    aHold = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "holdKnobs", holdBtn);

    // ---------------------------------------------------------------- unit knobs
    addGKnob (kIn,   "inLevel",  "INPUT",       30,  486, Colour (0xfff0a020), "Input level");
    addGKnob (kMix,  "mix",      "MIX",         122, 486, Colour (0xffffffff), "Dry / wet mix of the whole unit. 100 % on an aux return.");
    addGKnob (kBal,  "bal",      "EFFECT BAL",  214, 486, Colour (0xffbfe6ff), "Effect balance between the engines (Serial: dry around engine 2)");
    addGKnob (kOut,  "outLevel", "OUTPUT",      306, 486, Colour (0xff2fc46a), "Output level");
    addGKnob (kFeed, "eng2Feed", "ENG 2 FEED",  398, 486, Colour (0xffffa23a), "Parallel/Serial routing: how much of engine 1 feeds engine 2");
    addGKnob (kTap,  "tapMs",    "TEMPO ms",    620, 486, Colour (0xff8bff9f), "Quarter-note time used by delays that follow the tempo (Tap Subdivision)");

    bypassModeBox.addItemList ({ "0% Mix", "FX Input", "FX Output" }, 1);
    bypassModeBox.setBounds (500, 502, 104, 24);
    bypassModeBox.setTooltip ("How Bypass works. 0% Mix: dry only. FX Input: input muted, tails ring out. FX Output: effect output muted.");
    addAndMakeVisible (bypassModeBox);
    aBypassMode = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "bypassMode", bypassModeBox);

    inputModeBox.addItemList ({ "As hardware", "Sum to both" }, 1);
    inputModeBox.setBounds (500, 554, 104, 24);
    inputModeBox.setTooltip ("Dual Send/Return and Parallel/Serial: the hardware sends L to engine 1 and R to engine 2. 'Sum to both' feeds both from the mono sum (best for mono tracks).");
    addAndMakeVisible (inputModeBox);
    aInputMode = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "inputMode", inputModeBox);

    tapBtn.setBounds (722, 500, 64, 40);
    tapBtn.setTooltip ("Tap tempo: tap two or more times");
    tapBtn.onClick = [this] { tapPressed(); };
    addAndMakeVisible (tapBtn);

    hostBtn.setClickingTogglesState (true);
    hostBtn.setBounds (722, 548, 64, 30);
    hostBtn.setTooltip ("Follow the tempo of the DAW (when it provides one)");
    addAndMakeVisible (hostBtn);
    aHost = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "hostTempo", hostBtn);

    StringArray subs;
    for (int i = 0; i < mone::NumSubdiv; ++i) subs.add (mone::subdivName (i));
    subdivBox.addItemList (subs, 1);
    subdivBox.setBounds (820, 502, 110, 24);
    subdivBox.setTooltip ("Note value of the tap tempo that sets the delay time ('Ignored' keeps each effect's own time)");
    addAndMakeVisible (subdivBox);
    aSubdiv = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "subdiv", subdivBox);

    tapFuncBox.addItemList ({ "Engine 1", "Engine 2", "Both" }, 1);
    tapFuncBox.setBounds (820, 554, 110, 24);
    tapFuncBox.setTooltip ("Which engine(s) the tap tempo drives");
    addAndMakeVisible (tapFuncBox);
    aTapFunc = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "tapFunc", tapFuncBox);

    // ---------------------------------------------------------------- memories
    for (int i = 0; i < MoneProcessor::NumMemories; ++i)
    {
        auto& m = mem[i];
        m.setButtonText (String (i + 1));
        m.setBounds (40 + i * 54, 598, 48, 28);
        m.setTooltip ("Click: recall your stored settings. Hold 3 seconds: store the current settings.");
        m.onRecall = [this, i] { proc.recallMemory (i); };
        m.onStore = [this, i, &m] { proc.storeMemory (i); m.setColour (TextButton::textColourOffId, Colour (0xffffd24a)); };
        addAndMakeVisible (m);
    }

    startTimerHz (30);
    timerCallback();
}

MonePanel::~MonePanel()
{
    setLookAndFeel (nullptr);
}

void MonePanel::timerCallback()
{
    // preset and effect choosers follow the processor
    const int cur = proc.getCurrentProgram();
    if (presetBox.getSelectedId() != cur + 1) presetBox.setSelectedId (cur + 1, dontSendNotification);

    const auto* routingRaw = proc.apvts.getRawParameterValue ("routing");
    linkedEng2 = routingRaw != nullptr && (int) std::lround (routingRaw->load()) == mone::StereoLinked;

    for (int e = 0; e < 2; ++e)
    {
        const int fx = proc.engineType (e);
        if (typeBox[e].getSelectedId() != fx + 1) typeBox[e].setSelectedId (fx + 1, dontSendNotification);
        for (int s = 0; s < mone::MaxParams; ++s)
        {
            auto& k = sk[e][s];
            SlotParam* par = proc.slotParam (e, s);
            const mone::PDef* d = par != nullptr ? par->def() : nullptr;
            const bool vis = d != nullptr;
            k.s.setVisible (vis);  k.name.setVisible (vis);  k.val.setVisible (vis);
            if (vis)
            {
                k.name.setText (d->name, dontSendNotification);
                k.val.setText (par->getText (par->getValue(), 24), dontSendNotification);
            }
        }
    }
    // stereo linked: engine 2 is forced to engine 1's settings on the real unit
    for (int s = 0; s < mone::MaxParams; ++s) { sk[1][s].s.setEnabled (! linkedEng2); sk[1][s].s.setAlpha (linkedEng2 ? 0.35f : 1.0f); }
    typeBox[1].setEnabled (! linkedEng2);  typeBox[1].setAlpha (linkedEng2 ? 0.35f : 1.0f);

    for (auto& kp : gks)
        kp.first->val.setText (kp.second->getCurrentValueAsText() + " " + kp.second->getLabel(), dontSendNotification);

    // meters with a short hold
    const double now = Time::getMillisecondCounterHiRes();
    const float ip = proc.inPeakDb.load(), op = proc.outPeakDb.load();
    if (ip > heldIn) { heldIn = ip; holdInT = now; } else if (now - holdInT > 1200.0) heldIn = jmax (ip, heldIn - 2.5f);
    if (op > heldOut) { heldOut = op; holdOutT = now; } else if (now - holdOutT > 1200.0) heldOut = jmax (op, heldOut - 2.5f);
    for (int e = 0; e < 2; ++e)
    {
        const float g = proc.grDb[e].load();
        grHeld[e] = g > grHeld[e] ? g : jmax (g, grHeld[e] - 1.0f);
    }

    // display
    const bool edited = proc.isPresetEdited();
    lcd1 = MoneProcessor::presetTitle (cur) + (edited ? "   (edited)" : "");
    lcd2 = "1: " + String (mone::fxInfo (proc.engineType (0)).name) + "     2: " + String (mone::fxInfo (proc.engineType (1)).name);
    const double ms = proc.tempoUsedMs.load();
    lcd3 = String (mone::routingName (routingRaw != nullptr ? (int) std::lround (routingRaw->load()) : 0))
         + "      " + String (60000.0 / ms, 1) + " BPM  (" + String (ms, 0) + " ms)" + (proc.tempoFromHost.load() ? "  host" : "  tap");

    for (int i = 0; i < MoneProcessor::NumMemories; ++i)
        mem[i].setColour (TextButton::textColourOffId, proc.hasMemory (i) ? Colour (0xffffd24a) : Colours::white);
    repaint();
}

void MonePanel::paint (Graphics& g)
{
    // brushed panel and rack ears
    g.setGradientFill (ColourGradient (Colour (0xff2a2b30), 0, 0, Colour (0xff0e0f12), 0, (float) H, false));
    g.fillAll();
    for (int side = 0; side < 2; ++side)
    {
        const int x = side == 0 ? 0 : W - 14;
        g.setColour (Colour (0xff1a1b20));
        g.fillRect (x, 0, 14, H);
    }

    // title
    g.setColour (Colour (0xffe8e8ec));
    g.setFont (mkFont (26.0f, true));
    g.drawText (String::fromUTF8 ("M\xE2\x80\xA2ONE XL"), 24, 8, 220, 32, Justification::left);
    g.setFont (mkFont (10.5f));
    g.setColour (Colour (0xff9aa0ac));
    g.drawText ("DUAL ENGINE REVERB / EFFECTS PROCESSOR", 26, 40, 260, 14, Justification::left);

    // the display
    const Rectangle<float> lcd (270.0f, 8.0f, 482.0f, 62.0f);
    g.setColour (kLcdBack);
    g.fillRoundedRectangle (lcd, 5.0f);
    g.setColour (Colours::black);
    g.drawRoundedRectangle (lcd, 5.0f, 2.0f);
    auto lb = lcd.toNearestInt().reduced (10, 5);
    g.setColour (kLcdOn);
    g.setFont (mkFont (17.0f, true));
    g.drawText (lcd1, lb.removeFromTop (22), Justification::left, true);
    g.setFont (mkFont (13.0f, true));
    g.drawText (lcd2, lb.removeFromTop (18), Justification::left, true);
    g.setColour (kLcdDim);
    g.setFont (mkFont (11.5f));
    g.drawText (lcd3, lb, Justification::left, true);

    // engine panels
    for (int e = 0; e < 2; ++e)
    {
        const int x0 = e == 0 ? 20 : 600;
        const Rectangle<float> r ((float) x0, 70.0f, 560.0f, 400.0f);
        g.setColour (Colour (0x33000000));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (kEng[e].withAlpha (0.55f));
        g.drawRoundedRectangle (r, 8.0f, 1.5f);
        g.setColour (kEng[e]);
        g.setFont (mkFont (15.0f, true));
        g.drawText (e == 0 ? "ENGINE 1" : "ENGINE 2", x0 + 14, 76, 86, 26, Justification::left);
        g.setColour (Colour (0xff9aa0ac));
        g.setFont (mkFont (11.0f, true));
        g.drawText (String (mone::fxInfo (proc.engineType (e)).tag).toUpperCase(), x0 + 428, 76, 120, 26, Justification::right);
        if (e == 1 && linkedEng2)
        {
            g.setColour (Colour (0xffffd24a));
            g.setFont (mkFont (12.0f, true));
            g.drawText ("Stereo Linked: engine 2 uses engine 1's settings", x0 + 14, 452, 530, 16, Justification::centred);
        }
        if (proc.engineType (e) == mone::FxOff)
        {
            g.setColour (Colour (0xff7a7d86));
            g.setFont (mkFont (14.0f));
            g.drawText ("Off.  Choose an effect above.", x0 + 14, 250, 530, 24, Justification::centred);
        }
    }

    // bottom strip
    g.setColour (Colour (0x33000000));
    g.fillRoundedRectangle (20.0f, 478.0f, 1140.0f, 152.0f, 8.0f);
    g.setFont (mkFont (11.0f, true));
    g.setColour (Colour (0xff7fd8ff));
    g.drawText ("LEVELS", 30, 480, 100, 12, Justification::left);
    g.drawText ("BYPASS MODE", 500, 488, 110, 12, Justification::left);
    g.drawText ("INPUT MODE", 500, 540, 110, 12, Justification::left);
    g.drawText ("TAP TEMPO", 620, 480, 100, 12, Justification::left);
    g.drawText ("SUBDIVISION", 820, 488, 110, 12, Justification::left);
    g.drawText ("TAP FUNCTION", 820, 540, 110, 12, Justification::left);
    g.drawText ("MEMORY   (click = recall, hold 3 s = store)", 40, 584, 360, 12, Justification::left);

    // meters: input, output, gain reduction of engine 1 and 2 (compressor / limiter / gate / de-esser)
    auto bar = [&g] (const String& label, int y, float frac, Colour c, const String& txt)
    {
        const Rectangle<float> b (1000.0f, (float) y, 120.0f, 10.0f);
        g.setColour (Colour (0xff0b0c10));
        g.fillRect (b);
        g.setColour (c);
        g.fillRect (b.withWidth (b.getWidth() * jlimit (0.0f, 1.0f, frac)));
        g.setColour (Colour (0xff9aa0ac));
        g.setFont (mkFont (10.0f, true));
        g.drawText (label, 944, y - 2, 52, 14, Justification::right);
        g.drawText (txt, 1124, y - 2, 40, 14, Justification::left);
    };
    auto levelColour = [] (float db) { return db > -1.0f ? Colour (0xffff3a28) : (db > -9.0f ? Colour (0xffffb020) : Colour (0xff3adb6a)); };
    bar ("IN", 492, (heldIn + 60.0f) / 60.0f, levelColour (heldIn), heldIn > -99.0f ? String (heldIn, 0) : "-inf");
    bar ("OUT", 512, (heldOut + 60.0f) / 60.0f, levelColour (heldOut), heldOut > -99.0f ? String (heldOut, 0) : "-inf");
    bar ("GR 1", 536, grHeld[0] / 24.0f, kEng[0], String (grHeld[0], 1));
    bar ("GR 2", 556, grHeld[1] / 24.0f, kEng[1], String (grHeld[1], 1));

    g.setColour (Colour (0xff8fb4e0));
    g.setFont (mkFont (11.0f));
    g.drawFittedText ("Insert on a track: set MIX to taste.   Aux send / return: set MIX to 100 %.", 600, 596, 560, 30, Justification::centredRight, 2);
}

// =================================================================================================
MoneEditor::MoneEditor (MoneProcessor& p) : AudioProcessorEditor (&p), panel (p)
{
    addAndMakeVisible (panel);
    setResizable (true, true);
    setResizeLimits (590, 160, MonePanel::W * 2, MonePanel::H * 2);
    getConstrainer()->setFixedAspectRatio ((double) MonePanel::W / (double) MonePanel::H);
    setSize (MonePanel::W, MonePanel::H);
}

void MoneEditor::resized()
{
    panel.setTransform (AffineTransform::scale ((float) getWidth() / (float) MonePanel::W));
}
