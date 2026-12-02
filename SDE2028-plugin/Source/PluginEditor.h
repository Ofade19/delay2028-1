#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <functional>
#include <memory>
#include <vector>
#include "PluginProcessor.h"

namespace sdeui
{
// ---- look ------------------------------------------------------------------------------------
struct Look : public juce::LookAndFeel_V4
{
    Look();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
};

// seven-segment readout in ms
class SegDisplay : public juce::Component
{
public:
    void setValue (float v) { if (v != value) { value = v; repaint(); } }
    void paint (juce::Graphics&) override;
private:
    float value = 0.0f;
};

// a switch with an LED bar, attached to a boolean / choice parameter
class LedButton : public juce::ToggleButton
{
public:
    LedButton (const juce::String& t, juce::Colour c) : ToggleButton (t), text (c) {}
    juce::String onText, offText;     // if both are set they replace the label depending on the state
    void paintButton (juce::Graphics&, bool over, bool down) override;
private:
    juce::Colour text;
};

// memory key: click = recall, hold 3 s = store
class MemButton : public juce::TextButton, private juce::Timer
{
public:
    std::function<void()> onStore, onRecall;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    void timerCallback() override;
};
} // namespace sdeui

// ---- the panel (1180 x 330 design units, scaled to the window) --------------------------------
class SdePanel : public juce::Component, private juce::Timer
{
public:
    explicit SdePanel (SdeProcessor&);
    ~SdePanel() override;
    void paint (juce::Graphics&) override;
    void resized() override {}
    static constexpr int W = 1180, H = 330;

private:
    struct Knob
    {
        juce::Slider s;
        juce::Label name, val;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };

    void addKnob (Knob&, const juce::String& id, const juce::String& label, int x, int y, juce::Colour cap,
                  std::function<juce::String (double)> fmt, double def);
    void timerCallback() override;
    void setParam (const juce::String& id, double v);
    double getParam (const juce::String& id) const;

    SdeProcessor& proc;
    sdeui::Look look;
    sdeui::SegDisplay disp;
    juce::Component sweepBar;
    juce::Label sweepText, status, nameLbl;
    float sweepPos = 0.5f;

    Knob kAtt, kFb, kOut, kDry, kRate, kDepth, kDist, kTime;
    sdeui::LedButton bOn { "DELAY ON/OFF", juce::Colour (0xffc8e8ff) }, bPh { "DELAY PHASE", juce::Colour (0xff4fd6ee) },
                     bMod { "MOD", juce::Colour (0xff4fa0ff) }, bFb { "FEEDBACK", juce::Colour (0xff9be36a) },
                     bPwr { "POWER", juce::Colour (0xffb0b8ff) }, bX2 { "TIME x2", juce::Colour (0xffff8a3a) },
                     bSync { "TEMPO SYNC", juce::Colour (0xffffd24a) }, bHost { "USE HOST", juce::Colour (0xffffd24a) },
                     bDir { "REPEATS", juce::Colour (0xff7fd8ff) }, bDby { "DISTANCE OFF", juce::Colour (0xffff9a8a) };
    juce::TextButton bUp { "+" }, bDn { "-" }, bTap { "TAP" };
    sdeui::MemButton mem[4];
    juce::Slider bpm;
    juce::ComboBox note, mode;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aOn, aPh, aMod, aFb, aPwr, aX2, aSync, aHost, aDby, aDir;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aBpm;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> aNote, aMode;
    std::vector<double> taps;
    int nudge = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SdePanel)
};

class SdeEditor : public juce::AudioProcessorEditor
{
public:
    explicit SdeEditor (SdeProcessor&);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff05060a)); }
private:
    juce::TooltipWindow tooltip { this, 600 };
    SdePanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SdeEditor)
};
