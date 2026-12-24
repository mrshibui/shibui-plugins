// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "ArchiveEngine.h"
#include <array>

using Medium = ArchiveEngine::Medium;

struct Preset
{
    const char* name;
    Medium medium;
    float lowCut, highCut, horn, drive;      // Hz, Hz, %, %
    float compression, wear;                 // %
    float noise, crackle, blend;             // %
    float wow, flutter;                      // % pitch
    float room, output;                      // %, dB
};

// The first one is what a new plug-in starts with. Every preset is mono, at full mix.
inline constexpr std::array<Preset, 8> presets { {
    //                       medium          low    high   horn  drive comp  wear  noise crackle blend wow    flutter room  output
    { "Shellac 78, 1930s",   Medium::record, 200,   3900,  55,   55,   35,   40,   31,   40,     100,  0.45f, 0.15f,  0,     0.0f },
    { "Acoustic horn, 1910", Medium::record, 250,   2800,  80,   35,   0,    0,    50,   60,     0,    0.55f, 0.15f,  0,    -3.0f },
    { "Worn-out 78",         Medium::record, 180,   3800,  35,   55,   0,    0,    62,   95,     0,    0.90f, 0.20f,  0,    -1.0f },
    { "Newsreel",            Medium::film,   220,   3500,  60,   65,   70,   35,   19,   20,     100,  0.20f, 0.30f,  35,    0.0f },
    { "Valve radio, 1940s",  Medium::radio,  200,   3200,  60,   60,   65,   20,   20,   8,      100,  0.00f, 0.00f,  8,     0.0f },
    { "Shortwave",           Medium::radio,  350,   2700,  40,   45,   0,    0,    68,   60,     0,    0.35f, 0.05f,  0,    -1.0f },
    { "Pocket transistor",   Medium::radio,  400,   4500,  60,   55,   0,    0,    25,   5,      0,    0.00f, 0.00f,  0,    -2.0f },
    { "Band only, no dirt",  Medium::record, 120,   5000,  0,    0,    0,    0,    0,    0,      0,    0.00f, 0.00f,  0,     0.0f },
} };
