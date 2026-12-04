#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include "dsp/RmxCore.h"

class RmxProcessor : public juce::AudioProcessor
{
public:
    RmxProcessor();
    ~RmxProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "RMS AMX1600"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return engine.tailSeconds(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    // level lamps (audio thread writes, window reads)
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };
    std::atomic<bool> overflow { false };

    bool isUnlocked() const { return unlocked.load(); }
    bool tryKey (const juce::String&);

    // the nine user stores (kept in the project / preset with everything else)
    bool storeSave (int n);                // n = 1..9
    bool storeRecall (int n);
    bool storeUsed (int n) const;

    float get (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    void set (const char* id, float v);    // v in real units

private:
    template <typename T> void processT (juce::AudioBuffer<T>&);
    void readParams (rmx::Params&) const;

    std::atomic<bool> unlocked { false };
    rmx::Rmx engine;
    static constexpr int chunk = 512;
    std::array<rmx::Real, chunk> inD[2], outD[2];
    int nIn = 2;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RmxProcessor)
};
