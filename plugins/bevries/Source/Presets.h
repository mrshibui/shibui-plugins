// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>

struct Preset
{
    const char* name;
    bool follow, replace;                 // follow new attacks, mute the input while frozen
    float moment, fadeIn, fadeOut;        // seconds
    float movement, width, octave;        // %
    float lowCut, highCut;                // Hz
};

// The first one is what a new plug-in starts with. Presets leave Freeze, Ends after, Mix and Output alone.
inline constexpr std::array<Preset, 8> presets { {
    //                      follow replace moment in     out    move  width oct   low     high
    { "Endless cloud",      false, false,  0.5f,  1.0f,  4.0f,  35,   60,   0,    40.0f,  12000.0f },
    { "Still drone",        false, false,  0.0f,  2.0f,  6.0f,  4,    40,   0,    30.0f,  8000.0f },
    { "Follow the chords",  true,  false,  0.2f,  0.6f,  3.0f,  30,   70,   0,    120.0f, 7000.0f },
    { "Time stands still",  false, true,   0.1f,  0.05f, 0.3f,  12,   30,   0,    20.0f,  20000.0f },
    { "Dark undertow",      false, false,  1.0f,  3.0f,  8.0f,  50,   50,   0,    20.0f,  700.0f },
    { "Bright halo",        false, false,  0.5f,  2.0f,  6.0f,  40,   90,   70,   200.0f, 16000.0f },
    { "Whirling mist",      false, false,  2.0f,  1.5f,  5.0f,  100,  100,  20,   80.0f,  10000.0f },
    { "Slow horizon",       false, false,  1.5f,  10.0f, 20.0f, 45,   80,   15,   40.0f,  6000.0f },
} };
