#include "PluginEditor.h"
#include "dsp/RmxCore.h"

#ifndef RM_BUILD_TAG
#define RM_BUILD_TAG "dev"
#endif

namespace
{
const juce::Colour kPanel (0xff17181b), kPanel2 (0xff222327), kInk (0xffd8d8d2), kInkDim (0xff8c8c88),
                   kLed (0xffff3b1d), kLedDim (0xff3a120c), kGreen (0xff35d05a), kYellow (0xffe8c523), kBlack (0xff050404);
juce::Font sans (float h, bool bold = true) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
juce::Font mono (float h) { return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), h, juce::Font::bold)); }

// key ids
enum { K_PROG, K_PRE, K_DEC, K_LO, K_HI, K_SAVE, K_RECALL, K_DOWN, K_UP, K_POT, K_PAD0 };
const char* kPadLabels[16] = { "1", "2", "3", "A", "4", "5", "6", "B", "7", "8", "9", "C", "*", "0", "#", "D" };
const char* kFnLabels[9] = { "PROGRAM", "PRE-\nDELAY", "DECAY\nTIME", "DECAY\nLOW", "DECAY\nHIGH", "STORE\nSAVE", "CONTROL\nRECALL", "NUDGE\nDOWN", "NUDGE\nUP" };

// 7-segment glyphs: bits a b c d e f g
int segBits (char c)
{
    switch (c)
    {
        case '0': return 0x3f; case '1': return 0x06; case '2': return 0x5b; case '3': return 0x4f; case '4': return 0x66;
        case '5': return 0x6d; case '6': return 0x7d; case '7': return 0x07; case '8': return 0x7f; case '9': return 0x6f;
        case '-': return 0x40; case 'E': return 0x79; case 't': return 0x78; case 'o': return 0x5c; case 'n': return 0x54;
        default: return 0;
    }
}
void drawDigit (juce::Graphics& g, char c, juce::Rectangle<float> r, bool on)
{
    const float t = r.getWidth() * 0.17f, w = r.getWidth(), h = r.getHeight(), m = h * 0.5f;
    const juce::Rectangle<float> seg[7] = {
        { r.getX() + t, r.getY(), w - 2 * t, t },                  { r.getRight() - t, r.getY() + t, t, m - t * 1.5f },
        { r.getRight() - t, r.getY() + m + t * 0.5f, t, m - t * 1.5f }, { r.getX() + t, r.getBottom() - t, w - 2 * t, t },
        { r.getX(), r.getY() + m + t * 0.5f, t, m - t * 1.5f },       { r.getX(), r.getY() + t, t, m - t * 1.5f },
        { r.getX() + t, r.getY() + m - t * 0.5f, w - 2 * t, t } };
    const int b = segBits (c);
    for (int i = 0; i < 7; ++i)
    {
        const bool lit = on && (b & (1 << i));
        if (lit) { g.setColour (kLed.withAlpha (0.28f));  g.fillRoundedRectangle (seg[i].expanded (1.5f), 2.0f); }
        g.setColour (lit ? kLed : kLedDim);  g.fillRoundedRectangle (seg[i], 1.5f);
    }
}
void drawField (juce::Graphics& g, const juce::String& s, int digits, float x, float y, float dw, float dh)
{
    juce::String t = s;
    while (t.length() < digits) t = " " + t;
    float cx = x;
    for (int i = 0; i < t.length() && i < digits; ++i)
    {
        const juce::juce_wchar c = t[i];
        if (c == '.') { g.setColour (kLed);  g.fillEllipse (cx - dw * 0.30f, y + dh - 3.5f, 4.0f, 4.0f);  continue; }
        drawDigit (g, (char) c, { cx, y, dw, dh }, true);
        cx += dw * 1.35f;
    }
}
}

namespace rmxui
{
Look::Look()
{
    setColour (juce::TextButton::buttonColourId, kPanel2);
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff101012));
    setColour (juce::TooltipWindow::textColourId, kInk);
}
void Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&)
{
    const float cx = x + w * 0.5f, cy = y + h * 0.5f, r = juce::jmin (w, h) * 0.5f - 8.0f;
    for (int i = 0; i <= 10; ++i)
    {
        const float a = a0 + (a1 - a0) * (float) i / 10.0f;
        g.setColour (kInkDim);
        g.drawLine (cx + std::sin (a) * (r + 3), cy - std::cos (a) * (r + 3), cx + std::sin (a) * (r + 8), cy - std::cos (a) * (r + 8), 1.2f);
        g.setFont (sans (8.5f, false));
        g.drawText (juce::String (i), juce::Rectangle<float> (14, 10).withCentre ({ cx + std::sin (a) * (r + 15), cy - std::cos (a) * (r + 15) }), juce::Justification::centred);
    }
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4a4b50), cx - r * 0.5f, cy - r * 0.6f, juce::Colour (0xff111114), cx + r, cy + r, true));
    g.fillEllipse (cx - r, cy - r, 2 * r, 2 * r);
    g.setColour (juce::Colour (0xff000000));  g.drawEllipse (cx - r, cy - r, 2 * r, 2 * r, 1.5f);
    const float ang = a0 + pos * (a1 - a0);
    juce::Path p;  p.addRoundedRectangle (-1.6f, -r + 3.0f, 3.2f, r * 0.55f, 1.2f);
    g.setColour (kInk);  g.fillPath (p, juce::AffineTransform::rotation (ang).translated (cx, cy));
}
void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    auto face = r.withTrimmedTop (9.0f);
    g.setColour (juce::Colours::black);  g.fillRoundedRectangle (face.expanded (1.0f), 3.0f);
    g.setColour (down ? juce::Colour (0xff3b3c42) : over ? juce::Colour (0xff35363b) : kPanel2);
    g.fillRoundedRectangle (face, 3.0f);
    const bool lit = b.getToggleState();
    const auto lamp = juce::Rectangle<float> (8.0f, 4.0f).withCentre ({ r.getCentreX(), r.getY() + 3.0f });
    if (lit) { g.setColour (kLed.withAlpha (0.35f));  g.fillEllipse (lamp.expanded (3.0f)); }
    g.setColour (lit ? kLed : kLedDim);  g.fillRoundedRectangle (lamp, 1.5f);
}
void Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    auto r = b.getLocalBounds().toFloat().withTrimmedTop (9.0f);
    g.setColour (kInk);
    const bool pad = b.getButtonText().length() <= 1;
    g.setFont (pad ? sans (18.0f) : sans (8.5f));
    g.drawFittedText (b.getButtonText(), r.toNearestInt(), juce::Justification::centred, 3, 0.8f);
}
}

// ------------------------------------------------------------------------------------------------------------
RmxPanel::RmxPanel (RmxProcessor& p) : proc (p)
{
    setLookAndFeel (&look);
    setSize (W, H);

    for (auto* k : { &kIn, &kOut, &kPot })
    {
        k->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        k->setRotaryParameters (juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
        addAndMakeVisible (*k);
    }
    kIn.setBounds (24, 70, 96, 96);   kOut.setBounds (128, 70, 96, 96);   kPot.setBounds (300, 70, 96, 96);
    kIn.setDoubleClickReturnValue (true, 7.0);  kOut.setDoubleClickReturnValue (true, 7.0);
    kIn.setTooltip ("Input level (7 = normal)");  kOut.setTooltip ("Output level (7 = normal)");
    kPot.setRange (0.0, 9.9, 0.1);  kPot.setTooltip ("Decay time knob (switch it on with the POT key)");
    aIn = std::make_unique<SA> (p.apvts, "inLvl", kIn);
    aOut = std::make_unique<SA> (p.apvts, "outLvl", kOut);
    kPot.onValueChange = [this]
    {
        if (settingPot || ! potOn) return;
        proc.set (cur() == 0 ? "decA" : "decB", (float) kPot.getValue());
        storeIdx = 0;
    };

    // function keys: row under the display
    for (int i = 0; i < 9; ++i)
    {
        auto* b = keys.add (new juce::TextButton (kFnLabels[i]));
        b->setBounds (420 + i * 48, 150, 44, 60);
        b->onClick = [this, i] { press (i); };
        addAndMakeVisible (b);
    }
    auto* pb = keys.add (new juce::TextButton ("POT"));
    pb->setBounds (258, 160, 40, 50);  pb->onClick = [this] { press (K_POT); };  addAndMakeVisible (pb);
    for (int i = 0; i < 16; ++i)
    {
        auto* b = keys.add (new juce::TextButton (kPadLabels[i]));
        b->setBounds (900 + (i % 4) * 66, 20 + (i / 4) * 57, 58, 52);
        b->onClick = [this, i] { press (K_PAD0 + i); };
        addAndMakeVisible (b);
    }

    keyBox.setBounds (330, 150, 360, 40);
    keyBox.setFont (sans (24.0f));
    keyBox.setTextToShowWhenEmpty ("ENTER KEY", kInkDim);
    keyBox.setJustification (juce::Justification::centred);
    keyBox.setColour (juce::TextEditor::backgroundColourId, kBlack);
    keyBox.setColour (juce::TextEditor::textColourId, kInk);
    keyBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff77777a));
    keyBox.setColour (juce::TextEditor::focusedOutlineColourId, kLed);
    keyBox.setColour (juce::CaretComponent::caretColourId, kLed);
    keyBox.onReturnKey = [this] { tryUnlock(); };
    addAndMakeVisible (keyBox);
    unlockBtn.setBounds (710, 150, 120, 40);
    unlockBtn.onClick = [this] { tryUnlock(); };
    addAndMakeVisible (unlockBtn);

    startTimerHz (30);
}

RmxPanel::~RmxPanel() { stopTimer();  setLookAndFeel (nullptr); }

int RmxPanel::cur() const { return (rmx::info (juce::jlimit (1, rmx::kNumPrograms, (int) std::lround (proc.get ("program")))).kind == rmx::kEcho) ? outSel : 0; }

void RmxPanel::tryUnlock()
{
    if (proc.tryKey (keyBox.getText())) { keyMsg.clear();  keyBox.clear(); }
    else keyMsg = "That key is not right.";
    repaint();
}

void RmxPanel::flashError (const juce::String& m) { errText = m;  errTicks = 30;  entry.clear();  entryNeg = false; }

void RmxPanel::setMode (Mode m)
{
    mode = (mode == m) ? mNone : m;
    entry.clear();  entryNeg = false;
}

void RmxPanel::press (int k)
{
    if (! proc.isUnlocked()) return;
    if (k == K_POT) { potOn = ! potOn;  return; }
    if (k >= K_PAD0)
    {
        const juce::String s = kPadLabels[k - K_PAD0];
        if (s == "A" || s == "B" || s == "C" || s == "D")
        {
            const auto& pi = rmx::info ((int) std::lround (proc.get ("program")));
            if (pi.kind == rmx::kEcho) { outSel = (s == "B") ? 1 : 0;  return; }
            if (s == "A") proc.set ("mon", 1.0f);  else if (s == "B") proc.set ("mon", 2.0f);  else proc.set ("mon", 0.0f);
            return;
        }
        if (s == "#") { commit();  return; }
        if (mode == mNone) return;
        if (s == "*")
        {
            if (mode == mDec) { if (! entry.contains (".")) entry += ".";  if (entry == ".") entry = "0."; }
            else if (mode == mLo || mode == mHi) entryNeg = true;
            return;
        }
        if (entry.length() < 4) entry += s;
        return;
    }
    switch (k)
    {
        case K_PROG: setMode (mProg); break;   case K_PRE: setMode (mPre); break;   case K_DEC: setMode (mDec); break;
        case K_LO: setMode (mLo); break;       case K_HI: setMode (mHi); break;
        case K_SAVE: setMode (mSave); break;   case K_RECALL: setMode (mRecall); break;
        case K_DOWN: nudge (-1); break;        case K_UP: nudge (+1); break;
        default: break;
    }
}

void RmxPanel::nudge (int d)
{
    const int prog = (int) std::lround (proc.get ("program"));
    const auto& pi = rmx::info (prog);
    const char* sfx = cur() == 0 ? "A" : "B";
    auto id = [&] (const char* base) { return juce::String (base) + sfx; };
    switch (mode)
    {
        case mProg: proc.set ("program", (float) juce::jlimit (1, rmx::kNumPrograms, prog + d)); storeIdx = 0; break;
        case mPre:
        {
            const double step = pi.preStep;
            const double v = proc.get (id ("pre").toRawUTF8());
            proc.set (id ("pre").toRawUTF8(), (float) rmx::clampd (v + d * step, 0.0, (double) rmx::maxPreFor (prog, cur())));
            storeIdx = 0;  break;
        }
        case mDec:
        {
            const double v = proc.get (id ("dec").toRawUTF8());
            proc.set (id ("dec").toRawUTF8(), (float) rmx::clampd (std::round ((v + d * 0.1) * 10.0) / 10.0, 0.0, 9.9));
            storeIdx = 0;  break;
        }
        case mLo:
            if (! pi.lo) { flashError ("none");  break; }
            proc.set (id ("lo").toRawUTF8(), (float) juce::jlimit (-9, 9, (int) std::lround (proc.get (id ("lo").toRawUTF8())) + d));  storeIdx = 0;  break;
        case mHi:
            if (! pi.hi) { flashError ("none");  break; }
            proc.set (id ("hi").toRawUTF8(), (float) juce::jlimit (-9, 0, (int) std::lround (proc.get (id ("hi").toRawUTF8())) + d));  storeIdx = 0;  break;
        default: break;
    }
}

void RmxPanel::commit()
{
    if (mode == mNone) return;
    if (entry.isEmpty()) { mode = mNone;  return; }
    const int prog = (int) std::lround (proc.get ("program"));
    const auto& pi = rmx::info (prog);
    const char* sfx = cur() == 0 ? "A" : "B";
    const juce::String e = entry;
    switch (mode)
    {
        case mProg:
        {
            const int n = e.getIntValue();
            if (n < 1 || n > rmx::kNumPrograms) { flashError(); break; }
            proc.set ("program", (float) n);  storeIdx = 0;  mode = mNone;  entry.clear();  break;
        }
        case mPre:
        {
            const int n = e.getIntValue();
            if (n > rmx::maxPreFor (prog, cur())) { flashError(); break; }
            proc.set ((juce::String ("pre") + sfx).toRawUTF8(), (float) n);  storeIdx = 0;  mode = mNone;  entry.clear();  break;
        }
        case mDec:
        {
            double v = e.contains (".") ? e.getDoubleValue() : (e.length() >= 2 ? e.getIntValue() / 10.0 : (double) e.getIntValue());
            if (v > 9.9) { flashError(); break; }
            proc.set ((juce::String ("dec") + sfx).toRawUTF8(), (float) (std::round (v * 10.0) / 10.0));  storeIdx = 0;  mode = mNone;  entry.clear();  break;
        }
        case mLo: case mHi:
        {
            const bool lo = mode == mLo;
            if (lo ? ! pi.lo : ! pi.hi) { flashError ("none");  mode = mNone;  break; }
            int v = e.getIntValue() * (entryNeg ? -1 : 1);
            if (lo ? (v < -9 || v > 9) : (v < -9 || v > 0)) { flashError(); break; }
            proc.set (((lo ? juce::String ("lo") : juce::String ("hi")) + sfx).toRawUTF8(), (float) v);  storeIdx = 0;  mode = mNone;  entry.clear();  entryNeg = false;  break;
        }
        case mSave:
        {
            const int n = e.getIntValue();
            if (! proc.storeSave (n)) { flashError(); break; }
            storeIdx = n;  mode = mNone;  entry.clear();  break;
        }
        case mRecall:
        {
            const int n = e.getIntValue();
            if (! proc.storeRecall (n)) { flashError(); break; }
            storeIdx = n;  mode = mNone;  entry.clear();  break;
        }
        default: break;
    }
}

juce::String RmxPanel::fieldText (int f) const
{
    const int prog = (int) std::lround (proc.get ("program"));
    const char* s = cur() == 0 ? "A" : "B";
    auto get = [&] (const char* b) { return proc.get ((juce::String (b) + s).toRawUTF8()); };
    const auto& pi = rmx::info (prog);
    const bool showEntry = ! entry.isEmpty();   // entry replaces the field being edited
    switch (f)
    {
        case 0: return (mode == mProg && showEntry) ? entry : juce::String (prog);
        case 1: return (mode == mPre && showEntry) ? entry : juce::String ((int) std::lround (get ("pre")));
        case 2: return (mode == mDec && showEntry) ? entry : juce::String (get ("dec"), 1);
        case 3:
            if (mode == mLo && showEntry) return (entryNeg ? "-" : "") + entry;
            if (! pi.lo) return "-";
            { const int v = (int) std::lround (get ("lo")); return (v > 0 ? "+" : "") + juce::String (v); }
        case 4:
            if (mode == mHi && showEntry) return (entryNeg ? "-" : "") + entry;
            if (! pi.hi) return "-";
            return juce::String ((int) std::lround (get ("hi")));
        default: return {};
    }
}

void RmxPanel::timerCallback()
{
    ++tick;  blink = (tick / 10) & 1;
    if (errTicks > 0) --errTicks;
    const bool nowLocked = ! proc.isUnlocked();
    keyBox.setVisible (nowLocked);  unlockBtn.setVisible (nowLocked);
    if (nowLocked && keyBox.isVisible() && ! keyBox.hasKeyboardFocus (true) && tick == 3) keyBox.grabKeyboardFocus();
    locked = nowLocked;

    // keep the POT knob in step with the decay time unless it is being turned
    if (! kPot.isMouseButtonDown())
    {
        settingPot = true;
        kPot.setValue (proc.get (cur() == 0 ? "decA" : "decB"), juce::dontSendNotification);
        settingPot = false;
    }
    // level lamps: 18 / 12 / 6 dB below clipping, and the overflow lamp
    const float pk = proc.inPeak.load();
    const float th[3] = { 0.126f, 0.251f, 0.501f };
    for (int i = 0; i < 3; ++i) ledIn[i] = pk > th[i] ? 1.0f : 0.0f;
    ledIn[3] = (proc.overflow.load() || pk > 1.0f) ? 1.0f : 0.0f;

    for (int i = 0; i < 9; ++i)
    {
        const Mode m[9] = { mProg, mPre, mDec, mLo, mHi, mSave, mRecall, mNone, mNone };
        keys[i]->setToggleState (i < 7 && mode == m[i], juce::dontSendNotification);
    }
    keys[9]->setToggleState (potOn, juce::dontSendNotification);
    repaint();
}

void RmxPanel::paint (juce::Graphics& g)
{
    g.fillAll (kPanel);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff202125), 0, 0, juce::Colour (0xff121316), 0, (float) H, false));
    g.fillRect (3, 3, W - 6, H - 6);
    for (int sx : { 10, W - 10 }) for (int sy : { 14, H - 14 }) { g.setColour (juce::Colour (0xff060607));  g.fillEllipse ((float) sx - 5, (float) sy - 5, 10, 10); }

    // title block (my own name; no AMS logo)
    g.setColour (kInk);  g.setFont (sans (24.0f));  g.drawText ("RMS AMX1600", 24, 14, 240, 28, juce::Justification::left);
    g.setColour (kInkDim);  g.setFont (sans (10.5f, false));
    g.drawText ("DIGITAL REVERBERATION SYSTEM  " RM_BUILD_TAG, 24, 40, 300, 14, juce::Justification::left);
    g.setFont (sans (10.0f));  g.drawText ("INPUT", 24, 168, 96, 14, juce::Justification::centred);  g.drawText ("OUTPUT", 128, 168, 96, 14, juce::Justification::centred);
    g.drawText ("POT", 300, 168, 96, 14, juce::Justification::centred);

    // level lamps
    const juce::Colour lc[4] = { kGreen, kYellow, juce::Colour (0xffff2a1a), juce::Colour (0xffff2a1a) };
    const char* ll[4] = { "-18", "-12", "-6", "OVR" };
    for (int i = 0; i < 4; ++i)
    {
        const float x = 236.0f, y = 66.0f + i * 22.0f;
        if (ledIn[i] > 0.5f) { g.setColour (lc[i].withAlpha (0.35f));  g.fillEllipse (x - 4, y - 4, 18, 18); }
        g.setColour (ledIn[i] > 0.5f ? lc[i] : lc[i].withAlpha (0.18f));  g.fillEllipse (x, y, 10, 10);
        g.setColour (kInkDim);  g.setFont (sans (8.0f, false));  g.drawText (ll[i], (int) x + 12, (int) y - 2, 28, 14, juce::Justification::left);
    }

    // the display
    const juce::Rectangle<float> d (420.0f, 16.0f, 456.0f, 124.0f);
    g.setColour (juce::Colours::black);  g.fillRoundedRectangle (d, 5.0f);
    g.setColour (juce::Colour (0xff301410));  g.drawRoundedRectangle (d, 5.0f, 1.0f);
    const auto& pi = rmx::info ((int) std::lround (proc.get ("program")));
    const int prog = (int) std::lround (proc.get ("program"));
    g.setColour (kLed.withAlpha (0.55f));  g.setFont (sans (8.5f));
    const char* hd[6] = { "PROG", "PRE-DELAY ms", "DECAY s", "LOW", "HIGH", "STORE" };
    const float hx[6] = { 432, 462, 552, 636, 688, 740 };
    for (int i = 0; i < 6; ++i) g.drawText (hd[i], (int) hx[i], 20, 100, 10, juce::Justification::left);

    if (! proc.isUnlocked())
    {
        g.setColour (kLed);  g.setFont (mono (22.0f));
        g.drawText ("L O C K E D", d.toNearestInt().withTrimmedBottom (40), juce::Justification::centred);
        g.setFont (sans (12.0f, false));  g.setColour (keyMsg.isEmpty() ? kInkDim : kLed);
        g.drawText (keyMsg.isEmpty() ? "Type the key below, then press UNLOCK" : keyMsg, (int) d.getX(), (int) d.getY() + 76, (int) d.getWidth(), 20, juce::Justification::centred);
    }
    else if (errTicks > 0)
    {
        g.setColour (kLed);  g.setFont (mono (34.0f));
        g.drawText (errText == "none" ? "NONE" : "E", d.toNearestInt(), juce::Justification::centred);
    }
    else
    {
        drawField (g, fieldText (0), 2, 434, 34, 14, 40);
        drawField (g, fieldText (1), 4, 468, 34, 14, 40);
        drawField (g, fieldText (2), 3, 556, 34, 14, 40);
        drawField (g, fieldText (3), 2, 636, 34, 14, 40);
        drawField (g, fieldText (4), 2, 688, 34, 14, 40);
        drawField (g, storeIdx > 0 ? juce::String (storeIdx) : "t", 1, 748, 34, 14, 40);
        g.setColour (kLed);  g.setFont (mono (27.0f));
        g.drawText (juce::String (pi.name) + (pi.kind == rmx::kEcho ? (cur() == 0 ? "  [A]" : "  [B]") : ""), 430, 84, 440, 40, juce::Justification::centredLeft);
        // program number of a bar-code program is shown with its own name
        (void) prog;
    }

    g.setColour (kInkDim);  g.setFont (sans (8.0f, false));
    g.drawText ("A / B  select output (Echo) or monitor output 1 / 2     C  both outputs", 420, 214, 470, 12, juce::Justification::left);
    g.drawText (proc.isUnlocked() ? "MONITOR:  " + juce::StringArray { "1 + 2", "1 only", "2 only" }[(int) std::lround (proc.get ("mon"))] : "", 420, 227, 300, 12, juce::Justification::left);

    // power lamp
    g.setColour (kLed.withAlpha (0.35f));  g.fillEllipse (1138, 224, 18, 18);
    g.setColour (kLed);  g.fillEllipse (1142, 228, 10, 10);
    g.setColour (kInkDim);  g.setFont (sans (8.5f));  g.drawText ("POWER", 1112, 210, 70, 12, juce::Justification::centred);
}

// ------------------------------------------------------------------------------------------------------------
RmxEditor::RmxEditor (RmxProcessor& p) : AudioProcessorEditor (&p), panel (p)
{
    addAndMakeVisible (panel);
    setResizable (true, true);
    setResizeLimits (600, 125, 2400, 500);
    getConstrainer()->setFixedAspectRatio ((double) RmxPanel::W / (double) RmxPanel::H);
    setSize (RmxPanel::W, RmxPanel::H);
}

void RmxEditor::resized()
{
    panel.setBounds (0, 0, RmxPanel::W, RmxPanel::H);
    panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) RmxPanel::W));
}
