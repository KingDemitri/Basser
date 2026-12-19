// Factory presets: Style -> Preset. Only the listed values change; everything else uses defaults.
// Rule (Dec 2026, from the user's first listen): the input is nearly always a finished bass that already has a sub
// and FX. Presets top up and tidy; they do not re-balance the body or top (that is Listen + Fix, on request), and
// Drive, Squash and Clip stay moderate. Each must sound at least as good as dry on finished basses.
// outGain values are level trims from tools/render levels (Tailform test basses).
#pragma once
#include "ParamTable.h"

namespace bsr {

inline const std::vector<FactoryPreset>& factoryPresets()
{
    static const std::vector<FactoryPreset> p = {
        { "Init", "Default", {} },

        // ---- sub character of the reference tracks (top-up harmonics, cleaned sub, width)
        { "From Your References", "Assamblage Sub", { { "rebuild", 100 }, { "flavour", 0 }, { "steady", 40 } } },          // Imaabs
        { "From Your References", "Mazu Low End",   { { "rebuild", 80 }, { "flavour", 1 }, { "steady", 25 } } },            // B E N N
        { "From Your References", "Odd Weight",     { { "rebuild", 70 }, { "flavour", 2 }, { "gate", 15 } } },              // Dirty K
        { "From Your References", "Tube Hits",      { { "rebuild", 60 }, { "flavour", 3 }, { "gate", 40 } } },              // Intersecta
        { "From Your References", "Saw Body",       { { "rebuild", 40 }, { "flavour", 4 }, { "subWidth", 25 } } },          // Noah B

        // ---- UK breaks / dubstep
        { "Breaks and Dubstep", "Rolling Sub",     { { "rebuild", 70 }, { "flavour", 2 }, { "harmonics", 80 }, { "steady", 30 } } },
        { "Breaks and Dubstep", "Halfstep Weight", { { "rebuild", 80 }, { "flavour", 3 }, { "steady", 35 }, { "glue", 20 }, { "clip", 2 }, { "outGain", 0.6f } } },
        { "Breaks and Dubstep", "Growl Mid",       { { "rebuild", 50 }, { "flavour", 1 }, { "driveType", 4 }, { "drive", 10 }, { "driveMix", 35 },
                                                     { "squash", 20 } } },

        // ---- underground club
        { "Club", "Deep Pressure", { { "rebuild", 100 }, { "flavour", 1 }, { "harmonics", 70 }, { "steady", 40 }, { "clip", 2 }, { "knee", 30 }, { "outGain", -0.9f } } },
        { "Club", "Gqom Knock",    { { "rebuild", 70 }, { "flavour", 2 }, { "harmonics", 110 }, { "gate", 35 }, { "clip", 3 }, { "knee", 5 }, { "outGain", -1.8f } } },
        { "Club", "Deconstructed", { { "rebuild", 50 }, { "flavour", 4 }, { "driveType", 5 }, { "drive", 10 }, { "driveMix", 30 }, { "midWidth", 130 } } },

        // ---- 808s
        { "808", "Translate",  { { "rebuild", 50 }, { "flavour", 2 }, { "harmonics", 110 } } },
        { "808", "Knock",      { { "rebuild", 40 }, { "flavour", 3 }, { "steady", 20 }, { "clip", 3 }, { "knee", 5 }, { "outGain", -1.8f } } },
        { "808", "Distorted",  { { "rebuild", 60 }, { "flavour", 1 }, { "driveType", 3 }, { "drive", 12 }, { "driveMix", 40 } } },
        { "808", "Clean Long", { { "rebuild", 80 }, { "flavour", 1 }, { "harmonics", 60 }, { "steady", 25 } } },

        // ---- reese / neuro / wave / grime
        { "Reese and Neuro", "Reese Grind",  { { "rebuild", 60 }, { "flavour", 1 }, { "driveType", 4 }, { "drive", 8 }, { "driveMix", 30 }, { "squash", 20 } } },
        { "Reese and Neuro", "Neuro Crunch", { { "rebuild", 70 }, { "flavour", 1 }, { "driveType", 5 }, { "drive", 10 }, { "driveMix", 35 }, { "squash", 30 },
                                               { "glue", 15 }, { "outGain", 1.6f } } },
        { "Reese and Neuro", "Wave Wide",    { { "rebuild", 80 }, { "flavour", 3 }, { "harmonics", 70 }, { "midWidth", 140 }, { "topTone", -20 } } },
        { "Reese and Neuro", "Grime Bark",   { { "rebuild", 50 }, { "flavour", 2 }, { "driveType", 6 }, { "drive", 8 }, { "driveMix", 30 }, { "squash", 15 } } },

        // ---- single fixes
        { "Fixes", "Mono Low End Only", { { "clipOn", 0 }, { "outGain", -0.6f } } },
        { "Fixes", "Show On Phones",    { { "flavour", 2 }, { "harmonics", 130 }, { "clipOn", 0 }, { "outGain", -0.7f } } },
        { "Fixes", "Tame Fizz",         { { "topTone", -60 }, { "clipOn", 0 } } },
        { "Fixes", "Clean Up Sub",      { { "rebuild", 100 }, { "steady", 40 }, { "clipOn", 0 } } },
        { "Fixes", "Loud and Safe",     { { "glue", 25 }, { "clip", 4 } } },
    };
    return p;
}

} // namespace bsr
