#include "PluginEditor.h"
#include "ReaperArt.h"

namespace
{
const juce::Colour kBone   (0xfff2eed8);    // high-contrast lettering
const juce::Colour kBoneDim(0xffb9b59c);
const juce::Colour kLed    (0xffff3a2a);    // lit segment
const juce::Colour kLedOff (0xff3b0f0c);    // unlit segment
const juce::Colour kDrabHi (0xff67703f);
const juce::Colour kDrabLo (0xff3f4726);
const juce::Colour kBlack  (0xff0a0b07);

juce::Font impact (float h)  { return juce::Font (juce::FontOptions ("Impact", h, juce::Font::plain)); }
juce::Font sans (float h, bool bold = true) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }

void rivet (juce::Graphics& g, float cx, float cy, float r)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffc9c8b8), cx - r * 0.4f, cy - r * 0.5f, juce::Colour (0xff23251a), cx + r, cy + r, true));
    g.fillEllipse (cx - r, cy - r, 2 * r, 2 * r);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawEllipse (cx - r, cy - r, 2 * r, 2 * r, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.drawLine (cx - r * 0.55f, cy + r * 0.1f, cx + r * 0.55f, cy - r * 0.1f, 1.2f);          // screw slot
}

// ---- seven-segment digit ----
void drawDigit (juce::Graphics& g, juce::Rectangle<float> r, int mask)
{
    const float t = r.getWidth() * 0.19f, i = t * 0.62f;
    const float L = r.getX() + t * 0.5f, R = r.getRight() - t * 0.5f, T = r.getY() + t * 0.5f, B = r.getBottom() - t * 0.5f, M = r.getCentreY();
    auto hseg = [&] (float x0, float x1, float y)
    {
        juce::Path p;  p.startNewSubPath (x0, y);  p.lineTo (x0 + t * 0.5f, y - t * 0.5f);  p.lineTo (x1 - t * 0.5f, y - t * 0.5f);
        p.lineTo (x1, y);  p.lineTo (x1 - t * 0.5f, y + t * 0.5f);  p.lineTo (x0 + t * 0.5f, y + t * 0.5f);  p.closeSubPath();  return p;
    };
    auto vseg = [&] (float x, float y0, float y1)
    {
        juce::Path p;  p.startNewSubPath (x, y0);  p.lineTo (x + t * 0.5f, y0 + t * 0.5f);  p.lineTo (x + t * 0.5f, y1 - t * 0.5f);
        p.lineTo (x, y1);  p.lineTo (x - t * 0.5f, y1 - t * 0.5f);  p.lineTo (x - t * 0.5f, y0 + t * 0.5f);  p.closeSubPath();  return p;
    };
    const juce::Path seg[7] = { hseg (L + i, R - i, T), vseg (R, T + i, M - i), vseg (R, M + i, B - i), hseg (L + i, R - i, B),
                                vseg (L, M + i, B - i), vseg (L, T + i, M - i), hseg (L + i, R - i, M) };
    for (int s = 0; s < 7; ++s)
    {
        const bool on = (mask >> s) & 1;
        if (on)
        {
            g.setColour (kLed.withAlpha (0.22f));  g.strokePath (seg[s], juce::PathStrokeType (t * 0.9f, juce::PathStrokeType::curved));      // glow
            g.setColour (kLed.brighter (0.15f));
        }
        else g.setColour (kLedOff);
        g.fillPath (seg[s]);
    }
}

int maskFor (int d)
{
    static const int m[10] = { 63, 6, 91, 79, 102, 109, 125, 7, 127, 111 };
    return d >= 0 && d <= 9 ? m[d] : 0;
}

// one LED display: label, number (live), modulation bar and pan read-out
void drawDisplay (juce::Graphics& g, juce::Rectangle<float> r, const char* letter, double ms, double baseMsV, double pan)
{
    // letter above
    g.setColour (kBone);  g.setFont (impact (40.0f));
    g.drawText (letter, juce::Rectangle<float> (r.getX() + 4, r.getY() - 46, 60, 44), juce::Justification::centredLeft);
    g.setFont (sans (13.0f));  g.setColour (kBoneDim);
    g.drawText ("DELAY TIME", juce::Rectangle<float> (r.getX() + 60, r.getY() - 30, 150, 18), juce::Justification::centredLeft);

    // bezel and glass
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8a8c78), r.getX(), r.getY(), juce::Colour (0xff1c1d14), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r.expanded (5.0f), 9.0f);
    g.setColour (kBlack);  g.fillRoundedRectangle (r, 6.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.06f), r.getX(), r.getY(), juce::Colours::transparentBlack, r.getX(), r.getCentreY(), false));
    g.fillRoundedRectangle (r, 6.0f);

    const int tenths = juce::jlimit (0, 9999, (int) std::lround (ms * 10.0));
    const int dg[4] = { tenths / 1000 % 10, tenths / 100 % 10, tenths / 10 % 10, tenths % 10 };
    const float cw = 38.0f, gap = 6.0f, dotW = 12.0f, ch = 66.0f;
    const float total = 4 * cw + 3 * gap + dotW - gap;
    float x = r.getX() + (r.getWidth() - total) * 0.5f;
    const float y = r.getY() + 14.0f;
    for (int k = 0; k < 4; ++k)
    {
        const bool blank = (k == 0 && dg[0] == 0) || (k == 1 && dg[0] == 0 && dg[1] == 0);
        drawDigit (g, { x, y, cw, ch }, blank ? 0 : maskFor (dg[k]));
        x += cw + gap;
        if (k == 2)
        {
            g.setColour (kLed);  g.fillEllipse (x - gap * 0.2f, y + ch - 8.0f, 8.0f, 8.0f);
            x += dotW - gap + 2.0f;
        }
    }
    g.setColour (kLed.withAlpha (0.9f));  g.setFont (sans (13.0f));
    g.drawText ("ms", juce::Rectangle<float> (r.getRight() - 34, r.getY() + 3, 30, 14), juce::Justification::centredRight);

    // modulation bar: how far the live time is away from the set time (full scale = the biggest possible swing)
    const float bx = r.getX() + 18, bw = r.getWidth() - 36, by = r.getY() + 91, bh = 9.0f;
    g.setColour (juce::Colour (0xff1d1f15));  g.fillRoundedRectangle (bx, by, bw, bh, 3.0f);
    const double full = sc::kMaxModDepthMs * 1.05;
    const float off = (float) juce::jlimit (-1.0, 1.0, (ms - baseMsV) / full) * (bw * 0.5f);
    const float cx = bx + bw * 0.5f;
    g.setColour (kLed);
    if (off >= 0) g.fillRect (cx, by + 1, off, bh - 2); else g.fillRect (cx + off, by + 1, -off, bh - 2);
    g.setColour (kBone);  g.fillRect (cx - 1.0f, by - 2, 2.0f, bh + 4);
    g.setFont (sans (10.0f));  g.setColour (kBoneDim);
    g.drawText ("MOD", juce::Rectangle<float> (bx, by + bh + 1, 40, 12), juce::Justification::centredLeft);

    // pan
    juce::String ps = std::fabs (pan) < 0.5 ? juce::String ("PAN  C") : juce::String ("PAN  ") + (pan < 0 ? "L " : "R ") + juce::String (std::fabs (pan), 0);
    g.setFont (sans (13.0f));  g.setColour (kBone);
    g.drawText (ps, juce::Rectangle<float> (bx + 40, by + bh + 1, bw - 40, 14), juce::Justification::centredRight);
}

void sectionLabel (juce::Graphics& g, const juce::String& t, float cx, float y, float w = 140.0f)
{
    g.setColour (kBone);  g.setFont (sans (15.0f));
    g.drawText (t, juce::Rectangle<float> (cx - w * 0.5f, y, w, 20), juce::Justification::centred);
}
} // namespace

// ============================================================================================================
namespace soului
{
Look::Look()
{
    setColour (juce::Slider::textBoxTextColourId, kBone);
    setColour (juce::Slider::textBoxBackgroundColourId, kBlack);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff8a8c78));
    setColour (juce::Slider::textBoxHighlightColourId, kLed.withAlpha (0.5f));
    setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b301a));
    setColour (juce::TextButton::buttonOnColourId, kLed);
    setColour (juce::TextButton::textColourOffId, kBone);
    setColour (juce::TextButton::textColourOnId, kBlack);
    setColour (juce::TooltipWindow::backgroundColourId, kBlack);
    setColour (juce::TooltipWindow::textColourId, kBone);
}

void Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    const float d = (float) juce::jmin (w, h) - 22.0f;
    const float cx = x + w * 0.5f, cy = y + h * 0.5f, r = d * 0.5f;
    const float ang = a0 + pos * (a1 - a0);

    // scale ticks
    g.setColour (kBone);
    for (int k = 0; k <= 10; ++k)
    {
        const float a = a0 + (a1 - a0) * (float) k / 10.0f;
        const float r0 = r + 5.0f, r1 = r + (k % 5 == 0 ? 13.0f : 9.0f);
        g.drawLine (cx + std::sin (a) * r0, cy - std::cos (a) * r0, cx + std::sin (a) * r1, cy - std::cos (a) * r1, k % 5 == 0 ? 2.2f : 1.4f);
    }
    if (s.getValue() == s.getDoubleClickReturnValue() && s.getMinimum() < 0.0)       // centre mark for the pan knob
    { g.setColour (kLed);  g.fillEllipse (cx - 3.0f, cy - r - 21.0f, 6.0f, 6.0f); }

    // shadow, body, rim
    g.setColour (juce::Colours::black.withAlpha (0.55f));  g.fillEllipse (cx - r + 3.0f, cy - r + 5.0f, d, d);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff767a62), cx - r * 0.5f, cy - r * 0.7f, juce::Colour (0xff1b1d13), cx + r * 0.7f, cy + r, true));
    g.fillEllipse (cx - r, cy - r, d, d);
    g.setColour (juce::Colour (0xff0b0c07));  g.drawEllipse (cx - r, cy - r, d, d, 2.0f);
    // knurled edge
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    for (int k = 0; k < 36; ++k)
    {
        const float a = juce::MathConstants<float>::twoPi * (float) k / 36.0f;
        g.drawLine (cx + std::sin (a) * (r - 5.0f), cy - std::cos (a) * (r - 5.0f), cx + std::sin (a) * (r - 1.0f), cy - std::cos (a) * (r - 1.0f), 1.0f);
    }
    // cap
    const float rc = r * 0.68f;
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff59603f), cx - rc * 0.4f, cy - rc * 0.6f, juce::Colour (0xff2a2e1b), cx + rc, cy + rc, true));
    g.fillEllipse (cx - rc, cy - rc, rc * 2, rc * 2);
    g.setColour (juce::Colours::black.withAlpha (0.6f));  g.drawEllipse (cx - rc, cy - rc, rc * 2, rc * 2, 1.2f);
    // pointer
    juce::Path p;  p.addRoundedRectangle (-2.6f, -r + 2.0f, 5.2f, r * 0.62f, 2.0f);
    g.setColour (kBone);  g.fillPath (p, juce::AffineTransform::rotation (ang).translated (cx, cy));
}

void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    g.setGradientFill (juce::ColourGradient (on ? kLed.brighter (0.1f) : juce::Colour (0xff50563a), r.getX(), r.getY(),
                                             on ? kLed.darker (0.5f) : juce::Colour (0xff23271a), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (over ? kBone : juce::Colour (0xff0b0c07));  g.drawRoundedRectangle (r, 5.0f, 1.8f);
}

void Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setColour (b.getToggleState() ? kBlack : kBone);
    g.setFont (impact (24.0f));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}

void LedButton::paintButton (juce::Graphics& g, bool over, bool)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff50563a), r.getX(), r.getY(), juce::Colour (0xff23271a), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (over ? kBone : juce::Colour (0xff0b0c07));  g.drawRoundedRectangle (r, 5.0f, 1.8f);
    const bool on = getToggleState();
    auto lamp = juce::Rectangle<float> (r.getX() + 10, r.getCentreY() - 6.0f, 24.0f, 12.0f);
    g.setColour (on ? kLed : kLedOff);  g.fillRoundedRectangle (lamp, 3.0f);
    if (on) { g.setColour (kLed.withAlpha (0.3f));  g.fillRoundedRectangle (lamp.expanded (4.0f), 6.0f); }
    g.setColour (kBone);  g.setFont (impact (22.0f));
    g.drawText (getButtonText(), r.withTrimmedLeft (40.0f), juce::Justification::centredLeft);
}
} // namespace soului

// ============================================================================================================
SoulPanel::SoulPanel (SoulProcessor& p) : proc (p)
{
    setLookAndFeel (&look);
    setSize (W, H);
    pWidth = proc.rawParam ("width");

    addKnob (sPan,   "cPan",    152, 296, 0.0,  aPan);
    addKnob (sBal,   "balance", 397, 296, 35.0, aBal);
    addKnob (sRate,  "rate",    642, 296, 0.6,  aRate);
    addKnob (sDepth, "depth",   842, 296, 1.5,  aDepth);
    sPan.setNumDecimalPlacesToDisplay (1);
    sBal.setNumDecimalPlacesToDisplay (1);
    sRate.setNumDecimalPlacesToDisplay (2);
    sDepth.setNumDecimalPlacesToDisplay (2);

    addAndMakeVisible (autoBtn);
    aAuto = std::make_unique<BA> (proc.apvts, "autoBpm", autoBtn);
    autoBtn.setBounds (300, 492, 170, 46);
    autoBtn.setTooltip ("On: the delay follows the DAW's tempo. Off: it uses the BPM box.");

    sBpm.setSliderStyle (juce::Slider::IncDecButtons);
    sBpm.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 90, 46);
    sBpm.setIncDecButtonsMode (juce::Slider::incDecButtonsNotDraggable);
    sBpm.setNumDecimalPlacesToDisplay (1);
    addAndMakeVisible (sBpm);
    aBpm = std::make_unique<SA> (proc.apvts, "bpm", sBpm);
    sBpm.setBounds (490, 492, 190, 46);
    sBpm.setTooltip ("Manual tempo (30 - 300 BPM). Click the number to type one.");

    static const char* names[3] = { "10", "20", "30" };
    for (int i = 0; i < 3; ++i)
    {
        widthBtn[i].setButtonText (names[i]);
        widthBtn[i].setClickingTogglesState (false);
        widthBtn[i].setBounds (40 + i * 70, 492, 64, 46);
        widthBtn[i].onClick = [this, i] { setWidthIndex (i); };
        widthBtn[i].setTooltip ("Stereo width when C PAN is at 0: L and R sit this far left and right");
        addAndMakeVisible (widthBtn[i]);
    }
    keyBox.setBounds (250, 372, 360, 42);
    keyBox.setFont (impact (26.0f));
    keyBox.setTextToShowWhenEmpty ("ENTER KEY", kBoneDim);
    keyBox.setJustification (juce::Justification::centred);
    keyBox.setColour (juce::TextEditor::backgroundColourId, kBlack);
    keyBox.setColour (juce::TextEditor::textColourId, kBone);
    keyBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff8a8c78));
    keyBox.setColour (juce::TextEditor::focusedOutlineColourId, kLed);
    keyBox.setColour (juce::CaretComponent::caretColourId, kLed);
    keyBox.onReturnKey = [this] { tryUnlock(); };
    addAndMakeVisible (keyBox);
    unlockBtn.setBounds (630, 372, 120, 42);
    unlockBtn.onClick = [this] { tryUnlock(); };
    addAndMakeVisible (unlockBtn);

    startTimerHz (30);
    timerCallback();
}

SoulPanel::~SoulPanel()
{
    stopTimer();
    for (auto* c : getChildren()) c->setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void SoulPanel::addKnob (juce::Slider& s, const char* id, int cx, int top, double def, std::unique_ptr<SA>& att)
{
    s.setLookAndFeel (&look);
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 96, 24);
    s.setDoubleClickReturnValue (true, def);
    s.setBounds (cx - 70, top, 140, 140);
    addAndMakeVisible (s);
    att = std::make_unique<SA> (proc.apvts, id, s);
}

void SoulPanel::tryUnlock()
{
    if (proc.tryKey (keyBox.getText())) { keyMsg.clear();  keyBox.clear(); }
    else keyMsg = "WRONG KEY";
    timerCallback();
}

void SoulPanel::setWidthIndex (int i)
{
    if (auto* prm = proc.apvts.getParameter ("width"))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 ((float) i));
        prm->endChangeGesture();
    }
}

void SoulPanel::timerCallback()
{
    const bool fresh = (juce::Time::getMillisecondCounter() - (juce::uint32) proc.lastBlockMs.load()) < 400;
    const sc::Derived d = proc.derivedNow();
    for (int t = 0; t < 3; ++t)
    {
        baseMs[t] = d.timeMs[t];
        dispMs[t] = fresh ? (double) proc.liveMs[t].load() : d.timeMs[t];
        dispPan[t] = fresh ? (double) proc.livePan[t].load() : d.pan[t];
    }
    hostActive = proc.rawParam ("autoBpm")->load() > 0.5f && proc.bpmFromHost.load();
    bpmShown = hostActive ? (double) proc.activeBpm.load() : (double) proc.rawParam ("bpm")->load();
    halved = d.halvings > 0;
    sBpm.setEnabled (! hostActive);
    sBpm.setAlpha (hostActive ? 0.4f : 1.0f);
    const int w = juce::jlimit (0, 2, (int) std::lround (pWidth->load()));
    for (int i = 0; i < 3; ++i) widthBtn[i].setToggleState (i == w, juce::dontSendNotification);
    const bool nowLocked = ! proc.isUnlocked();
    if (nowLocked != locked || nowLocked)
    {
        locked = nowLocked;
        for (juce::Component* k : { (juce::Component*) &sPan, (juce::Component*) &sBal, (juce::Component*) &sRate, (juce::Component*) &sDepth,
                                    (juce::Component*) &sBpm, (juce::Component*) &autoBtn, (juce::Component*) &widthBtn[0], (juce::Component*) &widthBtn[1], (juce::Component*) &widthBtn[2] })
            k->setVisible (! locked);
        keyBox.setVisible (locked);  unlockBtn.setVisible (locked);
    }
    repaint();
}

void SoulPanel::paint (juce::Graphics& g)
{
    const auto all = getLocalBounds().toFloat();

    // olive-drab steel plate
    g.setGradientFill (juce::ColourGradient (kDrabHi, 0, 0, kDrabLo, 0, (float) H, false));
    g.fillAll();
    juce::Random rnd (2028);
    for (int k = 0; k < 700; ++k)                                   // brushed-metal grain
    {
        const float y = rnd.nextFloat() * H, x = rnd.nextFloat() * W, len = 40.0f + rnd.nextFloat() * 260.0f;
        g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.035f));
        g.drawLine (x, y, x + len, y, 1.0f);
    }
    g.setColour (juce::Colours::black.withAlpha (0.75f));  g.drawRect (all, 3.0f);
    g.setColour (juce::Colour (0xff8a9460).withAlpha (0.6f));  g.drawRect (all.reduced (4.0f), 1.0f);
    for (float rx : { 16.0f, (float) W - 16.0f }) for (float ry : { 16.0f, (float) H - 16.0f }) rivet (g, rx, ry, 6.0f);
    for (float rx : { 16.0f, (float) W - 16.0f }) rivet (g, rx, H * 0.5f, 5.0f);

    // title: steel letters, black outline, blood-red shadow
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (impact (100.0f), "SOUL COLLECTOR", 0.0f, 0.0f);
        juce::Path tp;  ga.createPath (tp);
        auto b = tp.getBounds();
        const juce::Rectangle<float> target (40.0f, 22.0f, 700.0f, 82.0f);
        const float sx = target.getWidth() / b.getWidth(), sy = target.getHeight() / b.getHeight();
        auto tf = juce::AffineTransform::translation (-b.getX(), -b.getY()).scaled (sx, sy).translated (target.getX(), target.getY());
        g.setColour (juce::Colour (0xff6c0d08));  g.fillPath (tp, tf.translated (4.0f, 5.0f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff4f4ea), 0, target.getY(), juce::Colour (0xff6b6f68), 0, target.getBottom(), false));
        g.fillPath (tp, tf);
        g.setColour (kBlack);  g.strokePath (tp, juce::PathStrokeType (2.0f), tf);
    }
    g.setColour (kBone);  g.setFont (sans (14.0f));
    g.drawText ("THREE-TAP DELAY   //   MONO IN   //   STEREO OUT   //   NO FEEDBACK", 42, 104, 700, 18, juce::Justification::centredLeft);

    // reaper plate
    {
        juce::Rectangle<float> plate (770.0f, 18.0f, 214.0f, 196.0f);
        g.setColour (juce::Colours::black.withAlpha (0.5f));  g.fillRoundedRectangle (plate.translated (3, 4), 10.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2d1a), plate.getX(), plate.getY(), juce::Colour (0xff0e100a), plate.getX(), plate.getBottom(), false));
        g.fillRoundedRectangle (plate, 10.0f);
        g.setColour (juce::Colour (0xff8a8c78));  g.drawRoundedRectangle (plate, 10.0f, 2.0f);
        reaperart::draw (g, plate.reduced (6.0f, 8.0f).withTrimmedBottom (14.0f));
        rivet (g, plate.getX() + 9, plate.getY() + 9, 3.5f);  rivet (g, plate.getRight() - 9, plate.getY() + 9, 3.5f);
        g.setColour (kBone);  g.setFont (impact (15.0f));
        g.drawText ("COLLECT THE ECHOES", plate.withTrimmedTop (plate.getHeight() - 24.0f), juce::Justification::centred);
    }

    // the three displays
    const float dy = 168.0f, dw = 225.0f, dh = 120.0f;
    const float dx[3] = { 40.0f, 285.0f, 530.0f };
    const char* letters[3] = { "L", "C", "R" };
    for (int t = 0; t < 3; ++t) drawDisplay (g, { dx[t], dy, dw, dh }, letters[t], dispMs[t], baseMs[t], dispPan[t]);

    if (locked)
    {
        const juce::Rectangle<float> plate (200.0f, 312.0f, 600.0f, 120.0f);
        g.setColour (juce::Colours::black.withAlpha (0.55f));  g.fillRoundedRectangle (plate.translated (3, 4), 10.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2d1a), 0, plate.getY(), juce::Colour (0xff0e100a), 0, plate.getBottom(), false));
        g.fillRoundedRectangle (plate, 10.0f);
        g.setColour (kLed);  g.drawRoundedRectangle (plate, 10.0f, 2.5f);
        g.setColour (kLed);  g.setFont (impact (30.0f));
        g.drawText ("UNIT LOCKED", plate.withHeight (46.0f).withTrimmedTop (6.0f), juce::Justification::centred);
        g.setColour (keyMsg.isEmpty() ? kBone : kLed);  g.setFont (sans (14.0f));
        g.drawText (keyMsg.isEmpty() ? juce::String ("TYPE THE KEY, THEN PRESS UNLOCK") : keyMsg, plate.withTop (plate.getY() + 50.0f).withHeight (20.0f), juce::Justification::centred);
        return;
    }

    // knob labels
    sectionLabel (g, "C PAN", 152, 436);
    sectionLabel (g, "BALANCE", 397, 436);
    sectionLabel (g, "MOD RATE", 642, 436);
    sectionLabel (g, "MOD DEPTH", 842, 436);
    g.setColour (kBoneDim);  g.setFont (sans (11.0f, false));
    g.drawText ("DRY", 397 - 70 - 2, 408, 36, 14, juce::Justification::centred);
    g.drawText ("DELAYS", 397 + 70 - 36, 408, 44, 14, juce::Justification::centred);

    g.setColour (kBoneDim);  g.setFont (sans (11.0f));
#ifdef SC_BUILD_TAG
    g.drawText ("BUILD " SC_BUILD_TAG, W - 140, H - 20, 118, 14, juce::Justification::centredRight);
#endif

    // bottom strip
    g.setColour (juce::Colours::black.withAlpha (0.35f));  g.fillRoundedRectangle (24.0f, 462.0f, W - 48.0f, 100.0f, 8.0f);
    g.setColour (kBone);  g.setFont (sans (14.0f));
    g.drawText ("STEREO WIDTH", 40, 466, 210, 20, juce::Justification::centredLeft);
    g.drawText ("TEMPO", 300, 466, 380, 20, juce::Justification::centredLeft);

    // tempo status
    juce::String line1 = hostActive ? "FOLLOWING DAW  " + juce::String (bpmShown, 1) + " BPM" : juce::String ("MANUAL  ") + juce::String (bpmShown, 1) + " BPM";
    g.setColour (hostActive ? kLed : kBone);  g.setFont (impact (22.0f));
    g.drawText (line1, 700, 490, 280, 26, juce::Justification::centredLeft);
    g.setColour (kBoneDim);  g.setFont (sans (13.0f));
    g.drawText (juce::String ("C = 7500 / BPM = ") + juce::String (baseMs[1], 1) + " ms" + (halved ? "   (halved: over 80 ms)" : ""), 700, 518, 280, 20, juce::Justification::centredLeft);
}

// ============================================================================================================
SoulEditor::SoulEditor (SoulProcessor& p) : juce::AudioProcessorEditor (p), panel (p)
{
    addAndMakeVisible (panel);
    setResizable (true, true);
    setResizeLimits (500, 290, 2000, 1160);
    getConstrainer()->setFixedAspectRatio ((double) SoulPanel::W / (double) SoulPanel::H);
    setSize (SoulPanel::W, SoulPanel::H);
}

void SoulEditor::resized()
{
    panel.setBounds (0, 0, SoulPanel::W, SoulPanel::H);
    panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) SoulPanel::W));
}
