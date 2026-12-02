#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <functional>
#include <memory>
#include <vector>
#include "PluginProcessor.h"

namespace moneui
{
struct Look : public juce::LookAndFeel_V4
{
    Look();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
};

// a push-button with an LED bar above the label
class LedButton : public juce::ToggleButton
{
public:
    LedButton (const juce::String& t, juce::Colour c) : ToggleButton (t), text (c) {}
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

// a knob for one engine slot: double-click returns to the default of the current effect, choices snap
class SlotSlider : public juce::Slider
{
public:
    SlotParam* par = nullptr;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    double snapValue (double attempted, DragMode) override;
};
} // namespace moneui

// ---- the panel (1180 x 640 design units, scaled to the window) --------------------------------------
class MonePanel : public juce::Component, private juce::Timer
{
public:
    explicit MonePanel (MoneProcessor&);
    ~MonePanel() override;
    void paint (juce::Graphics&) override;
    void resized() override {}
    static constexpr int W = 1180, H = 640;

private:
    struct GKnob      // a knob of the unit (input, mix, ...)
    {
        juce::Slider s;
        juce::Label name, val;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };
    struct SKnob      // a knob of an engine slot
    {
        moneui::SlotSlider s;
        juce::Label name, val;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };

    void addGKnob (GKnob&, const juce::String& id, const juce::String& label, int x, int y, juce::Colour cap, const juce::String& tip);
    void addSKnob (SKnob&, int engine, int slot, int x, int y, juce::Colour cap);
    void timerCallback() override;
    void tapPressed();
    void fillTypeMenu (juce::ComboBox&);

    MoneProcessor& proc;
    moneui::Look look;

    // engines
    SKnob sk[2][mone::MaxParams];
    juce::ComboBox typeBox[2];
    juce::TextButton bypBtn[2];
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aByp[2];

    // preset browser
    juce::ComboBox presetBox, routingBox;
    juce::TextButton prevBtn { "<" }, nextBtn { ">" }, lockBtn { "R.LOCK" }, holdBtn { "HOLD MIX" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> aRouting;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aLock, aHold;

    // unit
    GKnob kIn, kMix, kBal, kOut, kFeed, kTap;
    juce::ComboBox bypassModeBox, inputModeBox, subdivBox, tapFuncBox;
    juce::TextButton tapBtn { "TAP" }, hostBtn { "HOST TEMPO" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> aBypassMode, aInputMode, aSubdiv, aTapFunc;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aHost;
    moneui::MemButton mem[MoneProcessor::NumMemories];
    juce::Array<double> taps;
    std::vector<std::pair<GKnob*, juce::RangedAudioParameter*>> gks;

    // meters and the display
    float heldIn = -120.0f, heldOut = -120.0f, grHeld[2] = { 0.0f, 0.0f };
    double holdInT = 0.0, holdOutT = 0.0;
    juce::String lcd1, lcd2, lcd3;
    bool linkedEng2 = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MonePanel)
};

class MoneEditor : public juce::AudioProcessorEditor
{
public:
    explicit MoneEditor (MoneProcessor&);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff05060a)); }
private:
    juce::TooltipWindow tooltip { this, 600 };
    MonePanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MoneEditor)
};
