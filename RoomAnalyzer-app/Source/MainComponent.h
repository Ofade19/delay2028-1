#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <memory>
#include "AppEngine.h"

class MainComponent : public juce::Component, private juce::Timer
{
public:
    explicit MainComponent (AppEngine&);
    ~MainComponent() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragBand = -1; }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    static constexpr int W = 1280, H = 760;

private:
    void timerCallback() override;
    void setPage (int p);
    void updateVisibility();
    void applyEq();                       // the edited set goes to the engine (and to the other side when linked)
    void syncBandSliders();
    void doAutoEq();
    void openSettings();
    void tryUnlock();
    void refreshDisplay();
    void refreshRooms (const juce::String& select = {});
    void syncControlsFromEngine();
    juce::Rectangle<float> rtaRect() const { return { 170.0f, 62.0f, 1100.0f, 320.0f }; }
    juce::Rectangle<float> tfRect() const { return { 170.0f, 396.0f, 1100.0f, 196.0f }; }
    juce::Rectangle<float> eqRect() const { return { 170.0f, 62.0f, 1100.0f, 290.0f }; }
    float fx (double f, const juce::Rectangle<float>& r) const { return r.getX() + r.getWidth() * (float) (std::log10 (f / 20.0) / 3.0); }
    double xf (float x, const juce::Rectangle<float>& r) const { return 20.0 * std::pow (10.0, 3.0 * (x - r.getX()) / r.getWidth()); }
    void drawFreqGrid (juce::Graphics&, juce::Rectangle<float>) const;
    void paintMeasure (juce::Graphics&);
    void paintEq (juce::Graphics&);
    void paintMeters (juce::Graphics&);

    AppEngine& en;
    int page = 0, selBand = 0, dragBand = -1;
    bool locked = true;

    // displayed data
    std::vector<double> dFc, dRef, dMic, dTf, dCoh, dAvg, eqFc, eqTf;
    double rtaTop = -20, totRef = -99, totMic = -99, tfOffset = 0;
    bool haveData = false;
    int dFrames = 0;
    juce::String msg;
    ra::Snapshot lastSnap;
    std::vector<double> dEmpty, dDiff;  double hfChange = 0, lfChange = 0;  bool haveCmp = false;
    ra::Rt60Result rtRes;  int rtPrev = 0;

    // controls
    juce::TextButton tabMeasure { "MEASURE" }, tabEq { "EQ" }, settingsBtn { "AUDIO / CHANNELS" };
    juce::TextButton noiseBtn { "NOISE" }, autoDelayBtn { "AUTO" }, resetAvgBtn { "RESTART AVG" }, calLoadBtn { "LOAD" }, calClearBtn { "CLEAR" },
                     storeBtn { "STORE POSITION" }, clearPosBtn { "CLEAR POSITIONS" }, avgViewBtn { "SHOW AVERAGE" },
                     liveBtn { "LIVE" }, saveEmptyBtn { "SAVE EMPTY" }, compareBtn { "COMPARE" }, rtBtn { "MEASURE RT60" };
    juce::Slider noiseLevel, noiseOutLevel, delaySl, gateSl;
    juce::ComboBox routeBox, refBox, avgBox, resBox, wBox;
    juce::Label distLbl, calLbl, posLbl;

    juce::TextButton sideBtn { "EDIT: L" }, linkBtn { "L/R LINKED" }, bypassBtn { "EQ BYPASS" }, resetEqBtn { "RESET EQ" }, undoBtn { "UNDO" }, autoEqBtn { "AUTO EQ" }, holdBtn { "HOLD AUTO" }, backAutoBtn { "BACK TO AUTO" };
    juce::Slider boostSl, cutSl, loSl, hiSl, tiltSl;
    juce::ComboBox fromBox;
    juce::Slider bandF[ra::kBands], bandG[ra::kBands], bandQ[ra::kBands];

    juce::ComboBox roomBox;
    juce::TextButton saveRoomBtn { "SAVE ROOM" }, loadRoomBtn { "LOAD ROOM" }, delRoomBtn { "DELETE" };
    juce::TextEditor keyBox;
    juce::TextButton unlockBtn { "UNLOCK" };
    juce::String keyMsg;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<juce::Component*> measureComps, eqComps;
    float meterHold[6] = {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
