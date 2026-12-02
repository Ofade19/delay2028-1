#include "PluginProcessor.h"
#include "PluginEditor.h"

using juce::ParameterID;
using juce::AudioParameterFloat;
using juce::AudioParameterBool;
using juce::AudioParameterChoice;
using juce::NormalisableRange;

static juce::String slotId (int engine, int slot) { return "e" + juce::String (engine + 1) + "p" + juce::String (slot); }
static juce::String typeId (int engine) { return "e" + juce::String (engine + 1) + "type"; }

// =========================================================================================================
//  parameters
// =========================================================================================================
juce::AudioProcessorValueTreeState::ParameterLayout MoneProcessor::createLayout (std::atomic<int>* tv)
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto F = [&] (const juce::String& id, const char* name, float lo, float hi, float step, float def, const char* unit = "", float centre = 0.0f)
    {
        NormalisableRange<float> r (lo, hi, step);
        if (centre > lo && centre < hi) r.setSkewForCentre (centre);
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
                                                            juce::AudioParameterFloatAttributes().withLabel (unit)));
    };
    auto B = [&] (const juce::String& id, const char* name, bool def)
    { p.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto C = [&] (const juce::String& id, const char* name, juce::StringArray items, int def)
    { p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def)); };

    // --- the two engines: an effect type and 16 generic slots each
    juce::StringArray fxNames;
    for (int i = 0; i < mone::NumFx; ++i) fxNames.add (mone::fxInfo (i).name);
    for (int e = 0; e < 2; ++e)
    {
        C (typeId (e), e == 0 ? "Eng 1 Type" : "Eng 2 Type", fxNames, e == 0 ? (int) mone::Hall : (int) mone::FxOff);
        for (int s = 0; s < mone::MaxParams; ++s)
            p.push_back (std::make_unique<SlotParam> (ParameterID { slotId (e, s), 1 }, e == 0 ? "Eng 1" : "Eng 2", s, &tv[e]));
    }

    // --- the unit
    juce::StringArray routings;
    for (int i = 0; i < mone::NumRoutings; ++i) routings.add (mone::routingName (i));
    juce::StringArray subs;
    for (int i = 0; i < mone::NumSubdiv; ++i) subs.add (mone::subdivName (i));

    C ("routing", "Routing", routings, (int) mone::Parallel);
    F ("eng2Feed", "Eng 2 Feed (Par/Serial)", 0.0f, 100.0f, 1.0f, 50.0f, "%");
    F ("mix", "Mix", 0.0f, 100.0f, 0.1f, 35.0f, "%");
    F ("bal", "Effect Balance", -100.0f, 100.0f, 0.1f, 0.0f, "%");
    F ("inLevel", "Input Level", -30.0f, 12.0f, 0.1f, 0.0f, "dB");
    F ("outLevel", "Output Level", -30.0f, 12.0f, 0.1f, 0.0f, "dB");
    B ("bypass1", "Bypass Eng 1", false);
    B ("bypass2", "Bypass Eng 2", false);
    C ("bypassMode", "Bypass Mode", { "0% Mix", "FX Input", "FX Output" }, 1);
    C ("inputMode", "Input Mode", { "As hardware (L-Eng 1, R-Eng 2)", "Sum to both engines" }, 0);
    F ("tapMs", "Tap Tempo (quarter note)", 30.0f, 4000.0f, 0.1f, 500.0f, "ms", 600.0f);
    C ("subdiv", "Tap Subdivision", subs, 0);
    C ("tapFunc", "Tap Function", { "Engine 1", "Engine 2", "Both engines" }, 2);
    B ("hostTempo", "Tempo From Host", true);
    B ("routingLock", "Routing Lock", false);
    B ("holdKnobs", "Hold MIX/BAL on Preset Recall", false);
    return { p.begin(), p.end() };
}

MoneProcessor::MoneProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout (typeVar))
{
    auto g = [this] (const juce::String& id) { return apvts.getRawParameterValue (id); };
    raw.type[0] = g (typeId (0));  raw.type[1] = g (typeId (1));
    raw.routing = g ("routing");  raw.feed = g ("eng2Feed");  raw.mix = g ("mix");  raw.bal = g ("bal");
    raw.inLevel = g ("inLevel");  raw.outLevel = g ("outLevel");  raw.bypassMode = g ("bypassMode");  raw.inputMode = g ("inputMode");
    raw.byp1 = g ("bypass1");  raw.byp2 = g ("bypass2");  raw.tapMs = g ("tapMs");  raw.subdiv = g ("subdiv");  raw.tapFunc = g ("tapFunc");
    raw.hostTempo = g ("hostTempo");  raw.routingLock = g ("routingLock");  raw.holdKnobs = g ("holdKnobs");

    for (int e = 0; e < 2; ++e)
    {
        typePar[e] = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (typeId (e)));
        for (int s = 0; s < mone::MaxParams; ++s) slots[e][s] = dynamic_cast<SlotParam*> (apvts.getParameter (slotId (e, s)));
        apvts.addParameterListener (typeId (e), this);
    }
    syncTypeMirrors();
    // start with the first preset's engine values loaded so the first sound is a real M-ONE preset
    applyPreset (0);
}

MoneProcessor::~MoneProcessor()
{
    for (int e = 0; e < 2; ++e) apvts.removeParameterListener (typeId (e), this);
}

void MoneProcessor::parameterChanged (const juce::String&, float) { syncTypeMirrors(); }

void MoneProcessor::syncTypeMirrors()
{
    for (int e = 0; e < 2; ++e)
        if (typePar[e] != nullptr)
            typeVar[e].store (juce::jlimit (0, (int) mone::NumFx - 1, (int) std::lround (typePar[e]->convertFrom0to1 (typePar[e]->getValue()))));
}

bool MoneProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

// =========================================================================================================
//  audio
// =========================================================================================================
void MoneProcessor::prepareToPlay (double sr, int block)
{
    numChannels = juce::jmax (1, getTotalNumInputChannels());
    syncTypeMirrors();
    unit.prepare (sr, block);
    unit.reset();
    haveLast = false;
}

void MoneProcessor::readParams (mone::UnitParams& u) const
{
    u.routing = juce::jlimit (0, (int) mone::NumRoutings - 1, (int) std::lround (raw.routing->load()));
    u.eng2Feed = (double) raw.feed->load() * 0.01;
    u.mix = (double) raw.mix->load() * 0.01;
    u.bal = (double) raw.bal->load() * 0.01;
    u.inDb = raw.inLevel->load();
    u.outDb = raw.outLevel->load();
    u.bypassMode = juce::jlimit (0, 2, (int) std::lround (raw.bypassMode->load()));
    u.inputMode = (int) std::lround (raw.inputMode->load());
    u.bypass[0] = raw.byp1->load() > 0.5f;
    u.bypass[1] = raw.byp2->load() > 0.5f;
    u.tapMs = (double) raw.tapMs->load();
    u.subdiv = juce::jlimit (0, (int) mone::NumSubdiv - 1, (int) std::lround (raw.subdiv->load()));
    u.tapFunc = juce::jlimit (0, 2, (int) std::lround (raw.tapFunc->load()));
    for (int e = 0; e < 2; ++e)
    {
        const int fx = juce::jlimit (0, (int) mone::NumFx - 1, (int) std::lround (raw.type[e]->load()));
        const mone::FxInfo& I = mone::fxInfo (fx);
        u.e[e].fx = fx;
        for (int s = 0; s < mone::MaxParams; ++s)
            u.e[e].v[s] = (s < I.n && slots[e][s] != nullptr) ? (float) mone::fromNorm (I.p[s], (double) slots[e][s]->getValue()) : 0.0f;
    }
}

bool MoneProcessor::sameParams (const mone::UnitParams& a, const mone::UnitParams& b)
{
    if (a.routing != b.routing || a.eng2Feed != b.eng2Feed || a.mix != b.mix || a.bal != b.bal || a.inDb != b.inDb || a.outDb != b.outDb
        || a.bypassMode != b.bypassMode || a.inputMode != b.inputMode || a.bypass[0] != b.bypass[0] || a.bypass[1] != b.bypass[1]
        || a.tapMs != b.tapMs || a.subdiv != b.subdiv || a.tapFunc != b.tapFunc)
        return false;
    for (int e = 0; e < 2; ++e)
    {
        if (a.e[e].fx != b.e[e].fx) return false;
        for (int s = 0; s < mone::MaxParams; ++s)
            if (a.e[e].v[s] != b.e[e].v[s]) return false;
    }
    return true;
}

template <typename T>
void MoneProcessor::processT (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int nch = juce::jmin (buffer.getNumChannels(), numChannels);
    const int total = buffer.getNumSamples();
    for (int c = getTotalNumInputChannels(); c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, total);
    if (nch < 1) return;

    mone::UnitParams u;
    readParams (u);

    // the tempo of the host drives the delays when "Tempo From Host" is on
    bool fromHost = false;
    if (raw.hostTempo->load() > 0.5f)
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto bpm = pos->getBpm())
                    if (*bpm >= 20.0 && *bpm <= 400.0) { u.tapMs = juce::jlimit (30.0, 4000.0, 60000.0 / *bpm); fromHost = true; }
    tempoFromHost.store (fromHost);
    tempoUsedMs.store (u.tapMs);

    if (! haveLast || ! sameParams (u, lastParams))
    {
        unit.setParams (u);
        lastParams = u;
        haveLast = true;
        tailSeconds.store (unit.tailSeconds());
    }

    for (int start = 0; start < total; start += chunk)
    {
        const int n = juce::jmin (chunk, total - start);
        for (int c = 0; c < nch; ++c)
        {
            const T* d = buffer.getReadPointer (c) + start;
            for (int i = 0; i < n; ++i) inD[c][(size_t) i] = (double) d[i];
        }
        if (nch == 1) inD[1] = inD[0];

        unit.process (inD[0].data(), inD[1].data(), outD[0].data(), outD[1].data(), n);

        for (int c = 0; c < nch; ++c)
        {
            T* d = buffer.getWritePointer (c) + start;
            for (int i = 0; i < n; ++i) d[i] = (T) outD[c][(size_t) i];
        }
    }

    auto toDb = [] (double v) { return v > 1.0e-6 ? (float) (20.0 * std::log10 (v)) : -120.0f; };
    inPeakDb.store (toDb ((double) unit.takeInPeak()));
    outPeakDb.store (toDb ((double) unit.takeOutPeak()));
    grDb[0].store ((float) unit.gainReductionDb (0));
    grDb[1].store ((float) unit.gainReductionDb (1));
}

void MoneProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { processT (b); }
void MoneProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT (b); }

// =========================================================================================================
//  presets and engines
// =========================================================================================================
juce::String MoneProcessor::presetName (int index)
{
    return juce::String::fromUTF8 (mone::preset (index).name);
}

juce::String MoneProcessor::presetTitle (int index)
{
    if (index < 0 || index >= mone::presetCount()) return {};
    return juce::String (index + 1).paddedLeft ('0', 3) + "  " + presetName (index);
}

void MoneProcessor::setNormalised (juce::RangedAudioParameter* p, float n)
{
    if (p == nullptr) return;
    p->beginChangeGesture();
    p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, n));
    p->endChangeGesture();
}

void MoneProcessor::setParamValue (const char* id, float plainValue)
{
    if (auto* prm = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
        setNormalised (prm, prm->convertTo0to1 (plainValue));
}

void MoneProcessor::setEngineType (int e, int fx)
{
    if (e < 0 || e > 1) return;
    fx = juce::jlimit (0, (int) mone::NumFx - 1, fx);
    typeVar[e].store (fx);
    const mone::FxInfo& I = mone::fxInfo (fx);
    for (int s = 0; s < mone::MaxParams; ++s)
        setNormalised (slots[e][s], s < I.n ? (float) mone::toNorm (I.p[s], I.p[s].def) : 0.0f);
    setNormalised (typePar[e], typePar[e]->convertTo0to1 ((float) fx));
}

void MoneProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, mone::presetCount() - 1, index);
    const mone::UnitParams u = mone::presetToParams (index);

    // engines first (types before values), so the slot names and ranges are right while the values arrive
    for (int e = 0; e < 2; ++e)
    {
        typeVar[e].store (u.e[e].fx);
        setNormalised (typePar[e], typePar[e]->convertTo0to1 ((float) u.e[e].fx));
        const mone::FxInfo& I = mone::fxInfo (u.e[e].fx);
        for (int s = 0; s < mone::MaxParams; ++s)
            setNormalised (slots[e][s], s < I.n ? (float) mone::toNorm (I.p[s], (double) u.e[e].v[s]) : 0.0f);
    }
    if (raw.routingLock->load() < 0.5f) setParamValue ("routing", (float) u.routing);
    setParamValue ("eng2Feed", (float) (u.eng2Feed * 100.0));
    if (raw.holdKnobs->load() < 0.5f)
    {
        setParamValue ("mix", (float) (u.mix * 100.0));
        setParamValue ("bal", (float) (u.bal * 100.0));
    }
    setParamValue ("subdiv", (float) u.subdiv);
    setParamValue ("tapFunc", (float) u.tapFunc);
    currentPreset = index;
}

bool MoneProcessor::isPresetEdited() const
{
    const mone::UnitParams p = mone::presetToParams (currentPreset);
    mone::UnitParams c;
    readParams (c);
    for (int e = 0; e < 2; ++e)
    {
        if (c.e[e].fx != p.e[e].fx) return true;
        const mone::FxInfo& I = mone::fxInfo (p.e[e].fx);
        for (int s = 0; s < I.n; ++s)
            if (std::abs (mone::toNorm (I.p[s], (double) c.e[e].v[s]) - mone::toNorm (I.p[s], (double) p.e[e].v[s])) > 0.002) return true;
    }
    if (raw.routingLock->load() < 0.5f && c.routing != p.routing) return true;
    return std::abs (c.eng2Feed - p.eng2Feed) > 0.005 || c.subdiv != p.subdiv || c.tapFunc != p.tapFunc;
}

// =========================================================================================================
//  state and memories
// =========================================================================================================
void MoneProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    apvts.state.setProperty ("preset", currentPreset, nullptr);
    auto st = apvts.copyState();
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, dest);
}

void MoneProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            currentPreset = juce::jlimit (0, mone::presetCount() - 1, (int) apvts.state.getProperty ("preset", 0));
            syncTypeMirrors();
        }
}

void MoneProcessor::storeMemory (int idx)
{
    auto mems = apvts.state.getOrCreateChildWithName ("MEMORIES", nullptr);
    const auto name = "MEM" + juce::String (idx);
    mems.removeChild (mems.getChildWithName (name), nullptr);
    juce::ValueTree m (name);
    for (auto* prm : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
            m.setProperty (r->getParameterID(), (double) r->getValue(), nullptr);
    m.setProperty ("preset", currentPreset, nullptr);
    mems.appendChild (m, nullptr);
}

bool MoneProcessor::hasMemory (int idx) const
{
    return apvts.state.getChildWithName ("MEMORIES").getChildWithName ("MEM" + juce::String (idx)).isValid();
}

bool MoneProcessor::recallMemory (int idx)
{
    auto m = apvts.state.getChildWithName ("MEMORIES").getChildWithName ("MEM" + juce::String (idx));
    if (! m.isValid()) return false;

    // effect types first, then every other value (the slot values only make sense for their own type)
    for (int e = 0; e < 2; ++e)
        if (m.hasProperty (typeId (e)))
        {
            setNormalised (typePar[e], (float) (double) m.getProperty (typeId (e)));
            syncTypeMirrors();
        }
    for (auto* prm : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            const auto id = r->getParameterID();
            if (id == typeId (0) || id == typeId (1)) continue;
            if (m.hasProperty (id)) setNormalised (r, (float) (double) m.getProperty (id));
        }
    currentPreset = juce::jlimit (0, mone::presetCount() - 1, (int) m.getProperty ("preset", currentPreset));
    return true;
}

juce::AudioProcessorEditor* MoneProcessor::createEditor() { return new MoneEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MoneProcessor(); }
