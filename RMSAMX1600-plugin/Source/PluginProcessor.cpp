#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "KeyCheck.h"

using juce::ParameterID;
using juce::AudioParameterFloat;
using juce::AudioParameterInt;
using juce::AudioParameterChoice;

static const char* kStoreIds[] = { "program", "preA", "preB", "decA", "decB", "loA", "loB", "hiA", "hiB", "mon" };

juce::AudioProcessorValueTreeState::ParameterLayout RmxProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto I = [&] (const char* id, const char* name, int lo, int hi, int def)
    { p.push_back (std::make_unique<AudioParameterInt> (ParameterID { id, 1 }, name, lo, hi, def)); };
    auto F = [&] (const char* id, const char* name, juce::NormalisableRange<float> r, float def, const char* unit)
    { p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def, juce::AudioParameterFloatAttributes().withLabel (unit))); };

    I ("program", "Program", 1, rmx::kNumPrograms, 1);
    I ("preA", "Predelay (output 1 / A)", 0, 1630, 0);
    I ("preB", "Predelay (output B, Echo)", 0, 400, 0);
    F ("decA", "Decay Time", { 0.0f, 9.9f, 0.1f }, 2.0f, "s");
    F ("decB", "Decay Time B (Echo)", { 0.0f, 9.9f, 0.1f }, 2.0f, "s");
    I ("loA", "Decay Low", -9, 9, 0);
    I ("loB", "Decay Low B", -9, 9, 0);
    I ("hiA", "Decay High", -9, 0, 0);
    I ("hiB", "Decay High B", -9, 0, 0);
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "mon", 1 }, "Output monitor", juce::StringArray { "1 + 2", "1 only", "2 only" }, 0));
    F ("inLvl", "Input Level", { 0.0f, 10.0f, 0.1f }, 7.0f, "");
    F ("outLvl", "Output Level", { 0.0f, 10.0f, 0.1f }, 7.0f, "");
    return { p.begin(), p.end() };
}

RmxProcessor::RmxProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
}

bool RmxProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void RmxProcessor::set (const char* id, float v)
{
    if (auto* prm = apvts.getParameter (id))
        prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

void RmxProcessor::readParams (rmx::Params& p) const
{
    p.program = (int) std::lround (get ("program"));
    p.pre[0] = (double) get ("preA");  p.pre[1] = (double) get ("preB");
    p.decay[0] = (double) get ("decA");  p.decay[1] = (double) get ("decB");
    p.lo[0] = (int) std::lround (get ("loA"));  p.lo[1] = (int) std::lround (get ("loB"));
    p.hi[0] = (int) std::lround (get ("hiA"));  p.hi[1] = (int) std::lround (get ("hiB"));
    p.mon = (int) std::lround (get ("mon"));
}

void RmxProcessor::prepareToPlay (double sr, int)
{
    nIn = juce::jmax (1, getTotalNumInputChannels());
    engine.prepare (sr);
    rmx::Params p;  readParams (p);  engine.setParams (p, true);
}

// level 0 - 10 on the dial: 7 = unity, about 4 dB per step
static double dialGain (float v) { return v <= 0.01f ? 0.0 : std::pow (10.0, ((double) v - 7.0) * 4.0 / 20.0); }

template <typename T>
void RmxProcessor::processT (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples(), nCh = buffer.getNumChannels();
    if (nCh < 2) return;
    if (! unlocked.load())                                         // no key: dry signal only
    {
        if (nIn < 2) buffer.copyFrom (1, 0, buffer, 0, 0, total);
        for (int c = 2; c < nCh; ++c) buffer.clear (c, 0, total);
        return;
    }
    rmx::Params p;  readParams (p);
    engine.setParams (p);
    const double gi = dialGain (get ("inLvl")), go = dialGain (get ("outLvl"));
    const bool stereoIn = nIn >= 2;
    double pkIn = 0, pkOut = 0;

    for (int start = 0; start < total; start += chunk)
    {
        const int n = juce::jmin (chunk, total - start);
        const T* l = buffer.getReadPointer (0) + start;
        for (int i = 0; i < n; ++i) { inD[0][(size_t) i] = (rmx::Real) ((double) l[i] * gi);  pkIn = juce::jmax (pkIn, (double) std::abs (inD[0][(size_t) i])); }
        if (stereoIn)
        {
            const T* r = buffer.getReadPointer (1) + start;
            for (int i = 0; i < n; ++i) { inD[1][(size_t) i] = (rmx::Real) ((double) r[i] * gi);  pkIn = juce::jmax (pkIn, (double) std::abs (inD[1][(size_t) i])); }
        }
        engine.process (inD[0].data(), stereoIn ? inD[1].data() : nullptr, outD[0].data(), outD[1].data(), n);
        T* oL = buffer.getWritePointer (0) + start;
        T* oR = buffer.getWritePointer (1) + start;
        for (int i = 0; i < n; ++i)
        {
            const double a = (double) outD[0][(size_t) i] * go, b = (double) outD[1][(size_t) i] * go;
            pkOut = juce::jmax (pkOut, std::abs (a), std::abs (b));
            oL[i] = (T) a;  oR[i] = (T) b;
        }
    }
    for (int c = 2; c < nCh; ++c) buffer.clear (c, 0, total);

    const float prev = inPeak.load();
    inPeak.store ((float) juce::jmax (pkIn, (double) prev * 0.85));
    const float prevO = outPeak.load();
    outPeak.store ((float) juce::jmax (pkOut, (double) prevO * 0.85));
    overflow.store (engine.overflowing() || pkOut > 1.0);
}

void RmxProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { processT (b); }
void RmxProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT (b); }

// ---- the nine stores ---------------------------------------------------------------------------------
bool RmxProcessor::storeUsed (int n) const { return apvts.state.getChildWithName ("STORE" + juce::String (n)).isValid(); }

bool RmxProcessor::storeSave (int n)
{
    if (n < 1 || n > 9) return false;
    juce::ValueTree s ("STORE" + juce::String (n));
    for (auto* id : kStoreIds) s.setProperty (id, get (id), nullptr);
    auto old = apvts.state.getChildWithName (s.getType());
    if (old.isValid()) apvts.state.removeChild (old, nullptr);
    apvts.state.appendChild (s, nullptr);
    return true;
}

bool RmxProcessor::storeRecall (int n)
{
    auto s = apvts.state.getChildWithName ("STORE" + juce::String (n));
    if (! s.isValid()) return false;
    for (auto* id : kStoreIds) if (s.hasProperty (id)) set (id, (float) (double) s.getProperty (id));
    return true;
}

void RmxProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto st = apvts.copyState();
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, dest);
}

void RmxProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            unlocked.store (rmxkey::isValid (apvts.state.getProperty ("key").toString()));
        }
}

bool RmxProcessor::tryKey (const juce::String& key)
{
    if (! rmxkey::isValid (key)) return false;
    apvts.state.setProperty ("key", key.trim(), nullptr);
    unlocked.store (true);
    return true;
}

juce::AudioProcessorEditor* RmxProcessor::createEditor() { return new RmxEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RmxProcessor(); }
