#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <array>
#include "dsp/MoneCore.h"
#include "dsp/MonePresets.h"

// ---------------------------------------------------------------------------------------------------------
//  One of the 16 generic parameter slots of an engine.  What it is (name, range, unit, text) depends on the
//  effect type that is currently selected in that engine, exactly like the M-ONE's own knob-less editing:
//  the host sees "Eng 1 Decay", "Eng 1 Predelay" ... for a Hall and "Eng 1 Time 1" ... for a Delay.
//  The stored value is always 0..1 and is converted with the manual's own range and curve.
// ---------------------------------------------------------------------------------------------------------
class SlotParam : public juce::RangedAudioParameter
{
public:
    SlotParam (const juce::ParameterID& pid, const juce::String& prefixText, int slotIndex, const std::atomic<int>* typeVariable)
        : juce::RangedAudioParameter (pid, prefixText + " P" + juce::String (slotIndex + 1)),
          prefix (prefixText), slot (slotIndex), type (typeVariable), range (0.0f, 1.0f)
    {
        norm.store (typeDefaultNorm());
    }

    // the definition of this slot for the current effect type (nullptr if the effect has fewer parameters)
    const mone::PDef* def() const
    {
        const mone::FxInfo& I = mone::fxInfo (type->load());
        return slot < I.n ? &I.p[slot] : nullptr;
    }
    float typeDefaultNorm() const
    {
        const mone::PDef* d = def();
        return d ? (float) mone::toNorm (*d, d->def) : 0.0f;
    }

    const juce::NormalisableRange<float>& getNormalisableRange() const override { return range; }
    float getValue() const override { return norm.load(); }
    void setValue (float n) override { norm.store (juce::jlimit (0.0f, 1.0f, n)); }
    float getDefaultValue() const override { return typeDefaultNorm(); }

    juce::String getName (int maxLen) const override
    {
        const mone::PDef* d = def();
        return (prefix + " " + (d ? juce::String (d->name) : "(unused " + juce::String (slot + 1) + ")")).substring (0, maxLen);
    }
    juce::String getLabel() const override
    {
        const mone::PDef* d = def();
        return d && d->curve != mone::Choice ? juce::String (d->unit) : juce::String();
    }
    int getNumSteps() const override
    {
        const mone::PDef* d = def();
        return d && d->curve == mone::Choice ? juce::jmax (2, mone::choiceCount (*d)) : 0x7fffffff;
    }
    bool isDiscrete() const override { const mone::PDef* d = def(); return d && d->curve == mone::Choice; }

    juce::String getText (float n, int maxLen) const override
    {
        const mone::PDef* d = def();
        if (! d) return "-";
        return juce::String (mone::formatValue (*d, mone::fromNorm (*d, (double) n))).substring (0, maxLen);
    }
    float getValueForText (const juce::String& text) const override
    {
        const mone::PDef* d = def();
        if (! d) return 0.0f;
        const juce::String t = text.trim();
        if (d->curve == mone::Choice)
        {
            for (int i = 0; i < mone::choiceCount (*d); ++i)
                if (t.equalsIgnoreCase (juce::String (mone::choiceName (*d, i)))) return (float) mone::toNorm (*d, d->lo + i);
        }
        double v = t.getDoubleValue();
        if (d->curve == mone::PanC)
        {
            if (t.containsIgnoreCase ("L")) v = -std::abs (v);
            else if (t.containsIgnoreCase ("R")) v = std::abs (v);
        }
        else if (t.containsIgnoreCase ("k") && juce::String (d->unit) == "Hz") v *= 1000.0;
        else if (juce::String (d->unit) == "ms" && t.containsIgnoreCase ("s") && ! t.containsIgnoreCase ("ms")) v *= 1000.0;
        return (float) mone::toNorm (*d, v);
    }

private:
    juce::String prefix;
    int slot;
    const std::atomic<int>* type;
    juce::NormalisableRange<float> range;
    std::atomic<float> norm { 0.0f };
};

// ---------------------------------------------------------------------------------------------------------
class MoneProcessor : public juce::AudioProcessor, private juce::AudioProcessorValueTreeState::Listener
{
public:
    MoneProcessor();
    ~MoneProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MONE"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return tailSeconds.load(); }

    // the 200 factory presets are the host's program list
    int getNumPrograms() override { return mone::presetCount(); }
    int getCurrentProgram() override { return currentPreset; }
    void setCurrentProgram (int index) override { applyPreset (index); }
    const juce::String getProgramName (int index) override { return presetTitle (index); }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- presets and engines (message thread) ----
    static juce::String presetTitle (int index);           // "001  Name"
    static juce::String presetName (int index);            // "Name" exactly as printed in the manual
    void applyPreset (int index);
    bool isPresetEdited() const;                           // true when an engine value differs from the recalled preset
    void setEngineType (int engine, int fx);               // changes the effect and loads that effect's default values

    // ---- user memories (kept in the plugin state, saved with the project) ----
    static constexpr int NumMemories = 8;
    void storeMemory (int slotIndex);
    bool recallMemory (int slotIndex);
    bool hasMemory (int slotIndex) const;

    SlotParam* slotParam (int engine, int slot) const { return slots[engine][slot]; }
    int engineType (int engine) const { return typeVar[engine].load(); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout (std::atomic<int>* typeVars);

    std::atomic<int> typeVar[2] { { (int) mone::Hall }, { (int) mone::FxOff } };     // mirrors of "e1type" and "e2type"
    juce::AudioProcessorValueTreeState apvts;

    // read by the editor (about 30 times a second)
    std::atomic<float> inPeakDb { -120.0f }, outPeakDb { -120.0f };
    std::atomic<float> grDb[2] { { 0.0f }, { 0.0f } };      // gain reduction of a dynamics effect, dB (>= 0)
    std::atomic<double> tempoUsedMs { 500.0 };              // the quarter-note time the delays are really using
    std::atomic<bool> tempoFromHost { false };

    void setParamValue (const char* id, float plainValue);

private:
    void parameterChanged (const juce::String& id, float newValue) override;
    template <typename T> void processT (juce::AudioBuffer<T>&);
    void readParams (mone::UnitParams&) const;
    static bool sameParams (const mone::UnitParams&, const mone::UnitParams&);
    void syncTypeMirrors();
    void setNormalised (juce::RangedAudioParameter* p, float n);

    mone::Unit unit;
    mone::UnitParams lastParams;
    bool haveLast = false;
    int numChannels = 2;
    int currentPreset = 0;
    std::atomic<double> tailSeconds { 4.0 };

    SlotParam* slots[2][mone::MaxParams] {};
    juce::RangedAudioParameter* typePar[2] {};

    struct Raw
    {
        std::atomic<float> *type[2], *routing, *feed, *mix, *bal, *inLevel, *outLevel, *bypassMode, *inputMode, *byp1, *byp2,
                           *tapMs, *subdiv, *tapFunc, *hostTempo, *routingLock, *holdKnobs;
    } raw {};

    static constexpr int chunk = 512;
    std::array<double, chunk> inD[2], outD[2];

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MoneProcessor)
};
