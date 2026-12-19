#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Settings.h"

using namespace bsr;

static void atomicMax (std::atomic<float>& a, float v) { float c = a.load(); while (v > c && ! a.compare_exchange_weak (c, v)) {} }

juce::AudioProcessorValueTreeState::ParameterLayout BasserProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const int version = 1;
    for (auto& d : paramTable())
    {
        if (d.isChoice)
        {
            juce::StringArray names; for (auto* c : d.choices) names.add (c);
            layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { d.id, version }, d.name, names, (int) d.def));
        }
        else
        {
            juce::NormalisableRange<float> r (d.min, d.max, 0.0f);
            if (d.skewCentre > 0) r.setSkewForCentre (d.skewCentre);
            const ParamDef* dp = &d;
            layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { d.id, version }, d.name, r, d.def,
                juce::AudioParameterFloatAttributes()
                    .withStringFromValueFunction ([dp] (float v, int) { return valueText (*dp, v); })
                    .withValueFromStringFunction ([dp] (const juce::String& s) { return parseValue (*dp, s); })));
        }
    }
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "bypass", version }, "Bypass", juce::StringArray { "Off", "On" }, 0));
    return layout;
}

BasserProcessor::BasserProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                       .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    for (auto& d : paramTable()) raw.push_back (apvts.getRawParameterValue (d.id));
    bypassParam = dynamic_cast<juce::AudioParameterChoice*> (apvts.getParameter ("bypass"));
    target.store (juce::jlimit (0, (int) targets().size() - 1, (int) GlobalSettings::get().getDouble ("lastTarget", 0)));
    startTimer (100);
}

BasserProcessor::~BasserProcessor()
{
    stopTimer();
    alive->store (false);
    if (fixThread != nullptr && fixThread->joinable()) fixThread->join();
}

bool BasserProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (in != out) return false;
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    if (l.inputBuses.size() > 1)
    {
        const auto sc = l.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

void BasserProcessor::prepareToPlay (double sr, int block)
{
    Params p; readParams (p);
    engine.p = p;
    engine.prepare (sr, block, std::max (1, std::min (2, getMainBusNumOutputChannels())));
    setLatencySamples (BasserEngine::kLatency);
    if (listenState.load() != ListenState::Listening || std::abs (sr - capRate) > 1)
    {
        // allocation is fine here (not the audio thread)
        capRate = sr; capMax = (int) (sr * 8.0);
        capL.assign ((size_t) capMax, 0.0f); capR.assign ((size_t) capMax, 0.0f);
        capLen.store (0);
        if (listenState.load() == ListenState::Listening) listenState.store (ListenState::Idle);
    }
}

void BasserProcessor::readParams (Params& p) const
{
    const auto& t = paramTable();
    for (size_t i = 0; i < t.size(); ++i)
    {
        float v = raw[i]->load();
        if (! std::isfinite (v)) v = t[i].def;
        t[i].apply (p, v);
    }
    p.bypass = bypassParam != nullptr && bypassParam->getIndex() == 1;
}

void BasserProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { processT (b); }
void BasserProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT (b); }

template <typename T>
void BasserProcessor::processT (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals nd;
    auto mainIn = getBusBuffer (buffer, true, 0);
    auto mainOut = getBusBuffer (buffer, false, 0);
    const int nIn = mainIn.getNumChannels(), nOut = mainOut.getNumChannels();
    for (int c = nIn; c < nOut; ++c) mainOut.clear (c, 0, buffer.getNumSamples());
    const int nch = std::min (2, nOut);
    if (nch == 0) return;
    int nSc = 0;
    juce::AudioBuffer<T> sc;
    if (getBusCount (true) > 1 && getBus (true, 1) != nullptr && getBus (true, 1)->isEnabled())
    {
        sc = getBusBuffer (buffer, true, 1);
        nSc = std::min (2, sc.getNumChannels());
    }

    Params p; readParams (p);
    engine.setParams (p);
    engine.clearStats();
    const bool listening = listenState.load() == ListenState::Listening;

    const int total = buffer.getNumSamples();
    for (int pos = 0; pos < total; pos += kChunk)
    {
        const int n = std::min (kChunk, total - pos);
        double* ptr[2] = { work[0].data(), work[1].data() };
        float ipk[2] = { 0, 0 };
        for (int c = 0; c < 2; ++c)
        {
            const T* src = mainOut.getReadPointer (std::min (c, nch - 1), pos);
            for (int i = 0; i < n; ++i) { work[(size_t) c][(size_t) i] = (double) src[i]; ipk[c] = std::max (ipk[c], (float) std::abs (src[i])); }
        }
        atomicMax (inPeak[0], ipk[0]); atomicMax (inPeak[1], ipk[1]);
        if (listening && std::max (ipk[0], ipk[1]) > 0.001f) // skip silence: listen to the bass, not the gaps
        {
            int len = capLen.load();
            const int take = std::min (n, capMax - len);
            for (int i = 0; i < take; ++i) { capL[(size_t) (len + i)] = (float) work[0][(size_t) i]; capR[(size_t) (len + i)] = (float) work[1][(size_t) i]; }
            capLen.store (len + take);
        }
        const double* scp[2] = { nullptr, nullptr };
        for (int c = 0; c < nSc; ++c)
        {
            const T* src = sc.getReadPointer (c, pos);
            for (int i = 0; i < n; ++i) scWork[(size_t) c][(size_t) i] = (double) src[i];
            scp[c] = scWork[(size_t) c].data();
        }
        engine.process (ptr, nSc > 0 ? scp : nullptr, nSc, n);
        float opk[2] = { 0, 0 };
        for (int c = 0; c < nch; ++c)
        {
            T* dst = mainOut.getWritePointer (c, pos);
            for (int i = 0; i < n; ++i) { dst[i] = (T) work[(size_t) c][(size_t) i]; opk[c] = std::max (opk[c], (float) std::abs (dst[i])); }
        }
        atomicMax (outPeak[0], opk[0]); atomicMax (outPeak[1], nch > 1 ? opk[1] : opk[0]);
    }
    atomicMax (grClip, (float) engine.stats.grClipDb);
    atomicMax (grGlue, (float) engine.stats.grGlueDb);
    atomicMax (duckDb, (float) engine.stats.duckDb);
    trackHz.store ((float) engine.stats.trackHz);
    trackConf.store ((float) engine.stats.trackConf);
}

// ---------------------------------------------------------------- parameters as a tree

juce::ValueTree BasserProcessor::snapshotParams() const
{
    juce::ValueTree t ("PRESET");
    for (auto& d : paramTable()) t.setProperty (d.id, apvts.getRawParameterValue (d.id)->load(), nullptr);
    return t;
}

void BasserProcessor::applyParams (const juce::ValueTree& t)
{
    for (auto& d : paramTable())
        if (auto* prm = apvts.getParameter (d.id))
        {
            const float v = t.hasProperty (d.id) ? (float) t.getProperty (d.id) : d.def;
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->convertTo0to1 (juce::jlimit (d.min, d.max, v)));
            prm->endChangeGesture();
        }
}

// Fix changes these fields; everything else stays as the user had it.
void BasserProcessor::writeParams (const Params& p)
{
    auto set = [this] (const char* id, float v) {
        if (auto* prm = apvts.getParameter (id)) { prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); prm->endChangeGesture(); } };
    set ("inGain", (float) p.inDb); set ("outGain", (float) p.outDb);
    set ("subWidth", (float) (p.subWidth * 100)); set ("rebuild", (float) (p.rebuild * 100));
    set ("flavour", (float) (int) p.flavour); set ("harmonics", (float) (p.harm * 100));
    set ("steady", (float) (p.steady * 100)); set ("gate", (float) (p.gate * 100));
    set ("subLevel", (float) p.subDb); set ("midLevel", (float) p.midDb); set ("topLevel", (float) p.topDb);
}

// ---------------------------------------------------------------- presets

int BasserProcessor::getNumPrograms() { return (int) factoryPresets().size(); }
const juce::String BasserProcessor::getProgramName (int i)
{
    if (juce::isPositiveAndBelow (i, (int) factoryPresets().size()))
        return juce::String (factoryPresets()[(size_t) i].style) + " - " + factoryPresets()[(size_t) i].name;
    return {};
}
void BasserProcessor::setCurrentProgram (int i) { loadFactoryPreset (i); }

void BasserProcessor::loadFactoryPreset (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) factoryPresets().size())) return;
    if (historyPos >= 0 && juce::MessageManager::existsAndIsCurrentThread()) captureIfChanged (true);
    const auto& fp = factoryPresets()[(size_t) index];
    juce::ValueTree t ("PRESET");
    for (auto& d : paramTable()) t.setProperty (d.id, d.def, nullptr);
    for (auto& kv : fp.values) t.setProperty (kv.first, kv.second, nullptr);
    applyParams (t);
    currentFactory.store (index);
    setPresetName (fp.name);
    if (historyPos >= 0 && juce::MessageManager::existsAndIsCurrentThread()) captureIfChanged (true);
}

bool BasserProcessor::saveUserPreset (const juce::String& name)
{
    const auto clean = name.removeCharacters ("/\\&:*?\"<>|").trim();
    if (clean.isEmpty()) return false;
    auto dir = GlobalSettings::presetFolder();
    dir.createDirectory();
    auto t = snapshotParams();
    t.setProperty ("name", clean, nullptr);
    auto xml = t.createXml();
    const bool ok = xml != nullptr && xml->writeTo (dir.getChildFile (clean + ".basserpreset"));
    if (ok) setPresetName (clean);
    return ok;
}

bool BasserProcessor::loadUserPreset (const juce::File& f)
{
    auto xml = juce::XmlDocument::parse (f);
    if (xml == nullptr || ! xml->hasTagName ("PRESET")) return false;
    if (historyPos >= 0) captureIfChanged (true);
    applyParams (juce::ValueTree::fromXml (*xml));
    setPresetName (f.getFileNameWithoutExtension());
    if (historyPos >= 0) captureIfChanged (true);
    return true;
}

// ---------------------------------------------------------------- state

void BasserProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    const juce::ScopedLock sl (stateLock);
    juce::ValueTree root ("BASSER");
    root.setProperty ("version", 1, nullptr);
    root.setProperty ("uiScale", uiScale.load(), nullptr);
    root.setProperty ("uiPage", uiPage.load(), nullptr);
    root.setProperty ("preset", presetName, nullptr);
    root.setProperty ("target", target.load(), nullptr);
    root.appendChild (apvts.copyState(), nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary (*xml, dest);
}

void BasserProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    auto root = juce::ValueTree::fromXml (*xml);
    if (! root.hasType ("BASSER")) return;
    {
        const juce::ScopedLock sl (stateLock);
        auto params = root.getChildWithName (apvts.state.getType());
        if (params.isValid()) apvts.replaceState (params);
        uiScale.store ((float) (double) root.getProperty ("uiScale", -1.0));
        uiPage.store (juce::jlimit (0, 1, (int) root.getProperty ("uiPage", 0)));
        presetName = root.getProperty ("preset", "Default").toString();
        target.store (juce::jlimit (0, (int) targets().size() - 1, (int) root.getProperty ("target", 0)));
    }
    // a loaded project starts a fresh undo history (done on the message thread by the timer)
    if (juce::MessageManager::existsAndIsCurrentThread()) { history.clear(); historyPos = -1; }
    else
    {
        juce::MessageManager::callAsync ([this, a = alive] { if (a->load()) { history.clear(); historyPos = -1; } });
    }
}

// ---------------------------------------------------------------- undo / redo

uint64_t BasserProcessor::fullHash() const
{
    uint64_t h = 1469598103934665603ull;
    auto mix = [&h] (uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    for (auto* r : raw) { float v = r->load(); uint32_t u; std::memcpy (&u, &v, 4); mix (u); }
    mix ((uint64_t) getPresetName().hashCode64());
    return h;
}

BasserProcessor::Snapshot BasserProcessor::makeSnapshot()
{
    Snapshot s;
    auto t = snapshotParams();
    t.setProperty ("presetName", getPresetName(), nullptr);
    {
        juce::MemoryOutputStream raw_ (s.packed, false);
        juce::GZIPCompressorOutputStream gz (raw_, 6);
        t.writeToStream (gz);
    } // both streams flushed and the block trimmed before the copy below
    return s;
}

void BasserProcessor::applySnapshot (const Snapshot& s)
{
    juce::MemoryInputStream in (s.packed, false);
    juce::GZIPDecompressorInputStream gz (in);
    auto t = juce::ValueTree::readFromStream (gz);
    if (! t.isValid()) return;
    applyParams (t);
    setPresetName (t.getProperty ("presetName", "Default").toString());
    baselineHash = pendingHash = fullHash(); pendingTicks = 0; userTouched = false;
}

void BasserProcessor::captureIfChanged (bool userEdit)
{
    const auto h = fullHash();
    if (historyPos >= 0 && h == baselineHash) return;
    if (historyPos < 0 || ! userEdit)
    {
        if (historyPos < 0) { history.clear(); history.push_back (makeSnapshot()); historyPos = 0; }
        else history[(size_t) historyPos] = makeSnapshot();
    }
    else
    {
        history.erase (history.begin() + historyPos + 1, history.end());
        history.push_back (makeSnapshot());
        if ((int) history.size() > maxHistory) history.erase (history.begin());
        historyPos = (int) history.size() - 1;
    }
    baselineHash = pendingHash = fullHash(); pendingTicks = 0;
}

bool BasserProcessor::undo()
{
    captureIfChanged (true);
    if (! canUndo()) return false;
    applySnapshot (history[(size_t) --historyPos]);
    return true;
}

bool BasserProcessor::redo()
{
    captureIfChanged (true);
    if (! canRedo()) return false;
    applySnapshot (history[(size_t) ++historyPos]);
    return true;
}

void BasserProcessor::timerCallback()
{
    // Listen: capture full -> analyse
    if (listenState.load() == ListenState::Listening && capLen.load() >= capMax && capMax > 0) analyseCapture();
    // Fix finished on its thread -> apply here (one undo step)
    if (fixDone.exchange (false))
    {
        if (fixThread != nullptr && fixThread->joinable()) fixThread->join();
        fixThread.reset();
    }

    // undo history: snapshot a change once it has settled and no mouse button is down
    const juce::ScopedTryLock tl (stateLock);
    if (! tl.isLocked()) return; // the host is saving or loading: try next tick
    if (historyPos < 0) { captureIfChanged (false); return; }
    const auto h = fullHash();
    if (h == baselineHash) { pendingTicks = 0; return; }
    if (h != pendingHash) { pendingHash = h; pendingTicks = 0; return; }
    if (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return;
    if (++pendingTicks >= 2) { captureIfChanged (userTouched); userTouched = false; }
}

// ---------------------------------------------------------------- Listen / Fix

void BasserProcessor::startListening()
{
    if (listenState.load() == ListenState::Fixing) return;
    capLen.store (0);
    listenState.store (ListenState::Listening);
}

void BasserProcessor::stopListening()
{
    if (listenState.load() == ListenState::Listening) analyseCapture();
}

float BasserProcessor::listenProgress() const { return capMax > 0 ? (float) capLen.load() / (float) capMax : 0.0f; }

void BasserProcessor::setTarget (int t)
{
    target.store (juce::jlimit (0, (int) targets().size() - 1, t));
    GlobalSettings::get().set ("lastTarget", target.load());
}

void BasserProcessor::analyseCapture()
{
    listenState.store (ListenState::Analysed); // stops the audio thread writing before we read
    const int n = capLen.load();
    std::vector<float> l (capL.begin(), capL.begin() + n), r (capR.begin(), capR.begin() + n);
    const auto a = analyse (l, r, capRate);
    const juce::ScopedLock sl (stateLock);
    analysis = a;
    fixSummary = {};
}

std::vector<Tip> BasserProcessor::getTips() const
{
    const juce::ScopedLock sl (stateLock);
    if (! analysis.valid) return {};
    return tipsFor (analysis, targets()[(size_t) target.load()]);
}

void BasserProcessor::setCaptureForTest (const std::vector<float>& l, const std::vector<float>& r, double sr)
{
    capRate = sr; capMax = (int) l.size();
    capL = l; capR = r; capLen.store ((int) l.size());
    listenState.store (ListenState::Listening);
    analyseCapture();
}

void BasserProcessor::fix()
{
    if (listenState.load() != ListenState::Analysed || fixThread != nullptr) return;
    captureIfChanged (true);
    Params p; readParams (p);
    const int n = capLen.load();
    auto l = std::make_shared<std::vector<float>> (capL.begin(), capL.begin() + n);
    auto r = std::make_shared<std::vector<float>> (capR.begin(), capR.begin() + n);
    const Target t = targets()[(size_t) target.load()];
    const double sr = capRate;
    listenState.store (ListenState::Fixing);
    fixDone.store (false);
    auto a = alive;
    fixThread = std::make_unique<std::thread> ([this, a, p, l, r, t, sr] {
        auto res = std::make_shared<FixResult> (bsr::fix (p, t, *l, *r, sr, [a] { return ! a->load(); }));
        if (a->load()) postFixResult (res);
    });
}

// Runs on the Fix thread: hands the result to the message thread (MSVC can't use `this` in a lambda nested in another).
void BasserProcessor::postFixResult (std::shared_ptr<FixResult> res)
{
    auto a = alive;
    juce::MessageManager::callAsync ([this, a, res] { if (a->load()) applyFixResult (*res); });
}

void BasserProcessor::applyFixResult (const FixResult& res)
{
    writeParams (res.p);
    {
        const juce::ScopedLock sl (stateLock);
        fixSummary = res.summary;
        analysis = res.after.valid ? res.after : res.before;
        analysis.peakDb = res.before.peakDb; // tips about the input level refer to the input
    }
    if (! getPresetName().endsWith ("(Fixed)")) setPresetName (getPresetName() + " (Fixed)");
    listenState.store (ListenState::Analysed);
    captureIfChanged (true);
    fixDone.store (true);
}

bool BasserProcessor::waitForFix (int timeoutMs)
{
#if JUCE_MODAL_LOOPS_PERMITTED // test builds only
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (juce::Time::getMillisecondCounter() < end)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        if (listenState.load() == ListenState::Analysed && fixThread != nullptr) timerCallback();
        if (listenState.load() == ListenState::Analysed && fixThread == nullptr) return true;
    }
#else
    juce::ignoreUnused (timeoutMs);
#endif
    return false;
}

juce::AudioProcessorEditor* BasserProcessor::createEditor() { return new BasserEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BasserProcessor(); }
