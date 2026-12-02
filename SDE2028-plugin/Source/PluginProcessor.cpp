#include "PluginProcessor.h"
#include "PluginEditor.h"

using juce::ParameterID;
using juce::AudioParameterFloat;
using juce::AudioParameterBool;
using juce::AudioParameterChoice;
using juce::NormalisableRange;

static const char* const kParamIds[] = { "time", "x2", "att", "fb", "fbOn", "out", "dry", "rate", "depth", "mod", "dist", "dir", "dby",
                                         "ph", "on", "pwr", "sync", "useHost", "bpm", "note", "mode" };

juce::AudioProcessorValueTreeState::ParameterLayout SdeProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto F = [&] (const char* id, const char* name, float lo, float hi, float step, float def, const char* unit = "")
    { p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, step), def,
                                                          juce::AudioParameterFloatAttributes().withLabel (unit))); };
    auto B = [&] (const char* id, const char* name, bool def)
    { p.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };

    F ("time", "Time", 0.0f, 562.5f, 0.1f, 250.0f, "ms");
    B ("x2", "Time x2", false);
    F ("att", "Input Att", -30.0f, 0.0f, 0.1f, 0.0f, "dB");
    F ("fb", "Feedback", 0.0f, 10.0f, 0.01f, 0.0f);
    B ("fbOn", "Feedback On", true);
    F ("out", "Delay Out", 0.0f, 10.0f, 0.01f, 4.0f);
    F ("dry", "Dry", 0.0f, 10.0f, 0.01f, 7.0f);
    F ("rate", "Rate", 0.0f, 10.0f, 0.01f, 3.0f);
    F ("depth", "Depth", 0.0f, 10.0f, 0.01f, 3.0f);
    B ("mod", "Mod On", false);
    F ("dist", "Distance", 0.0f, 10.0f, 0.01f, 5.0f);
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "dir", 1 }, "Repeats", juce::StringArray { "Away", "Toward" }, 0));
    B ("dby", "Distance Bypass", false);
    B ("ph", "Delay Phase", false);
    B ("on", "Delay On", true);
    B ("pwr", "Power", true);
    B ("sync", "Tempo Sync", false);
    B ("useHost", "Use Host Tempo", true);
    F ("bpm", "BPM", 30.0f, 300.0f, 0.1f, 120.0f, "BPM");

    juce::StringArray notes;
    for (auto& n : sde::noteTable()) notes.add (n.name);
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "note", 1 }, "Note", notes, 5));   // 1/4
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Stereo Mode", juce::StringArray { "Dual Mono", "Ping-Pong" }, 0));
    return { p.begin(), p.end() };
}

SdeProcessor::SdeProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    auto g = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    raw = { g ("time"), g ("x2"), g ("att"), g ("fb"), g ("fbOn"), g ("out"), g ("dry"), g ("rate"), g ("depth"), g ("mod"), g ("dist"),
            g ("dir"), g ("dby"), g ("ph"), g ("on"), g ("pwr"), g ("sync"), g ("useHost"), g ("bpm"), g ("note"), g ("mode") };
}

bool SdeProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void SdeProcessor::prepareToPlay (double sr, int)
{
    sampleRateHz = sr;
    numChannels = juce::jmax (1, getTotalNumInputChannels());
    engine.prepare (sr, numChannels);
}

void SdeProcessor::readParams (sde::Params& p)
{
    const bool sync = raw.sync->load() > 0.5f;
    double bpm = raw.bpm->load();
    int src = 0;
    if (sync)
    {
        src = 1;
        if (raw.useHost->load() > 0.5f)
            if (auto* ph = getPlayHead())
                if (auto pos = ph->getPosition())
                    if (auto b = pos->getBpm())
                        if (*b > 1.0) { bpm = *b; src = 2; }
        p.timeMs = sde::syncedMs (bpm, (int) std::lround (raw.note->load()));
    }
    else
        p.timeMs = (double) raw.time->load() * (raw.x2->load() > 0.5f ? 2.0 : 1.0);

    p.attDb = raw.att->load();   p.fb = raw.fb->load();   p.fbOn = raw.fbOn->load() > 0.5f;
    p.out = raw.out->load();     p.dry = raw.dry->load(); p.rate = raw.rate->load();
    p.depth = raw.depth->load(); p.mod = raw.mod->load() > 0.5f;
    p.dist = raw.dist->load();   p.toward = raw.dir->load() > 0.5f; p.distBypass = raw.dby->load() > 0.5f;
    p.phase = raw.ph->load() > 0.5f; p.delayOn = raw.on->load() > 0.5f; p.power = raw.pwr->load() > 0.5f;
    p.pingPong = numChannels > 1 && raw.mode->load() > 0.5f;

    bpmUsed.store ((float) bpm);
    tempoSource.store (src);
    timeUsedMs.store ((float) p.timeMs);
    tailSeconds.store (sde::Engine::tailSeconds (p.timeMs, p.fb, p.fbOn));
}

template <typename T>
void SdeProcessor::processT (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int nch = juce::jmin (buffer.getNumChannels(), numChannels);
    const int total = buffer.getNumSamples();
    for (int c = getTotalNumInputChannels(); c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, total);
    if (nch < 1) return;

    sde::Params p;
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
    liveMs.store ((float) engine.liveDelayMs());
    centerMs.store ((float) engine.centerMs());
    sweepMs.store ((float) engine.sweepMs());
}

void SdeProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { processT (b); }
void SdeProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT (b); }

// ---- state and memories -----------------------------------------------------------------------
void SdeProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto st = apvts.copyState();
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, dest);
}

void SdeProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

void SdeProcessor::storeMemory (int slot)
{
    auto mems = apvts.state.getOrCreateChildWithName ("MEMORIES", nullptr);
    const auto name = "MEM" + juce::String (slot);
    mems.removeChild (mems.getChildWithName (name), nullptr);
    juce::ValueTree m (name);
    for (auto* id : kParamIds)
        if (auto* a = apvts.getRawParameterValue (id)) m.setProperty (id, a->load(), nullptr);
    mems.appendChild (m, nullptr);
}

bool SdeProcessor::hasMemory (int slot) const
{
    return apvts.state.getChildWithName ("MEMORIES").getChildWithName ("MEM" + juce::String (slot)).isValid();
}

bool SdeProcessor::recallMemory (int slot)
{
    auto m = apvts.state.getChildWithName ("MEMORIES").getChildWithName ("MEM" + juce::String (slot));
    if (! m.isValid()) return false;
    for (auto* id : kParamIds)
        if (m.hasProperty (id))
            if (auto* prm = apvts.getParameter (id))
            {
                prm->beginChangeGesture();
                prm->setValueNotifyingHost (prm->convertTo0to1 ((float) (double) m.getProperty (id)));
                prm->endChangeGesture();
            }
    return true;
}

juce::AudioProcessorEditor* SdeProcessor::createEditor() { return new SdeEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SdeProcessor(); }
