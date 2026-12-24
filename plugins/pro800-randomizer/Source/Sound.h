// SPDX-License-Identifier: GPL-3.0-only
// The sounds of the Pro-800 Randomizer: parameters, safety rules, random sounds, variations and breeding.
// A port of the web version (pro800.shibui.nl). The same seed gives the same sound. Plain C++ without JUCE.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <vector>

namespace randomizer
{

enum Key
{
    aFreq, aSaw, aTri, aSqr, aPW, oscSync, bFreq, bFine, bSaw, bTri, bSqr, bPW, aVol, bVol, noise,
    pmFilEnv, pmOscB, pmFreqA, pmFilter, lfoFreq, lfoAmt, lfoFreqAB, lfoPwAB, lfoFilter, glide,
    cutoff, reso, envAmt, vcfVel, fA, fD, fS, fR, fExp, fSlow, vA, vD, vS, vR, vExp, vSlow, vcaVel,
    numKeys
};

enum Group { oscillators, filter, amplifier, modulation, numGroups };

struct Parameter
{
    const char* id;       // the name in the web version's files
    const char* name;
    const char* brief;    // fits under a knob
    std::uint8_t cc;
    bool isSwitch;        // 0 is off, 64 is on
    Group group;
};

// The web version sends "LFO to PW" as CC 75 and "LFO to filter" as CC 76. The manual and the measurements in
// github.com/steinachim/pro800_manager_plugin have them the other way round, and so do a real PRO-800 and this table.
// Projects and favorites files are read and written by CC number, so a sound stays the same sound either way.
inline constexpr std::array<Parameter, numKeys> parameters { {
    { "aFreq",     "Osc A frequency",       "FREQ",    8,  false, oscillators },
    { "aSaw",      "Osc A saw",             "SAW",     48, true,  oscillators },
    { "aTri",      "Osc A triangle",        "TRI",     49, true,  oscillators },
    { "aSqr",      "Osc A pulse",           "PULSE",   50, true,  oscillators },
    { "aPW",       "Osc A pulse width",     "WIDTH",   10, false, oscillators },
    { "sync",      "Sync",                  "SYNC",    54, true,  oscillators },
    { "bFreq",     "Osc B frequency",       "FREQ",    11, false, oscillators },
    { "bFine",     "Osc B fine",            "FINE",    14, false, oscillators },
    { "bSaw",      "Osc B saw",             "SAW",     51, true,  oscillators },
    { "bTri",      "Osc B triangle",        "TRI",     52, true,  oscillators },
    { "bSqr",      "Osc B pulse",           "PULSE",   53, true,  oscillators },
    { "bPW",       "Osc B pulse width",     "WIDTH",   13, false, oscillators },
    { "aVol",      "Osc A level",           "OSC A",   9,  false, oscillators },
    { "bVol",      "Osc B level",           "OSC B",   12, false, oscillators },
    { "noise",     "Noise",                 "NOISE",   37, false, oscillators },
    { "pmFilEnv",  "Poly-Mod filter env",   "F.ENV",   26, false, modulation },
    { "pmOscB",    "Poly-Mod osc B",        "OSC B",   27, false, modulation },
    { "pmFreqA",   "Poly-Mod to freq A",    "FREQ A",  55, true,  modulation },
    { "pmFilter",  "Poly-Mod to filter",    "FILTER",  56, true,  modulation },
    { "lfoFreq",   "LFO frequency",         "FREQ",    28, false, modulation },
    { "lfoAmt",    "LFO amount",            "AMOUNT",  29, false, modulation },
    { "lfoFreqAB", "LFO to freq A-B",       "FREQ",    74, true,  modulation },
    { "lfoPwAB",   "LFO to PW A-B",         "WIDTH",   76, true,  modulation },
    { "lfoFilter", "LFO to filter",         "FILTER",  75, true,  modulation },
    { "glide",     "Glide",                 "GLIDE",   30, false, modulation },
    { "cutoff",    "Cutoff",                "CUTOFF",  15, false, filter },
    { "reso",      "Resonance",             "RES",     16, false, filter },
    { "envAmt",    "Envelope amount",       "ENV",     17, false, filter },
    { "vcfVel",    "Filter velocity",       "VEL",     32, false, filter },
    { "fA",        "Filter attack",         "ATT",     21, false, filter },
    { "fD",        "Filter decay",          "DEC",     20, false, filter },
    { "fS",        "Filter sustain",        "SUS",     19, false, filter },
    { "fR",        "Filter release",        "REL",     18, false, filter },
    { "fExp",      "Filter env exp. curve", "EXP",     61, true,  filter },
    { "fSlow",     "Filter env slow",       "SLOW",    62, true,  filter },
    { "vA",        "Amp attack",            "ATT",     25, false, amplifier },
    { "vD",        "Amp decay",             "DEC",     24, false, amplifier },
    { "vS",        "Amp sustain",           "SUS",     23, false, amplifier },
    { "vR",        "Amp release",           "REL",     22, false, amplifier },
    { "vExp",      "Amp env exp. curve",    "EXP",     63, true,  amplifier },
    { "vSlow",     "Amp env slow",          "SLOW",    72, true,  amplifier },
    { "vcaVel",    "Amp velocity",          "VEL",     31, false, amplifier }
} };

constexpr int on = 64, off = 0;
constexpr std::uint8_t unisonCC = 65;   // set to 0 before each sound, or a sound could come out monophonic

using Sound = std::array<std::uint8_t, numKeys>;

inline std::optional<Key> keyForCC (int cc)
{
    for (std::size_t i = 0; i < numKeys; ++i)
        if (parameters[i].cc == cc)
            return (Key) i;
    return {};
}

// A value as it can arrive from the synth or a file: a switch becomes off or on.
inline std::uint8_t cleaned (Key key, int value)
{
    if (parameters[key].isSwitch)
        return value >= on ? on : off;
    return (std::uint8_t) std::clamp (value, 0, 127);
}

//==============================================================================
struct Range
{
    constexpr Range() = default;
    constexpr Range (int low, int high) : from (low), to (high) {}
    constexpr Range (std::initializer_list<int> values) { for (auto v : values) choices[(std::size_t) numChoices++] = v; }
    int from = 0, to = 0, numChoices = 0;
    std::array<int, 7> choices {};
};

inline Range pick (std::initializer_list<int> values) { return Range (values); }

struct Limits { int minSustain = 50, maxAttack = 80; };

struct Profile
{
    const char* id;
    const char* label;
    Limits limits;
    std::vector<std::pair<Key, Range>> ranges;   // what differs from the first profile
};

inline const std::vector<Profile>& profiles()
{
    // Oscillator frequencies stay in the middle of their four octaves. Osc B usually sits on osc A, detuned with Fine.
    static const std::vector<Profile> list {
        { "any", "Any", {}, {
            { aFreq, Range (44, 84) }, { aSaw, pick ({ on, on, off }) }, { aTri, pick ({ off, off, on }) }, { aSqr, pick ({ off, on }) },
            { aPW, Range (20, 107) }, { oscSync, pick ({ off, off, off, on }) }, { bFreq, Range (44, 84) }, { bFine, Range (0, 40) },
            { bSaw, pick ({ on, off }) }, { bTri, pick ({ off, off, on }) }, { bSqr, pick ({ off, on }) }, { bPW, Range (20, 107) },
            { aVol, Range (60, 82) }, { bVol, Range (30, 82) }, { noise, pick ({ 0, 0, 0, 0, 10, 25, 40 }) },
            { pmFilEnv, Range (0, 50) }, { pmOscB, Range (0, 50) }, { pmFreqA, pick ({ off, off, off, on }) }, { pmFilter, pick ({ off, off, on }) },
            { lfoFreq, Range (10, 100) }, { lfoAmt, Range (0, 40) }, { lfoFreqAB, pick ({ off, off, off, on }) },
            { lfoPwAB, pick ({ off, off, on }) }, { lfoFilter, pick ({ off, off, on }) }, { glide, pick ({ 0, 0, 0, 0, 0, 20, 40 }) },
            { cutoff, Range (45, 110) }, { reso, Range (0, 75) }, { envAmt, Range (20, 100) }, { vcfVel, Range (0, 60) },
            { fA, Range (0, 60) }, { fD, Range (20, 100) }, { fS, Range (10, 100) }, { fR, Range (10, 90) },
            { fExp, pick ({ off, on }) }, { fSlow, pick ({ off, off, off, on }) },
            { vA, Range (0, 50) }, { vD, Range (30, 100) }, { vS, Range (60, 127) }, { vR, Range (12, 80) },
            { vExp, pick ({ off, on }) }, { vSlow, pick ({ off, off, off, off, on }) }, { vcaVel, Range (0, 60) } } },
        { "bass", "Bass", {}, {
            { aFreq, Range (36, 56) }, { bFreq, Range (36, 56) }, { cutoff, Range (40, 85) }, { reso, Range (0, 60) }, { envAmt, Range (40, 110) },
            { fA, Range (0, 6) }, { fD, Range (20, 70) }, { fS, Range (5, 60) }, { fR, Range (8, 40) },
            { vA, Range (0, 4) }, { vD, Range (40, 90) }, { vS, Range (70, 127) }, { vR, Range (10, 30) },
            { lfoAmt, Range (0, 15) }, { oscSync, pick ({ off, off, on }) }, { noise, pick ({ 0 }) }, { vSlow, pick ({ off }) } } },
        { "lead", "Lead", {}, {
            { aFreq, Range (56, 92) }, { bFreq, Range (56, 92) }, { cutoff, Range (55, 115) }, { reso, Range (10, 80) },
            { vA, Range (0, 12) }, { vS, Range (90, 127) }, { vR, Range (12, 50) }, { lfoFreq, Range (55, 85) }, { lfoAmt, Range (5, 25) },
            { glide, pick ({ 0, 15, 30, 45 }) }, { oscSync, pick ({ off, on, on }) }, { vSlow, pick ({ off }) } } },
        { "pluck", "Pluck", { 0, 80 }, {
            { cutoff, Range (40, 95) }, { envAmt, Range (60, 120) }, { fA, Range (0, 4) }, { fD, Range (15, 60) }, { fS, Range (0, 25) }, { fR, Range (8, 40) },
            { vA, Range (0, 3) }, { vD, Range (50, 90) }, { vS, Range (0, 20) }, { vR, Range (12, 50) }, { lfoAmt, Range (0, 12) },
            { glide, pick ({ 0 }) }, { vSlow, pick ({ off }) }, { fSlow, pick ({ off }) } } },
        { "pad", "Pad", { 50, 110 }, {
            { aFreq, Range (44, 76) }, { bFreq, Range (44, 76) }, { bFine, Range (6, 40) },
            { vA, Range (45, 110) }, { vD, Range (60, 127) }, { vS, Range (90, 127) }, { vR, Range (60, 115) },
            { fA, Range (40, 110) }, { fD, Range (70, 127) }, { fS, Range (40, 110) }, { fR, Range (50, 110) },
            { lfoFreq, Range (5, 45) }, { lfoAmt, Range (15, 60) }, { lfoFilter, pick ({ on, on, off }) }, { lfoPwAB, pick ({ on, off }) },
            { reso, Range (10, 70) }, { glide, pick ({ 0 }) }, { vSlow, pick ({ off }) } } },
        { "fx", "FX", {}, {
            { oscSync, pick ({ off, on, on }) }, { bFreq, Range (20, 108) }, { pmFreqA, pick ({ on, on, off }) },
            { pmFilEnv, Range (20, 70) }, { pmOscB, Range (20, 80) }, { lfoAmt, Range (30, 90) }, { lfoFreq, Range (40, 127) },
            { reso, Range (40, 100) }, { noise, pick ({ 0, 20, 50 }) }, { glide, pick ({ 0, 40, 80 }) } } }
    };
    return list;
}
constexpr int numProfiles = 6;
constexpr int fxProfile = 5;

//==============================================================================
class Rng   // Mulberry32, as in the web version
{
public:
    explicit Rng (std::uint32_t seed) : state (seed) {}

    double next()
    {
        state += 0x6d2b79f5u;
        auto t = state;
        t = (t ^ (t >> 15)) * (t | 1u);
        t ^= t + (t ^ (t >> 7)) * (t | 61u);
        return (double) (t ^ (t >> 14)) / 4294967296.0;
    }

    int between (int low, int high) { return low + (int) std::floor (next() * (high - low + 1)); }
    bool chance (double p)          { return next() < p; }

    int from (const Range& r)
    {
        return r.numChoices == 0 ? between (r.from, r.to) : r.choices[(std::size_t) std::floor (next() * r.numChoices)];
    }

    double gaussian()
    {
        const auto radius = std::sqrt (-2.0 * std::log (std::max (next(), 1e-9)));
        return radius * std::cos (2.0 * 3.141592653589793 * next());
    }

private:
    std::uint32_t state;
};

//==============================================================================
struct Oscillator { Key saw, tri, pulse, width, level; };
inline constexpr std::array<Oscillator, 2> bothOscillators { { { aSaw, aTri, aSqr, aPW, aVol }, { bSaw, bTri, bSqr, bPW, bVol } } };

// An oscillator is heard when it has a waveform and a level. A pulse of 0 % or 100 % is silent.
inline bool isHeard (const Sound& s, const Oscillator& o)
{
    return s[o.level] >= 55 && (s[o.saw] != 0 || s[o.tri] != 0 || (s[o.pulse] != 0 && s[o.width] >= 16 && s[o.width] <= 111));
}

// The rules that keep a sound audible and tame.
inline bool isSafe (const Sound& s, const Limits& limits)
{
    for (const auto& o : bothOscillators)
        if (s[o.level] > 90 || (s[o.pulse] != 0 && (s[o.width] < 8 || s[o.width] > 119)))
            return false;
    const auto inTune = [&] (Key k) { return s[k] >= 20 && s[k] <= 108; };
    return (isHeard (s, bothOscillators[0]) || isHeard (s, bothOscillators[1]))
        && s[noise] <= 70 && s[cutoff] >= 38 && s[reso] <= 100
        && s[vA] <= (s[vSlow] != 0 ? std::min (limits.maxAttack, 45) : limits.maxAttack)
        && (s[vS] >= limits.minSustain || s[vD] >= 50) && s[vS] >= std::min (limits.minSustain, 15)
        && s[vR] >= 8 && s[vcaVel] <= 80
        && (s[lfoFreqAB] == 0 || s[lfoAmt] <= 45) && (s[lfoFilter] == 0 || s[lfoAmt] <= 95)
        && (s[pmFreqA] == 0 || (s[pmFilEnv] <= 70 && s[pmOscB] <= 80))
        && inTune (aFreq) && inTune (bFreq);
}

// Brings a sound back inside the rules, but never further than `reference` already was.
inline Sound enforce (Sound s, const Sound* reference, const Limits& limits)
{
    const auto atLeast = [&] (Key k, int v) { s[k] = (std::uint8_t) std::max<int> (s[k], reference ? std::min<int> (v, (*reference)[k]) : v); };
    const auto atMost  = [&] (Key k, int v) { s[k] = (std::uint8_t) std::min<int> (s[k], reference ? std::max<int> (v, (*reference)[k]) : v); };

    atMost (aVol, 90);
    atMost (bVol, 90);
    atMost (noise, 70);
    for (const auto& o : bothOscillators)
        if (s[o.pulse] != 0)
        {
            const auto alone = s[o.saw] == 0 && s[o.tri] == 0;
            atLeast (o.width, alone ? 16 : 8);
            atMost (o.width, alone ? 111 : 119);
        }
    if (! isHeard (s, bothOscillators[0]) && ! isHeard (s, bothOscillators[1]))
    {
        s[aSaw] = on;
        s[aVol] = std::max<std::uint8_t> (s[aVol], 70);
    }
    atLeast (cutoff, 38);
    atMost (reso, 100);

    const auto attack = s[vSlow] != 0 ? std::min (limits.maxAttack, 45) : limits.maxAttack;
    if (s[vSlow] != 0 && ! (reference != nullptr && (*reference)[vSlow] != 0))
        s[vA] = (std::uint8_t) std::min<int> (s[vA], attack);
    else
        atMost (vA, attack);
    atLeast (vR, 8);
    if (s[vS] < limits.minSustain && s[vD] < 50)
        s[vD] = 50;
    atLeast (vS, std::min (limits.minSustain, 15));
    atMost (vcaVel, 80);

    // A depth may only stay above its limit when the reference already had that same routing.
    const auto cap = [&] (Key routing, Key depth, int most)
    {
        if (s[routing] != 0)
            s[depth] = (std::uint8_t) std::min<int> (s[depth], reference != nullptr && (*reference)[routing] != 0 ? std::max<int> (most, (*reference)[depth]) : most);
    };
    cap (lfoFreqAB, lfoAmt, 45);
    cap (lfoFilter, lfoAmt, 95);
    cap (pmFreqA, pmFilEnv, 70);
    cap (pmFreqA, pmOscB, 80);
    for (auto k : { aFreq, bFreq })
    {
        atLeast (k, 20);
        atMost (k, 108);
    }
    return s;
}

//==============================================================================
using Locks = std::array<bool, numGroups>;

inline void applyLocks (Sound& s, const Sound& reference, const Locks& locks)
{
    for (std::size_t i = 0; i < numKeys; ++i)
        if (locks[parameters[i].group])
            s[i] = reference[i];
}

// A random sound. With a reference, the locked groups are taken from it.
inline Sound newSound (std::uint32_t seed, int profile, const Sound* reference = nullptr, const Locks& locks = {})
{
    const auto& basis = profiles()[0];
    const auto& chosen = profiles()[(std::size_t) profile];
    std::array<const Range*, numKeys> ranges {};
    for (const auto* p : { &basis, &chosen })
        for (const auto& [key, range] : p->ranges)
            ranges[key] = &range;

    Rng rng (seed);
    Sound s {};
    for (std::size_t i = 0; i < numKeys; ++i)
        s[i] = (std::uint8_t) rng.from (*ranges[i]);
    if (profile != fxProfile && rng.chance (0.7))
        s[bFreq] = s[aFreq];
    s = enforce (s, nullptr, chosen.limits);

    if (reference != nullptr && std::any_of (locks.begin(), locks.end(), [] (bool l) { return l; }))
    {
        applyLocks (s, *reference, locks);
        s = enforce (s, reference, chosen.limits);
    }
    return s;
}

// A new random part, the rest kept.
inline Sound newGroup (const Sound& source, Group group, int profile, std::uint32_t seed)
{
    Locks keep;
    keep.fill (true);
    keep[group] = false;
    return newSound (seed, profile, &source, keep);
}

inline Sound vary (const Sound& source, double amount, Rng& rng, const Limits& limits, const Locks& locks = {})
{
    auto s = source;
    for (std::size_t i = 0; i < numKeys; ++i)
    {
        if (! rng.chance (amount * 0.8))
            continue;
        if (parameters[i].isSwitch)
        {
            if (rng.chance (amount * 0.5))
                s[i] = rng.from (pick ({ off, on })) != 0 ? on : off;
        }
        else
            s[i] = (std::uint8_t) std::clamp ((int) std::floor (source[i] + rng.gaussian() * 127.0 * amount * 0.35 + 0.5), 0, 127);
    }
    applyLocks (s, source, locks);
    return enforce (s, &source, limits);
}

// Each group from one of the parents, then a light variation.
inline Sound breed (const Sound& a, const Sound& b, std::uint32_t seed, const Limits& limits)
{
    Rng rng (seed);
    Locks fromB;
    for (auto& f : fromB)
        f = rng.chance (0.5);
    if (std::all_of (fromB.begin(), fromB.end(), [&] (bool f) { return f == fromB[0]; }))
    {
        const auto other = ! fromB[0];
        fromB[(std::size_t) rng.between (0, numGroups - 1)] = other;
    }
    auto s = a;
    applyLocks (s, b, fromB);
    return enforce (vary (s, 0.12, rng, limits), nullptr, limits);
}

} // namespace randomizer
