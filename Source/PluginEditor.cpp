#include "PluginEditor.h"
#include "Settings.h"

using namespace bsr;
using namespace bsr::ui;

static float dbOf (float a) { return a > 1e-6f ? 20.0f * std::log10 (a) : -120.0f; }
static juce::Font font (float h, bool bold = false) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }

// ============================================================ LookAndFeel

LookAndFeel::LookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, Col::bg);
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff2c2f34));
    setColour (juce::TooltipWindow::textColourId, Col::text);
    setColour (juce::TooltipWindow::outlineColourId, Col::sub);
    setColour (juce::PopupMenu::backgroundColourId, Col::panel);
    setColour (juce::PopupMenu::textColourId, Col::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Col::panelHi.brighter (0.15f));
    setColour (juce::TextButton::buttonColourId, Col::panelHi);
    setColour (juce::TextButton::textColourOffId, Col::text);
    setColour (juce::Slider::textBoxTextColourId, Col::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, Col::text);
    setColour (juce::ComboBox::backgroundColourId, Col::panelHi);
    setColour (juce::ComboBox::textColourId, Col::text);
    setColour (juce::ComboBox::arrowColourId, Col::dim);
    setColour (juce::TextEditor::backgroundColourId, Col::well);
    setColour (juce::TextEditor::textColourId, Col::text);
    setColour (juce::AlertWindow::backgroundColourId, Col::panel);
    setColour (juce::AlertWindow::textColourId, Col::text);
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
    const float size = std::min (r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre (size, size);
    const auto c = r.getCentre();
    const float rad = size * 0.5f, ang = a0 + pos * (a1 - a0);
    const auto accent = s.findColour (juce::Slider::rotarySliderFillColourId);

    juce::Path track; track.addCentredArc (c.x, c.y, rad - 3, rad - 3, 0, a0, a1, true);
    g.setColour (juce::Colour (0xff383b40)); g.strokePath (track, juce::PathStrokeType (4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const auto& rng = s.getNormalisableRange();
    float startPos = 0.0f;
    if (rng.start < 0 && rng.end > 0) startPos = (float) rng.convertTo0to1 (0.0);
    juce::Path val; val.addCentredArc (c.x, c.y, rad - 3, rad - 3, 0, a0 + startPos * (a1 - a0), ang, true);
    g.setColour (accent); g.strokePath (val, juce::PathStrokeType (4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    auto body = r.reduced (size * 0.17f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3d4045), body.getX(), body.getY(), juce::Colour (0xff1a1c1f), body.getRight(), body.getBottom(), false));
    g.fillEllipse (body);
    g.setColour (juce::Colour (0xff0b0c0e)); g.drawEllipse (body, 1.5f);
    const float br = body.getWidth() * 0.5f;
    g.setColour (Col::text);
    g.drawLine (juce::Line<float> (c.getPointOnCircumference (br * 0.25f, ang), c.getPointOnCircumference (br * 0.9f, ang)), 3.0f);
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const auto accent = b.getProperties().contains ("accent") ? juce::Colour ((juce::uint32) (juce::int64) b.getProperties()["accent"]) : Col::sub;
    auto base = b.getToggleState() ? Col::panelHi.interpolatedWith (accent, 0.28f) : Col::panelHi;
    if (over) base = base.brighter (0.12f);
    if (down) base = base.darker (0.2f);
    g.setColour (base); g.fillRoundedRectangle (r, 5.0f);
    g.setColour (b.getToggleState() ? accent : juce::Colour (0xff3b3f45));
    g.drawRoundedRectangle (r, 5.0f, 1.3f);
}

juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int h) { return font ((float) std::min (17, (int) (h * 0.55f)), true); }

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    juce::Colour c = b.getToggleState() ? Col::text : Col::text.withAlpha (0.85f);
    if (! b.isEnabled()) c = c.withAlpha (0.35f);
    g.setColour (c);
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (3), juce::Justification::centred, 1);
}

juce::Label* LookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (font (15.0f));
    l->setColour (juce::Label::textColourId, Col::text);
    l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    return l;
}

void LookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (1.0f);
    g.setColour (Col::panelHi); g.fillRoundedRectangle (r, 5.0f);
    g.setColour (juce::Colour (0xff3b3f45)); g.drawRoundedRectangle (r, 5.0f, 1.2f);
    juce::Path arrow; const float ax = (float) w - 16, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 5, ay - 3, ax + 5, ay - 3, ax, ay + 4);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId)); g.fillPath (arrow);
}

// ============================================================ controls

void Knob::TypeSlider::mouseDown (const juce::MouseEvent& e)
{
    if ((e.mods.isAltDown() || e.mods.isCommandDown()) && prm != nullptr)
    {
        prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->getDefaultValue()); prm->endChangeGesture();
        return;
    }
    juce::Slider::mouseDown (e);
}

Knob::Knob (BasserProcessor& p, const juce::String& id, const juce::String& t, juce::Colour accent) : paramID (id), title (t)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 92, 20);
    slider.setMouseDragSensitivity (220);
    slider.prm = p.apvts.getParameter (id);
    slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    slider.setColour (juce::Slider::textBoxBackgroundColourId, Col::well);
    addAndMakeVisible (slider);
    att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, id, slider);
    setHelpText (helpFor (id));
}

void Knob::resized() { slider.setBounds (getLocalBounds().withTrimmedTop (19)); }

void Knob::paint (juce::Graphics& g)
{
    g.setColour (Col::dim);
    g.setFont (font (13.5f, true));
    g.drawFittedText (title.toUpperCase(), getLocalBounds().removeFromTop (19), juce::Justification::centred, 1);
}

Toggle::Toggle (BasserProcessor& p, const juce::String& id, const juce::String& label) : juce::TextButton (label), paramID (id)
{
    setClickingTogglesState (true);
    att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, id, *this);
    setHelpText (helpFor (id));
}

ChoiceRow::ChoiceRow (BasserProcessor& p, const juce::String& id, juce::Colour accent) : paramID (id), prm (p.apvts.getParameter (id))
{
    const ParamDef* d = findParam (id.toRawUTF8());
    if (d != nullptr)
        for (size_t i = 0; i < d->choices.size(); ++i)
        {
            auto* b = buttons.add (new juce::TextButton (juce::String (d->choices[i]).toUpperCase()));
            b->getProperties().set ("accent", (juce::int64) accent.getARGB());
            b->onClick = [this, i] { select ((int) i); };
            addAndMakeVisible (b);
        }
    att = std::make_unique<juce::ParameterAttachment> (*prm, [this] (float v) {
        const int idx = juce::roundToInt (v);
        for (int i = 0; i < buttons.size(); ++i) buttons[i]->setToggleState (i == idx, juce::dontSendNotification);
    });
    att->sendInitialUpdate();
    setHelpText (helpFor (id));
    for (auto* b : buttons) b->setHelpText (helpFor (id));
}

void ChoiceRow::select (int i) { att->setValueAsCompleteGesture ((float) i); }

void ChoiceRow::resized()
{
    const int n = buttons.size();
    if (n == 0) return;
    const float w = (float) getWidth() / (float) n;
    for (int i = 0; i < n; ++i) buttons[i]->setBounds (juce::roundToInt (i * w) + 2, 0, juce::roundToInt (w) - 4, getHeight());
}

ChoiceBox::ChoiceBox (BasserProcessor& p, const juce::String& id) : paramID (id)
{
    if (const ParamDef* d = findParam (id.toRawUTF8()))
        for (size_t i = 0; i < d->choices.size(); ++i) addItem (d->choices[i], (int) i + 1);
    att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, id, *this);
    setHelpText (helpFor (id));
}

void UndoArrowButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    g.setColour (Col::panelHi.brighter (down ? 0.25f : over ? 0.12f : 0.0f));
    g.fillRoundedRectangle (r, 5.0f);
    const auto col = isEnabled() ? (over ? Col::sub : Col::text) : Col::text.withAlpha (0.25f);
    const float cx = r.getCentreX(), cy = r.getCentreY(), u = r.getHeight() * 0.07f;
    juce::Path p;
    p.startNewSubPath (cx - 3.2f * u, cy - 1.6f * u);
    p.lineTo (cx + 1.2f * u, cy - 1.6f * u);
    p.addCentredArc (cx + 1.2f * u, cy + 0.4f * u, 2.0f * u, 2.0f * u, 0.0f, 0.0f, juce::MathConstants<float>::pi, false);
    p.lineTo (cx - 1.0f * u, cy + 2.4f * u);
    juce::Path head;
    head.addTriangle (cx - 4.6f * u, cy - 1.6f * u, cx - 2.6f * u, cy - 3.3f * u, cx - 2.6f * u, cy + 0.1f * u);
    if (isRedo) { const auto flip = juce::AffineTransform::scale (-1.0f, 1.0f, cx, cy); p.applyTransform (flip); head.applyTransform (flip); }
    g.setColour (col);
    g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.fillPath (head);
}

// ============================================================ meters / lock

Meters::Meters (BasserProcessor& p) : proc (p)
{
    in.label = "IN"; out.label = "OUT"; clip.label = "CLIP"; duck.label = "DUCK"; glue.label = "GLUE";
    in.c = Col::dim; out.c = Col::out; clip.c = Col::red; duck.c = Col::sub; glue.c = Col::top;
    clip.gr = duck.gr = glue.gr = true;
    in.setHelpText (helpFor ("inMeter")); out.setHelpText (helpFor ("outMeter"));
    clip.setHelpText (helpFor ("grClip")); duck.setHelpText (helpFor ("grDuck")); glue.setHelpText (helpFor ("grGlue"));
    for (auto* b : { &in, &out, &clip, &duck, &glue }) addAndMakeVisible (b);
}

void Meters::resized()
{
    auto r = getLocalBounds();
    const int w = r.getWidth() / 5;
    for (auto* b : { &in, &out, &clip, &duck, &glue }) b->setBounds (r.removeFromLeft (w).reduced (4, 0));
}

void Meters::paint (juce::Graphics&) {}

void Meters::tick()
{
    auto take = [] (std::atomic<float>& a) { return a.exchange (0.0f); };
    const float i = dbOf (std::max (take (proc.inPeak[0]), take (proc.inPeak[1])));
    const float o = dbOf (std::max (take (proc.outPeak[0]), take (proc.outPeak[1])));
    in.v = std::max (i, in.v - 1.2f); out.v = std::max (o, out.v - 1.2f);
    clip.v = std::max (take (proc.grClip), clip.v * 0.85f);
    duck.v = std::max (take (proc.duckDb), duck.v * 0.85f);
    glue.v = std::max (take (proc.grGlue), glue.v * 0.85f);
    for (auto* b : { &in, &out, &clip, &duck, &glue }) b->repaint();
}

void Meters::Bar::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    auto lab = r.removeFromBottom (18);
    auto val = r.removeFromTop (18);
    g.setColour (Col::dim); g.setFont (font (12.0f, true));
    g.drawText (label, lab, juce::Justification::centred);
    g.setColour (Col::text);
    g.drawText (gr ? juce::String (v, 1) : (v < -99 ? juce::String ("-inf") : juce::String (v, 1)), val, juce::Justification::centred);
    auto bar = r.reduced (std::max (0.0f, r.getWidth() * 0.5f - 9.0f), 2.0f);
    g.setColour (Col::well); g.fillRoundedRectangle (bar, 3.0f);
    float t = gr ? std::sqrt (juce::jlimit (0.0f, 1.0f, v / 24.0f)) : juce::jlimit (0.0f, 1.0f, (v + 48.0f) / 51.0f);
    g.setColour (c);
    if (gr) g.fillRect (bar.withHeight (bar.getHeight() * t).reduced (2, 0));
    else
    {
        g.fillRect (bar.withTop (bar.getBottom() - bar.getHeight() * t).reduced (2, 0));
        if (v > 0) { g.setColour (Col::red); g.fillRect (bar.withHeight (5).reduced (2, 0)); }
    }
}

void LockDisplay::tick()
{
    const float h = proc.trackHz.load(), c = proc.trackConf.load();
    if (std::abs (h - hz) > 0.05f || std::abs (c - conf) > 0.02f) { hz = h; conf = c; repaint(); }
}

void LockDisplay::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Col::well); g.fillRoundedRectangle (r, 6.0f);
    const bool locked = conf > 0.7f;
    auto top = r.removeFromTop (24).reduced (8, 4);
    g.setColour (Col::dim); g.setFont (font (12.0f, true));
    g.drawText ("SUB LOCK", top, juce::Justification::left);
    g.setColour (locked ? Col::sub : Col::dim.withAlpha (0.4f));
    g.fillEllipse (top.removeFromRight (12).withSizeKeepingCentre (11, 11));
    g.setColour (locked ? Col::text : Col::dim);
    g.setFont (font (30.0f, true));
    g.drawText (locked ? juce::String (noteName (hz)) : juce::String ("--"), r.removeFromTop (r.getHeight() * 0.6f), juce::Justification::centred);
    g.setFont (font (14.0f));
    g.setColour (Col::dim);
    g.drawText (locked ? juce::String (hz, 1) + " Hz" : juce::String ("no pitch"), r, juce::Justification::centred);
}

// ============================================================ Listen panel

ListenPanel::ListenPanel (BasserProcessor& p) : proc (p)
{
    int id = 1;
    for (auto& t : targets()) targetBox.addItem (t.name, id++);
    targetBox.setSelectedId (proc.getTarget() + 1, juce::dontSendNotification);
    targetBox.onChange = [this] { proc.setTarget (targetBox.getSelectedId() - 1); };
    targetBox.setHelpText (helpFor ("target"));
    listenBtn.getProperties().set ("accent", (juce::int64) Col::sub.getARGB());
    fixBtn.getProperties().set ("accent", (juce::int64) Col::warn.getARGB());
    listenBtn.onClick = [this] {
        if (proc.getListenState() == BasserProcessor::ListenState::Listening) proc.stopListening(); else proc.startListening(); };
    fixBtn.onClick = [this] { proc.fix(); };
    listenBtn.setHelpText (helpFor ("listen")); fixBtn.setHelpText (helpFor ("fix")); tipList.setHelpText (helpFor ("tips"));
    for (juce::Component* c : std::initializer_list<juce::Component*> { &targetBox, &listenBtn, &fixBtn, &tipList }) addAndMakeVisible (c);
}

void ListenPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Col::panel); g.fillRoundedRectangle (r, 8.0f);
    g.setColour (Col::sub); g.setFont (font (22.0f, true));
    g.drawText ("LISTEN", r.reduced (14, 8).removeFromTop (28), juce::Justification::left);
    g.setColour (Col::dim); g.setFont (font (13.0f, true));
    g.drawText ("REFERENCE", juce::Rectangle<int> (14, 44, 200, 18), juce::Justification::left);
    if (proc.getListenState() == BasserProcessor::ListenState::Listening)
    {
        auto bar = listenBtn.getBounds().toFloat().translated (0, (float) listenBtn.getHeight() + 6).withHeight (6);
        g.setColour (Col::well); g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (Col::sub); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * proc.listenProgress()), 3.0f);
    }
}

void ListenPanel::resized()
{
    auto r = getLocalBounds().reduced (14, 0);
    targetBox.setBounds (r.getX(), 64, r.getWidth(), 34);
    listenBtn.setBounds (r.getX(), 110, (r.getWidth() - 10) / 2, 40);
    fixBtn.setBounds (listenBtn.getRight() + 10, 110, r.getRight() - listenBtn.getRight() - 10, 40);
    tipList.setBounds (r.getX(), 166, r.getWidth(), getHeight() - 180);
}

void ListenPanel::tick()
{
    const auto st = proc.getListenState();
    const bool listening = st == BasserProcessor::ListenState::Listening, fixing = st == BasserProcessor::ListenState::Fixing;
    listenBtn.setButtonText (listening ? "STOP" : "LISTEN");
    listenBtn.setToggleState (listening, juce::dontSendNotification);
    fixBtn.setEnabled (st == BasserProcessor::ListenState::Analysed);
    fixBtn.setButtonText (fixing ? "FIXING..." : "FIX");
    if (targetBox.getSelectedId() != proc.getTarget() + 1) targetBox.setSelectedId (proc.getTarget() + 1, juce::dontSendNotification);
    const auto summary = proc.getFixSummary();
    if (listening) repaint();
    if (st != lastState || summary != lastSummary || proc.getTarget() != lastTarget)
    {
        lastState = st; lastSummary = summary; lastTarget = proc.getTarget();
        tipList.tips = proc.getTips();
        tipList.summary = summary;
        tipList.status = listening ? "Listening... play your bass. Silence is skipped; click STOP to analyse early."
                       : fixing ? "Working out the settings and checking them on your recording..."
                       : st == BasserProcessor::ListenState::Idle ? "Pick a reference, then click LISTEN and play your bass for about 8 seconds." : "";
        tipList.repaint(); repaint();
    }
}

void ListenPanel::TipList::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Col::well); g.fillRoundedRectangle (r, 6.0f);
    r = r.reduced (10, 8);
    g.setFont (font (14.5f));
    auto para = [&] (const juce::String& text, juce::Colour dot, juce::Colour c) {
        juce::AttributedString as; as.append (text, font (14.5f), c); as.setWordWrap (juce::AttributedString::byWord);
        juce::TextLayout tl; tl.createLayout (as, r.getWidth() - 18);
        const float h = tl.getHeight();
        if (r.getHeight() < h) return;
        auto row = r.removeFromTop (h);
        if (! dot.isTransparent()) { g.setColour (dot); g.fillEllipse (row.getX(), row.getY() + 5, 8, 8); }
        tl.draw (g, row.withTrimmedLeft (18));
        r.removeFromTop (9);
    };
    if (status.isNotEmpty()) para (status, juce::Colours::transparentBlack, Col::dim);
    if (summary.isNotEmpty()) para (summary, Col::warn, Col::text);
    for (auto& t : tips) para (t.text, t.ok ? Col::ok : Col::warn, Col::text);
}

// ============================================================ Content

Content::Content (BasserProcessor& p)
    : proc (p),
      bypass (p, "bypass", "BYPASS"),
      listen (p),
      mFlavour (p, "flavour", Col::sub), mDrive (p, "driveType", Col::body),
      mSub (p, "subLevel", "Sub", Col::sub), mRebuild (p, "rebuild", "Rebuild", Col::sub), mHarm (p, "harmonics", "Harmonics", Col::sub),
      mSteady (p, "steady", "Steady", Col::sub), mSubWidth (p, "subWidth", "Width", Col::sub), mGate (p, "gate", "Gate", Col::sub),
      mDriveAmt (p, "drive", "Drive", Col::body), mBody (p, "midLevel", "Body", Col::body), mSquash (p, "squash", "Squash", Col::body),
      mFizz (p, "topTone", "Fizz", Col::top), mTop (p, "topLevel", "Top", Col::top),
      mGlue (p, "glue", "Glue", Col::out), mClip (p, "clip", "Clip Drive", Col::out), mOut (p, "outGain", "Output", Col::out),
      lock (p), meters (p),
      aInGain (p, "inGain", "Input", Col::out), aXSub (p, "xSub", "Sub Split", Col::sub), aXTop (p, "xTop", "Top Split", Col::top),
      aSub (p, "subLevel", "Sub", Col::sub), aSubWidth (p, "subWidth", "Width", Col::sub), aRebuild (p, "rebuild", "Rebuild", Col::sub),
      aHarm (p, "harmonics", "Harmonics", Col::sub), aSteady (p, "steady", "Steady", Col::sub), aGate (p, "gate", "Gate", Col::sub),
      aDuck (p, "duck", "Duck", Col::sub), aDuckRel (p, "duckRelease", "Duck Rel", Col::sub),
      aBody (p, "midLevel", "Body", Col::body), aDrive (p, "drive", "Drive", Col::body), aDriveTone (p, "driveTone", "Drive Tone", Col::body),
      aDriveMix (p, "driveMix", "Drive Mix", Col::body), aSquash (p, "squash", "Squash", Col::body), aBodyWidth (p, "midWidth", "Width", Col::body),
      aTop (p, "topLevel", "Top", Col::top), aFizz (p, "topTone", "Fizz", Col::top),
      aGlue (p, "glue", "Glue", Col::out), aClip (p, "clip", "Clip Drive", Col::out), aCeiling (p, "ceiling", "Ceiling", Col::out),
      aKnee (p, "knee", "Softness", Col::out), aMix (p, "mix", "Dry/Wet", Col::out), aOut (p, "outGain", "Output", Col::out),
      aFlavour (p, "flavour"), aDuckTarget (p, "duckTarget"), aDriveType (p, "driveType"),
      aClipOn (p, "clipOn", "CLIP ON")
{
    setLookAndFeel (&lnf);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &logo, &presetPrev, &presetNext, &presetName, &helpBtn, &pageMain, &pageAdv,
                                                                       &undoBtn, &redoBtn, &bypass, &mainPage, &advPage })
        addAndMakeVisible (c);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &listen, &mFlavour, &mDrive, &mSub, &mRebuild, &mHarm, &mSteady, &mSubWidth, &mGate,
                                                                       &mDriveAmt, &mBody, &mSquash, &mFizz, &mTop, &mGlue, &mClip, &mOut, &lock, &meters })
        mainPage.addAndMakeVisible (c);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &aInGain, &aXSub, &aXTop, &aSub, &aSubWidth, &aRebuild, &aHarm, &aSteady, &aGate,
                                                                       &aDuck, &aDuckRel, &aBody, &aDrive, &aDriveTone, &aDriveMix, &aSquash, &aBodyWidth,
                                                                       &aTop, &aFizz, &aGlue, &aClip, &aCeiling, &aKnee, &aMix, &aOut,
                                                                       &aFlavour, &aDuckTarget, &aDriveType, &aClipOn })
        advPage.addAndMakeVisible (c);
    mainPage.setInterceptsMouseClicks (false, true);
    advPage.setInterceptsMouseClicks (false, true);
    aClipOn.getProperties().set ("accent", (juce::int64) Col::out.getARGB());
    bypass.getProperties().set ("accent", (juce::int64) Col::warn.getARGB());
    for (auto* b : { &pageMain, &pageAdv }) b->getProperties().set ("accent", (juce::int64) Col::text.getARGB());

    logo.onClick = [this] { showSettingsMenu(); };
    presetName.onClick = [this] { showPresetMenu(); };
    presetPrev.onClick = [this] { stepPreset (-1); };
    presetNext.onClick = [this] { stepPreset (1); };
    undoBtn.onClick = [this] { proc.undo(); };
    redoBtn.onClick = [this] { proc.redo(); };
    helpBtn.setClickingTogglesState (true);
    helpBtn.onClick = [this] { setHelp (helpBtn.getToggleState()); };
    pageMain.onClick = [this] { showPage (0); };
    pageAdv.onClick = [this] { showPage (1); };

    logo.setHelpText (helpFor ("logo")); presetName.setHelpText (helpFor ("preset")); presetPrev.setHelpText (helpFor ("preset"));
    presetNext.setHelpText (helpFor ("preset")); helpBtn.setHelpText (helpFor ("help")); undoBtn.setHelpText (helpFor ("undo"));
    redoBtn.setHelpText (helpFor ("redo")); pageMain.setHelpText (helpFor ("pageMain")); pageAdv.setHelpText (helpFor ("pageAdv"));
    lock.setHelpText (helpFor ("lock"));

    addMouseListener (this, true); // every press marks the next change as the user's (undo steps)
    refreshUserPresets();
    setHelp (GlobalSettings::get().getBool ("helpOn", true));
    setSize (W, H);
    showPage (proc.uiPage.load());
    startTimerHz (30);
}

Content::~Content() { stopTimer(); removeMouseListener (this); tips.reset(); setLookAndFeel (nullptr); }

void Content::showPage (int pg)
{
    page = juce::jlimit (0, 1, pg);
    proc.uiPage.store (page);
    mainPage.setVisible (page == 0);
    advPage.setVisible (page == 1);
    pageMain.setToggleState (page == 0, juce::dontSendNotification);
    pageAdv.setToggleState (page == 1, juce::dontSendNotification);
    repaint();
}

void Content::setHelp (bool on)
{
    helpBtn.setToggleState (on, juce::dontSendNotification);
    GlobalSettings::get().set ("helpOn", on);
    if (on && tips == nullptr) { tips = std::make_unique<juce::TooltipWindow> (this, 450); tips->setLookAndFeel (&lnf); }
    if (! on) tips.reset();
    // TooltipWindow reads SettableTooltipClient::getTooltip(), not the help text: mirror it
    std::function<void (juce::Component*)> apply = [&] (juce::Component* c) {
        if (auto* tc = dynamic_cast<juce::SettableTooltipClient*> (c))
        {
            auto t = c->getHelpText();
            if (t.isEmpty() && c->getParentComponent() != nullptr) t = c->getParentComponent()->getHelpText(); // knob sliders, choice buttons
            tc->setTooltip (on ? t : juce::String());
        }
        for (auto* ch : c->getChildren()) apply (ch);
    };
    for (auto* c : getChildren()) apply (c);
}

std::vector<Knob*> Content::getKnobs()
{
    return { &mSub, &mRebuild, &mHarm, &mSteady, &mSubWidth, &mGate, &mDriveAmt, &mBody, &mSquash, &mFizz, &mTop, &mGlue, &mClip, &mOut,
             &aInGain, &aXSub, &aXTop, &aSub, &aSubWidth, &aRebuild, &aHarm, &aSteady, &aGate, &aDuck, &aDuckRel, &aBody, &aDrive, &aDriveTone,
             &aDriveMix, &aSquash, &aBodyWidth, &aTop, &aFizz, &aGlue, &aClip, &aCeiling, &aKnee, &aMix, &aOut };
}

std::vector<juce::Button*> Content::getButtons()
{
    std::vector<juce::Button*> v { &bypass, &helpBtn, &presetPrev, &presetNext, &undoBtn, &redoBtn, &listen.listenBtn, &listen.fixBtn, &aClipOn };
    for (auto* b : mFlavour.buttons) v.push_back (b);
    for (auto* b : mDrive.buttons) v.push_back (b);
    v.push_back (&pageMain); v.push_back (&pageAdv); // page buttons last: click storms sweep a page before switching
    return v;
}

juce::Component* Content::findByParam (const juce::String& id, int pg)
{
    for (auto* k : getKnobs())
        if (k->paramID == id && (pg < 0 || k->getParentComponent() == (pg == 0 ? &mainPage : &advPage))) return &k->getSlider();
    if (id == "bypass") return &bypass;
    if (id == "clipOn") return &aClipOn;
    return nullptr;
}

void Content::paintPanel (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& name, juce::Colour c)
{
    g.setColour (Col::panel); g.fillRoundedRectangle (r.toFloat(), 8.0f);
    g.setColour (c); g.fillRoundedRectangle (r.toFloat().withWidth (4.0f).reduced (0, 10), 2.0f);
    g.setFont (font (20.0f, true));
    g.drawText (name, r.reduced (16, 8).removeFromTop (26), juce::Justification::left);
}

void Content::paint (juce::Graphics& g)
{
    g.fillAll (Col::bg);
    g.setColour (Col::panel); g.fillRect (0, 0, W, 56);
    if (page == 0)
    {
        paintPanel (g, rSub, "SUB", Col::sub);
        paintPanel (g, rBody, "BODY + TOP", Col::body);
        paintPanel (g, rOut, "OUTPUT", Col::out);
        g.setColour (Col::dim); g.setFont (font (12.0f, true));
        g.drawText ("HARMONICS TYPE", mFlavour.getBounds().translated (0, -18).withHeight (16), juce::Justification::left);
        g.drawText ("DRIVE TYPE (BODY ONLY)", mDrive.getBounds().translated (0, -18).withHeight (16), juce::Justification::left);
    }
    else
    {
        paintPanel (g, rASplit, "INPUT", Col::text);
        paintPanel (g, rASub, "SUB", Col::sub);
        paintPanel (g, rABody, "BODY", Col::body);
        paintPanel (g, rATop, "TOP", Col::top);
        paintPanel (g, rAOut, "OUTPUT", Col::out);
        g.setColour (Col::dim); g.setFont (font (12.0f, true));
        for (juce::Component* c : std::initializer_list<juce::Component*> { &aFlavour, &aDuckTarget, &aDriveType })
            g.drawText (helpFor (static_cast<ChoiceBox*> (c)->paramID).upToFirstOccurrenceOf (":", false, false).toUpperCase(),
                        c->getBounds().translated (0, -17).withHeight (16), juce::Justification::left);
    }
}

void Content::layoutGrid (juce::Rectangle<int> area, std::initializer_list<juce::Component*> items, int cols, int kw, int kh)
{
    int i = 0;
    const int gap = cols > 1 ? (area.getWidth() - cols * kw) / (cols - 1) : 0;
    for (auto* c : items)
    {
        c->setBounds (area.getX() + (i % cols) * (kw + gap), area.getY() + (i / cols) * (kh + 8), kw, kh);
        ++i;
    }
}

void Content::resized()
{
    logo.setBounds (12, 10, 110, 36);
    presetPrev.setBounds (136, 10, 34, 36);
    presetName.setBounds (174, 10, 300, 36);
    presetNext.setBounds (478, 10, 34, 36);
    undoBtn.setBounds (524, 10, 40, 36);
    redoBtn.setBounds (566, 10, 40, 36);
    pageMain.setBounds (640, 10, 110, 36);
    pageAdv.setBounds (754, 10, 130, 36);
    bypass.setBounds (W - 160, 10, 96, 36);
    helpBtn.setBounds (W - 56, 10, 44, 36);
    mainPage.setBounds (0, 0, W, H);
    advPage.setBounds (0, 0, W, H);

    const int kw = 100, kh = 112;
    // ---------------- main page
    listen.setBounds (12, 66, 360, H - 78);
    const int x0 = 384, x1 = W - 12;
    rSub = { x0, 66, x1 - x0, 250 };
    rBody = { x0, 324, x1 - x0, 204 };
    rOut = { x0, 536, x1 - x0, H - 12 - 536 };
    mFlavour.setBounds (rSub.getX() + 16, rSub.getY() + 58, 520, 32);
    layoutGrid ({ rSub.getX() + 16, rSub.getY() + 106, 640, kh }, { &mSub, &mRebuild, &mHarm, &mSteady, &mSubWidth, &mGate }, 6, kw, kh);
    lock.setBounds (rSub.getRight() - 136, rSub.getY() + 40, 120, 116);
    mDrive.setBounds (rBody.getX() + 16, rBody.getY() + 58, 640, 32);
    layoutGrid ({ rBody.getX() + 16, rBody.getY() + 94, rBody.getWidth() - 32, 104 }, { &mDriveAmt, &mBody, &mSquash, &mFizz, &mTop }, 5, kw, 104);
    layoutGrid ({ rOut.getX() + 16, rOut.getY() + 40, 360, 120 }, { &mGlue, &mClip, &mOut }, 3, kw, 120);
    meters.setBounds (rOut.getRight() - 330, rOut.getY() + 12, 314, rOut.getHeight() - 24);

    // ---------------- advanced page
    const int ay = 66, ah = H - 78;
    rASplit = { 12, ay, 132, ah };
    rASub = { 152, ay, 450, ah };
    rABody = { 610, ay, 236, ah };
    rATop = { 854, ay, 116, ah };
    rAOut = { 978, ay, W - 12 - 978, ah };
    layoutGrid ({ rASplit.getX() + 16, ay + 44, kw, ah }, { &aInGain, &aXSub, &aXTop }, 1, kw, kh);
    aFlavour.setBounds (rASub.getX() + 16, ay + 62, 200, 32);
    aDuckTarget.setBounds (rASub.getX() + 232, ay + 62, 202, 32);
    layoutGrid ({ rASub.getX() + 16, ay + 110, rASub.getWidth() - 32, ah }, { &aSub, &aSubWidth, &aRebuild, &aHarm, &aSteady, &aGate, &aDuck, &aDuckRel }, 4, kw, kh);
    aDriveType.setBounds (rABody.getX() + 16, ay + 62, rABody.getWidth() - 32, 32);
    layoutGrid ({ rABody.getX() + 16, ay + 110, rABody.getWidth() - 32, ah }, { &aBody, &aDrive, &aDriveTone, &aDriveMix, &aSquash, &aBodyWidth }, 2, kw, kh);
    layoutGrid ({ rATop.getX() + 8, ay + 110, kw, ah }, { &aTop, &aFizz }, 1, kw, kh);
    aClipOn.setBounds (rAOut.getX() + 16, ay + 62, rAOut.getWidth() - 32, 32);
    layoutGrid ({ rAOut.getX() + 8, ay + 110, rAOut.getWidth() - 16, ah }, { &aGlue, &aClip, &aCeiling, &aKnee, &aMix, &aOut }, 2, kw, kh);
}

void Content::timerCallback()
{
    meters.tick(); lock.tick(); listen.tick();
    const auto pn = proc.getPresetName();
    if (presetName.getButtonText() != pn) presetName.setButtonText (pn);
    undoBtn.setEnabled (proc.canUndo());
    redoBtn.setEnabled (proc.canRedo());
    auto val = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const bool driveOff = val ("driveType") < 0.5f, clipOff = val ("clipOn") < 0.5f, clean = val ("flavour") < 0.5f;
    for (auto* k : { &mDriveAmt, &aDrive, &aDriveTone, &aDriveMix }) k->setDimmed (driveOff);
    for (auto* k : { &mClip, &aClip, &aCeiling, &aKnee }) k->setDimmed (clipOff);
    for (auto* k : { &mHarm, &aHarm }) k->setDimmed (clean);
    aDuckRel.setDimmed (val ("duck") < 0.05f);
}

// ---------------------------------------------------------------- menus

void Content::showSettingsMenu()
{
    juce::PopupMenu m;
    m.addItem (502, "Help tips on hover", true, tips != nullptr);
    m.addSeparator();
    m.addItem (601, "Save current size as default");
    m.addItem (602, "Reset size to default");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&logo),
                     [sp = juce::Component::SafePointer<Content> (this)] (int r) { if (sp != nullptr) sp->handleSettings (r); });
}

void Content::handleSettings (int r)
{
    auto& s = GlobalSettings::get();
    if (r == 502) setHelp (tips == nullptr);
    else if (r == 601) { if (auto* ed = findParentComponentOfClass<BasserEditor>()) s.set ("defaultScale", ed->getScale()); }
    else if (r == 602) { s.set ("defaultScale", 0.85); if (onSizeRequest) onSizeRequest(); }
}

void Content::refreshUserPresets()
{
    userPresets.clear();
    auto dir = GlobalSettings::presetFolder();
    if (dir.isDirectory())
        for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.basserpreset")) userPresets.add (f);
    struct Cmp { static int compareElements (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()); } } cmp;
    userPresets.sort (cmp);
}

void Content::showPresetMenu()
{
    refreshUserPresets();
    juce::PopupMenu m;
    const auto& fp = factoryPresets();
    juce::StringArray styles;
    for (auto& p : fp) styles.addIfNotAlreadyThere (p.style);
    const auto cur = proc.getPresetName();
    for (auto& st : styles)
    {
        juce::PopupMenu sub;
        for (int i = 0; i < (int) fp.size(); ++i)
            if (st == fp[(size_t) i].style) sub.addItem (1000 + i, fp[(size_t) i].name, true, cur == fp[(size_t) i].name);
        m.addSubMenu (st, sub);
    }
    juce::PopupMenu user;
    for (int i = 0; i < userPresets.size(); ++i) user.addItem (2000 + i, userPresets[i].getFileNameWithoutExtension(), true, cur == userPresets[i].getFileNameWithoutExtension());
    if (userPresets.isEmpty()) user.addItem (-1, "(none saved yet)", false);
    m.addSubMenu ("User", user);
    m.addSeparator();
    m.addItem (3001, "Save preset...");
    m.addItem (3002, "Open preset folder");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetName),
                     [sp = juce::Component::SafePointer<Content> (this)] (int r) { if (sp != nullptr) sp->handlePreset (r); });
}

void Content::handlePreset (int r)
{
    if (r >= 1000 && r < 2000) { proc.loadFactoryPreset (r - 1000); presetIndexForStep = r - 1000; }
    else if (r >= 2000 && r < 3000 && r - 2000 < userPresets.size()) { proc.loadUserPreset (userPresets[r - 2000]); presetIndexForStep = (int) factoryPresets().size() + r - 2000; }
    else if (r == 3001) askSavePreset();
    else if (r == 3002) { GlobalSettings::presetFolder().createDirectory(); GlobalSettings::presetFolder().startAsProcess(); }
}

void Content::stepPreset (int delta)
{
    refreshUserPresets();
    const int nf = (int) factoryPresets().size(), total = nf + userPresets.size();
    presetIndexForStep = ((presetIndexForStep + delta) % total + total) % total;
    if (presetIndexForStep < nf) proc.loadFactoryPreset (presetIndexForStep);
    else proc.loadUserPreset (userPresets[presetIndexForStep - nf]);
}

void Content::askSavePreset()
{
    saveDialog = std::make_unique<juce::AlertWindow> ("Save preset", "Name for this preset:", juce::MessageBoxIconType::NoIcon, this);
    saveDialog->setLookAndFeel (&lnf);
    saveDialog->addTextEditor ("name", proc.getPresetName());
    saveDialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    saveDialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    saveDialog->enterModalState (true, juce::ModalCallbackFunction::create ([sp = juce::Component::SafePointer<Content> (this)] (int r) {
        if (sp == nullptr || sp->saveDialog == nullptr) return;
        if (r == 1) sp->proc.saveUserPreset (sp->saveDialog->getTextEditorContents ("name"));
        sp->saveDialog.reset();
    }), false);
}

// ============================================================ Editor

BasserEditor::BasserEditor (BasserProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    using C = bsr::ui::Content;
    float s = proc.uiScale.load(); // read before anything can resize us
    if (! (s > 0.3f && s < 3.0f)) s = (float) GlobalSettings::get().getDouble ("defaultScale", 0.85);
    scale = juce::jlimit (0.55f, 2.0f, s);

    content = std::make_unique<C> (p);
    addAndMakeVisible (*content);
    content->onSizeRequest = [this] {
        const float ns = (float) GlobalSettings::get().getDouble ("defaultScale", 0.85);
        setSize (juce::roundToInt (C::W * ns), juce::roundToInt (C::H * ns));
    };
    constrainer.setFixedAspectRatio ((double) C::W / C::H);
    constrainer.setSizeLimits (juce::roundToInt (C::W * 0.55f), juce::roundToInt (C::H * 0.55f), C::W * 2, C::H * 2);
    setConstrainer (&constrainer);
    setResizable (true, true);
    setSize (juce::roundToInt (C::W * scale), juce::roundToInt (C::H * scale));
    setWantsKeyboardFocus (true);
    initialising = false;
    resized();
}

BasserEditor::~BasserEditor() { content.reset(); }

void BasserEditor::resized()
{
    using C = bsr::ui::Content;
    if (content == nullptr) return;
    const float s = (float) getWidth() / (float) C::W;
    content->setBounds (0, 0, C::W, C::H);
    content->setTransform (juce::AffineTransform::scale (s));
    if (! initialising) { scale = s; proc.uiScale.store (s); }
}

bool BasserEditor::keyPressed (const juce::KeyPress& k)
{
    if (! k.getModifiers().isCommandDown()) return false;
    const int c = k.getKeyCode();
    if ((c == 'Z' || c == 'z') && k.getModifiers().isShiftDown()) { proc.redo(); return true; }
    if (c == 'Z' || c == 'z') { proc.undo(); return true; }
    if (c == 'Y' || c == 'y') { proc.redo(); return true; }
    return false;
}
