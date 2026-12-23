// SPDX-License-Identifier: GPL-3.0-only
// From one JV-1080 patch to another. Addresses and ranges: JV-1080 Owner's Manual, MIDI implementation.
//
// A patch has four tones. A tone that A uses and B does not (or the other way round) is a separate voice: it fades. So
// the tones of B are moved to places that A leaves free where possible, and the whole patch then cross fades. A tone
// that both use glides, and when something in it cannot glide, such as its wave, it dips to silence for a moment.
#pragma once

#include "Lanes.h"

#include <array>
#include <optional>

namespace morph::jv
{

constexpr int commonSize = 0x48, toneSize = 0x81, patchSize = commonSize + 4 * toneSize;
using Patch = std::array<std::uint8_t, patchSize>;

// Offsets in the common part
constexpr int efxType = 0x0c, efxOut = 0x19, efxOutLevel = 0x1a, efxChorusSend = 0x1b, efxReverbSend = 0x1c, efxControl = 0x1d;
constexpr int chorusLevel = 0x21, chorusOut = 0x26, reverbType = 0x27, reverbLevel = 0x28, reverbTime = 0x29, reverbFeedback = 0x2b;
constexpr int tempo = 0x2c, patchLevel = 0x2e, patchPan = 0x2f, analogFeel = 0x30, portamentoTime = 0x39, controlSource2 = 0x3a, structure = 0x44;
// Offsets in a tone
constexpr int toneOn = 0x00, wave = 0x01, coarse = 0x3d, fine = 0x3e, pitchFollow = 0x40, filterType = 0x50, toneLevel = 0x65,
              biasDirection = 0x66, biasLevel = 0x68, toneOut = 0x7d;

constexpr int toneStart (int tone) { return commonSize + tone * toneSize; }

// Which of the 12 EFX values are a choice and cannot glide, one bit each, for the 40 types.
constexpr std::uint16_t efxChoices[40] {
    0x125, 0x004, 0x004, 0x000, 0x100, 0x000, 0x001, 0x010, 0x008, 0x014, 0x000, 0x000, 0x000, 0x001, 0x001, 0x000, 0x019, 0x001, 0x000, 0x000,
    0x000, 0x001, 0x001, 0x001, 0x001, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000 };

inline bool isOn (const Patch& p, int tone)           { return p[(std::size_t) toneStart (tone)] != 0; }
inline int  at (const Patch& p, int tone, int offset) { return p[(std::size_t) (toneStart (tone) + offset)]; }
inline int  structureOf (const Patch& p, int pair)    { return p[(std::size_t) (structure + 2 * pair)]; }
inline bool usesEfx (const Patch& p)
{
    for (int t = 0; t < 4; ++t)
        if (isOn (p, t) && at (p, t, toneOut) == 1)
            return true;
    return false;
}

inline bool pitchDiffers (const Patch& a, const Patch& b, int tone) { return at (a, tone, coarse) != at (b, tone, coarse) || at (a, tone, pitchFollow) != at (b, tone, pitchFollow); }

// What cannot glide, and is heard as a click or another sound: wave, gain, FXM, delay mode, filter type, output.
constexpr int hardOffsets[] { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x09, filterType, toneOut };

inline bool changesHard (const Patch& a, const Patch& b, int tone, bool pitchGlides)
{
    for (int o : hardOffsets)
        if (at (a, tone, o) != at (b, tone, o))
            return true;
    return ! pitchGlides && pitchDiffers (a, b, tone);
}

// The structure of a pair is 0 when its two tones do not influence each other.
inline bool pairChanges (const Patch& a, const Patch& b, int pair, bool pitchGlides)
{
    const auto t = 2 * pair;
    const auto usedByBoth = (isOn (a, t) || isOn (a, t + 1)) && (isOn (b, t) || isOn (b, t + 1));
    const auto joined = structureOf (a, pair) != 0 || structureOf (b, pair) != 0;
    if (! usedByBoth || ! joined)
        return false;
    auto differs = structureOf (a, pair) != structureOf (b, pair) || a[(std::size_t) (structure + 2 * pair + 1)] != b[(std::size_t) (structure + 2 * pair + 1)];
    for (int i : { t, t + 1 })
        differs = differs || isOn (a, i) != isOn (b, i) || (isOn (a, i) && changesHard (a, b, i, pitchGlides));
    return differs;
}

using Order = std::array<int, 4>;   // the tone of B that comes in each place

inline Patch reordered (const Patch& p, const Order& order)
{
    auto result = p;
    for (int t = 0; t < 4; ++t)
        std::copy_n (p.begin() + toneStart (order[(std::size_t) t]), toneSize, result.begin() + toneStart (t));
    if (order[0] / 2 != 0 && order[1] / 2 != 0)   // the pairs changed places
        for (int i = 0; i < 2; ++i)
            std::swap (result[(std::size_t) (structure + i)], result[(std::size_t) (structure + 2 + i)]);
    return result;
}

inline bool isAllowed (const Patch& b, const Order& order)
{
    for (int pair = 0; pair < 2; ++pair)
        if (structureOf (b, pair) != 0)
        {
            const Order kept { 0, 1, 2, 3 }, swapped { 2, 3, 0, 1 };   // joined tones stay together, in the same order
            const auto first = 2 * pair;
            const auto place = (int) (std::find (order.begin(), order.end(), first) - order.begin());
            if (place % 2 != 0 || order[(std::size_t) place + 1] != first + 1 || (order != kept && order != swapped))
                return false;
        }
    return true;
}

// The places for the tones of B that leave the fewest tones to change on the spot.
inline Order bestOrder (const Patch& a, const Patch& b, bool pitchGlides)
{
    Order order { 0, 1, 2, 3 }, best = order;
    auto lowest = 1 << 30;
    do
    {
        if (! isAllowed (b, order))
            continue;
        const auto moved = reordered (b, order);
        auto cost = 0;
        for (int t = 0; t < 4; ++t)
        {
            const auto pair = pairChanges (a, moved, t / 2, pitchGlides);
            if ((isOn (a, t) && isOn (moved, t) && changesHard (a, moved, t, pitchGlides)) || (pair && (isOn (a, t) || isOn (moved, t))))
                cost += 100;
            cost += order[(std::size_t) t] != t ? 1 : 0;
        }
        if (cost < lowest)
        {
            lowest = cost;
            best = order;
        }
    }
    while (std::next_permutation (order.begin(), order.end()));
    return best;
}

inline Plan makePlan (const Patch& a, const Patch& original, bool pitchGlides)
{
    const auto b = reordered (original, bestOrder (a, original, pitchGlides));
    Plan plan;
    plan.start.assign (patchSize, 0);
    plan.weight.assign (patchSize, 1.0f);

    const auto lane = [&] (int cell, Law law, double when = 0.5, int neutral = 0)
    {
        Lane l;
        l.cell = cell;
        l.from = a[(std::size_t) cell];
        l.to = b[(std::size_t) cell];
        l.law = law;
        l.at = when;
        l.neutral = neutral;
        return l;
    };
    const auto differs = [&] (int cell) { return a[(std::size_t) cell] != b[(std::size_t) cell]; };
    const auto glide = [&] (int cell)                             { plan.add (lane (cell, Law::glide)); };
    const auto jump = [&] (int cell, double when = 0.5)           { plan.add (lane (cell, Law::jump, when)); };
    const auto depth = [&] (int cell, bool changes, double when, int neutral) { plan.add (lane (cell, changes ? Law::viaZero : Law::glide, when, neutral)); };
    const auto keep = [&] (int cell, const Patch& from)           { plan.start[(std::size_t) cell] = from[(std::size_t) cell]; };

    const auto guard = [&] (int cell, int level, int other) { plan.guards.push_back ({ cell, { level, other } }); };
    const auto levelOf = [] (int tone) { return toneStart (tone) + toneLevel; };
    guard (efxType, efxOutLevel, efxOutLevel);
    guard (reverbType, reverbLevel, reverbLevel);
    for (int t = 0; t < 4; ++t)
    {
        for (int o : hardOffsets)
            guard (toneStart (t) + o, levelOf (t), levelOf (t));
        if (! pitchGlides)
            for (int o : { coarse, pitchFollow })
                guard (toneStart (t) + o, levelOf (t), levelOf (t));
        if (structureOf (a, t / 2) != 0 || structureOf (b, t / 2) != 0)
            guard (structure + t, levelOf (t / 2 * 2), levelOf (t / 2 * 2 + 1));   // structure and booster of each pair
    }

    //==============================================================================
    // When each tone changes
    std::array<bool, 4> dips {};
    std::array<double, 4> when { 0.5, 0.5, 0.5, 0.5 };
    std::array<bool, 2> pairTogether { pairChanges (a, b, 0, pitchGlides), pairChanges (a, b, 1, pitchGlides) };
    int moments = 0;
    std::array<int, 4> moment {};
    for (int t = 0; t < 4; ++t)
    {
        const auto together = pairTogether[(std::size_t) t / 2];
        dips[(std::size_t) t] = together ? isOn (a, t) || isOn (b, t) : isOn (a, t) && isOn (b, t) && changesHard (a, b, t, pitchGlides);
        moment[(std::size_t) t] = together && t % 2 != 0 ? moment[(std::size_t) t - 1] : (together || dips[(std::size_t) t] ? moments++ : -1);
    }
    for (int t = 0; t < 4; ++t)
        if (moment[(std::size_t) t] >= 0)
            when[(std::size_t) t] = momentOf (moment[(std::size_t) t], moments);
    for (int i = 0; i < moments; ++i)
        plan.marks.push_back (momentOf (i, moments));

    //==============================================================================
    // The common part
    for (int i = 0; i < efxType; ++i)   // the name: nobody hears it, so it can wait
    {
        jump (i);
        plan.weight[(std::size_t) i] = 0.001f;
    }

    if (usesEfx (a) != usesEfx (b) || ! usesEfx (a))
        for (int i = efxType; i < chorusLevel; ++i)
            keep (i, usesEfx (b) ? b : a);   // nobody hears the EFX of the other side
    else
    {
        const auto otherType = differs (efxType);
        jump (efxType);
        const auto choices = efxChoices[std::min<int> (a[efxType], 39)];
        for (int i = 0; i < 12; ++i)
            if (otherType || (choices >> i & 1) != 0)
                jump (efxType + 1 + i);
            else
                glide (efxType + 1 + i);
        jump (efxOut);
        auto level = lane (efxOutLevel, Law::level);
        level.dip = otherType || differs (efxOut) ? 0.08 : 0.0;
        plan.add (level);
        if (otherType && std::find (plan.marks.begin(), plan.marks.end(), 0.5) == plan.marks.end())
            plan.marks.push_back (0.5);
        glide (efxChorusSend);
        glide (efxReverbSend);
        for (int i = 0; i < 4; i += 2)
        {
            jump (efxControl + i);
            depth (efxControl + i + 1, differs (efxControl + i), 0.5, 63);
        }
    }

    // An effect that one side does not use takes its settings from the other side, and only its level moves.
    const auto unusedBy = [] (const Patch& p, int level) { return p[(std::size_t) level] == 0; };
    glide (chorusLevel);
    for (int i = chorusLevel + 1; i <= chorusOut; ++i)
        if (unusedBy (a, chorusLevel))      keep (i, b);
        else if (unusedBy (b, chorusLevel)) keep (i, a);
        else if (i == chorusOut)            jump (i);
        else                                glide (i);

    auto reverb = lane (reverbLevel, Law::level);
    const auto bothUseReverb = ! unusedBy (a, reverbLevel) && ! unusedBy (b, reverbLevel);
    reverb.dip = bothUseReverb && differs (reverbType) ? 0.08 : 0.0;
    plan.add (reverb);
    for (int i : { reverbType, reverbTime, reverbTime + 1, reverbFeedback })
        if (unusedBy (a, reverbLevel))      keep (i, b);
        else if (unusedBy (b, reverbLevel)) keep (i, a);
        else if (i == reverbType)           jump (i);
        else                                glide (i);

    for (int i = tempo; i < structure; ++i)
        if (i == patchLevel || i == patchPan || i == analogFeel || i == portamentoTime)
            glide (i);
        else
            jump (i);

    for (int pair = 0; pair < 2; ++pair)
    {
        const auto t = 2 * pair;
        const auto usedByA = isOn (a, t) || isOn (a, t + 1), usedByB = isOn (b, t) || isOn (b, t + 1);
        for (int i : { structure + 2 * pair, structure + 2 * pair + 1 })
            if (usedByA && usedByB)
                jump (i, when[(std::size_t) t]);
            else
                keep (i, usedByB ? b : a);
    }

    //==============================================================================
    // The tones
    for (int t = 0; t < 4; ++t)
    {
        const auto base = toneStart (t);
        const auto onA = isOn (a, t), onB = isOn (b, t);
        const auto moves = when[(std::size_t) t];

        // On from the start, also when it is still silent: a chord that is held during the morph then has this tone too.
        plan.start[(std::size_t) base] = onA || onB ? 1 : 0;
        auto level = lane (base + toneLevel, Law::level, moves);
        level.fade = onA == onB ? Fade::none : onB ? Fade::in : Fade::out;
        level.dip = dips[(std::size_t) t] ? dipWidth (moments) : 0.0;
        if (onA || onB)
        {
            if (! onA) level.from = 0;
            if (! onB) level.to = 0;
            plan.add (level);
        }
        else
            keep (base + toneLevel, a);

        if (! (onA && onB))
        {
            for (int o = 1; o < toneSize; ++o)
                if (o != toneLevel)
                    keep (base + o, onB ? b : a);
            continue;
        }

        const auto pitchJumps = ! pitchGlides && pitchDiffers (a, b, t);
        const auto lfoChanges = [&] (int lfo)
        {
            const auto o = base + 0x2d + 8 * lfo;
            return differs (o) || differs (o + 3) || differs (o + 7);   // waveform, offset, external sync
        };
        for (int o = 1; o < toneSize; ++o)
        {
            const auto cell = base + o;
            if (o == toneLevel)
                continue;
            if (o >= 0x15 && o < 0x2d)   // three controllers with four destinations each
            {
                const auto index = o - 0x15, controller = index / 8;
                if (index % 2 == 0)
                    jump (cell, moves);
                else
                {
                    const auto source = controller > 0 && differs (controlSource2 + controller - 1);
                    depth (cell, differs (cell - 1) || source, differs (cell - 1) ? moves : 0.5, 63);
                }
                continue;
            }
            switch (o)
            {
                case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x09:   // wave, FXM, delay mode
                case 0x0c: case 0x0d: case 0x0e: case 0x0f:                                               // ranges
                case 0x10: case 0x11: case 0x12: case 0x13: case 0x14:                                    // switches
                case 0x2d: case 0x2e: case 0x30: case 0x32: case 0x34:                                    // LFO 1
                case 0x35: case 0x36: case 0x38: case 0x3a: case 0x3c:                                    // LFO 2
                case filterType: case 0x56: case biasDirection: case 0x69: case toneOut:
                    jump (cell, moves);
                    break;

                case coarse:
                case fine:
                    if (pitchJumps)
                        jump (cell, moves);
                    else
                    {
                        const auto cents = [&] (const Patch& p) { return (at (p, t, coarse) - 48) * 100 + at (p, t, fine) - 50; };
                        auto l = lane (cell, o == coarse ? Law::coarse : Law::fine, 0.5, o == coarse ? 48 : 50);
                        l.from = cents (a);
                        l.to = cents (b);
                        plan.add (l);
                    }
                    break;
                case pitchFollow:
                    plan.add (lane (cell, pitchJumps ? Law::jump : Law::glide, moves));
                    break;

                case biasLevel:                       depth (cell, differs (base + biasDirection), moves, 7); break;
                case 0x4e: case 0x63: case 0x75: case 0x7b: depth (cell, lfoChanges (0), moves, 63); break;
                case 0x4f: case 0x64: case 0x76: case 0x7c: depth (cell, lfoChanges (1), moves, 63); break;
                default:                              glide (cell); break;
            }
        }
    }

    // A sounding note follows these at once. Most other values are only heard in the next note, so they can wait a little.
    for (int t = 0; t < 4; ++t)
        for (int o : { 0x51, 0x53, 0x77, 0x7e, 0x7f, 0x80 })   // cutoff, resonance, pan and the sends
            plan.weight[(std::size_t) (toneStart (t) + o)] *= 3.0f;
    return plan;
}

//==============================================================================
struct Stretch { int block = 0, offset = 0, size = 0; };   // block 0 is the common part, 1 to 4 are the tones

constexpr int blockStart (int block) { return block == 0 ? 0 : toneStart (block - 1); }
constexpr int blockSize (int block)  { return block == 0 ? commonSize : toneSize; }

// The next message: the stretch of bytes that brings the synth closest to where it has to be, for the time it takes.
// Notes on the same cable wait for a message, so it never gets longer than asked, or a little when bytes belong together.
// `wanted` comes from Plan::guarded.
inline std::optional<Stretch> nextStretch (const Plan& plan, const Image& known, const Image& wanted, int longest)
{
    constexpr auto overhead = 70.0f;   // header, checksum and the pause after a message, in bytes
    std::optional<Stretch> best;
    auto highest = 0.0f;
    for (int block = 0; block < 5; ++block)
    {
        const auto start = blockStart (block), size = blockSize (block);
        for (int first = 0; first < size; ++first)
        {
            if (plan.error (known, wanted, (std::size_t) (start + first)) <= 0.0f)
                continue;
            auto sum = 0.0f;
            for (int i = first; i < std::min (size, first + longest); ++i)
            {
                const auto e = plan.error (known, wanted, (std::size_t) (start + i));
                if (e <= 0.0f)
                    continue;
                sum += e;
                const auto length = i - first + 1;
                if (const auto score = sum / (overhead + (float) length); score > highest)
                {
                    highest = score;
                    best = Stretch { block, first, length };
                }
            }
        }
    }
    if (! best)
        return best;

    // These belong together: the JV should not see half of a change.
    const auto together = [&] (int start, int size)
    {
        auto& s = *best;
        const auto end = std::max (s.offset + s.size, start + size);
        if (s.offset < start + size && s.offset + s.size > start)
        {
            s.offset = std::min (s.offset, start);
            s.size = end - s.offset;
        }
    };
    if (best->block == 0)
    {
        together (0, 12);          // name
        if (known[efxType] != wanted[efxType])
            together (efxType, 13);
        together (tempo, 2);
    }
    else
    {
        together (wave, 4);
        together (0x0c, 2);        // velocity range
        together (0x0e, 2);        // key range
        together (coarse, 2);
    }
    return best;
}

} // namespace morph::jv
