// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>

struct Preset
{
    const char* name;
    bool radio;
    float lowCut, highCut, horn, drive;      // Hz, Hz, %, %
    float noise, crackle, wow, flutter;      // %, %, % pitch, % pitch
    float output;                            // dB
};

// The first one is what a new plug-in starts with. Every preset is mono, at full mix.
inline constexpr std::array<Preset, 8> presets { {
    //                       radio   low    high   horn  drive noise crackle wow    flutter  output
    { "Shellac 78, 1930s",   false,  120,   5000,  15,   25,   40,   45,     0.25f, 0.08f,   0.0f },
    { "Acoustic horn, 1910", false,  250,   2800,  80,   35,   50,   60,     0.55f, 0.15f,  -3.0f },
    { "Worn-out 78",         false,  180,   3800,  35,   55,   62,   95,     0.90f, 0.20f,  -1.0f },
    { "Newsreel",            false,  140,   5500,  35,   50,   33,   22,     0.15f, 0.20f,  -1.0f },
    { "Valve radio, 1940s",  true,   110,   4200,  30,   30,   35,   10,     0.00f, 0.00f,   0.0f },
    { "Shortwave",           true,   350,   2700,  40,   45,   68,   60,     0.35f, 0.05f,  -1.0f },
    { "Pocket transistor",   true,   400,   4500,  60,   55,   25,   5,      0.00f, 0.00f,  -2.0f },
    { "Band only, no dirt",  false,  120,   5000,  0,    0,    0,    0,      0.00f, 0.00f,   0.0f },
} };
