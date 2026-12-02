#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <array>
#include "dsp/PcmCore.h"

// the factory settings: the front-panel pictures in the owner's manual (Figs 13-20), as parameter values
struct PcmFactory
{
    const char* name;
    int program, size, time;     // program 0 = Room, 1 = Plate;  size and time 0..3
    bool bass, treble;
    float mix;                   // percent (read from the Mix knob in the picture, approximate)
};

class PcmProcessor : public juce::AudioProcessor
{
public:
    PcmProcessor();
    ~PcmProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "PCM60"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return tailSeconds.load(); }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentFactory; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static const std::array<PcmFactory, 8>& factory();
    void applyFactory (int index);

    // the four memories (kept inside the plugin state, saved with the project)
    void storeMemory (int slot);
    bool recallMemory (int slot);
    bool hasMemory (int slot) const;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    // read by the editor (about 30 times a second)
    std::atomic<float> peakDb { -120.0f };    // input peak of the last block, dB re full scale (after the input level control)

private:
    template <typename T> void processT (juce::AudioBuffer<T>&);
    void readParams (pcm::Params& p);
    void setParamValue (const char* id, float value);

    pcm::Engine engine;
    int numChannels = 2;
    int currentFactory = 0;
    std::atomic<double> tailSeconds { 2.0 };

    struct Raw
    {
        std::atomic<float> *program, *size, *time, *bass, *treble, *mix, *inLevel, *outLevel, *bypass, *vintage;
    } raw {};

    static constexpr int chunk = 512;
    std::array<double, chunk> inD[2], outD[2];

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PcmProcessor)
};
