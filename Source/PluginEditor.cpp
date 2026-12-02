#include "PluginEditor.h"

using namespace juce;

static Font mkFont (float h, bool bold = false) { return Font (FontOptions (h, bold ? Font::bold : Font::plain)); }

// =================================================================================================
//  look and small widgets
// =================================================================================================
pcmui::Look::Look()
{
    setColourScheme (LookAndFeel_V4::getMidnightColourScheme());
    setColour (ComboBox::backgroundColourId, Colour (0xff0b0c10));
    setColour (ComboBox::textColourId, Colour (0xff9ad0ff));
    setColour (ComboBox::outlineColourId, Colour (0xff333333));
    setColour (TextButton::buttonColourId, Colour (0xff22242a));
    setColour (TextButton::textColourOffId, Colours::white);
    setColour (TooltipWindow::backgroundColourId, Colour (0xff101626));
    setColour (TooltipWindow::textColourId, Colours::white);
}

void pcmui::Look::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.0f);
    const auto c = b.getCentre();
    const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f;
    g.setColour (Colour (0xff888888));
    for (int i = 0; i < 11; ++i)
    {
        const float ang = a0 + (a1 - a0) * (float) i / 10.0f;
        g.drawLine (Line<float> (c.getPointOnCircumference (r, ang), c.getPointOnCircumference (r - 5.0f, ang)), 1.5f);
    }
    const float kr = r * 0.76f;
    g.setGradientFill (ColourGradient (Colour (0xff3a3b40), c.x - kr * 0.4f, c.y - kr * 0.5f, Colour (0xff0d0d10), c.x + kr, c.y + kr, true));
    g.fillEllipse (c.x - kr, c.y - kr, kr * 2.0f, kr * 2.0f);
    g.setColour (Colours::black);
    g.drawEllipse (c.x - kr, c.y - kr, kr * 2.0f, kr * 2.0f, 2.0f);
    const float ang = a0 + pos * (a1 - a0);
    g.setColour (s.findColour (Slider::thumbColourId));
    const auto tip = c.getPointOnCircumference (kr * 0.78f, ang);
    g.fillEllipse (tip.x - 4.0f, tip.y - 4.0f, 8.0f, 8.0f);
}

void pcmui::LedButton::paintButton (Graphics& g, bool over, bool down)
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

void pcmui::MemButton::mouseDown (const MouseEvent& e) { TextButton::mouseDown (e); startTimer (3000); }
void pcmui::MemButton::mouseUp (const MouseEvent& e)
{
    const bool pending = isTimerRunning();
    stopTimer();
    TextButton::mouseUp (e);
    if (pending && contains (e.getPosition()) && onRecall) onRecall();
}
void pcmui::MemButton::timerCallback() { stopTimer(); if (onStore) onStore(); }

// =================================================================================================
//  the panel
// =================================================================================================
double PcmPanel::getParam (const String& id) const
{
    if (auto* a = proc.apvts.getRawParameterValue (id)) return (double) a->load();
    return 0.0;
}

void PcmPanel::setChoice (const char* id, int index)
{
    if (auto* p = proc.apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) index));
        p->endChangeGesture();
    }
}

void PcmPanel::addKnob (Knob& k, const String& id, const String& label, int x, int y, Colour cap, std::function<String (double)> fmt, double def)
{
    k.s.setSliderStyle (Slider::RotaryVerticalDrag);
    k.s.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
    k.s.setRotaryParameters (MathConstants<float>::pi * 1.17f, MathConstants<float>::pi * 2.83f, true);
    k.s.setColour (Slider::thumbColourId, cap);
    k.s.setBounds (x, y, 64, 64);
    k.s.setPopupDisplayEnabled (false, false, nullptr);
    k.s.setTooltip (label + " (double-click: reset)");
    addAndMakeVisible (k.s);
    k.att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k.s);
    k.s.setDoubleClickReturnValue (true, def);

    k.name.setText (label, dontSendNotification);
    k.name.setJustificationType (Justification::centred);
    k.name.setFont (mkFont (11.0f, true));
    k.name.setColour (Label::textColourId, Colour (0xffdddddd));
    k.name.setBounds (x - 10, y + 66, 84, 14);
    k.name.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (k.name);

    k.val.setJustificationType (Justification::centred);
    k.val.setFont (mkFont (11.0f, true));
    k.val.setColour (Label::textColourId, Colour (0xffffd24a));
    k.val.setBounds (x - 10, y + 80, 84, 14);
    k.val.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (k.val);

    auto upd = [&k, fmt] { k.val.setText (fmt (k.s.getValue()), dontSendNotification); };
    k.s.onValueChange = upd;
    upd();
}

void PcmPanel::makeRow (std::vector<std::unique_ptr<pcmui::LedButton>>& row, const char* id, const char* const* labels, int count, int x, int y, int w, int gap)
{
    for (int i = 0; i < count; ++i)
    {
        auto b = std::make_unique<pcmui::LedButton> (labels[i], Colour (0xffdfe6f2));
        b->setClickingTogglesState (false);
        b->setBounds (x + i * (w + gap), y, w, 50);
        const String sid (id);
        b->onClick = [this, sid, i] { setChoice (sid.toRawUTF8(), i); };
        addAndMakeVisible (*b);
        row.push_back (std::move (b));
    }
}

PcmPanel::PcmPanel (PcmProcessor& p) : proc (p)
{
    setSize (W, H);
    setLookAndFeel (&look);

    // --- levels
    addKnob (kIn,  "inLevel",  "INPUT LEVEL",  130, 46, Colour (0xfff0a020), [] (double v) { return String (v, 1) + " dB"; }, 0.0);
    addKnob (kMix, "mix",      "MIX  dry-wet", 226, 46, Colour (0xffffffff), [] (double v) { return String (v, 0) + " % wet"; }, 30.0);
    addKnob (kOut, "outLevel", "OUTPUT LEVEL", 322, 46, Colour (0xff2fc46a), [] (double v) { return String (v, 1) + " dB"; }, 0.0);

    bBypass.setBounds (426, 52, 84, 50);
    bBypass.setTooltip ("Bypass: the input goes straight to the outputs");
    addAndMakeVisible (bBypass);

    // --- the reverb buttons (like the front panel: program, size, reverb time, contour)
    static const char* const progLabels[] = { "ROOM", "PLATE" };
    static const char* const sizeLabels[] = { "1  SMALL", "2", "3", "4  LARGE" };
    static const char* const timeLabels[] = { "1  SHORT", "2", "3", "4  LONG" };
    makeRow (progRow, "program", progLabels, 2, 560, 46, 64, 6);
    makeRow (sizeRow, "size", sizeLabels, 4, 700, 46, 58, 4);
    makeRow (timeRow, "time", timeLabels, 4, 944, 46, 58, 4);
    progRow[0]->setTooltip ("Room program");  progRow[1]->setTooltip ("Plate program");
    for (auto& b : sizeRow) b->setTooltip ("Apparent size of the space: sets the pre-delay and scales the reverb time");
    for (auto& b : timeRow) b->setTooltip ("Reverb time (the exact seconds are in the read-out)");

    bBass.setBounds (560, 124, 64, 50);   bTreble.setBounds (630, 124, 64, 50);
    bVintage.setBounds (700, 124, 84, 50);
    bBass.setTooltip ("Contour: longer low-frequency reverb time (Room and Plate behave differently, as in the manual)");
    bTreble.setTooltip ("Contour: shorter high-frequency reverb time with a gentle roll-off above 2 kHz (as in the manual)");
    bVintage.setTooltip ("Reverb limited to 10 kHz with an 80 dB noise floor and almost no modulation, like the original's specifications");
    for (auto* b : { &bBass, &bTreble, &bVintage }) addAndMakeVisible (*b);

    aBypass = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "bypass", bBypass);
    aBass = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "bass", bBass);
    aTreble = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "treble", bTreble);
    aVintage = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "vintage", bVintage);

    // --- factory settings from the manual
    factory.setTextWhenNothingSelected ("Factory settings from the manual...");
    for (int i = 0; i < (int) PcmProcessor::factory().size(); ++i) factory.addItem (PcmProcessor::factory()[(size_t) i].name, i + 1);
    factory.setBounds (800, 132, 314, 28);
    factory.setTooltip ("The eight settings printed in the owner's manual (Representative Settings)");
    factory.onChange = [this] { proc.applyFactory (factory.getSelectedItemIndex()); };
    addAndMakeVisible (factory);

    // --- memories
    for (int i = 0; i < 4; ++i)
    {
        auto& m = mem[i];
        m.setButtonText (String (i + 1));
        m.setBounds (560 + i * 62, 208, 56, 34);
        m.setTooltip ("Click: recall. Hold 3 seconds: store the current settings");
        m.onRecall = [this, i] { proc.recallMemory (i); };
        m.onStore = [this, i, &m] { proc.storeMemory (i); m.setColour (TextButton::textColourOffId, Colour (0xffffd24a)); };
        addAndMakeVisible (m);
    }

    startTimerHz (30);
    timerCallback();
}

PcmPanel::~PcmPanel()
{
    setLookAndFeel (nullptr);
}

void PcmPanel::timerCallback()
{
    // radio rows follow the parameters
    auto follow = [this] (std::vector<std::unique_ptr<pcmui::LedButton>>& row, const char* id)
    {
        const int v = (int) std::lround (getParam (id));
        for (int i = 0; i < (int) row.size(); ++i) row[(size_t) i]->setToggleState (i == v, dontSendNotification);
    };
    follow (progRow, "program");  follow (sizeRow, "size");  follow (timeRow, "time");

    // headroom meter with a short hold
    const double now = Time::getMillisecondCounterHiRes();
    const float pk = proc.peakDb.load();
    if (pk > held)                       { held = pk; holdTime = now; }
    else if (now - holdTime > 1500.0)    held = jmax (pk, held - 3.0f);
    if (pk >= -0.1f)                     { clipFlash = true; clipTime = now; }
    else if (clipFlash && now - clipTime > 400.0) clipFlash = false;

    // read-outs
    const int prog = (int) std::lround (getParam ("program")), size = (int) std::lround (getParam ("size")), tm = (int) std::lround (getParam ("time"));
    const bool bass = getParam ("bass") > 0.5, treble = getParam ("treble") > 0.5;
    const auto c = pcm::contourFor (prog, bass, treble);
    line1 = String (prog == pcm::Plate ? "PLATE" : "ROOM") + "    SIZE " + String (size + 1) + "    TIME " + String (tm + 1);
    line2 = "REVERB TIME " + String (pcm::rt60 (prog, size, tm), 1) + " s     PRE-DELAY " + String (pcm::preDelayMs (prog, size), 0) + " ms";
    line3 = "below 800 Hz: x" + String (c.lf, 2) + "      above 800 Hz: x" + String (c.hf, 2) + (c.rolloff ? "      roll-off above 2 kHz" : "");
    for (int i = 0; i < 4; ++i)
        mem[i].setColour (TextButton::textColourOffId, proc.hasMemory (i) ? Colour (0xffffd24a) : Colours::white);
    repaint();
}

void PcmPanel::paint (Graphics& g)
{
    // rack ears and brushed panel
    g.setGradientFill (ColourGradient (Colour (0xff2a2b30), 0, 0, Colour (0xff0e0f12), 0, (float) H, false));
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

    g.setColour (Colour (0xffe8e8ec));
    g.setFont (mkFont (24.0f, true));
    g.drawText ("PCM60", 44, 8, 200, 30, Justification::left);
    g.setFont (mkFont (10.5f));
    g.setColour (Colour (0xff9aa0ac));
    g.drawText ("DIGITAL REVERBERATOR", 130, 16, 200, 14, Justification::left);

    // headroom meter: 24 / 18 / 12 / 6 / 0 dB below clipping
    static const float thr[5] = { -24.0f, -18.0f, -12.0f, -6.0f, -1.0f };
    static const char* const lab[5] = { "24", "18", "12", "6", "0 dB" };
    g.setFont (mkFont (10.0f, true));
    g.setColour (Colour (0xff9aa0ac));
    g.drawText ("HEADROOM", 40, 38, 80, 12, Justification::left);
    for (int i = 0; i < 5; ++i)
    {
        const int y = 130 - i * 16 - 14;
        const bool lit = held >= thr[i];
        const bool red = i == 4;
        g.setColour (lit ? (red ? (clipFlash ? Colour (0xffff5544) : Colour (0xffff2a18)) : Colour (0xffffb020)) : Colour (0xff2a1a10));
        g.fillRect (62, y, 28, 9);
        g.setColour (Colour (0xff9aa0ac));
        g.drawText (lab[i], 94, y - 2, 34, 12, Justification::left);
    }

    // section lines and captions
    g.setColour (Colours::black);
    g.fillRect (540, 14, 1, H - 28);
    g.setFont (mkFont (11.0f, true));
    g.setColour (Colour (0xff7fd8ff));
    g.drawText ("PROGRAM", 560, 28, 134, 14, Justification::left);
    g.drawText ("SIZE   (small - large)", 700, 28, 230, 14, Justification::left);
    g.drawText ("REVERB TIME   (short - long)", 944, 28, 230, 14, Justification::left);
    g.drawText ("CONTOUR", 560, 106, 134, 14, Justification::left);
    g.drawText ("MEMORY   (click = recall, hold 3 s = store)", 560, 190, 330, 14, Justification::left);
    g.drawText ("LEVELS", 130, 28, 280, 14, Justification::left);

    // read-out box
    const Rectangle<float> box (130.0f, 168.0f, 380.0f, 78.0f);
    g.setColour (Colour (0xff060000));
    g.fillRoundedRectangle (box, 5.0f);
    g.setColour (Colours::black);
    g.drawRoundedRectangle (box, 5.0f, 2.0f);
    g.setColour (Colour (0xffff4a38));
    g.setFont (mkFont (15.0f, true));
    g.drawText (line1, box.toNearestInt().reduced (12, 6).removeFromTop (20), Justification::left);
    g.setFont (mkFont (14.0f, true));
    g.drawText (line2, box.toNearestInt().reduced (12, 6).withTrimmedTop (24).removeFromTop (20), Justification::left);
    g.setColour (Colour (0xffc04a3a));
    g.setFont (mkFont (11.5f));
    g.drawText (line3, box.toNearestInt().reduced (12, 6).withTrimmedTop (50), Justification::left);

    g.setColour (Colour (0xff8fb4e0));
    g.setFont (mkFont (11.0f));
    g.drawFittedText ("Insert on a track: set MIX to taste.\nAux send or return: set MIX to 100 % wet.", 800, 176, 314, 34, Justification::topLeft, 3);
}

// =================================================================================================
PcmEditor::PcmEditor (PcmProcessor& p) : AudioProcessorEditor (&p), panel (p)
{
    addAndMakeVisible (panel);
    setResizable (true, true);
    setResizeLimits (590, 135, PcmPanel::W * 2, PcmPanel::H * 2);
    getConstrainer()->setFixedAspectRatio ((double) PcmPanel::W / (double) PcmPanel::H);
    setSize (PcmPanel::W, PcmPanel::H);
}

void PcmEditor::resized()
{
    panel.setTransform (AffineTransform::scale ((float) getWidth() / (float) PcmPanel::W));
}
