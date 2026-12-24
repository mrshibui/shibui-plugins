// SPDX-License-Identifier: GPL-3.0-only
// Starting points. A preset chooses the notes and their sound; the routing stays as it is.
#pragma once

#include "ShadowEngine.h"

namespace schaduw
{

struct Preset
{
    const char* name;
    Follow follow;
    int low, high, margin, fromVelocity, skipMs, shift, laterMs, velocity, dynamics;
};

inline constexpr std::array<Preset, 7> presets {{
    //                                                    range    margin  from  skip  shift  later  velocity  dynamics
    { "Flute on the high notes",       Follow::highest,  72,  96,  2,       1,    0,    0,    20,    60,       70 },
    { "Piccolo, an octave higher",     Follow::highest,  76,  96,  0,       1,    0,   12,    20,    45,       55 },
    { "Oboe on the middle",            Follow::highest,  60,  84,  2,       1,    0,    0,    20,    55,       65 },
    { "Horn, an octave lower",         Follow::highest,  60,  88,  2,       1,  200,  -12,    30,    55,       65 },
    { "Double bass under the bass",    Follow::lowest,   40,  60,  2,       1,    0,  -12,    20,    70,       80 },
    { "Bells on the accents",          Follow::highest,  60,  96,  0,      100,  250,   12,     0,    50,      100 },
    { "Everything, very softly",       Follow::every,     0, 127,  0,       1,    0,    0,    20,    35,       45 },
}};

} // namespace schaduw
