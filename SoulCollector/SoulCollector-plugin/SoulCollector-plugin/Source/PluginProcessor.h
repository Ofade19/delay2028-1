#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include "dsp/SoulCore.h"

class SoulProcessor : public juce::AudioProcessor
{
public:
    SoulProcessor();
    ~SoulProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Soul Collector"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return engine.tailSeconds(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    // what the window shows (written by the audio thread, read about 60 times a second)
    std::atomic<float> liveMs[3] { { 0.0f }, { 0.0f }, { 0.0f } };         // L, C, R delay time right now, with modulation
    std::atomic<float> livePan[3] { { 0.0f }, { 0.0f }, { 0.0f } };
    std::atomic<float> baseMs[3] { { 0.0f }, { 0.0f }, { 0.0f } };         // the times without modulation
    std::atomic<float> activeBpm { 120.0f };
    std::atomic<bool> bpmFromHost { false };
    std::atomic<juce::int64> lastBlockMs { 0 };                             // when the audio last ran

    bool isUnlocked() const { return unlocked.load(); }
    bool tryKey (const juce::String& key);                                  // true = accepted, and remembered in the project/preset
    sc::Derived derivedNow() const;                                         // the rules applied to the knobs (window)
    std::atomic<float>* rawParam (const char* id) const { return apvts.getRawParameterValue (id); }

private:
    template <typename T> void processT (juce::AudioBuffer<T>&);
    void knobParams (sc::Params&) const;
    void readParams (sc::Params&, bool& fromHost) const;

    std::atomic<bool> unlocked { false };
    sc::SoulCollector engine;
    static constexpr int chunk = 512;
    std::array<sc::Real, chunk> inD[2], outD[2];
    int nIn = 2;
    std::atomic<float> *pBpm {}, *pAuto {}, *pWidth {}, *pPan {}, *pBalance {}, *pRate {}, *pDepth {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoulProcessor)
};
