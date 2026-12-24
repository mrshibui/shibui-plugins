// SPDX-License-Identifier: GPL-3.0-only
// The rooms and loudspeakers. Every number here is an estimate for a typical room or loudspeaker of its kind.
// None of them is measured in a real building, and there are no recordings in the plug-in.
#pragma once

#include <array>

struct Room
{
    const char* name;
    double length, width, height;       // metres
    double low, mid, high;              // seconds for the sound to die away (60 dB), in the bass, middle and treble
    double early;                       // 0 to 1: how much of the room is separate reflections
    double colourHz, colourDb;          // the note the room favours
};

inline constexpr std::array<Room, 9> rooms { {
    //                      length width height  low   mid   high  early  colour
    { "Front parlour",        5.5,  4.2,  3.2,   0.55, 0.42, 0.28, 0.75,  190.0, 2.5 },
    { "Brick cellar",         4.0,  3.0,  2.1,   0.95, 0.75, 0.42, 0.60,  115.0, 5.0 },
    { "Stairwell",            5.0,  4.0, 14.0,   1.90, 2.20, 1.30, 0.55,  480.0, 3.0 },
    { "Bathhouse",            9.0,  6.0,  4.0,   2.00, 2.60, 1.70, 0.50,  900.0, 3.0 },
    { "Music hall",          24.0, 18.0, 12.0,   1.40, 1.10, 0.75, 0.60,  240.0, 2.0 },
    { "Picture palace",      30.0, 18.0, 10.0,   1.35, 0.90, 0.55, 0.65,  160.0, 2.0 },
    { "Concert hall",        44.0, 20.0, 17.0,   2.60, 2.10, 1.30, 0.45,  200.0, 1.0 },
    { "Village church",      28.0, 12.0, 13.0,   3.40, 3.00, 1.70, 0.40,  320.0, 1.5 },
    { "Railway station",     90.0, 40.0, 22.0,   5.20, 4.40, 1.90, 0.45,  260.0, 1.5 },
} };

struct Bell { double hz, q, db; };

struct Speaker
{
    const char* name;
    double lowCutHz, highCutHz;
    std::array<Bell, 3> bells;          // resonances of the box, the horn or the cone
    double gainDb;                      // makes the speakers about equally loud
};

// Number 0 is no loudspeaker: the sound itself is in the room.
inline constexpr std::array<Speaker, 8> speakers { {
    { "No loudspeaker",      20.0, 20000.0, { Bell { 200.0, 1.0, 0.0 },  Bell { 1000.0, 1.0, 0.0 },  Bell { 3000.0, 1.0, 0.0 } },  0.0 },
    { "Valve radio",         95.0,  4800.0, { Bell { 185.0, 1.6, 6.0 },  Bell { 900.0, 1.2, -4.0 },  Bell { 2600.0, 2.0, 5.0 } },  0.0 },
    { "Gramophone horn",    230.0,  3300.0, { Bell { 520.0, 3.0, 7.0 },  Bell { 1050.0, 3.0, 8.0 },  Bell { 2100.0, 3.0, 9.0 } }, -2.5 },
    { "Cinema horn",         70.0,  7500.0, { Bell { 130.0, 1.4, 4.0 },  Bell { 480.0, 1.6, 5.0 },   Bell { 1900.0, 1.4, 5.0 } }, -2.0 },
    { "Station announcer",  350.0,  4500.0, { Bell { 700.0, 2.4, 7.0 },  Bell { 1500.0, 2.4, 9.0 },  Bell { 3100.0, 3.0, 6.0 } }, -2.5 },
    { "Megaphone",          480.0,  3800.0, { Bell { 820.0, 2.5, 5.0 },  Bell { 1250.0, 3.5, 12.0 }, Bell { 2500.0, 3.5, 9.0 } }, -3.0 },
    { "Telephone",          310.0,  3300.0, { Bell { 600.0, 1.5, -4.0 }, Bell { 1150.0, 3.5, 7.0 },  Bell { 2350.0, 3.0, 9.0 } },  0.0 },
    { "Pocket transistor",  330.0,  5200.0, { Bell { 520.0, 2.2, 6.0 },  Bell { 1700.0, 2.0, 5.0 },  Bell { 3700.0, 3.0, 6.0 } }, -0.5 },
} };
