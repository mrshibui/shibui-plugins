// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>

// Loop lengths that follow the tempo of the project.
struct SyncLength { const char* name; double beats, bars; };
inline constexpr std::array<SyncLength, 8> syncLengths { {
    { "1 beat", 1, 0 }, { "2 beats", 2, 0 }, { "3 beats", 3, 0 }, { "1 bar", 0, 1 },
    { "2 bars", 0, 2 }, { "4 bars", 0, 4 }, { "8 bars", 0, 8 }, { "16 bars", 0, 16 } } };

struct Preset
{
    const char* name;
    bool sync;
    float seconds;     // used when sync is off
    int length;        // index in syncLengths, used when sync is on
    float repeats, endsAfter;                         // passes, seconds
    float dulling, dropouts, wobble, hiss, drive;     // %
};

// The first one is what a new plug-in starts with. Presets leave Record, Mix and Output alone.
inline constexpr std::array<Preset, 8> presets { {
    //                       sync   sec    length rep  ends  dull drop wob  hiss drive
    { "Slowly fading",       true,  8.0f,  4,     12,  45,   35,  20,  35,  25,  20 },
    { "Falling apart",       false, 12.0f, 4,     40,  240,  22,  70,  30,  30,  25 },
    { "Two tape machines",   false, 7.0f,  4,     20,  120,  18,  5,   22,  20,  15 },
    { "Worn-out cassette",   true,  8.0f,  3,     8,   30,   60,  55,  70,  50,  40 },
    { "Melting",             true,  8.0f,  4,     16,  60,   45,  10,  100, 15,  20 },
    { "Dark cloud",          false, 3.3f,  4,     30,  90,   75,  0,   45,  10,  35 },
    { "Short echo",          true,  8.0f,  2,     6,   20,   40,  15,  30,  20,  30 },
    { "Clean loop, no wear", true,  8.0f,  5,     60,  120,  0,   0,   0,   0,   0 },
} };
