#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include "PluginProcessor.h"

namespace paui
{
struct Look : public juce::LookAndFeel_V4
{
    Look();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
};
}

// the panel: 1000 x 320 design units, scaled to the window
class PaPanel : public juce::Component, private juce::Timer
{
public:
    explicit PaPanel (PaProcessor&);
    ~PaPanel() override;
    void paint (juce::Graphics&) override;
    static constexpr int W = 1000, H = 320;

private:
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    void timerCallback() override;
    void tryUnlock();
    void setPhase (float deg);

    PaProcessor& proc;
    paui::Look look;
    juce::Slider kPhase;
    std::unique_ptr<SA> aPhase;
    juce::TextButton inOut { "IN / OUT" };
    std::unique_ptr<BA> aInOut;
    juce::TextButton pre[5];
    juce::TextEditor keyBox;
    juce::TextButton unlockBtn { "UNLOCK" };

    float dispAngle = 0, dispCorr = 1, mL = 0, mR = 0;     // meter values shown (dB-ish, smoothed)
    float holdL = 0, holdR = 0;
    bool present = false, active = true, locked = true;
    int tick = 0;
    juce::String keyMsg;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PaPanel)
};

class PaEditor : public juce::AudioProcessorEditor
{
public:
    explicit PaEditor (PaProcessor&);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff050506)); }
private:
    juce::TooltipWindow tooltip { this, 600 };
    PaPanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PaEditor)
};
