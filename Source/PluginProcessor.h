#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "BasserEngine.h"
#include "Listen.h"
#include "Params.h"
#include "Presets.h"
#include <array>
#include <atomic>
#include <memory>
#include <thread>

class BasserProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    BasserProcessor();
    ~BasserProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Basser"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.7; } // duck release + gate + glue

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentFactory.load(); }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    // ---- presets
    void loadFactoryPreset (int index);
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::File& f);
    juce::String getPresetName() const { const juce::ScopedLock sl (stateLock); return presetName; }
    void setPresetName (const juce::String& n) { const juce::ScopedLock sl (stateLock); presetName = n; }

    // ---- undo / redo (message thread). Each settled user edit is one step; about 1000 are kept.
    bool undo();
    bool redo();
    bool canUndo() const { return historyPos > 0; }
    bool canRedo() const { return historyPos >= 0 && historyPos + 1 < (int) history.size(); }
    void noteUserActivity() { userTouched = true; }
    void checkpoint() { captureIfChanged (true); }

    // ---- Listen / Fix
    enum class ListenState { Idle, Listening, Analysed, Fixing };
    void startListening();
    void stopListening();                 // analyse what has been captured so far
    float listenProgress() const;         // 0..1 while listening
    ListenState getListenState() const { return listenState.load(); }
    int getTarget() const { return target.load(); }
    void setTarget (int t);
    bsr::Analysis getAnalysis() const { const juce::ScopedLock sl (stateLock); return analysis; }
    std::vector<bsr::Tip> getTips() const;
    juce::String getFixSummary() const { const juce::ScopedLock sl (stateLock); return fixSummary; }
    void fix();                           // background thread; applies on the message thread when done
    bool waitForFix (int timeoutMs);      // tests

    // ---- UI
    std::atomic<float> uiScale { -1.0f };
    std::atomic<int> uiPage { 0 };

    // ---- meters (audio thread writes, UI reads and resets)
    std::array<std::atomic<float>, 2> inPeak {}, outPeak {};
    std::atomic<float> grClip { 0 }, grGlue { 0 }, duckDb { 0 }, trackHz { 0 }, trackConf { 0 };

    juce::AudioProcessorValueTreeState apvts;
    juce::CriticalSection& getStateLock() { return stateLock; }
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // test hook: feed the capture directly
    void setCaptureForTest (const std::vector<float>& l, const std::vector<float>& r, double sr);

private:
    void timerCallback() override;
    template <typename T> void processT (juce::AudioBuffer<T>&);
    void readParams (bsr::Params&) const;
    void writeParams (const bsr::Params&);
    juce::ValueTree snapshotParams() const;
    void applyParams (const juce::ValueTree&);
    void analyseCapture();
    void postFixResult (std::shared_ptr<bsr::FixResult>);
    void applyFixResult (const bsr::FixResult&);

    struct Snapshot { juce::MemoryBlock packed; };
    Snapshot makeSnapshot();
    void applySnapshot (const Snapshot&);
    void captureIfChanged (bool userEdit);
    uint64_t fullHash() const;

    bsr::BasserEngine engine;
    std::vector<const std::atomic<float>*> raw;
    juce::AudioParameterChoice* bypassParam = nullptr;
    static constexpr int kChunk = 128;
    std::array<std::array<double, kChunk>, 2> work {};
    std::array<std::array<double, kChunk>, 2> scWork {};

    // capture for Listen: written by the audio thread only while Listening
    std::vector<float> capL, capR;
    std::atomic<int> capLen { 0 };
    int capMax = 0;
    double capRate = 48000;
    std::atomic<ListenState> listenState { ListenState::Idle };
    std::atomic<int> target { 0 };
    bsr::Analysis analysis;
    juce::String fixSummary;
    std::unique_ptr<std::thread> fixThread;
    std::atomic<bool> fixDone { false };

    mutable juce::CriticalSection stateLock;
    juce::String presetName { "Default" };
    std::atomic<int> currentFactory { 0 };

    std::vector<Snapshot> history;
    int historyPos = -1;
    static constexpr int maxHistory = 1000;
    uint64_t baselineHash = 0, pendingHash = 0;
    int pendingTicks = 0;
    bool userTouched = false;

    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BasserProcessor)
};
