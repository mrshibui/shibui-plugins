// SPDX-License-Identifier: GPL-3.0-only
// The seats of the orchestra and the halls. Metres, seen from the conductor: x to the right, depth to the back.
#pragma once

#include <array>
#include <cstddef>

struct Seat { float x, depth; };

struct Section
{
    const char* name;
    const char* code;       // on the stage
    Seat modern;            // all violins on the left, cellos on the right
    Seat antiphonal;        // first and second violins opposite each other, cellos and basses on the left
    float width;            // metres of stage
    float players;          // starting value of the slider, in %
};

// The strings follow the seating that Spitfire describes for the BBC Symphony Orchestra: first violins left of the
// conductor, second violins next to them, violas just right of the middle, cellos on the right with the basses behind.
// The metres, and the places of all the other sections, are estimates of a common seating.
inline constexpr std::array<Section, 20> sections { {
    { "Violins 1",         "V1",  { -5.5f,  3.0f }, { -5.5f,  3.0f },  5.0f, 30.0f },
    { "Violins 2",         "V2",  { -2.8f,  5.4f }, {  5.5f,  3.0f },  4.5f, 30.0f },
    { "Violas",            "VA",  {  2.2f,  5.4f }, {  2.6f,  5.4f },  4.0f, 30.0f },
    { "Cellos",            "VC",  {  5.4f,  3.2f }, { -2.4f,  5.4f },  4.5f, 30.0f },
    { "Basses",            "CB",  {  8.2f,  6.0f }, { -8.2f,  6.0f },  3.5f, 30.0f },
    { "Flutes",            "FL",  { -1.6f,  7.8f }, { -1.6f,  7.8f },  1.8f, 10.0f },
    { "Oboes",             "OB",  {  1.4f,  7.8f }, {  1.4f,  7.8f },  1.8f, 10.0f },
    { "Clarinets",         "CL",  { -1.6f,  9.6f }, { -1.6f,  9.6f },  1.8f, 10.0f },
    { "Bassoons",          "BN",  {  1.4f,  9.6f }, {  1.4f,  9.6f },  1.8f, 10.0f },
    { "Horns",             "HN",  { -5.2f, 10.0f }, { -5.2f, 10.0f },  3.2f, 10.0f },
    { "Trumpets",          "TP",  {  0.8f, 11.8f }, {  0.8f, 11.8f },  2.4f, 10.0f },
    { "Trombones",         "TB",  {  3.8f, 11.8f }, {  3.8f, 11.8f },  2.6f, 10.0f },
    { "Tuba",              "TU",  {  6.2f, 11.4f }, {  6.2f, 11.4f },  1.0f,  0.0f },
    { "Timpani",           "TI",  { -1.6f, 13.6f }, { -1.6f, 13.6f },  2.0f,  0.0f },
    { "Percussion",        "PC",  { -5.4f, 13.4f }, { -5.4f, 13.4f },  4.0f, 10.0f },
    { "Harp",              "HP",  { -8.6f,  7.0f }, {  8.6f,  7.0f },  1.2f,  0.0f },
    { "Piano and celesta", "PN",  { -8.6f,  9.4f }, {  8.6f,  9.4f },  1.6f,  0.0f },
    { "Choir",             "CH",  {  0.0f, 16.4f }, {  0.0f, 16.4f }, 13.0f, 40.0f },
    { "Soloist",           "SO",  { -1.0f,  1.0f }, { -1.0f,  1.0f },  0.6f,  0.0f },
    { "Something else",    "?",   {  0.0f,  4.0f }, {  0.0f,  4.0f },  2.0f,  0.0f },
} };
inline constexpr std::size_t somethingElse = sections.size() - 1;

struct Seating { const char* name; Seat Section::* seat; };
inline constexpr std::array<Seating, 2> seatings { {
    { "Modern", &Section::modern },
    { "Antiphonal", &Section::antiphonal },
} };

struct Hall
{
    const char* name;
    double length, width, height;       // metres
    double backWall;                    // depth of the wall behind the orchestra
    double low, mid, high;              // decay times in seconds
};

// Estimates for a typical hall of its kind; none is a copy of a real place.
inline constexpr std::array<Hall, 4> halls { {
    { "Studio hall",  34.0, 24.0, 10.0, 18.0, 1.7, 1.5, 1.0 },
    { "Concert hall", 46.0, 25.0, 17.0, 19.0, 2.3, 2.0, 1.3 },
    { "Chamber hall", 28.0, 21.0,  9.0, 18.0, 1.3, 1.2, 0.9 },
    { "Church",       56.0, 26.0, 20.0, 21.0, 4.4, 4.0, 1.9 },
} };
