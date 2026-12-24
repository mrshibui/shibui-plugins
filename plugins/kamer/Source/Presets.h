// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>

struct Preset
{
    const char* name;
    int room, speaker;                                       // numbers in Spaces.h
    float distance, size, decay, damping, preDelay;          // %, %, %, %, ms
    float character, drive, width, output;                   // %, %, %, dB
};

// The first one is what a new plug-in starts with. Every preset is at full mix.
inline constexpr std::array<Preset, 12> presets { {
    //                               room speaker dist  size  decay  damp  pre  char  drive width  output
    { "Parlour recital, 1910",        0,  0,      40,   100,  100,   20,   0,   100,  0,    100,   0.0f },
    { "Gramophone in the parlour",    0,  2,      35,   100,  100,   35,   0,   80,   30,   100,   0.0f },
    { "Wireless in the cellar",       1,  1,      45,   100,  100,   0,    0,   100,  25,   90,    0.0f },
    { "Singing on the stairs",        2,  0,      45,   100,  100,   0,    0,   100,  0,    100,   0.0f },
    { "Bathhouse echo",               3,  0,      50,   100,  100,   0,    0,   100,  0,    100,   0.0f },
    { "Music hall, back row",         4,  0,      65,   100,  100,   15,   10,  100,  0,    100,   0.0f },
    { "Picture palace, 1935",         5,  3,      50,   100,  100,   25,   0,   100,  35,   70,    0.0f },
    { "Concert hall, good seat",      6,  0,      38,   100,  100,   0,    15,  100,  0,    100,   0.0f },
    { "Village church, last pew",     7,  0,      70,   100,  100,   0,    0,   100,  0,    100,   0.0f },
    { "Platform four, 1950",          8,  4,      55,   100,  80,    0,    40,  90,   50,   100,  -2.0f },
    { "Telephone in the hallway",     2,  6,      25,   50,   40,    0,    0,   80,   30,   60,    0.0f },
    { "Transistor in the bathroom",   3,  7,      35,   50,   30,    0,    0,   90,   30,   80,    0.0f },
} };
