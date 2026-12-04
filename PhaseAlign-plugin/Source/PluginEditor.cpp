#include "PluginEditor.h"

#ifndef PA_BUILD_TAG
#define PA_BUILD_TAG "dev"
#endif

namespace
{
const juce::Colour kPanel (0xff1a1b1e), kPanel2 (0xff2a2b30), kInk (0xffdcdcd6), kInkDim (0xff8e8e8a), kGreen (0xff34d058),
                   kYellow (0xffe6c424), kRed (0xffff3321), kBlack (0xff060606), kAmber (0xffff9a1f);
juce::Font sans (float h, bool bold = true) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
juce::Font mono (float h) { return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), h, juce::Font::bold)); }
const char* kDeg = "\xC2\xB0";
juce::String deg() { return juce::String::fromUTF8 (kDeg); }

void led (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool on)
{
    if (on) { g.setColour (c.withAlpha (0.30f));  g.fillRoundedRectangle (r.expanded (2.5f), 3.0f); }
    g.setColour (on ? c : c.withAlpha (0.14f));  g.fillRoundedRectangle (r, 2.0f);
}
}

namespace paui
{
Look::Look()
{
    setColour (juce::TextButton::buttonColourId, kPanel2);
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff101012));
    setColour (juce::TooltipWindow::textColourId, kInk);
}
void Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&)
{
    const float cx = x + w * 0.5f, cy = y + h * 0.5f, r = juce::jmin (w, h) * 0.5f - 22.0f;
    const int marks[] = { -180, -135, -90, -45, 0, 45, 90, 135, 180 };
    for (int m : marks)
    {
        const float a = a0 + (a1 - a0) * ((float) m + 180.0f) / 360.0f;
        const bool major = m % 90 == 0;
        g.setColour (m == 0 ? kInk : kInkDim);
        g.drawLine (cx + std::sin (a) * (r + 3), cy - std::cos (a) * (r + 3), cx + std::sin (a) * (r + (major ? 12.0f : 8.0f)), cy - std::cos (a) * (r + (major ? 12.0f : 8.0f)), major ? 2.0f : 1.2f);
        if (major)
        {
            g.setFont (sans (11.0f));
            g.drawText ((m > 0 ? "+" : "") + juce::String (m), juce::Rectangle<float> (40, 14).withCentre ({ cx + std::sin (a) * (r + 25), cy - std::cos (a) * (r + 25) }), juce::Justification::centred);
        }
    }
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff55565c), cx - r * 0.5f, cy - r * 0.6f, juce::Colour (0xff101012), cx + r, cy + r, true));
    g.fillEllipse (cx - r, cy - r, 2 * r, 2 * r);
    g.setColour (juce::Colours::black);  g.drawEllipse (cx - r, cy - r, 2 * r, 2 * r, 2.0f);
    const float ang = a0 + pos * (a1 - a0);
    juce::Path p;  p.addRoundedRectangle (-2.2f, -r + 4.0f, 4.4f, r * 0.5f, 1.5f);
    g.setColour (kAmber);  g.fillPath (p, juce::AffineTransform::rotation (ang).translated (cx, cy));
}
void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colours::black);  g.fillRoundedRectangle (r.expanded (1.0f), 4.0f);
    g.setColour (down ? juce::Colour (0xff3f4046) : over ? juce::Colour (0xff383940) : kPanel2);
    g.fillRoundedRectangle (r, 4.0f);
}
void Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setColour (kInk);  g.setFont (sans (13.0f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred, 1);
}
}

// ------------------------------------------------------------------------------------------------------------
PaPanel::PaPanel (PaProcessor& p) : proc (p)
{
    setLookAndFeel (&look);
    setSize (W, H);

    kPhase.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    kPhase.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    kPhase.setRotaryParameters (juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
    kPhase.setDoubleClickReturnValue (true, 0.0);
    kPhase.setTooltip ("Phase of the right channel against the left, -180 to +180 degrees (double-click = 0). Hold Shift for fine steps.");
    kPhase.setBounds (330, 60, 230, 230);
    kPhase.setMouseDragSensitivity (400);
    addAndMakeVisible (kPhase);
    aPhase = std::make_unique<SA> (p.apvts, "phase", kPhase);

    const int v[5] = { -90, 0, 90, 180, -180 };
    const char* nm[5] = { "-90", "0", "+90", "180", "-180" };
    for (int i = 0; i < 5; ++i)
    {
        pre[i].setButtonText (juce::String::fromUTF8 (nm[i]) + deg());
        pre[i].setBounds (305 + i * 56, 292, 52, 24);
        pre[i].onClick = [this, val = v[i]] { setPhase ((float) val); };
        pre[i].setTooltip ("Set the phase to " + juce::String (v[i]) + " degrees");
        addAndMakeVisible (pre[i]);
    }

    inOut.setClickingTogglesState (true);
    inOut.setBounds (880, 250, 90, 34);
    inOut.setTooltip ("IN = the correction is in the signal path (green).  OUT = bypass: the inputs pass untouched and are measured (red).");
    addAndMakeVisible (inOut);
    aInOut = std::make_unique<BA> (p.apvts, "active", inOut);

    keyBox.setBounds (300, 232, 300, 40);
    keyBox.setFont (sans (24.0f));
    keyBox.setTextToShowWhenEmpty ("ENTER KEY", kInkDim);
    keyBox.setJustification (juce::Justification::centred);
    keyBox.setColour (juce::TextEditor::backgroundColourId, kBlack);
    keyBox.setColour (juce::TextEditor::textColourId, kInk);
    keyBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff77777a));
    keyBox.setColour (juce::TextEditor::focusedOutlineColourId, kAmber);
    keyBox.setColour (juce::CaretComponent::caretColourId, kAmber);
    keyBox.onReturnKey = [this] { tryUnlock(); };
    addAndMakeVisible (keyBox);
    unlockBtn.setBounds (620, 232, 110, 40);
    unlockBtn.onClick = [this] { tryUnlock(); };
    addAndMakeVisible (unlockBtn);

    startTimerHz (30);
}

PaPanel::~PaPanel() { stopTimer();  setLookAndFeel (nullptr); }

void PaPanel::setPhase (float d)
{
    if (auto* prm = proc.apvts.getParameter ("phase")) prm->setValueNotifyingHost (prm->convertTo0to1 (d));
}

void PaPanel::tryUnlock()
{
    if (proc.tryKey (keyBox.getText())) { keyMsg.clear();  keyBox.clear(); }
    else keyMsg = "That key is not right.";
    repaint();
}

static float toDb (float v) { return v <= 1.0e-5f ? -100.0f : 20.0f * std::log10 (v); }

void PaPanel::timerCallback()
{
    ++tick;
    locked = ! proc.isUnlocked();
    keyBox.setVisible (locked);  unlockBtn.setVisible (locked);
    kPhase.setEnabled (! locked);
    if (locked && tick == 3) keyBox.grabKeyboardFocus();
    active = proc.apvts.getRawParameterValue ("active")->load() > 0.5f;
    present = proc.present.load();
    dispAngle += (proc.angle.load() - dispAngle) * 0.5f;
    dispCorr += (proc.corr.load() - dispCorr) * 0.5f;
    mL = toDb (proc.inL.load());  mR = toDb (proc.inR.load());
    holdL = juce::jmax (mL, holdL - 0.4f);  holdR = juce::jmax (mR, holdR - 0.4f);
    repaint();
}

void PaPanel::paint (juce::Graphics& g)
{
    g.fillAll (kPanel);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff222327), 0, 0, juce::Colour (0xff131417), 0, (float) H, false));
    g.fillRect (3, 3, W - 6, H - 6);
    for (int sx : { 12, W - 12 }) for (int sy : { 14, H - 14 }) { g.setColour (juce::Colour (0xff060607));  g.fillEllipse ((float) sx - 5, (float) sy - 5, 10, 10); }

    g.setColour (kInk);  g.setFont (sans (26.0f));  g.drawText ("PHASE ALIGN", 30, 16, 300, 30, juce::Justification::left);
    g.setColour (kInkDim);  g.setFont (sans (11.0f, false));
    g.drawText ("PHASE CORRELATION METER WITH PHASE ROTATOR  " PA_BUILD_TAG, 30, 46, 380, 14, juce::Justification::left);

    // ---- input meters (-60 .. 0 dBFS, 20 LEDs each) ----
    g.setColour (kInk);  g.setFont (sans (11.0f));
    g.drawText ("INPUT", 30, 70, 120, 14, juce::Justification::left);
    const float dbL[2] = { mL, mR }, dbH[2] = { holdL, holdR };
    for (int ch = 0; ch < 2; ++ch)
    {
        const float x = 40.0f + ch * 90.0f;
        for (int i = 0; i < 20; ++i)
        {
            const float lvl = -60.0f + 3.0f * (float) (i + 1);                  // -57 .. 0
            const bool on = dbL[ch] >= lvl - 3.0f + 0.01f;
            const juce::Colour c = lvl > -3.5f ? kRed : lvl > -12.5f ? kYellow : kGreen;
            led (g, { x, 268.0f - (float) i * 9.5f, 34.0f, 6.5f }, c, locked ? false : on);
        }
        g.setColour (kInk);  g.setFont (sans (13.0f));
        g.drawText (ch == 0 ? "L" : "R", (int) x, 276, 34, 16, juce::Justification::centred);
        g.setFont (mono (12.0f));  g.setColour (dbH[ch] > -3.0f ? kRed : kInkDim);
        g.drawText (locked || dbH[ch] < -99.0f ? "-inf" : juce::String (dbH[ch], 1), (int) x - 10, 292, 54, 14, juce::Justification::centred);
    }
    g.setColour (kInkDim);  g.setFont (sans (9.0f, false));
    const int tickDb[5] = { 0, -12, -24, -36, -48 };
    for (int t : tickDb) g.drawText (juce::String (t), 4, (int) (268.0f - ((float) (t + 60) / 3.0f - 1.0f) * 9.5f) - 4, 30, 10, juce::Justification::right);

    // ---- the phase knob and its readout ----
    const float ph = (float) proc.apvts.getRawParameterValue ("phase")->load();
    g.setColour (juce::Colours::black);  g.fillRoundedRectangle (345.0f, 14.0f, 200.0f, 46.0f, 5.0f);
    g.setColour (kAmber);  g.setFont (mono (32.0f));
    g.drawText ((ph > 0.05f ? "+" : "") + juce::String (ph, 1) + deg(), 345, 14, 200, 46, juce::Justification::centred);
    g.setColour (kInkDim);  g.setFont (sans (10.5f));
    g.drawText ("PHASE   R  vs  L", 345, 60, 200, 12, juce::Justification::centred);

    // ---- the phase (correlation) meter, as the EDISON: 0 .. 180 degrees, green to 90, red beyond ----
    const float mx = 620.0f, my = 62.0f;
    g.setColour (juce::Colours::black);  g.fillRoundedRectangle (mx - 10, my - 6, 370, 150, 6.0f);
    g.setColour (kInkDim);  g.setFont (sans (10.0f));
    g.drawText ("PHASE CORRELATION METER", (int) mx, (int) my - 2, 350, 12, juce::Justification::centred);
    const bool show = ! locked && present;
    const int lit = show ? juce::jlimit (0, 18, (int) std::lround (dispAngle / 10.0f)) : -1;
    for (int i = 0; i <= 18; ++i)
    {
        const float x = mx + 2.0f + (float) i * 18.0f;
        const bool red = i > 9;
        led (g, { x, my + 22.0f, 13.0f, 40.0f }, red ? kRed : (i == 0 ? kGreen : kGreen), i == lit);
        if (i % 3 == 0)
        {
            g.setColour (kInkDim);  g.setFont (sans (10.0f, false));
            g.drawText (juce::String (i * 10) + deg(), (int) x - 14, (int) my + 66, 41, 12, juce::Justification::centred);
        }
    }
    g.setColour (kInkDim);  g.setFont (sans (9.5f, false));
    g.drawText ("IN PHASE / MONO", (int) mx, (int) my + 84, 110, 12, juce::Justification::left);
    g.drawText ("NO COMMON CONTENT", (int) mx + 100, (int) my + 84, 150, 12, juce::Justification::centred);
    g.drawText ("OUT OF PHASE", (int) mx + 240, (int) my + 84, 110, 12, juce::Justification::right);
    g.setFont (mono (26.0f));
    g.setColour (show ? (dispAngle > 90.0f ? kRed : kGreen) : kInkDim);
    g.drawText (show ? juce::String (dispAngle, 1) + deg() : "--", (int) mx, (int) my + 100, 170, 34, juce::Justification::centred);
    g.setFont (mono (16.0f));  g.setColour (kInk);
    g.drawText (show ? "r = " + juce::String (dispCorr, 2) : "r = --", (int) mx + 180, (int) my + 106, 150, 24, juce::Justification::centred);

    // ---- IN / OUT lamp ----
    g.setColour (kInkDim);  g.setFont (sans (10.0f));  g.drawText (active ? "READING THE OUTPUT" : "READING THE INPUTS", 790, 214, 190, 12, juce::Justification::centred);
    const juce::Colour lc = active ? kGreen : kRed;
    g.setColour (lc.withAlpha (0.3f));  g.fillEllipse (918, 224, 24, 24);
    g.setColour (lc);  g.fillEllipse (924, 230, 12, 12);

    if (locked)
    {
        g.setColour (kAmber);  g.setFont (mono (20.0f));
        g.drawText ("L O C K E D", 300, 190, 430, 30, juce::Justification::centred);
        g.setFont (sans (12.0f, false));  g.setColour (keyMsg.isEmpty() ? kInkDim : kRed);
        g.drawText (keyMsg.isEmpty() ? "Type the key, then press UNLOCK. The signal passes untouched until then." : keyMsg, 300, 276, 430, 18, juce::Justification::centred);
    }
}

// ------------------------------------------------------------------------------------------------------------
PaEditor::PaEditor (PaProcessor& p) : AudioProcessorEditor (&p), panel (p)
{
    addAndMakeVisible (panel);
    setResizable (true, true);
    setResizeLimits (500, 160, 2000, 640);
    getConstrainer()->setFixedAspectRatio ((double) PaPanel::W / (double) PaPanel::H);
    setSize (PaPanel::W, PaPanel::H);
}

void PaEditor::resized()
{
    panel.setBounds (0, 0, PaPanel::W, PaPanel::H);
    panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) PaPanel::W));
}
