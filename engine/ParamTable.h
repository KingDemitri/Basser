// One table for every parameter: layout, engine mapping, help text. No JUCE dependency, so the offline
// renderer and the plugin share it. Choice parameters store their index; on/off parameters are 2-choice
// ("Off", "On") so hosts can't leave them at in-between raw values.
#pragma once
#include "BasserEngine.h"
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace bsr {

enum class Unit { Db, Hz, Percent, Bipolar, Ms, None };

struct ParamDef
{
    const char* id;
    const char* name;
    bool isChoice;
    float min, max, def, skewCentre, step;
    Unit unit;
    std::vector<const char*> choices;
    void (*apply) (Params&, float);
    const char* help;
};

inline const std::vector<ParamDef>& paramTable()
{
    static const std::vector<ParamDef> t = {
        { "inGain", "Input", false, -24, 24, 0, 0, 0.1f, Unit::Db, {}, [] (Params& p, float v) { p.inDb = v; },
          "Input: level into Basser. Listen tells you if the bass is too hot or too quiet; Fix sets this for you." },
        { "xSub", "Sub Split", false, 40, 250, 110, 100, 1, Unit::Hz, {}, [] (Params& p, float v) { p.xSub = v; },
          "Sub Split: where the sub band ends and the body begins. Everything below is the sub section (mono, rebuilt, steadied). 100-120 Hz suits most basses; lower it for high 808s." },
        { "xTop", "Top Split", false, 800, 10000, 3000, 3000, 1, Unit::Hz, {}, [] (Params& p, float v) { p.xTop = v; },
          "Top Split: where the body band ends and the top (fizz) band begins." },

        { "subLevel", "Sub", false, -24, 12, 0, 0, 0.1f, Unit::Db, {}, [] (Params& p, float v) { p.subDb = v; },
          "Sub: level of the whole sub section (the rebuilt sine plus its harmonics). In all five reference tracks the sub was the loudest part of the song." },
        { "subWidth", "Sub Width", false, 0, 100, 0, 0, 1, Unit::Percent, {}, [] (Params& p, float v) { p.subWidth = v / 100.0; },
          "Sub Width: 0% = the sub is fully mono, like four of the five references. Raise it for a low end with some stereo, like Noah B's (about 25%)." },
        { "rebuild", "Rebuild", false, 0, 100, 0, 0, 1, Unit::Percent, {}, [] (Params& p, float v) { p.rebuild = v / 100.0; },
          "Rebuild: follows the pitch of your bass and replaces the sub with a clean sine locked to it (same phase, same level). 100% = only the clean sine, like the Imaabs and B E N N subs. Muddy or wobbly subs come out steady." },
        { "flavour", "Harmonics Type", true, 0, 4, 0, 0, 1, Unit::None, { "Clean", "Light", "Odd", "Even", "Full" },
          [] (Params& p, float v) { p.flavour = (Flavour) (int) std::lround (v); },
          "Harmonics Type: which overtones get added on top of the sub, so it still shows on phones and laptops. Clean = none (Imaabs). Light = a touch (B E N N). Odd = square-ish, hollow and hard (Dirty K remix). Even = warm, tube-like (Intersecta). Full = rich and saw-like (Noah B). Each one was measured from that track." },
        { "harmonics", "Harmonics", false, 0, 200, 100, 0, 1, Unit::Percent, {}, [] (Params& p, float v) { p.harm = v / 100.0; },
          "Harmonics: how loud the added overtones are. 100% = the level measured in the reference track; 200% is 6 dB more." },
        { "steady", "Steady", false, 0, 100, 0, 0, 1, Unit::Percent, {}, [] (Params& p, float v) { p.steady = v / 100.0; },
          "Steady: evens out the sub's level so every note hits the same weight. The Imaabs sub barely moves (1.7 dB); this gets you there." },
        { "gate", "Sub Gate", false, 0, 100, 0, 0, 1, Unit::Percent, {}, [] (Params& p, float v) { p.gate = v / 100.0; },
          "Sub Gate: cuts the sub's quiet tails between notes, so each hit is clean and the kick gets space. Intersecta's sub drops by about 27 dB between hits. Higher = cuts sooner." },
        { "duck", "Duck", false, 0, 30, 0, 0, 0.1f, Unit::Db, {}, [] (Params& p, float v) { p.duckDb = v; },
          "Duck: turns the sub down while your kick plays. In FL, route the kick's mixer track into Basser's sidechain input (right-click the arrow on the routing panel > Sidechain to this track). Nothing happens without a sidechain." },
        { "duckRelease", "Duck Release", false, 20, 600, 120, 150, 1, Unit::Ms, {}, [] (Params& p, float v) { p.duckRelMs = v; },
          "Duck Release: how fast the sub comes back after the kick." },
        { "duckTarget", "Duck Target", true, 0, 2, 0, 0, 1, Unit::None, { "Sub", "Sub and Body", "Everything" },
          [] (Params& p, float v) { p.duckTarget = (DuckTarget) (int) std::lround (v); },
          "Duck Target: what the kick ducks: only the sub, the sub and the body, or the whole bass." },

        { "midLevel", "Body", false, -24, 12, 0, 0, 0.1f, Unit::Db, {}, [] (Params& p, float v) { p.midDb = v; },
          "Body: level of the middle band (between the two splits), where the character lives. B E N N keeps it low; most of the others keep it about 10 dB under the sub." },
        { "driveType", "Drive Type", true, 0, 6, 0, 0, 1, Unit::None, { "Off", "Warm", "Tube", "Clip", "Fold", "Fuzz", "Rectify" },
          [] (Params& p, float v) { p.driveType = (DriveType) (int) std::lround (v); },
          "Drive Type: the distortion on the body band only (the sub stays clean). Warm = soft saturation. Tube = warm and thick (even harmonics). Clip = hard and loud. Fold = metallic, growly. Fuzz = broken, asymmetric. Rectify = adds an octave up, hollow and nasal." },
        { "drive", "Drive", false, 0, 36, 12, 0, 0.1f, Unit::Db, {}, [] (Params& p, float v) { p.driveDb = v; },
          "Drive: how hard the body band is pushed into the distortion. The level is kept roughly the same as you turn it, so you hear the character, not just loudness." },
        { "driveTone", "Drive Tone", false, -100, 100, 0, 0, 1, Unit::Bipolar, {}, [] (Params& p, float v) { p.driveTone = v / 100.0; },
          "Drive Tone: which part of the body gets distorted hardest. Left = the low body (thicker, rounder), right = the upper body (more bite and growl). The overall tone is put back afterwards." },
        { "driveMix", "Drive Mix", false, 0, 100, 100, 0, 1, Unit::Percent, {}, [] (Params& p, float v) { p.driveMix = v / 100.0; },
          "Drive Mix: blends the distorted body with the clean body (parallel distortion)." },
        { "squash", "Squash", false, 0, 100, 0, 0, 1, Unit::Percent, {}, [] (Params& p, float v) { p.squash = v / 100.0; },
          "Squash: OTT-style compression on the body and top: loud parts pulled down, quiet details pulled up. Makes a bass dense and in-your-face. Never touches the sub." },
        { "midWidth", "Body Width", false, 0, 200, 100, 0, 1, Unit::Percent, {}, [] (Params& p, float v) { p.midWidth = v / 100.0; },
          "Body Width: stereo width of the body band. 100% = as it comes in, 0% = mono, 200% = extra wide." },

        { "topLevel", "Top", false, -24, 12, 0, 0, 0.1f, Unit::Db, {}, [] (Params& p, float v) { p.topDb = v; },
          "Top: level of the top band (above the Top Split): the fizz and air." },
        { "topTone", "Fizz", false, -100, 100, 0, 0, 1, Unit::Bipolar, {}, [] (Params& p, float v) { p.topTone = v / 100.0; },
          "Fizz: left tames harsh fizz (compresses and softens the top), right excites it (brighter, more grit on the edges)." },

        { "glue", "Glue", false, 0, 100, 0, 0, 1, Unit::Percent, {}, [] (Params& p, float v) { p.glue = v / 100.0; },
          "Glue: gentle compression on the whole bass after the bands are put back together, so they move as one sound." },
        { "clipOn", "Clip On", true, 0, 1, 1, 0, 1, Unit::None, { "Off", "On" }, [] (Params& p, float v) { p.clipOn = v > 0.5f; },
          "Clip On: the final clipper. It keeps the bass under the Ceiling and lets you push it loud." },
        { "clip", "Clip Drive", false, 0, 24, 0, 0, 0.1f, Unit::Db, {}, [] (Params& p, float v) { p.clipDb = v; },
          "Clip Drive: pushes the bass into the clipper. More = louder and more solid, then crunchy. The reference tracks peak right at 0 dB with an average around -5 to -9 dB." },
        { "ceiling", "Ceiling", false, -12, 0, -0.3f, 0, 0.1f, Unit::Db, {}, [] (Params& p, float v) { p.ceilingDb = v; },
          "Ceiling: the highest level the clipper lets through." },
        { "knee", "Clip Softness", false, 0, 100, 10, 0, 1, Unit::Percent, {}, [] (Params& p, float v) { p.knee = v / 100.0; },
          "Clip Softness: hard clipping (0%) is clean and loud; softer adds warmth and rounds the corners." },
        { "mix", "Dry/Wet", false, 0, 100, 100, 0, 1, Unit::Percent, {}, [] (Params& p, float v) { p.mix = v / 100.0; },
          "Dry/Wet: blends Basser with the untouched input." },
        { "outGain", "Output", false, -24, 24, 0, 0, 0.1f, Unit::Db, {}, [] (Params& p, float v) { p.outDb = v; },
          "Output: final level after everything (after the clipper)." },
    };
    return t;
}

inline const ParamDef* findParam (const char* id)
{
    for (auto& d : paramTable()) if (std::strcmp (d.id, id) == 0) return &d;
    return nullptr;
}

inline Params defaultParams()
{
    Params p;
    for (auto& d : paramTable()) d.apply (p, d.def);
    return p;
}

struct FactoryPreset
{
    const char* style;
    const char* name;
    std::vector<std::pair<const char*, float>> values;
};

inline Params paramsForPreset (const FactoryPreset& fp)
{
    Params p = defaultParams();
    for (auto& [id, v] : fp.values) if (auto* d = findParam (id)) d->apply (p, v);
    return p;
}

} // namespace bsr
