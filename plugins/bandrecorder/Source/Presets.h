// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>

struct Preset
{
    const char* name;
    int speed;                                    // number in TapeMachine::speeds
    float drive, valve, warmth;                   // %
    float wow, flutter;                           // % of pitch, largest deviation
    float hiss;                                   // %
    float output;                                 // dB
};

// The first one is what a new plug-in starts with. Every preset is at full mix. Hiss is off unless it is the point.
inline constexpr std::array<Preset, 10> presets { {
    //                           speed drive valve warmth wow    flutter hiss output
    { "Warm track",                1,  35,   25,   100,   0.06f, 0.04f,  0,   0.0f },
    { "Whole mix, barely there",   2,  20,   10,   80,    0.02f, 0.02f,  0,   0.0f },
    { "Strings on two-track",      1,  30,   35,   120,   0.08f, 0.05f,  0,   0.0f },
    { "Piano in the front room",   0,  35,   30,   100,   0.12f, 0.06f,  25,  0.0f },
    { "Round bass",                1,  55,   40,   140,   0.03f, 0.02f,  0,   0.0f },
    { "Drums into the red",        2,  75,   20,   130,   0.02f, 0.03f,  0,   0.0f },
    { "Voice, close and soft",     1,  45,   50,   90,    0.04f, 0.04f,  0,   0.0f },
    { "Synth that drifts",         0,  45,   30,   110,   0.22f, 0.08f,  0,   0.0f },
    { "Demo from the attic",       0,  60,   40,   160,   0.25f, 0.14f,  50,  0.0f },
    { "Machine needs service",     0,  50,   35,   180,   0.45f, 0.26f,  60,  0.0f },
} };
