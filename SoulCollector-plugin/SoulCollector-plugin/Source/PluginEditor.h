#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include "PluginProcessor.h"

namespace soului
{
// army-drab metal knobs, bone-white pointers
struct Look : public juce::LookAndFeel_V4
{
    Look();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
};

// a push-button with a red LED lamp
class LedButton : public juce::ToggleButton
{
public:
    explicit LedButton (const juce::String& t) : ToggleButton (t) {}
    void paintButton (juce::Graphics&, bool over, bool down) override;
};
} // namespace soului

// ---- the panel (1000 x 580 design units, scaled to the window) --------------------------------------
class SoulPanel : public juce::Component, private juce::Timer
{
public:
    explicit SoulPanel (SoulProcessor&);
    ~SoulPanel() override;
    void paint (juce::Graphics&) override;
    static constexpr int W = 1000, H = 580;

private:
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void timerCallback() override;
    void addKnob (juce::Slider&, const char* id, int cx, int top, double defaultValue, std::unique_ptr<SA>& att);
    void setWidthIndex (int i);
    void tryUnlock();

    SoulProcessor& proc;
    soului::Look look;

    juce::Slider sPan, sBal, sRate, sDepth, sBpm;
    std::unique_ptr<SA> aPan, aBal, aRate, aDepth, aBpm;
    soului::LedButton autoBtn { "AUTO BPM" };
    std::unique_ptr<BA> aAuto;
    juce::TextButton widthBtn[3];

    // what the displays show right now
    double dispMs[3] = {}, baseMs[3] = {}, dispPan[3] = {};
    double bpmShown = 120.0;
    bool hostActive = false, halved = false;
    std::atomic<float>* pWidth = nullptr;

    // the key plate (shown while the unit is locked)
    juce::TextEditor keyBox;
    juce::TextButton unlockBtn { "UNLOCK" };
    bool locked = true;
    juce::String keyMsg;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoulPanel)
};

class SoulEditor : public juce::AudioProcessorEditor
{
public:
    explicit SoulEditor (SoulProcessor&);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff0b0c07)); }
private:
    juce::TooltipWindow tooltip { this, 600 };
    SoulPanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoulEditor)
};
