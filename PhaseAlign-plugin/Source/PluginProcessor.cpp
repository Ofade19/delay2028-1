#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "KeyCheck.h"

juce::AudioProcessorValueTreeState::ParameterLayout PaProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "phase", 1 }, "Phase (R vs L)",
                 juce::NormalisableRange<float> (-180.0f, 180.0f, 0.1f), 0.0f,
                 juce::AudioParameterFloatAttributes().withLabel (juce::String::fromUTF8 ("\xC2\xB0"))));
    p.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "active", 1 }, "IN/OUT (on = processing)", true));
    return { p.begin(), p.end() };
}

PaProcessor::PaProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    pPhase = apvts.getRawParameterValue ("phase");
    pActive = apvts.getRawParameterValue ("active");
}

bool PaProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void PaProcessor::prepareToPlay (double sr, int)
{
    engine.prepare (sr);
    engine.setParams ((double) pPhase->load(), pActive->load() < 0.5f);
}

template <typename T>
void PaProcessor::processT (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2) return;
    if (! unlocked.load()) return;                                   // no key: signal passes untouched, nothing is read

    engine.setParams ((double) pPhase->load(), pActive->load() < 0.5f);
    for (int start = 0; start < total; start += chunk)
    {
        const int n = juce::jmin (chunk, total - start);
        const T* l = buffer.getReadPointer (0) + start;
        const T* r = buffer.getReadPointer (1) + start;
        for (int i = 0; i < n; ++i) { inD[0][(size_t) i] = (pa::Real) l[i];  inD[1][(size_t) i] = (pa::Real) r[i]; }
        engine.process (inD[0].data(), inD[1].data(), outD[0].data(), outD[1].data(), n);
        T* oL = buffer.getWritePointer (0) + start;
        T* oR = buffer.getWritePointer (1) + start;
        for (int i = 0; i < n; ++i) { oL[i] = (T) outD[0][(size_t) i];  oR[i] = (T) outD[1][(size_t) i]; }
    }
    angle.store ((float) engine.angleDeg());
    corr.store ((float) engine.correlation());
    present.store (engine.signalPresent());
    inL.store ((float) engine.peakIn (0));   inR.store ((float) engine.peakIn (1));
    outL.store ((float) engine.peakOut (0)); outR.store ((float) engine.peakOut (1));
}

void PaProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { processT (b); }
void PaProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT (b); }

void PaProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto st = apvts.copyState();
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, dest);
}

void PaProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            unlocked.store (pakey::isValid (apvts.state.getProperty ("key").toString()));
        }
}

bool PaProcessor::tryKey (const juce::String& key)
{
    if (! pakey::isValid (key)) return false;
    apvts.state.setProperty ("key", key.trim(), nullptr);
    unlocked.store (true);
    return true;
}

juce::AudioProcessorEditor* PaProcessor::createEditor() { return new PaEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PaProcessor(); }
