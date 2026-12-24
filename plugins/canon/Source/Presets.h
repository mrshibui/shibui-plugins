// SPDX-License-Identifier: GPL-3.0-only
// Starting points. A preset sets the voices; the key, the scale and the routing stay as they are.
#pragma once

#include "CanonEngine.h"

namespace canon
{

struct Preset
{
    const char* name;
    std::array<Voice, 3> voices;         // voice 2, 3 and 4
};

inline constexpr std::array<Preset, 8> presets {{
    { "Round, 1 bar apart",          {{ { true,  4.0,   0, false, 1.0 },  { true,  8.0,   0, false, 1.0 },  { true, 12.0,  0, false, 1.0 } }} },
    { "Round, 2 bars apart",         {{ { true,  8.0,   0, false, 1.0 },  { true, 16.0,   0, false, 1.0 },  { true, 24.0,  0, false, 1.0 } }} },
    { "Octaves",                     {{ { true,  4.0,   7, false, 0.9 },  { true,  8.0,  -7, false, 0.9 },  { false, 12.0, 0, false, 0.9 } }} },
    { "Fifth above, octave below",   {{ { true,  4.0,   4, false, 0.9 },  { true,  8.0,  -7, false, 0.9 },  { false, 12.0, -3, false, 0.9 } }} },
    { "Mirror",                      {{ { true,  4.0,   0, true,  0.9 },  { false, 8.0,  -7, false, 0.9 },  { false, 12.0, 7, true,  0.9 } }} },
    { "Mirror in four voices",       {{ { true,  4.0,   0, true,  0.9 },  { true,  8.0,  -7, false, 0.9 },  { true, 12.0, -7, true,  0.9 } }} },
    { "Close behind",                {{ { true,  1.0,   7, false, 0.8 },  { true,  2.0,  -7, false, 0.8 },  { false, 3.0,  0, false, 0.8 } }} },
    { "Fading echo",                 {{ { true,  0.75,  0, false, 0.7 },  { true,  1.5,   0, false, 0.5 },  { true,  2.25, 0, false, 0.35 } }} },
}};

} // namespace canon
