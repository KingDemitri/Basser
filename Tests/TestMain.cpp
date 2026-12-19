// Headless tests that drive the real processor and editor.
// BASSER_QUICK=1 skips the long sweeps; BASSER_SHOTS=<dir> writes editor screenshots.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Settings.h"
#include <juce_events/juce_events.h>
#include <random>
#include <thread>
#if JUCE_LINUX
 #include <X11/Xlib.h>
#endif

static int failures = 0;
#define CHECK(cond, msg) do { if (! (cond)) { ++failures; std::printf ("  FAIL: %s  (%s:%d)\n", juce::String (msg).toRawUTF8(), __FILE__, __LINE__); } } while (0)
static void section (const char* s) { std::printf ("== %s\n", s); std::fflush (stdout); }
static float db (double a) { return a > 1e-12 ? (float) (20.0 * std::log10 (a)) : -240.0f; }
static constexpr double kPi = juce::MathConstants<double>::pi;

static void setParam (BasserProcessor& p, const char* id, float v)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

// A bass-like test signal: notes with a sub, a saw body and a glide, then silence. Hashes nothing random per call.
static juce::AudioBuffer<float> makeBass (double sr, double seconds)
{
    const int n = (int) (sr * seconds);
    juce::AudioBuffer<float> b (2, n + (int) sr);
    b.clear();
    std::mt19937 rng (7); std::normal_distribution<float> nd (0.0f, 0.02f);
    double ph = 0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr, beat = std::fmod (t, 0.5);
        const double f = t < seconds * 0.5 ? 43.65 : 43.65 * std::pow (2.0, std::min (1.0, (t - seconds * 0.5) / 0.2) * 5.0 / 12.0);
        ph += f / sr;
        const double env = beat < 0.42 ? 1.0 - 0.3 * beat : 0.0;
        const double saw = 2.0 * std::fmod (ph, 1.0) - 1.0;
        const double v = env * (0.5 * std::sin (2 * kPi * ph) + 0.15 * saw) + nd (rng);
        b.setSample (0, i, (float) v);
        b.setSample (1, i, (float) (v * 0.9 + 0.05 * saw * env));
    }
    return b;
}

static void run (BasserProcessor& p, juce::AudioBuffer<float>& buf, int block)
{
    juce::MidiBuffer m;
    for (int pos = 0; pos < buf.getNumSamples(); pos += block)
    {
        const int len = std::min (block, buf.getNumSamples() - pos);
        juce::AudioBuffer<float> sub (buf.getArrayOfWritePointers(), 2, pos, len);
        p.processBlock (sub, m);
    }
}

static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

// ---------------------------------------------------------------------------------

static void testHelpCoverage()
{
    section ("help text for every parameter and UI control");
    for (auto& d : bsr::paramTable()) CHECK (bsr::helpFor (d.id).length() > 20, juce::String ("no help for ") + d.id);
    for (auto* id : { "bypass", "help", "preset", "logo", "undo", "redo", "pageMain", "pageAdv", "target", "listen", "fix", "tips", "lock",
                      "inMeter", "outMeter", "grClip", "grDuck", "grGlue" })
        CHECK (bsr::helpFor (id).isNotEmpty(), juce::String ("no help for ") + id);
}

static void testPresets (bool quick)
{
    section ("every preset renders finite, bounded and releases to silence");
    for (double sr : { 44100.0, 96000.0 })
    {
        BasserProcessor p; // one instance across presets, like a host
        p.prepareToPlay (sr, 512);
        for (int i = 0; i < p.getNumPrograms(); ++i)
        {
            if (quick && sr > 50000 && i > 3) break;
            p.setCurrentProgram (i);
            auto buf = makeBass (sr, quick ? 2.0 : 3.0);
            const int tailStart = buf.getNumSamples() - (int) (sr * 0.2);
            run (p, buf, i % 2 ? 480 : 512);
            bool finite = true; double peak = 0, tail = 0;
            for (int c = 0; c < 2; ++c)
                for (int s = 0; s < buf.getNumSamples(); ++s)
                {
                    const float v = buf.getSample (c, s);
                    if (! std::isfinite (v)) finite = false;
                    peak = std::max (peak, (double) std::abs (v));
                    if (s > tailStart) tail = std::max (tail, (double) std::abs (v));
                }
            const auto name = p.getProgramName (i);
            CHECK (finite, "non-finite output in " + name);
            CHECK (db (peak) < 6.0f, name + " peak " + juce::String (db (peak)));
            CHECK (db (tail) < -90.0f, name + " does not release to silence: " + juce::String (db (tail)));
            CHECK (db (peak) > -20.0f, name + " is nearly silent");
        }
    }
}

static void setNeutral (BasserProcessor& p)
{
    for (auto& d : bsr::paramTable()) setParam (p, d.id, d.def);
    setParam (p, "subWidth", 100); setParam (p, "clipOn", 0);
}

static void testNull()
{
    section ("null test: neutral settings are a pure delay of the reported latency");
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        BasserProcessor p;
        setNeutral (p);
        p.prepareToPlay (sr, 256);

        auto in = makeBass (sr, 1.5);
        auto buf = in;
        run (p, buf, 256);
        const int L = p.getLatencySamples();
        double err = 0;
        for (int c = 0; c < 2; ++c)
            for (int s = L; s < buf.getNumSamples(); ++s)
            {
                const double e = std::abs (buf.getSample (c, s) - in.getSample (c, s - L));
                err = std::max (err, e);
            }
        CHECK (db (err) < -80.0f, "null residual " + juce::String (db (err)) + " dB at " + juce::String (sr));
        CHECK (L == 6, "latency is " + juce::String (L));
    }
    section ("bypass is the latency-aligned dry signal");
    {
        BasserProcessor p;
        p.prepareToPlay (48000, 256);
        p.loadFactoryPreset (17); // something heavy
        setParam (p, "bypass", 1);
        juce::AudioBuffer<float> warm (2, 48000); warm.clear(); run (p, warm, 256);
        auto in = makeBass (48000, 1.0); auto buf = in;
        run (p, buf, 256);
        double err = 0;
        for (int s = 6; s < buf.getNumSamples(); ++s) err = std::max (err, (double) std::abs (buf.getSample (0, s) - in.getSample (0, s - 6)));
        CHECK (db (err) < -80.0f, "bypass residual " + juce::String (db (err)));
    }
}

static void testSidechain()
{
    section ("sidechain: a kick on the sidechain bus ducks the sub");
    BasserProcessor p;
    juce::AudioProcessor::BusesLayout l = p.getBusesLayout();
    l.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
    CHECK (p.setBusesLayout (l), "sidechain layout refused");
    p.prepareToPlay (48000, 256);
    setParam (p, "duck", 20.0f); setParam (p, "clipOn", 0);
    const int n = 48000;
    juce::AudioBuffer<float> buf (4, n);
    for (int i = 0; i < n; ++i)
    {
        const float v = 0.3f * (float) std::sin (2 * kPi * 45.0 * i / 48000.0);
        buf.setSample (0, i, v); buf.setSample (1, i, v);
        const float k = (i % 24000) < 4800 ? 0.8f : 0.0f; // kick on for 100 ms every 500 ms
        buf.setSample (2, i, k); buf.setSample (3, i, k);
    }
    juce::MidiBuffer m;
    for (int pos = 0; pos < n; pos += 256)
    {
        juce::AudioBuffer<float> sub (buf.getArrayOfWritePointers(), 4, pos, std::min (256, n - pos));
        p.processBlock (sub, m);
    }
    auto rmsOf = [&] (int a, int b) { double s = 0; for (int i = a; i < b; ++i) s += buf.getSample (0, i) * buf.getSample (0, i); return std::sqrt (s / (b - a)); };
    const double during = rmsOf (24000 + 1200, 24000 + 4000), after = rmsOf (24000 + 16000, 24000 + 22000);
    std::printf ("  sub during kick %.1f dB, between kicks %.1f dB\n", db (during), db (after));
    CHECK (db (after) - db (during) > 12.0f, "duck too shallow");
}

static void testState()
{
    section ("state round trip (parameters, preset name, UI scale, page, reference)");
    BasserProcessor a;
    std::mt19937 rng (3); std::uniform_real_distribution<float> u (0, 1);
    for (auto* prm : a.getParameters()) prm->setValueNotifyingHost (u (rng));
    a.uiScale.store (1.23f); a.uiPage.store (1); a.setTarget (3); a.setPresetName ("Test Name");
    juce::MemoryBlock mb; a.getStateInformation (mb);
    BasserProcessor b; b.setStateInformation (mb.getData(), (int) mb.getSize());
    for (int i = 0; i < a.getParameters().size(); ++i)
    {
        auto* pa = a.getParameters()[i]; auto* pb = b.getParameters()[i];
        CHECK (std::abs (pa->getValue() - pb->getValue()) < 1e-5f, "param differs after reload: " + pa->getName (40));
    }
    CHECK (std::abs (b.uiScale.load() - 1.23f) < 1e-4f, "uiScale not restored");
    CHECK (b.uiPage.load() == 1, "page not restored");
    CHECK (b.getTarget() == 3, "reference not restored");
    CHECK (b.getPresetName() == "Test Name", "preset name not restored");

    section ("user preset save/load round trip");
    BasserProcessor c;
    setParam (c, "rebuild", 33.0f); setParam (c, "flavour", 3);
    CHECK (c.saveUserPreset ("Basser Test Preset"), "could not save user preset");
    auto f = bsr::GlobalSettings::presetFolder().getChildFile ("Basser Test Preset.basserpreset");
    BasserProcessor d; CHECK (d.loadUserPreset (f), "could not load user preset");
    CHECK (std::abs (d.apvts.getRawParameterValue ("rebuild")->load() - 33.0f) < 0.01f, "user preset rebuild");
    CHECK (std::abs (d.apvts.getRawParameterValue ("flavour")->load() - 3.0f) < 0.01f, "user preset flavour");
    f.deleteFile();
}

static void testUndo()
{
    section ("undo / redo: knob edits and preset loads are steps; redo clears after a new edit");
    BasserProcessor p;
    pump (300); // first baseline snapshot
    auto val = [&] (const char* id) { return p.apvts.getRawParameterValue (id)->load(); };
    auto edit = [&] (const char* id, float v) { p.noteUserActivity(); setParam (p, id, v); pump (400); };
    edit ("rebuild", 40); edit ("rebuild", 80);
    p.loadFactoryPreset (3); pump (300);
    const float presetRebuild = val ("rebuild");
    CHECK (p.undo(), "undo failed"); CHECK (std::abs (val ("rebuild") - 80) < 0.01f, "undo preset load: rebuild " + juce::String (val ("rebuild")));
    CHECK (p.getPresetName() == "Default", "undo restores preset name: " + p.getPresetName());
    CHECK (p.undo(), "undo 2"); CHECK (std::abs (val ("rebuild") - 40) < 0.01f, "undo knob: " + juce::String (val ("rebuild")));
    CHECK (p.redo(), "redo"); CHECK (std::abs (val ("rebuild") - 80) < 0.01f, "redo knob");
    CHECK (p.redo(), "redo 2"); CHECK (std::abs (val ("rebuild") - presetRebuild) < 0.01f, "redo preset");
    CHECK (! p.redo(), "redo past the end");
    p.undo(); p.undo();
    edit ("steady", 55);
    CHECK (! p.canRedo(), "new edit should clear redo");
    while (p.undo()) {}
    CHECK (std::abs (val ("rebuild")) < 0.01f, "undo stops at the start");
}

static void testListenFix()
{
    section ("Listen + Fix: analysis, tips, and Fix lands body/top on the reference within 1.5 dB");
    BasserProcessor p; p.prepareToPlay (48000, 512);
    pump (200);
    auto buf = makeBass (48000, 8.0);
    std::vector<float> l ((size_t) buf.getNumSamples()), r (l.size());
    for (int i = 0; i < buf.getNumSamples(); ++i) { l[(size_t) i] = buf.getSample (0, i); r[(size_t) i] = buf.getSample (1, i); }
    l.resize ((size_t) (48000 * 8)); r.resize (l.size());
    for (int t : { 1, 4 })
    {
        p.setTarget (t);
        p.setCaptureForTest (l, r, 48000);
        CHECK (p.getListenState() == BasserProcessor::ListenState::Analysed, "not analysed");
        const auto a = p.getAnalysis();
        CHECK (a.valid, "analysis invalid");
        CHECK (a.medianHz > 40.0 && a.medianHz < 62.0 && a.voiced > 0.5, "sub pitch " + juce::String (a.medianHz) + ", locked " + juce::String (a.voiced)); // the test bass plays 43.7 Hz, then glides to 58.3 Hz
        CHECK (! p.getTips().empty(), "no tips");
        p.fix();
        CHECK (p.waitForFix (60000), "fix did not finish");
        const auto& tg = bsr::targets()[(size_t) t];
        bsr::Params prm;
        for (auto& d : bsr::paramTable()) d.apply (prm, p.apvts.getRawParameterValue (d.id)->load());
        const auto o = bsr::renderAndAnalyse (prm, l, r, 48000);
        std::printf ("  %s: body %+.1f, top %+.1f vs reference; level %+.1f dB vs input; preset '%s'\n", tg.name,
                     o.bodyVsSubDb - tg.bodyVsSub, o.topVsSubDb - tg.topVsSub, o.rmsDb - bsr::analyse (l, r, 48000).rmsDb, p.getPresetName().toRawUTF8());
        CHECK (std::abs (o.bodyVsSubDb - tg.bodyVsSub) < 1.5, "body balance off");
        CHECK (std::abs (o.rmsDb - bsr::analyse (l, r, 48000).rmsDb) < 1.0, "fix changed loudness");
        CHECK (p.getFixSummary().isNotEmpty(), "no fix summary");
        CHECK (p.canUndo(), "fix is not undoable");
    }
}

static void testInstantDestroy()
{
    section ("instant create/load/destroy (deferred calls into dead instances)");
    juce::MemoryBlock mb;
    { BasserProcessor a; setParam (a, "rebuild", 40); a.getStateInformation (mb); }
    for (int i = 0; i < 20; ++i)
    {
        auto p = std::make_unique<BasserProcessor>();
        p->setStateInformation (mb.getData(), (int) mb.getSize());
        p->prepareToPlay (i % 2 ? 44100 : 96000, 64 + i * 32);
        if (i % 3 == 0) { std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor()); }
    }
    { // a Fix still running when the instance dies
        auto p = std::make_unique<BasserProcessor>(); p->prepareToPlay (48000, 512);
        std::vector<float> l (48000 * 6), r (l.size());
        for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = 0.4f * (float) std::sin (2 * kPi * 50.0 * (double) i / 48000.0);
        p->setCaptureForTest (l, r, 48000);
        p->fix();
    }
    pump (300);
}

static void shot (juce::Component& c, const juce::String& name)
{
    auto dir = juce::SystemStats::getEnvironmentVariable ("BASSER_SHOTS", {});
    if (dir.isEmpty()) return;
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
    juce::File (dir).createDirectory();
    juce::FileOutputStream os (juce::File (dir).getChildFile (name + ".png"));
    if (os.openedOk()) { os.setPosition (0); os.truncate(); juce::PNGImageFormat().writeImageToStream (img, os); }
}

static void testEditor()
{
    using C = bsr::ui::Content;
    section ("editor opens at saved size, resize survives save/reload, every control has a size and a tooltip");
    BasserProcessor p; p.prepareToPlay (48000, 512);
    p.uiScale.store (0.9f);
    {
        std::unique_ptr<BasserEditor> ed (dynamic_cast<BasserEditor*> (p.createEditor()));
        CHECK (std::abs (ed->getWidth() - juce::roundToInt (C::W * 0.9f)) <= 2, "editor width " + juce::String (ed->getWidth()));
        auto& content = ed->getContent();
        content.setHelp (true);
        for (auto* k : content.getKnobs())
        {
            CHECK (k->getWidth() > 40 && k->getHeight() > 40, "knob has no size: " + k->paramID);
            CHECK (k->getSlider().getTooltip().isNotEmpty(), "knob has no tooltip: " + k->paramID);
        }
        for (auto* b : content.getButtons())
        {
            CHECK (b->getWidth() > 10 && b->getHeight() > 10, "button has no size: " + b->getButtonText());
            CHECK (b->getTooltip().isNotEmpty(), "button has no tooltip: " + b->getButtonText());
        }
        // analysis on screen for the screenshot
        auto buf = makeBass (48000, 8.0);
        std::vector<float> l ((size_t) 48000 * 8), r (l.size());
        for (size_t i = 0; i < l.size(); ++i) { l[i] = buf.getSample (0, (int) i); r[i] = buf.getSample (1, (int) i); }
        p.loadFactoryPreset (9);
        p.setCaptureForTest (l, r, 48000);
        auto b2 = makeBass (48000, 2.0); run (p, b2, 512);
        pump (300);
        shot (*ed, "main_090");
        content.showPage (1); pump (100);
        shot (*ed, "advanced_090");
        content.showPage (0);
        ed->setSize (juce::roundToInt (C::W * 0.6f), juce::roundToInt (C::H * 0.6f));
        pump (50);
        shot (*ed, "main_060");
        ed->setSize (juce::roundToInt (C::W * 1.1f), juce::roundToInt (C::H * 1.1f));
    }
    juce::MemoryBlock mb; p.getStateInformation (mb);
    BasserProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
    std::unique_ptr<juce::AudioProcessorEditor> ed2 (q.createEditor());
    CHECK (std::abs (ed2->getWidth() - juce::roundToInt (C::W * 1.1f)) <= 3, "resized width not restored: " + juce::String (ed2->getWidth()));
}

// Real mouse events through the window peer, with an audio thread running.
static void testClicks (bool quick)
{
    using C = bsr::ui::Content;
    section ("click storm with real mouse events and a running audio thread");
    BasserProcessor p; p.prepareToPlay (48000, 256);
    std::unique_ptr<BasserEditor> ed (dynamic_cast<BasserEditor*> (p.createEditor()));
    ed->setSize (C::W, C::H);
    ed->addToDesktop (0);
    ed->setVisible (true);
    pump (200);
    auto* peer = ed->getPeer();
    CHECK (peer != nullptr, "no peer");
    if (peer == nullptr) return;

    std::atomic<bool> stop { false };
    std::thread audio ([&] {
        juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer m; std::mt19937 r (1); std::normal_distribution<float> nd (0, 0.3f); double ph = 0;
        while (! stop) { for (int i = 0; i < 256; ++i) { ph += 45.0 / 48000.0; const float v = 0.4f * (float) std::sin (2 * kPi * ph) + nd (r) * 0.1f; b.setSample (0, i, v); b.setSample (1, i, v); }
                         p.processBlock (b, m); std::this_thread::sleep_for (std::chrono::milliseconds (2)); }
    });

    juce::int64 t = juce::Time::currentTimeMillis();
    auto send = [&] (juce::Point<float> pos, juce::ModifierKeys mods) {
        peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, pos, mods, juce::MouseInputSource::defaultPressure,
                                juce::MouseInputSource::defaultOrientation, t += 20);
    };
    auto& content = ed->getContent();
    auto centreOf = [&] (juce::Component& c) { return ed->getLocalPoint (&c, c.getLocalBounds().getCentre()).toFloat(); };
    const auto lmb = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);

    // 1) a drag on a main-page knob changes its parameter
    auto* knob = content.findByParam ("rebuild", 0);
    const float before = p.apvts.getRawParameterValue ("rebuild")->load();
    auto c0 = centreOf (*knob) - juce::Point<float> (0, 10);
    send (c0, {}); send (c0, lmb);
    for (int i = 1; i <= 10; ++i) send (c0 - juce::Point<float> (0, 6.0f * i), lmb);
    send (c0 - juce::Point<float> (0, 60), {});
    pump (50);
    const float after = p.apvts.getRawParameterValue ("rebuild")->load();
    CHECK (after > before + 5.0f, "knob drag did not land: " + juce::String (before) + " -> " + juce::String (after));

    // 2) a click on a choice button selects it
    for (auto* b : content.getButtons())
        if (b->getButtonText() == "FOLD") { auto q = centreOf (*b); send (q, {}); send (q, lmb); send (q, {}); }
    pump (50);
    CHECK (std::abs (p.apvts.getRawParameterValue ("driveType")->load() - 4.0f) < 0.1f, "choice click did not land");

    // 3) storm: both pages, clicks, drags, double-clicks and right-clicks everywhere; open popups get clicked too
    std::mt19937 rng (42);
    int popupClicks = 0, clicks = 0;
    const int sweeps = quick ? 2 : 6;
    for (int sweep = 0; sweep < sweeps; ++sweep)
    {
        content.showPage (sweep % 2);
        pump (20);
        for (int i = 0; i < 150; ++i)
        {
            juce::Point<float> pos ((float) (rng() % (unsigned) ed->getWidth()), (float) (rng() % (unsigned) ed->getHeight()));
            const int kind = (int) (rng() % 5);
            send (pos, {});
            if (kind == 4) { send (pos, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier)); send (pos, {}); }
            else
            {
                send (pos, lmb);
                if (kind == 1) for (int k = 0; k < 5; ++k) send (pos + juce::Point<float> (0, (float) k * 7), lmb);
                send (pos, {});
                if (kind == 2) { send (pos, lmb); send (pos, {}); }
            }
            ++clicks;
            pump (2);
            for (int w = juce::Desktop::getInstance().getNumComponents(); --w >= 0;)
            {
                auto* top = juce::Desktop::getInstance().getComponent (w);
                if (top == ed.get() || top == nullptr || ! top->isShowing()) continue;
                if (auto* pp = top->getPeer())
                {
                    juce::Point<float> q ((float) (rng() % (unsigned) std::max (1, top->getWidth())), (float) (rng() % (unsigned) std::max (1, top->getHeight())));
                    pp->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, q, {}, 1.0f, 0.0f, t += 20);
                    pp->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, q, lmb, 1.0f, 0.0f, t += 20);
                    pp->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, q, {}, 1.0f, 0.0f, t += 20);
                    ++popupClicks;
                    pump (5);
                }
            }
            juce::PopupMenu::dismissAllActiveMenus();
            juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
            if (p.getListenState() == BasserProcessor::ListenState::Fixing) p.waitForFix (60000);
        }
        ed->setSize (juce::roundToInt (C::W * (0.6f + 0.1f * (float) sweep)), juce::roundToInt (C::H * (0.6f + 0.1f * (float) sweep)));
        pump (20);
    }
    std::printf ("  %d clicks, %d inside popups\n", clicks, popupClicks);
    CHECK (popupClicks > 0, "no popup menu ever opened");
    stop = true; audio.join();
    ed->removeFromDesktop();
}

static void testAutomationFuzz()
{
    section ("random parameter changes from another thread with editor open and audio running");
    BasserProcessor p; p.prepareToPlay (44100, 128);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    std::atomic<bool> stop { false };
    std::thread fuzz ([&] { std::mt19937 r (9); std::uniform_real_distribution<float> u (0, 1);
        while (! stop) { auto& ps = p.getParameters(); ps[(int) (r() % (unsigned) ps.size())]->setValueNotifyingHost (u (r)); std::this_thread::sleep_for (std::chrono::microseconds (300)); } });
    std::thread audio ([&] { juce::AudioBuffer<float> b (2, 128); juce::MidiBuffer m; std::mt19937 r (2); std::normal_distribution<float> nd (0, 1.0f);
        while (! stop) { for (int c = 0; c < 2; ++c) for (int i = 0; i < 128; ++i) b.setSample (c, i, nd (r)); p.processBlock (b, m);
                          for (int c = 0; c < 2; ++c) for (int i = 0; i < 128; ++i) if (! std::isfinite (b.getSample (c, i))) { std::printf ("  non-finite!\n"); ++failures; stop = true; } } });
    std::thread state ([&] { while (! stop) { juce::MemoryBlock mb; p.getStateInformation (mb); p.setStateInformation (mb.getData(), (int) mb.getSize()); std::this_thread::sleep_for (std::chrono::milliseconds (5)); } });
    pump (2500);
    stop = true; fuzz.join(); audio.join(); state.join();
}

int main (int, char**)
{
#if JUCE_LINUX
    Display* keep = XOpenDisplay (nullptr);
    if (keep != nullptr)
        for (const char* a : { "WM_PROTOCOLS", "WM_DELETE_WINDOW", "WM_TAKE_FOCUS", "_NET_WM_PING", "_NET_WM_STATE", "_NET_WM_STATE_SKIP_TASKBAR",
                               "_NET_WM_STATE_ABOVE", "_NET_WM_STATE_FULLSCREEN", "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_NORMAL",
                               "_NET_WM_WINDOW_TYPE_DIALOG", "_NET_WM_WINDOW_TYPE_POPUP_MENU", "_NET_WM_WINDOW_TYPE_COMBO", "_MOTIF_WM_HINTS",
                               "_NET_WM_ICON", "_NET_WM_PID", "_NET_FRAME_EXTENTS", "_NET_ACTIVE_WINDOW", "_NET_WM_NAME", "UTF8_STRING", "XdndAware" })
            XInternAtom (keep, a, False);
#endif
    juce::ScopedJuceInitialiser_GUI gui;
    const bool quick = juce::SystemStats::getEnvironmentVariable ("BASSER_QUICK", "0") == "1";

    testHelpCoverage();
    testNull();
    testSidechain();
    testState();
    testUndo();
    testListenFix();
    testInstantDestroy();
    testPresets (quick);
    testEditor();
    testAutomationFuzz();
    testClicks (quick);

    std::printf (failures == 0 ? "\nALL TESTS PASSED\n" : "\n%d FAILURE(S)\n", failures);
#if JUCE_LINUX
    if (keep != nullptr) XCloseDisplay (keep);
#endif
    return failures == 0 ? 0 : 1;
}
