// SPDX-License-Identifier: GPL-3.0-only
// The ratios and pattern presets of the web version. On hits: X accent, x normal, o ghost, ? 50% chance, . rest.
#pragma once

#include "Pattern.h"
#include <string_view>
#include <vector>

namespace kringloop
{

constexpr int defaultNotes[numSounds] = { 36, 38, 42, 37, 60 };

struct RatioPreset { const char* name; struct Part { bool polyrhythm; int length, pulses; }; std::vector<Part> parts; };

inline const std::vector<RatioPreset>& ratioPresets()
{
    static const std::vector<RatioPreset> all {
        { "3 : 2",                    { { true, 3, 3 }, { true, 2, 2 } } },
        { "4 : 3",                    { { true, 4, 4 }, { true, 3, 3 } } },
        { "5 : 4",                    { { true, 5, 5 }, { true, 4, 4 } } },
        { "7 : 4",                    { { true, 7, 7 }, { true, 4, 4 } } },
        { "3 : 4 : 5 : 7",            { { true, 4, 4 }, { true, 3, 3 }, { true, 5, 5 }, { true, 7, 7 } } },
        { "Polymeter 16 : 12 : 10 : 7", { { false, 16, 4 }, { false, 12, 3 }, { false, 10, 5 }, { false, 7, 3 } } },
    };
    return all;
}

struct RingSpec
{
    Sound sound = tone;
    std::string_view hits {};
    bool polyrhythm = false;
    int note = -1;
    const char* scale = "off";
    int swing = 50;
    std::vector<int> degrees {};
    int length = 16, pulses = 0, rotation = 0;    // used when hits is empty: a Euclidean pattern
    double level = 0.0;                           // 0 = the normal levels
    int channel = 0;                              // 0 = the number of the ring
    bool mute = false;
    std::vector<int> conditions {};
};

struct PatternPreset { const char* name; int bpm; std::vector<RingSpec> rings; };

inline const std::vector<PatternPreset>& patternPresets()
{
    static const std::vector<PatternPreset> all {
        { "Four on the floor", 124, {
            { .sound = kick,  .hits = "X...X...X...X..." },
            { .sound = snare, .hits = "....X.......X..." },
            { .sound = hat,   .hits = "o.x.o.x.o.x.o.x?", .swing = 54 },
            { .sound = tone,  .hits = "x..x..x...x..x.o", .note = 36, .scale = "minor", .degrees = { 0,0,0,7,0,0,0,0,0,0,3,0,0,5,0,7 } } } },
        { "Son clave 3-2", 100, {
            { .sound = click, .hits = "X..x..x...x.x..." },
            { .sound = kick,  .hits = "......x.......x." },
            { .sound = hat,   .hits = "x.oxx.oxx.oxx.ox", .swing = 55 },
            { .sound = tone,  .hits = "...x..x...x..x..", .note = 43, .scale = "dorian", .degrees = { 0,0,0,4,0,0,4,0,0,0,0,0,0,7,0,0 } } } },
        { "Bemb\xc3\xa9 12/8", 108, {
            { .sound = click, .hits = "X.x.xx.x.x.x", .polyrhythm = true },
            { .sound = kick,  .hits = "Xxxx", .polyrhythm = true },
            { .sound = hat,   .hits = "xooxooxooxoo", .polyrhythm = true },
            { .sound = tone,  .hits = "xxx", .polyrhythm = true, .note = 57, .scale = "minpent", .degrees = { 4,2,0 } } } },
        { "Phase 12 / 13", 132, {
            { .sound = click, .hits = "XxX.xx.x.xx." },
            { .sound = tone,  .hits = "XxX.xx.x.xx..", .note = 69, .scale = "majpent", .degrees = { 0,2,4,0,1,3,0,2,0,4,1,0,0 } },
            { .sound = kick,  .hits = "X..........." },
            { .sound = hat,   .length = 16, .pulses = 4, .mute = true } } },
        { "Tresillo stack", 96, {
            { .sound = kick,  .length = 8,  .pulses = 3 },
            { .sound = snare, .length = 12, .pulses = 5, .rotation = 2 },
            { .sound = hat,   .swing = 56, .length = 8, .pulses = 5 },
            { .sound = tone,  .note = 48, .scale = "phrygian", .degrees = { 0,0,1,0,3,0,0,1,4,0,0,3,0,1,0,7 }, .length = 16, .pulses = 7 } } },
        { "Broken 7/8", 118, {
            { .sound = kick,  .hits = "X.....x..x...." },
            { .sound = snare, .hits = "....X.....oX.." },
            { .sound = hat,   .hits = "x.x?x.xox.x?x.xo" },
            { .sound = tone,  .hits = "x.....x..x..x.", .note = 41, .scale = "mixolydian", .degrees = { 0,0,0,0,0,0,7,0,0,5,0,0,4,0 } } } },
        { "Gamelan 4 / 5 / 7", 84, {
            { .sound = kick,  .hits = "X...", .polyrhythm = true },
            { .sound = tone,  .hits = "xxxxxxx", .polyrhythm = true, .note = 72, .scale = "majpent", .degrees = { 4,2,1,0,2,4,7 } },
            { .sound = tone,  .hits = "xxxxx", .polyrhythm = true, .note = 60, .scale = "majpent", .degrees = { 0,2,4,2,1 } },
            { .sound = click, .hits = "xoxoxoxoxoxo", .polyrhythm = true } } },
        { "Ambient drift", 72, {
            { .sound = tone,  .hits = "x??x?", .polyrhythm = true, .note = 60, .scale = "lydian", .degrees = { 0,4,7,2,9 } },
            { .sound = tone,  .hits = "?x?.x??", .polyrhythm = true, .note = 72, .scale = "lydian", .degrees = { 4,2,6,0,7,9,11 }, .conditions = { 0,1,0,0,0,3,0 } },
            { .sound = kick,  .hits = "x.......?......." },
            { .sound = hat,   .length = 10, .pulses = 3, .level = 0.4 } } },
        // Behringer LM Drum: its default note map (BD 36, SD 40, CH 42, tom 45 and 50, cowbell 56), all on channel 10.
        { "LM Drum: Linn funk", 98, {
            { .sound = kick,  .hits = "X.....x.X.....x.", .note = 36, .channel = 10 },
            { .sound = snare, .hits = "....X.......X..o", .note = 40, .channel = 10 },
            { .sound = hat,   .hits = "X.x.xox.X.x.xox?", .note = 42, .swing = 56, .channel = 10 },
            { .sound = click, .note = 56, .length = 12, .pulses = 5, .level = 0.6, .channel = 10 } } },
        { "LM Drum: toms 3 / 4 / 5", 92, {
            { .sound = kick,  .hits = "X...", .polyrhythm = true, .note = 36, .channel = 10 },
            { .sound = tone,  .hits = "Xxx", .polyrhythm = true, .note = 45, .channel = 10 },
            { .sound = tone,  .hits = "xxoxo", .polyrhythm = true, .note = 50, .channel = 10 },
            { .sound = hat,   .hits = "xoxXoxxoxXox", .polyrhythm = true, .note = 42, .channel = 10 } } },
    };
    return all;
}

inline int findScale (std::string_view key) noexcept
{
    for (int i = 0; i < numScales; ++i)
        if (key == scales[i].key)
            return i;
    return -1;
}

inline Ring makeRing (const RingSpec& spec, int index)
{
    Ring ring;
    ring.sound = (std::uint8_t) spec.sound;
    ring.polyrhythm = spec.polyrhythm;
    ring.note = (std::uint8_t) (spec.note >= 0 ? spec.note : defaultNotes[spec.sound]);
    ring.scale = (std::uint8_t) std::max (0, findScale (spec.scale));
    ring.swing = (std::uint8_t) spec.swing;
    ring.mute = spec.mute;
    ring.channel = (std::uint8_t) (spec.channel > 0 ? spec.channel : index + 1);

    if (! spec.hits.empty())
    {
        ring.length = (std::uint8_t) spec.hits.size();
        ring.edited = true;
        for (size_t i = 0; i < spec.hits.size(); ++i)
        {
            const auto c = spec.hits[i];
            ring.steps[i] = { (std::uint8_t) (c != '.'), (std::uint8_t) (c == 'X' ? 100 : c == 'o' ? 45 : 78),
                              (std::uint8_t) (c == '?' ? 50 : 100) };
            ring.pulses += ring.steps[i].on;
        }
    }
    else
    {
        ring.length = (std::uint8_t) spec.length;
        ring.pulses = (std::uint8_t) spec.pulses;
        ring.rotation = (std::uint8_t) spec.rotation;
        ring.regenerate();
        for (int i = 0; i < ring.length; ++i)
            ring.steps[(size_t) i].velocity = (std::uint8_t) (i == 0 ? 100 : spec.level > 0.0 ? (int) (spec.level * 100.0 + 0.5) : 78);
    }
    for (size_t i = 0; i < spec.degrees.size(); ++i)
        ring.steps[i].degree = (std::uint8_t) spec.degrees[i];
    for (size_t i = 0; i < spec.conditions.size(); ++i)
        ring.steps[i].condition = (std::uint8_t) spec.conditions[i];
    return ring;
}

inline Scene makeScene (const PatternPreset& preset)
{
    Scene scene;
    for (int i = 0; i < numRings; ++i)
        scene.rings[(size_t) i] = makeRing (preset.rings[(size_t) i], i);
    return scene;
}

inline void applyRatio (Scene& scene, const RatioPreset& preset)
{
    for (size_t i = 0; i < (size_t) numRings; ++i)
    {
        auto& ring = scene.rings[i];
        ring.mute = i >= preset.parts.size();
        if (ring.mute)
            continue;
        ring.polyrhythm = preset.parts[i].polyrhythm;
        ring.pulses = (std::uint8_t) preset.parts[i].pulses;
        ring.rotation = 0;
        ring.swing = 50;
        ring.nudgeMs = 0;
        ring.setLength (preset.parts[i].length);
        ring.pulses = (std::uint8_t) preset.parts[i].pulses;
        for (auto& step : ring.steps)
        {
            step.chance = 100;
            step.ratchet = 1;
            step.condition = 0;
        }
        ring.regenerate();
    }
}

// Scene A holds the first preset. The others start without hits, on the default notes and channels.
inline Document makeDefaultDocument()
{
    Document doc;
    constexpr Sound sounds[numRings] = { kick, snare, hat, tone };
    for (auto& scene : doc.scenes)
        for (int i = 0; i < numRings; ++i)
        {
            auto& ring = scene.rings[(size_t) i];
            ring.sound = (std::uint8_t) sounds[i];
            ring.note = (std::uint8_t) defaultNotes[sounds[i]];
            ring.channel = (std::uint8_t) (i + 1);
        }
    doc.scenes[0] = makeScene (patternPresets()[0]);
    return doc;
}

} // namespace kringloop
