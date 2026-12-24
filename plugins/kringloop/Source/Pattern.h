// SPDX-License-Identifier: GPL-3.0-only
// The pattern model of Kringloop. Plain data without pointers, so the audio thread can copy it.
// It follows the web version at kringloop.shibui.nl.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace kringloop
{

constexpr int numRings = 4, numScenes = 8, maxSteps = 16, maxSongEntries = 64, maxSongBars = 64, maxDegree = 14;
constexpr int beatsPerBar = 4;

constexpr const char* soundNames[] = { "Kick", "Snare", "Hi-hat", "Click", "Tone" };
constexpr const char* soundKeys[]  = { "kick", "snare", "hat", "click", "tone" };
constexpr int numSounds = 5;
enum Sound { kick, snare, hat, click, tone };

// A:B = play on cycle A of every B.
struct Condition { const char* name; int cycle, of; };
constexpr Condition conditions[] = { { "", 1, 1 }, { "1:2", 1, 2 }, { "2:2", 2, 2 }, { "1:3", 1, 3 },
                                     { "1:4", 1, 4 }, { "3:4", 3, 4 }, { "4:4", 4, 4 } };
constexpr int numConditions = 7;

struct Scale { const char* key; const char* name; int size; int steps[12]; };
constexpr Scale scales[] = {
    { "off",        "Off (fixed note)", 1,  { 0 } },
    { "chromatic",  "Chromatic",        12, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
    { "major",      "Major",            7,  { 0, 2, 4, 5, 7, 9, 11 } },
    { "minor",      "Natural minor",    7,  { 0, 2, 3, 5, 7, 8, 10 } },
    { "dorian",     "Dorian",           7,  { 0, 2, 3, 5, 7, 9, 10 } },
    { "phrygian",   "Phrygian",         7,  { 0, 1, 3, 5, 7, 8, 10 } },
    { "lydian",     "Lydian",           7,  { 0, 2, 4, 6, 7, 9, 11 } },
    { "mixolydian", "Mixolydian",       7,  { 0, 2, 4, 5, 7, 9, 10 } },
    { "harmminor",  "Harmonic minor",   7,  { 0, 2, 3, 5, 7, 8, 11 } },
    { "majpent",    "Major pentatonic", 5,  { 0, 2, 4, 7, 9 } },
    { "minpent",    "Minor pentatonic", 5,  { 0, 3, 5, 7, 10 } },
    { "wholetone",  "Whole tone",       6,  { 0, 2, 4, 6, 8, 10 } },
};
constexpr int numScales = 12;

struct Step
{
    std::uint8_t on = 0, velocity = 80, chance = 100;   // velocity and chance in percent
    std::uint8_t ratchet = 1, condition = 0, degree = 0;
    bool operator== (const Step&) const = default;
};

struct Ring
{
    bool polyrhythm = false;                 // one turn = one bar; otherwise one step = a sixteenth
    std::uint8_t length = 16, pulses = 0, rotation = 0;
    std::uint8_t swing = 50;                 // percent, 50 to 75
    std::int8_t nudgeMs = 0;                 // -30 to 30
    std::uint8_t channel = 1, note = 60, sound = tone, scale = 0;
    bool mute = false, solo = false, edited = false;
    std::array<Step, maxSteps> steps {};

    bool operator== (const Ring&) const = default;

    double stepBeats() const noexcept { return polyrhythm ? (double) beatsPerBar / length : 0.25; }
    int stepsPerBar() const noexcept  { return polyrhythm ? length : 16; }
    int periodInSixteenths() const noexcept { return polyrhythm ? 16 : length; }

    int noteFor (const Step& step) const noexcept
    {
        if (scale == 0)
            return note;
        const auto& s = scales[scale];
        return std::clamp (note + step.degree / s.size * 12 + s.steps[step.degree % s.size], 0, 127);
    }

    // Puts the hits back on their Euclidean places. The other settings of each step stay.
    void regenerate() noexcept
    {
        for (int i = 0; i < length; ++i)
        {
            const auto j = ((i - rotation) % length + length) % length;
            steps[(size_t) i].on = pulses > 0 && (j * pulses) % length < pulses;
        }
        edited = false;
    }

    void setLength (int n) noexcept
    {
        n = std::clamp (n, 1, maxSteps);
        for (int i = length; i < n; ++i)
            steps[(size_t) i] = {};
        length = (std::uint8_t) n;
        pulses = std::min (pulses, length);
        rotation = (std::uint8_t) std::min<int> (rotation, n - 1);
        regenerate();
    }
};

struct Scene
{
    std::array<Ring, numRings> rings {};
    bool operator== (const Scene&) const = default;

    bool isSilent (int index) const noexcept
    {
        const auto& ring = rings[(size_t) index];
        return ring.mute || (! ring.solo && std::any_of (rings.begin(), rings.end(), [] (const Ring& r) { return r.solo; }));
    }

    bool isEmpty() const noexcept
    {
        for (const auto& ring : rings)
            for (int i = 0; i < ring.length; ++i)
                if (ring.steps[(size_t) i].on)
                    return false;
        return true;
    }

    // After how many sixteenths all rings meet again.
    int cycleInSixteenths() const noexcept;
};

struct SongEntry
{
    std::uint8_t scene = 0, bars = 4;
    bool operator== (const SongEntry&) const = default;
};

struct Document
{
    std::array<Scene, numScenes> scenes {};
    std::array<SongEntry, maxSongEntries> song {};
    int songLength = 0;
    bool songOn = false;
    std::uint64_t seed = 1;                  // decides which chance steps play

    bool operator== (const Document&) const = default;

    bool songPlays() const noexcept { return songOn && songLength > 0; }

    // The song starts at bar 0 of the host and repeats. So every place in the project has a fixed scene.
    int songEntryAt (std::int64_t bar) const noexcept
    {
        int total = 0;
        for (int i = 0; i < songLength; ++i)
            total += song[(size_t) i].bars;
        if (total == 0)
            return 0;
        auto left = (int) (((bar % total) + total) % total);
        for (int i = 0; i < songLength; ++i)
            if ((left -= song[(size_t) i].bars) < 0)
                return i;
        return 0;
    }
};

inline int leastCommonMultiple (int a, int b) noexcept
{
    auto x = a, y = b;
    while (y != 0)
        x = std::exchange (y, x % y);
    return a / x * b;
}

inline int Scene::cycleInSixteenths() const noexcept
{
    int result = 1;
    for (const auto& ring : rings)
        result = leastCommonMultiple (result, ring.periodInSixteenths());
    return result;
}

} // namespace kringloop
