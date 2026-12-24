// SPDX-License-Identifier: GPL-3.0-only
// From one PRO-800 preset to another, as MIDI controllers. That is what the synth can change while it plays: 128 steps
// for each value, and not everything has a controller (see Total Recall).
//
// The two oscillators are the voices here: one that only one side hears fades, one that both sides hear glides, and
// dips to silence for a moment when its waveform changes.
#pragma once

#include "Lanes.h"
#include "Pro800.h"

#include <map>
#include <optional>

namespace morph::pro
{

using Controllers = std::map<int, int>;

// The envelope speeds. Total Recall sends them, but Morph was only tested without: they stay as they are in A.
constexpr int filterEnvelopeSpeed = 62, ampEnvelopeSpeed = 72;

inline Controllers controllersOf (const recall::Bytes& preset)
{
    Controllers result;
    for (const auto& [cc, value] : recall::pro800::asControllers (preset))
        result[cc] = value;
    for (const auto& c : recall::pro800::controllers)       // to the nearest step, because a morph always sends these
        if (c.steps == 0)
            result[c.cc] = std::min ((int) (recall::pro800::wordAt (preset, c.position) + 256) >> 9, 127);
    result.erase (filterEnvelopeSpeed);
    result.erase (ampEnvelopeSpeed);
    return result;
}

// Measured on firmware 1.4.6: the first controller after a preset with Unison makes it play more voices than it stored.
inline bool hasUnison (const recall::Bytes& preset) { return recall::pro800::byteAt (preset, 82) != 0; }

inline bool envelopeSpeedDiffers (const recall::Bytes& a, const recall::Bytes& b)
{
    using recall::pro800::byteAt;
    return byteAt (a, 79) != byteAt (b, 79) || byteAt (a, 170) != byteAt (b, 170);
}

struct Oscillator { int frequency, saw, triangle, pulse, width, level; };
constexpr Oscillator oscillatorA { 8, 48, 49, 50, 10, 9 }, oscillatorB { 11, 51, 52, 53, 13, 12 };
constexpr int fineB = 14, sync = 54, polyModEnvelope = 26, polyModB = 27, polyModToFrequency = 55, polyModToFilter = 56,
              lfoFrequency = 28, lfoAmount = 29, lfoShape = 57, lfoSpeed = 58, lfoTarget = 59;

inline bool isSwitch (int cc) { return (cc >= 48 && cc <= 79); }

inline Plan makePlan (Controllers a, Controllers b, bool pitchGlides)
{
    for (const auto& [cc, value] : b) a.insert ({ cc, value });   // older presets have fewer controllers
    for (const auto& [cc, value] : a) b.insert ({ cc, value });

    Plan plan;
    plan.start.assign (128, -1);
    plan.weight.assign (128, 1.0f);
    const auto differs = [&] (int cc) { return a[cc] != b[cc]; };

    const auto hasWave = [] (Controllers& c, const Oscillator& o) { return c[o.saw] >= 64 || c[o.triangle] >= 64 || c[o.pulse] >= 64; };
    const auto isHeard = [&] (Controllers& c, const Oscillator& o) { return c[o.level] > 0 && hasWave (c, o); };
    const auto modulates = [] (Controllers& c)   // oscillator B also works on oscillator A and the filter
    {
        return c[sync] >= 64 || (c[polyModB] > 0 && (c[polyModToFrequency] >= 64 || c[polyModToFilter] >= 64));
    };

    // An oscillator that one side does not hear takes its settings from the other side.
    struct Voice { Fade fade = Fade::none; bool dips = false; double at = 0.5; };
    std::array<Voice, 2> voices;
    for (std::size_t i = 0; i < 2; ++i)
    {
        const auto& o = i == 0 ? oscillatorA : oscillatorB;
        auto& v = voices[i];
        const auto heardA = isHeard (a, o), heardB = isHeard (b, o);
        const auto borrow = [&] (Controllers& silent, Controllers& heard, Fade fade)
        {
            v.fade = fade;
            silent[o.level] = 0;
            for (int cc : { o.frequency, o.saw, o.triangle, o.pulse, o.width })
                silent[cc] = heard[cc];
            if (i == 0) silent[sync] = heard[sync];
            else        silent[fineB] = heard[fineB];
        };
        if (! heardA && heardB && (i == 0 || ! modulates (a))) borrow (a, b, Fade::in);
        if (heardA && ! heardB && (i == 0 || ! modulates (b))) borrow (b, a, Fade::out);
        v.dips = v.fade == Fade::none && a[o.level] + b[o.level] > 0
              && (differs (o.saw) || differs (o.triangle) || differs (o.pulse) || (i == 0 && differs (sync)) || (! pitchGlides && differs (o.frequency)));
    }
    for (const auto& o : { oscillatorA, oscillatorB })
    {
        for (int cc : { o.saw, o.triangle, o.pulse })
            plan.guards.push_back ({ cc, { o.level, o.level } });
        if (! pitchGlides)
            plan.guards.push_back ({ o.frequency, { o.level, o.level } });
    }
    plan.guards.push_back ({ sync, { oscillatorA.level, oscillatorA.level } });

    const auto moments = (voices[0].dips ? 1 : 0) + (voices[1].dips ? 1 : 0);
    int moment = 0;
    for (auto& v : voices)
        if (v.dips)
        {
            v.at = momentOf (moment++, moments);
            plan.marks.push_back (v.at);
        }

    const auto polyModChanges = differs (polyModToFrequency) || differs (polyModToFilter);
    auto lfoChanges = false;
    for (int cc : { lfoShape, lfoSpeed, lfoTarget, 74, 75, 76 })
        lfoChanges = lfoChanges || differs (cc);

    for (const auto& [cc, value] : a)
    {
        Lane l;
        l.cell = cc;
        l.from = value;
        l.to = b[cc];
        l.law = isSwitch (cc) ? Law::jump : Law::glide;
        for (std::size_t i = 0; i < 2; ++i)
        {
            const auto& o = i == 0 ? oscillatorA : oscillatorB;
            const auto& v = voices[i];
            if (cc == o.level)
            {
                l.law = Law::level;
                l.fade = v.fade;
                l.at = v.at;
                l.dip = v.dips ? dipWidth (moments) : 0.0;
            }
            if (cc == o.saw || cc == o.triangle || cc == o.pulse || (i == 0 && cc == sync))
                l.at = v.at;
            if (cc == o.frequency && ! pitchGlides)
            {
                l.law = Law::jump;
                l.at = v.at;
            }
            if (i == 1 && cc == fineB && ! pitchGlides && differs (o.frequency))
            {
                l.law = Law::jump;
                l.at = v.at;
            }
        }
        if ((cc == polyModEnvelope || cc == polyModB) && polyModChanges)
            l.law = Law::viaZero;
        if (cc == lfoAmount && lfoChanges)
            l.law = Law::viaZero;
        if (cc == lfoFrequency && differs (lfoSpeed))
            l.law = Law::jump;
        plan.add (l);
    }
    return plan;
}

// `wanted` comes from Plan::guarded.
inline std::optional<int> nextController (const Plan& plan, const Image& known, const Image& wanted)
{
    std::optional<int> best;
    auto highest = 0.0f;
    for (std::size_t cc = 0; cc < wanted.size(); ++cc)
        if (const auto e = plan.error (known, wanted, cc); e > highest)
        {
            highest = e;
            best = (int) cc;
        }
    return best;
}

} // namespace morph::pro
