#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <array>
#include "dsp/SdeCore.h"

class SdeProcessor : public juce::AudioProcessor
{
public:
    SdeProcessor();
    ~SdeProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SDE2028"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return tailSeconds.load(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // the four memories (settings kept inside the plugin state, saved with the project)
    void storeMemory (int slot);
    bool recallMemory (int slot);
    bool hasMemory (int slot) const;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    // read by the editor (about 30 times a second)
    std::atomic<float> liveMs { 250.0f };     // the delay time right now, including the modulation
    std::atomic<float> centerMs { 250.0f };   // the set time
    std::atomic<float> sweepMs { 0.0f };      // half the modulation swing
    std::atomic<float> bpmUsed { 120.0f };
    std::atomic<float> timeUsedMs { 250.0f };
    std::atomic<int> tempoSource { 0 };       // 0 = tempo sync off, 1 = manual BPM, 2 = host tempo

private:
    template <typename T> void processT (juce::AudioBuffer<T>&);
    void readParams (sde::Params& p);

    sde::Engine engine;
    int numChannels = 2;
    double sampleRateHz = 44100.0;
    std::atomic<double> tailSeconds { 0.5 };

    struct Raw
    {
        std::atomic<float> *time, *x2, *att, *fb, *fbOn, *out, *dry, *rate, *depth, *mod, *dist, *dir, *dby, *ph, *on, *pwr,
                           *sync, *useHost, *bpm, *note, *mode;
    } raw {};

    static constexpr int chunk = 512;
    std::array<double, chunk> inD[2], outD[2];

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SdeProcessor)
};
