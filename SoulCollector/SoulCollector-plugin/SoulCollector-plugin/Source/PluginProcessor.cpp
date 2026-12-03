#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "KeyCheck.h"

using juce::ParameterID;
using juce::AudioParameterFloat;
using juce::AudioParameterBool;
using juce::AudioParameterChoice;
using juce::NormalisableRange;

juce::AudioProcessorValueTreeState::ParameterLayout SoulProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto F = [&] (const char* id, const char* name, NormalisableRange<float> r, float def, const char* unit)
    { p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def, juce::AudioParameterFloatAttributes().withLabel (unit))); };

    F ("bpm", "Manual BPM", { (float) sc::kMinBpm, (float) sc::kMaxBpm, 0.1f }, 120.0f, "BPM");
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "autoBpm", 1 }, "Auto BPM (follow the DAW)", true));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "width", 1 }, "Stereo Width (at C Pan 0)", juce::StringArray { "10", "20", "30" }, 1));
    F ("cPan", "C Pan", { -100.0f, 100.0f, 0.1f }, 0.0f, "");
    F ("balance", "Balance (dry - delays)", { 0.0f, 100.0f, 0.1f }, 35.0f, "%");
    NormalisableRange<float> rate (0.05f, 10.0f, 0.01f);  rate.setSkewForCentre (1.0f);
    F ("rate", "Mod Rate", rate, 0.6f, "Hz");
    F ("depth", "Mod Depth", { 0.0f, (float) sc::kMaxModDepthMs, 0.01f }, 1.5f, "ms");
    return { p.begin(), p.end() };
}

SoulProcessor::SoulProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    auto g = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    pBpm = g ("bpm");  pAuto = g ("autoBpm");  pWidth = g ("width");  pPan = g ("cPan");  pBalance = g ("balance");  pRate = g ("rate");  pDepth = g ("depth");
    const sc::Derived d = derivedNow();
    for (int t = 0; t < 3; ++t) { liveMs[t].store ((float) d.timeMs[t]);  baseMs[t].store ((float) d.timeMs[t]);  livePan[t].store ((float) d.pan[t]); }
}

// mono in (or stereo in, summed) and stereo out
bool SoulProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

// the knobs, without the host tempo (safe on any thread)
void SoulProcessor::knobParams (sc::Params& p) const
{
    p.bpm = (double) pBpm->load();
    p.cPan = (double) pPan->load();
    p.width = juce::jlimit (0, 2, (int) std::lround (pWidth->load()));
    p.balance = (double) pBalance->load();
    p.rate = (double) pRate->load();
    p.depth = (double) pDepth->load();
}

// audio thread: knobs plus the DAW's tempo when Auto BPM is on
void SoulProcessor::readParams (sc::Params& p, bool& fromHost) const
{
    fromHost = false;
    knobParams (p);
    if (pAuto->load() > 0.5f)
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto bpm = pos->getBpm())
                    if (*bpm >= 20.0 && *bpm <= 999.0) { p.bpm = *bpm;  fromHost = true; }
}

// message thread (the window): the tempo the audio thread last used
sc::Derived SoulProcessor::derivedNow() const
{
    sc::Params p;
    knobParams (p);
    if (pAuto->load() > 0.5f && bpmFromHost.load()) p.bpm = (double) activeBpm.load();
    return sc::derive (p);
}

void SoulProcessor::prepareToPlay (double sr, int)
{
    nIn = juce::jmax (1, getTotalNumInputChannels());
    engine.prepare (sr);
    sc::Params p;
    knobParams (p);
    engine.setParams (p, true);
}

template <typename T>
void SoulProcessor::processT (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    const int nCh = buffer.getNumChannels();
    if (nCh < 2) return;
    if (! unlocked.load())                                            // no key: the unit does nothing (the dry signal passes, no delays)
    {
        if (nIn < 2) buffer.copyFrom (1, 0, buffer, 0, 0, total);
        for (int c = 2; c < nCh; ++c) buffer.clear (c, 0, total);
        return;
    }                                              // the plugin is stereo out; anything else is not supported

    sc::Params p;  bool fromHost = false;
    readParams (p, fromHost);
    engine.setParams (p);
    activeBpm.store ((float) juce::jlimit (sc::kMinBpm, sc::kMaxBpm, p.bpm));
    bpmFromHost.store (fromHost);

    const bool stereoIn = nIn >= 2;
    for (int start = 0; start < total; start += chunk)
    {
        const int n = juce::jmin (chunk, total - start);
        const T* l = buffer.getReadPointer (0) + start;
        for (int i = 0; i < n; ++i) inD[0][(size_t) i] = (sc::Real) l[i];
        if (stereoIn)
        {
            const T* r = buffer.getReadPointer (1) + start;
            for (int i = 0; i < n; ++i) inD[1][(size_t) i] = (sc::Real) r[i];
        }
        engine.process (inD[0].data(), stereoIn ? inD[1].data() : nullptr, outD[0].data(), outD[1].data(), n);
        T* oL = buffer.getWritePointer (0) + start;
        T* oR = buffer.getWritePointer (1) + start;
        for (int i = 0; i < n; ++i) { oL[i] = (T) outD[0][(size_t) i];  oR[i] = (T) outD[1][(size_t) i]; }
    }
    for (int c = 2; c < nCh; ++c) buffer.clear (c, 0, total);

    const sc::Derived d = sc::derive (p);
    for (int t = 0; t < 3; ++t)
    {
        liveMs[t].store ((float) engine.liveTimeMs (t));
        livePan[t].store ((float) engine.livePanValue (t));
        baseMs[t].store ((float) d.timeMs[t]);
    }
    lastBlockMs.store (juce::Time::getMillisecondCounter());
}

void SoulProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { processT (b); }
void SoulProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT (b); }

void SoulProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto st = apvts.copyState();
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, dest);
}

void SoulProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            unlocked.store (soulkey::isValid (apvts.state.getProperty ("key").toString()));
        }
}

bool SoulProcessor::tryKey (const juce::String& key)
{
    if (! soulkey::isValid (key)) return false;
    apvts.state.setProperty ("key", key.trim(), nullptr);
    unlocked.store (true);
    return true;
}

juce::AudioProcessorEditor* SoulProcessor::createEditor() { return new SoulEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SoulProcessor(); }
