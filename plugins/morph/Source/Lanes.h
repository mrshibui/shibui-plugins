// SPDX-License-Identifier: GPL-3.0-only
// How one value of a sound gets from A to B. A plan is a list of these lanes over an image of the synth: bytes for the
// JV-1080, controllers for the PRO-800. Plain C++ without JUCE.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace morph
{

enum class Law
{
    glide,      // a straight line
    jump,       // from A to B at one moment
    viaZero,    // to a neutral value first, then on to B: for a depth whose destination changes on the way
    level,      // a loudness: fades and dips, see below
    coarse,     // from and to are cents; this lane holds the whole semitones, the lane `fine` the rest
    fine
};

enum class Fade { none, in, out };

struct Lane
{
    int cell = 0;                 // where in the image
    int from = 0, to = 0;
    Law law = Law::glide;
    double at = 0.5;              // the moment of a jump, or of the neutral value
    int neutral = 0;
    Fade fade = Fade::none;       // level only: this voice exists on one side only
    double dip = 0.0;             // level only: silent around `at`, over this distance to both sides
};

// A voice has to be silent a little before and after its jump, because MIDI takes time.
inline double dipGain (double p, double at, double width)
{
    if (width <= 0.0)
        return 1.0;
    constexpr auto silentPart = 0.2;
    return std::clamp ((std::abs (p - at) / width - silentPart) / (1.0 - silentPart), 0.0, 1.0);
}

inline int valueAt (const Lane& l, double p)
{
    const auto line = [] (double a, double b, double x) { return a + (b - a) * x; };
    const auto round = [] (double v) { return (int) std::floor (v + 0.5); };
    constexpr auto quarterTurn = 1.5707963267948966;
    switch (l.law)
    {
        case Law::glide:   return round (line (l.from, l.to, p));
        case Law::jump:    return p < l.at ? l.from : l.to;
        case Law::viaZero: return round (p < l.at ? line (l.from, l.neutral, p / l.at) : line (l.neutral, l.to, (p - l.at) / (1.0 - l.at)));
        case Law::level:
        {
            // Two voices that cross fade keep the same power together.
            const auto level = l.fade == Fade::in ? l.to * std::sin (p * quarterTurn)
                             : l.fade == Fade::out ? l.from * std::cos (p * quarterTurn)
                             : line (l.from, l.to, p);
            return round (level * dipGain (p, l.at, l.dip));
        }
        case Law::coarse:  return round (line (l.from, l.to, p) / 100.0) + l.neutral;
        case Law::fine:
        {
            const auto cents = line (l.from, l.to, p);
            return std::clamp (round (cents - 100.0 * std::floor (cents / 100.0 + 0.5)), -50, 50) + l.neutral;
        }
    }
    return l.from;
}

using Image = std::vector<int>;   // -1: not used, or not known

struct Plan
{
    std::vector<Lane> lanes;
    Image start;                  // everything that stays the same, and room for the lanes
    std::vector<float> weight;    // how much a difference of one step matters, for each cell
    std::vector<double> marks;    // the moments at which a voice changes in a way that cannot glide
    int gliding = 0;              // for the window

    // A cell that is heard as a click when it changes, and the one or two levels that have to be 0 at that moment.
    struct Guard { int cell; std::array<int, 2> levels; };
    std::vector<Guard> guards;

    Image at (double p) const
    {
        auto image = start;
        for (const auto& l : lanes)
            image[(std::size_t) l.cell] = valueAt (l, p);
        return image;
    }

    void add (Lane l)
    {
        // A jump counts as a big difference at once. A step of a level is heard sooner than one of another value.
        weight[(std::size_t) l.cell] = l.law == Law::jump ? 1.0f : l.law == Law::level ? 1.0f / 8.0f : 1.0f / 32.0f;
        if (l.from != l.to || l.law == Law::level)
        {
            if (l.from != l.to)
                gliding += l.law == Law::jump ? 0 : 1;
            lanes.push_back (l);
        }
        else
            start[(std::size_t) l.cell] = valueAt (l, 0.0);
    }

    // What to send now, given what the synth has. In a slow morph a voice is already silent when it has to jump. When the
    // morph goes faster than the cable, or leaps, this silences the voice first and brings it back after the jump.
    Image guarded (const Image& known, Image wanted) const
    {
        const auto target = wanted;
        for (const auto& g : guards)
            if (const auto cell = (std::size_t) g.cell; known[cell] != target[cell])
                for (const auto level : g.levels)
                {
                    wanted[(std::size_t) level] = 0;
                    if (known[(std::size_t) level] > 0)
                        wanted[cell] = known[cell];
                }
        return wanted;
    }

    // The weight of what is still wrong in one cell.
    float error (const Image& known, const Image& wanted, std::size_t cell) const
    {
        if (wanted[cell] < 0 || known[cell] == wanted[cell])
            return 0.0f;
        if (known[cell] < 0)
            return 1.0f;
        return std::min (4.0f, (float) std::abs (known[cell] - wanted[cell]) * weight[cell]);
    }
};

// Spreads the moments of change over the morph, so that the sound as a whole never falls silent when more than one
// voice has to change.
inline double momentOf (int index, int count) { return (index + 1.0) / (count + 1.0); }
inline double dipWidth (int count)            { return std::min (0.5 / (count + 1.0), 0.12); }

} // namespace morph
