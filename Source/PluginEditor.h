#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <functional>
#include <memory>
#include <vector>
#include "PluginProcessor.h"

namespace pcmui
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
} // namespace pcmui

// ---- the panel (1180 x 270 design units, scaled to the window) ---------------------------------------
class PcmPanel : public juce::Component, private juce::Timer
{
public:
    explicit PcmPanel (PcmProcessor&);
    ~PcmPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override {}
    static constexpr int W = 1180, H = 270;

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
    void setChoice (const char* id, int index);
    double getParam (const juce::String& id) const;
    void makeRow (std::vector<std::unique_ptr<pcmui::LedButton>>& row, const char* id, const char* const* labels, int count, int x, int y, int w, int gap);

    PcmProcessor& proc;
    pcmui::Look look;

    Knob kIn, kMix, kOut;
    pcmui::LedButton bBypass { "BYPASS", juce::Colour (0xffffb0a0) }, bBass { "BASS", juce::Colour (0xffe9d84a) },
                     bTreble { "TREBLE", juce::Colour (0xff7fd8ff) }, bVintage { "VINTAGE", juce::Colour (0xffffa860) };
    std::vector<std::unique_ptr<pcmui::LedButton>> progRow, sizeRow, timeRow;
    pcmui::MemButton mem[4];
    juce::ComboBox factory;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aBypass, aBass, aTreble, aVintage;

    // meter and read-outs
    float held = -120.0f;
    double holdTime = 0.0, clipTime = 0.0;
    bool clipFlash = false;
    juce::String line1, line2, line3;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PcmPanel)
};

class PcmEditor : public juce::AudioProcessorEditor
{
public:
    explicit PcmEditor (PcmProcessor&);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff05060a)); }
private:
    juce::TooltipWindow tooltip { this, 600 };
    PcmPanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PcmEditor)
};
