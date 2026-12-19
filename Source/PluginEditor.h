#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

namespace bsr::ui {

namespace Col
{
    const juce::Colour bg      { 0xff131416 };
    const juce::Colour panel   { 0xff1d1f23 };
    const juce::Colour panelHi { 0xff292c31 };
    const juce::Colour well    { 0xff0e0f11 };
    const juce::Colour text    { 0xffe2e3e4 };
    const juce::Colour dim     { 0xff8b9096 };
    const juce::Colour sub     { 0xffb4e05a }; // lime: sub band
    const juce::Colour body    { 0xfff08a3c }; // orange: body band
    const juce::Colour top     { 0xff5cc8e6 }; // cyan: top band
    const juce::Colour out     { 0xffd6d0e8 }; // lilac: output
    const juce::Colour ok      { 0xff6fd08c };
    const juce::Colour warn    { 0xfff0b03c };
    const juce::Colour red     { 0xffe0483c };
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    juce::Font getTextButtonFont (juce::TextButton&, int h) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::Font (juce::FontOptions (16.0f)); }
    juce::Font getPopupMenuFont() override { return juce::Font (juce::FontOptions (16.0f)); }
};

class Knob : public juce::Component
{
public:
    Knob (BasserProcessor&, const juce::String& id, const juce::String& title, juce::Colour);
    void resized() override;
    void paint (juce::Graphics&) override;
    juce::Slider& getSlider() { return slider; }
    void setDimmed (bool d) { if (d != dimmed) { dimmed = d; setAlpha (d ? 0.4f : 1.0f); } }
    const juce::String paramID;
private:
    struct TypeSlider : juce::Slider { void mouseDoubleClick (const juce::MouseEvent&) override { showTextBox(); } void mouseDown (const juce::MouseEvent&) override; juce::RangedAudioParameter* prm = nullptr; };
    TypeSlider slider;
    juce::String title;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    bool dimmed = false;
};

class Toggle : public juce::TextButton
{
public:
    Toggle (BasserProcessor&, const juce::String& id, const juce::String& text);
    const juce::String paramID;
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
};

// A row of radio buttons for a choice parameter.
class ChoiceRow : public juce::Component, public juce::SettableTooltipClient
{
public:
    ChoiceRow (BasserProcessor&, const juce::String& id, juce::Colour);
    void resized() override;
    const juce::String paramID;
    juce::OwnedArray<juce::TextButton> buttons;
private:
    void select (int i);
    juce::RangedAudioParameter* prm;
    std::unique_ptr<juce::ParameterAttachment> att;
};

class ChoiceBox : public juce::ComboBox
{
public:
    ChoiceBox (BasserProcessor&, const juce::String& id);
    const juce::String paramID;
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

class UndoArrowButton : public juce::Button
{
public:
    explicit UndoArrowButton (bool redoArrow) : juce::Button (redoArrow ? "Redo" : "Undo"), isRedo (redoArrow) {}
    void paintButton (juce::Graphics&, bool over, bool down) override;
private:
    bool isRedo;
};

class Meters : public juce::Component
{
public:
    explicit Meters (BasserProcessor& p);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();
private:
    struct Bar : juce::Component, juce::SettableTooltipClient { juce::String label; float v = 0; bool gr = false; juce::Colour c; void paint (juce::Graphics&) override; };
    BasserProcessor& proc;
    Bar in, out, clip, duck, glue;
};

class LockDisplay : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit LockDisplay (BasserProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void tick();
private:
    BasserProcessor& proc;
    float hz = 0, conf = 0;
};

class ListenPanel : public juce::Component
{
public:
    explicit ListenPanel (BasserProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();
    juce::TextButton listenBtn { "LISTEN" }, fixBtn { "FIX" };
    juce::ComboBox targetBox;
    struct TipList : juce::Component, juce::SettableTooltipClient { std::vector<Tip> tips; juce::String summary, status; void paint (juce::Graphics&) override; } tipList;
private:
    BasserProcessor& proc;
    BasserProcessor::ListenState lastState = BasserProcessor::ListenState::Idle;
    juce::String lastSummary;
    int lastTarget = -1;
};

// Everything is laid out at a fixed design size and scaled by the editor.
class Content : public juce::Component, private juce::Timer
{
public:
    static constexpr int W = 1200, H = 720;
    explicit Content (BasserProcessor&);
    ~Content() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override { proc.noteUserActivity(); }
    void setHelp (bool on);
    void showPage (int page);
    int getPage() const { return page; }
    std::function<void()> onSizeRequest;
    // for tests
    std::vector<Knob*> getKnobs();
    std::vector<juce::Button*> getButtons();
    juce::Component* findByParam (const juce::String& id, int pageIndex = -1);
    ListenPanel& getListen() { return listen; }

private:
    void timerCallback() override;
    void showSettingsMenu();
    void handleSettings (int);
    void showPresetMenu();
    void handlePreset (int);
    void stepPreset (int);
    void askSavePreset();
    void refreshUserPresets();
    void paintPanel (juce::Graphics&, juce::Rectangle<int>, const juce::String&, juce::Colour);
    void layoutGrid (juce::Rectangle<int> area, std::initializer_list<juce::Component*> items, int cols, int kw, int kh);

    BasserProcessor& proc;
    LookAndFeel lnf;
    juce::TextButton logo { "BASSER" }, presetPrev { "<" }, presetNext { ">" }, presetName, helpBtn { "?" }, pageMain { "MAIN" }, pageAdv { "ADVANCED" };
    UndoArrowButton undoBtn { false }, redoBtn { true };
    Toggle bypass;
    juce::Component mainPage, advPage;

    // main page
    ListenPanel listen;
    ChoiceRow mFlavour, mDrive;
    Knob mSub, mRebuild, mHarm, mSteady, mSubWidth, mGate, mDriveAmt, mBody, mSquash, mFizz, mTop, mGlue, mClip, mOut;
    LockDisplay lock;
    Meters meters;
    juce::Rectangle<int> rSub, rBody, rOut;

    // advanced page
    Knob aInGain, aXSub, aXTop, aSub, aSubWidth, aRebuild, aHarm, aSteady, aGate, aDuck, aDuckRel,
         aBody, aDrive, aDriveTone, aDriveMix, aSquash, aBodyWidth, aTop, aFizz, aGlue, aClip, aCeiling, aKnee, aMix, aOut;
    ChoiceBox aFlavour, aDuckTarget, aDriveType;
    Toggle aClipOn;
    juce::Rectangle<int> rASplit, rASub, rABody, rATop, rAOut;

    std::unique_ptr<juce::TooltipWindow> tips;
    juce::Array<juce::File> userPresets;
    std::unique_ptr<juce::AlertWindow> saveDialog;
    int presetIndexForStep = 0;
    int page = 0;
};

} // namespace bsr::ui

class BasserEditor : public juce::AudioProcessorEditor
{
public:
    explicit BasserEditor (BasserProcessor&);
    ~BasserEditor() override;
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (bsr::ui::Col::bg); }
    bool keyPressed (const juce::KeyPress&) override;
    bsr::ui::Content& getContent() { return *content; }
    float getScale() const { return scale; }
private:
    BasserProcessor& proc;
    std::unique_ptr<bsr::ui::Content> content;
    juce::ComponentBoundsConstrainer constrainer;
    float scale = 1.0f;
    bool initialising = true;
};
