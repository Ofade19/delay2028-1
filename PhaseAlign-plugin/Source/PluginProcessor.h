#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include "dsp/PhaseCore.h"

class PaProcessor : public juce::AudioProcessor
{
public:
    PaProcessor();
    ~PaProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Phase Align"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    // readings for the window (audio thread writes)
    std::atomic<float> angle { 0.0f }, corr { 1.0f }, inL { 0.0f }, inR { 0.0f }, outL { 0.0f }, outR { 0.0f };
    std::atomic<bool> present { false };

    bool isUnlocked() const { return unlocked.load(); }
    bool tryKey (const juce::String&);

private:
    template <typename T> void processT (juce::AudioBuffer<T>&);

    std::atomic<bool> unlocked { false };
    pa::PhaseAlign engine;
    static constexpr int chunk = 512;
    std::array<pa::Real, chunk> inD[2], outD[2];
    std::atomic<float> *pPhase {}, *pActive {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PaProcessor)
};
