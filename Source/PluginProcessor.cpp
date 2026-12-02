#include "PluginProcessor.h"
#include "PluginEditor.h"

using juce::ParameterID;
using juce::AudioParameterFloat;
using juce::AudioParameterBool;
using juce::AudioParameterChoice;
using juce::NormalisableRange;

static const char* const kParamIds[] = { "program", "size", "time", "bass", "treble", "mix", "inLevel", "outLevel", "bypass", "vintage" };

const std::array<PcmFactory, 8>& PcmProcessor::factory()
{
    // Figs 13-20 of the owner's manual ("Representative Settings").  Buttons are read from the pictures;
    // the Mix knob positions are estimated from the pointer and are only a starting point.
    static const std::array<PcmFactory, 8> f = { {
        { "Vocal reverb (Fig 13)",              0, 3, 1, true,  false, 25.0f },
        { "Vocal enhancement (Fig 14)",         0, 0, 0, false, false, 30.0f },
        { "Contemporary snare (Fig 15)",        1, 1, 0, false, false, 30.0f },
        { "Kick drum, 50s and 60s (Fig 16)",    0, 2, 1, true,  true,  30.0f },
        { "Room sound for drum units (Fig 17)", 0, 0, 2, false, true,  20.0f },
        { "Lead guitar (Fig 18)",               0, 3, 2, true,  false, 20.0f },
        { "Rhythm guitar (Fig 19)",             1, 1, 1, true,  false, 50.0f },
        { "Concert piano (Fig 20)",             0, 1, 1, true,  false, 20.0f },
    } };
    return f;
}

juce::AudioProcessorValueTreeState::ParameterLayout PcmProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto F = [&] (const char* id, const char* name, float lo, float hi, float step, float def, const char* unit = "")
    { p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, step), def,
                                                          juce::AudioParameterFloatAttributes().withLabel (unit))); };
    auto B = [&] (const char* id, const char* name, bool def)
    { p.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto C = [&] (const char* id, const char* name, juce::StringArray items, int def)
    { p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def)); };

    C ("program", "Program", { "Room", "Plate" }, 0);
    C ("size", "Size", { "1 (small)", "2", "3", "4 (large)" }, 2);
    C ("time", "Reverb Time", { "1 (short)", "2", "3", "4 (long)" }, 1);
    B ("bass", "Contour Bass", false);
    B ("treble", "Contour Treble", false);
    F ("mix", "Mix", 0.0f, 100.0f, 0.1f, 30.0f, "%");
    F ("inLevel", "Input Level", -30.0f, 12.0f, 0.1f, 0.0f, "dB");
    F ("outLevel", "Output Level", -30.0f, 12.0f, 0.1f, 0.0f, "dB");
    B ("bypass", "Bypass", false);
    B ("vintage", "Vintage", false);
    return { p.begin(), p.end() };
}

PcmProcessor::PcmProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    auto g = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    raw = { g ("program"), g ("size"), g ("time"), g ("bass"), g ("treble"), g ("mix"), g ("inLevel"), g ("outLevel"), g ("bypass"), g ("vintage") };
}

bool PcmProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void PcmProcessor::prepareToPlay (double sr, int)
{
    numChannels = juce::jmax (1, getTotalNumInputChannels());
    engine.prepare (sr, numChannels);
    pcm::Params p;
    readParams (p);
    engine.setParams (p);
}

void PcmProcessor::readParams (pcm::Params& p)
{
    p.program = (int) std::lround (raw.program->load());
    p.size = (int) std::lround (raw.size->load());
    p.time = (int) std::lround (raw.time->load());
    p.bass = raw.bass->load() > 0.5f;
    p.treble = raw.treble->load() > 0.5f;
    p.mix = (double) raw.mix->load() * 0.01;
    p.inDb = raw.inLevel->load();
    p.outDb = raw.outLevel->load();
    p.bypass = raw.bypass->load() > 0.5f;
    p.vintage = raw.vintage->load() > 0.5f;
    tailSeconds.store (pcm::tailSeconds (p));
}

template <typename T>
void PcmProcessor::processT (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int nch = juce::jmin (buffer.getNumChannels(), numChannels);
    const int total = buffer.getNumSamples();
    for (int c = getTotalNumInputChannels(); c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, total);
    if (nch < 1) return;

    pcm::Params p;
    readParams (p);
    engine.setParams (p);

    for (int start = 0; start < total; start += chunk)
    {
        const int n = juce::jmin (chunk, total - start);
        const double* ip[2] = { nullptr, nullptr };
        double* op[2] = { nullptr, nullptr };
        for (int c = 0; c < nch; ++c)
        {
            T* d = buffer.getWritePointer (c) + start;
            for (int i = 0; i < n; ++i) inD[c][(size_t) i] = (double) d[i];
            ip[c] = inD[c].data();
            op[c] = outD[c].data();
        }
        engine.process (ip, op, n);
        for (int c = 0; c < nch; ++c)
        {
            T* d = buffer.getWritePointer (c) + start;
            for (int i = 0; i < n; ++i) d[i] = (T) outD[c][(size_t) i];
        }
    }
    const double pk = (double) engine.takePeak();
    peakDb.store (pk > 1.0e-6 ? (float) (20.0 * std::log10 (pk)) : -120.0f);
}

void PcmProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { processT (b); }
void PcmProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT (b); }

// ---- the factory settings as the host's program list ---------------------------------------------------
int PcmProcessor::getNumPrograms() { return (int) factory().size(); }

const juce::String PcmProcessor::getProgramName (int index)
{
    if (index < 0 || index >= (int) factory().size()) return {};
    return factory()[(size_t) index].name;
}

void PcmProcessor::setParamValue (const char* id, float value)
{
    if (auto* prm = apvts.getParameter (id))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 (value));
        prm->endChangeGesture();
    }
}

void PcmProcessor::applyFactory (int index)
{
    if (index < 0 || index >= (int) factory().size()) return;
    const auto& f = factory()[(size_t) index];
    setParamValue ("program", (float) f.program);
    setParamValue ("size", (float) f.size);
    setParamValue ("time", (float) f.time);
    setParamValue ("bass", f.bass ? 1.0f : 0.0f);
    setParamValue ("treble", f.treble ? 1.0f : 0.0f);
    setParamValue ("mix", f.mix);
    currentFactory = index;
}

void PcmProcessor::setCurrentProgram (int index) { applyFactory (index); }

// ---- state and memories -------------------------------------------------------------------------------
void PcmProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto st = apvts.copyState();
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, dest);
}

void PcmProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

void PcmProcessor::storeMemory (int slot)
{
    auto mems = apvts.state.getOrCreateChildWithName ("MEMORIES", nullptr);
    const auto name = "MEM" + juce::String (slot);
    mems.removeChild (mems.getChildWithName (name), nullptr);
    juce::ValueTree m (name);
    for (auto* id : kParamIds)
        if (auto* a = apvts.getRawParameterValue (id)) m.setProperty (id, a->load(), nullptr);
    mems.appendChild (m, nullptr);
}

bool PcmProcessor::hasMemory (int slot) const
{
    return apvts.state.getChildWithName ("MEMORIES").getChildWithName ("MEM" + juce::String (slot)).isValid();
}

bool PcmProcessor::recallMemory (int slot)
{
    auto m = apvts.state.getChildWithName ("MEMORIES").getChildWithName ("MEM" + juce::String (slot));
    if (! m.isValid()) return false;
    for (auto* id : kParamIds)
        if (m.hasProperty (id))
            setParamValue (id, (float) (double) m.getProperty (id));
    return true;
}

juce::AudioProcessorEditor* PcmProcessor::createEditor() { return new PcmEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PcmProcessor(); }
