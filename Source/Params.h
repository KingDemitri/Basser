// JUCE side of the parameter table: value text, parsing and help for UI-only controls.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "ParamTable.h"

namespace bsr {

inline juce::String valueText (const ParamDef& d, float v)
{
    if (d.isChoice) { const int i = juce::jlimit (0, (int) d.choices.size() - 1, juce::roundToInt (v)); return d.choices[(size_t) i]; }
    switch (d.unit)
    {
        case Unit::Db:      return (v > 0.04f ? "+" : "") + juce::String (v, 1) + " dB";
        case Unit::Hz:      return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.0f, v < 10000.0f ? 2 : 1) + " kHz";
        case Unit::Percent: return juce::String (juce::roundToInt (v)) + " %";
        case Unit::Bipolar: return std::abs (v) < 0.5f ? juce::String ("0") : (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v));
        case Unit::Ms:      return juce::String (juce::roundToInt (v)) + " ms";
        case Unit::None:    break;
    }
    return juce::String (v, 2);
}

inline float parseValue (const ParamDef& d, const juce::String& s)
{
    auto t = s.trim().toLowerCase();
    if (d.isChoice)
    {
        for (size_t i = 0; i < d.choices.size(); ++i) if (t == juce::String (d.choices[i]).toLowerCase()) return (float) i;
        return (float) t.getIntValue();
    }
    float v = t.retainCharacters ("0123456789.-").getFloatValue();
    if (d.unit == Unit::Hz && (t.endsWith ("k") || t.endsWith ("khz"))) v *= 1000.0f;
    return juce::jlimit (d.min, d.max, v);
}

inline juce::String helpFor (const juce::String& id)
{
    for (auto& d : paramTable()) if (id == d.id) return d.help;
    if (id == "bypass") return "Bypass: hear the input with Basser switched off (still in time with everything else).";
    if (id == "help") return "Help: hover over anything to see what it does. Click again to turn the tips off.";
    if (id == "preset") return "Presets: click for the factory presets (sorted by style) and your own. The arrows step through them.";
    if (id == "logo") return "Settings: default window size and help tips.";
    if (id == "undo") return "Undo (Ctrl+Z): step back one change.";
    if (id == "redo") return "Redo (Ctrl+Shift+Z or Ctrl+Y): step forward again.";
    if (id == "pageMain") return "Main page: Listen, and the controls that matter most.";
    if (id == "pageAdv") return "Advanced page: every control, grouped by band.";
    if (id == "target") return "Reference: which of your reference tracks Listen and Fix compare against. General is a middle ground. Each one was measured from the track (sub width, how steady the sub is, how loud the body and top are against it).";
    if (id == "listen") return "Listen: play your bass (FL playing, or a loop). Basser records about 8 seconds of it, then measures it against the reference and lists what is off. Silence is skipped.";
    if (id == "fix") return "Fix: sets Basser so your bass matches the reference: Input, Sub Width, Harmonics type, Rebuild, Steady or Sub Gate, Body and Top. It checks the result by running the recording through Basser, and keeps the output at your input's loudness. One undo step.";
    if (id == "tips") return "What Listen found. Green = already close to the reference. Orange = something Fix will change (or a suggestion).";
    if (id == "lock") return "Sub lock: the note Basser hears in your sub, and whether Rebuild and Harmonics are locked to it (green). Grey = no clear pitch, so your own sub passes through.";
    if (id == "inMeter") return "Input level (before Input).";
    if (id == "outMeter") return "Output level.";
    if (id == "grClip") return "How much the clipper is cutting (dB).";
    if (id == "grDuck") return "How much the kick is ducking the sub (dB). Needs the kick on Basser's sidechain input.";
    if (id == "grGlue") return "How much Glue is compressing (dB).";
    return {};
}

} // namespace bsr
