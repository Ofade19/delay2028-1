#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include "PluginProcessor.h"

namespace rmxui
{
struct Look : public juce::LookAndFeel_V4
{
    Look();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
};
}

// the front panel: 1200 x 250 design units (a 2U rack face), scaled to the window
class RmxPanel : public juce::Component, private juce::Timer
{
public:
    explicit RmxPanel (RmxProcessor&);
    ~RmxPanel() override;
    void paint (juce::Graphics&) override;
    static constexpr int W = 1200, H = 250;

private:
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    enum Mode { mNone, mProg, mPre, mDec, mLo, mHi, mSave, mRecall };

    void timerCallback() override;
    void press (int key);                 // key ids: see the .cpp
    void commit();
    void nudge (int dir);
    void setMode (Mode);
    void flashError (const juce::String& m = "E");
    void tryUnlock();
    juce::String fieldText (int field) const;
    int cur() const;                      // 0 = output 1 / A, 1 = output B (Echo)

    RmxProcessor& proc;
    rmxui::Look look;
    juce::Slider kIn, kOut, kPot;
    std::unique_ptr<SA> aIn, aOut;
    juce::OwnedArray<juce::TextButton> keys;     // 0..8 function keys, 9 pot key, 10..25 keypad
    juce::TextEditor keyBox;
    juce::TextButton unlockBtn { "UNLOCK" };

    Mode mode = mNone;
    juce::String entry;
    bool entryNeg = false, potOn = false, locked = true, blink = false, settingPot = false;
    int outSel = 0, storeIdx = 0, errTicks = 0, tick = 0;
    juce::String errText, keyMsg;
    int lastSig = -1;
    float ledIn[4] = {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RmxPanel)
};

class RmxEditor : public juce::AudioProcessorEditor
{
public:
    explicit RmxEditor (RmxProcessor&);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff050506)); }
private:
    juce::TooltipWindow tooltip { this, 600 };
    RmxPanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RmxEditor)
};
