// SPDX-License-Identifier: GPL-3.0-only
// Keys, chords and the choice of a chord for a melody note. No JUCE in here, so that it can be tested on its own.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace harmonie
{

enum class Scale : int { major, minor, naturalMinor, dorian, phrygian, lydian, mixolydian };
enum class Colour : int { fifths, triads, sevenths, ninths };
enum class Spacing : int { close, open, wide };

inline constexpr int numScales = 7, numDegrees = 7, maxVoices = 6;     // voices includes the melody

struct Settings
{
    int key = 0;                                 // 0 = C
    Scale scale = Scale::major;
    std::array<int, numDegrees> chordFor {};     // for each note of the scale: 0 = automatic, 1 to 7 = chord on that degree
    Colour colour = Colour::triads;
    Spacing spacing = Spacing::open;
    int voices = 4;
    double motion = 0.6;                         // 0 = keep the chord when it fits, 1 = change it on every note
    bool borrow = true;                          // chords from outside the key, for melody notes from outside the key
    int lowest = 36;                             // no chord note below this

    int change = 0;                              // new chord: 0 = with every note, 1 = every beat, 2 = every two beats, 3 = every bar
    double velocity = 0.85;                      // of the chord notes, compared with the melody
    double overlapMs = 20.0;                     // how long the old notes may sound into the new chord
    bool hold = true;                            // chord notes that stay the same are not played again
    bool singleLine = true;                      // a new melody note ends the one before
    bool playMelody = true;
    int keyswitchesBelow = 21;                   // 0 = off

    bool operator== (const Settings&) const = default;
};

constexpr int wrap (int pitch) { return ((pitch % 12) + 12) % 12; }

//==============================================================================
// Every scale here is a major scale that starts on another note. That gives the notes and also their names.
struct Key
{
    static constexpr std::array<int, 7> majorSteps { 0, 2, 4, 5, 7, 9, 11 };

    constexpr Key (int tonicPitch, Scale s) : tonic (wrap (tonicPitch)), scale (s)
    {
        constexpr std::array<int, numScales> starts { 0, 5, 5, 1, 2, 3, 4 };
        start = starts[(size_t) s];
        parent = wrap (tonic - majorSteps[(size_t) start]);
    }

    constexpr int note (int degree) const { return wrap (parent + majorSteps[(size_t) ((start + degree) % 7)]); }

    // In a minor key the chord on the fifth degree is major, with the raised leading note.
    constexpr int raised() const { return scale == Scale::minor ? wrap (tonic + 11) : -1; }
    constexpr int leading() const { return scale == Scale::minor || wrap (note (6) + 1) == tonic ? wrap (tonic + 11) : -1; }

    constexpr int degreeOf (int pitch) const
    {
        for (int d = 0; d < numDegrees; ++d)
            if (note (d) == wrap (pitch))
                return d;
        return -1;
    }
    constexpr bool contains (int pitch) const { return degreeOf (pitch) >= 0 || wrap (pitch) == raised(); }

    int tonic, start = 0, parent = 0;
    Scale scale;
};

struct Chord
{
    int root = -1, third = -1, fifth = -1, seventh = -1, ninth = -1;     // pitch classes, -1 = not in the chord
    int degree = -1;                                                    // -1 = borrowed
    int target = -1;                                                    // a borrowed dominant wants to go to this root

    bool exists() const { return root >= 0; }
    unsigned mask() const
    {
        auto bits = 0u;
        for (const auto n : { root, third, fifth, seventh, ninth })
            if (n >= 0)
                bits |= 1u << n;
        return bits;
    }
    bool contains (int pitch) const { return ((mask() >> wrap (pitch)) & 1u) != 0; }
    bool operator== (const Chord&) const = default;
};

// The chord on a degree of the key. The melody note decides between the major and the minor chord on five in minor.
inline Chord makeChord (const Key& key, int degree, Colour colour, int melody)
{
    const auto raise = [&] (int d)
    {
        const auto n = key.note (d);
        return degree == 4 && key.raised() >= 0 && d % 7 == 6 && wrap (melody) != n ? key.raised() : n;
    };
    Chord c;
    c.degree = degree;
    c.root = key.note (degree);
    c.fifth = raise (degree + 4);
    if (colour >= Colour::triads || wrap (melody) == key.raised())      // that note only fits as a third
        c.third = raise (degree + 2);
    if (colour >= Colour::sevenths)
        c.seventh = raise (degree + 6);
    if (colour == Colour::ninths && wrap (key.note (degree + 1) - c.root) == 2)      // a minor ninth is too harsh
        c.ninth = key.note (degree + 1);
    return c;
}

//==============================================================================
struct Voicing
{
    int melody = -1, count = 0;                          // count is without the melody
    std::array<int, maxVoices - 1> pitches {};           // from high to low
};

struct Choice { Chord chord; Voicing voicing; };

// Tries every fitting chord in every position below the melody and takes the cheapest. The costs are ordinary harmony
// lessons: move little, no parallel fifths, falling fifths between the roots, the root in the bass.
class Harmoniser
{
public:
    // "only" keeps the chord and looks for a new position. The result has no chord when there is no room for one.
    Choice choose (const Settings& s, int melody, const Choice& before, const Chord* only = nullptr)
    {
        settings = &s;
        previous = &before;
        const Key key (s.key, s.scale);
        leadingNote = key.leading();

        std::array<Candidate, 16> candidates;
        const auto numCandidates = only != nullptr ? (candidates[0] = { *only, 0.0f }, 1) : collect (key, melody, candidates);

        Choice result;
        for (auto count = std::clamp (s.voices, 2, maxVoices) - 1; count > 0 && result.voicing.count == 0; --count)
        {
            best = std::numeric_limits<float>::max();
            work.melody = melody;
            work.count = count;
            follows = before.voicing.count == count && before.voicing.melody >= 0;
            for (int i = 0; i < numCandidates; ++i)
            {
                current = &candidates[(size_t) i].chord;
                mask = current->mask();
                place (0, melody, candidates[(size_t) i].cost, result);
            }
        }
        return result;
    }

private:
    struct Candidate { Chord chord; float cost = 0.0f; };

    //==============================================================================
    int collect (const Key& key, int melody, std::array<Candidate, 16>& list) const
    {
        const auto& s = *settings;
        auto n = 0;
        const auto add = [&] (const Chord& c, float cost) { if (n < (int) list.size()) list[(size_t) n++] = { c, cost + step (c, key, melody) }; };

        const auto degree = key.degreeOf (melody);
        if (degree >= 0 && s.chordFor[(size_t) degree] > 0)
        {
            add (makeChord (key, std::min (s.chordFor[(size_t) degree], numDegrees) - 1, s.colour, melody), 0.0f);
            return n;
        }
        if (key.contains (melody))
        {
            for (int d = 0; d < numDegrees; ++d)
            {
                const auto c = makeChord (key, d, s.colour, melody);
                if (! c.contains (melody))
                    continue;
                auto cost = degreeCosts[(size_t) s.scale][(size_t) d];
                if (wrap (c.fifth - c.root) == 6)
                    cost += d == 1 ? 6.0f : (s.colour >= Colour::sevenths ? 12.0f : 20.0f);
                if (wrap (melody) == c.seventh) cost += 7.0f;
                if (wrap (melody) == c.ninth)   cost += 10.0f;
                add (c, cost);
            }
            return n;
        }

        // From outside the key: major and minor chords in which only the melody note is strange.
        for (int root = 0; root < 12; ++root)
            for (const auto third : { 4, 3 })
            {
                Chord c { root, wrap (root + third), wrap (root + 7), -1, -1, -1, -1 };
                if (! c.contains (melody))
                    continue;
                auto strange = 0;
                for (const auto p : { c.root, c.third, c.fifth })
                    strange += ! key.contains (p) && p != wrap (melody);
                if (strange > 0)
                    continue;
                auto cost = third == 4 ? 9.0f : 11.0f;
                if (third == 4 && c.third == wrap (melody) && key.contains (root + 5))
                {
                    cost = 4.0f;
                    c.target = wrap (root + 5);
                    if (s.colour >= Colour::sevenths && key.contains (root + 10))
                        c.seventh = wrap (root + 10);
                }
                if (s.colour == Colour::fifths && c.third != wrap (melody))
                    c.third = -1;
                add (c, cost);
            }
        return n;
    }

    // What it costs to go from the previous chord to this one.
    float step (const Chord& c, const Key& key, int melody) const
    {
        const auto& last = previous->chord;
        if (! last.exists())
            return c.degree == 0 ? 0.0f : 8.0f;                 // begin at home when that fits
        if (last.root == c.root && last.third == c.third)
            return -20.0f + 48.0f * (float) settings->motion - (melody == previous->voicing.melody ? 8.0f : 0.0f);
        if (last.target >= 0)
            return c.root == last.target ? -6.0f : 6.0f;
        if (last.degree < 0 || c.degree < 0)
            return 3.0f;

        static constexpr std::array<float, 7> moves { 0.0f, 2.0f, 5.0f, 0.0f, 3.0f, 2.0f, 3.0f };     // steps up in the scale
        auto cost = moves[(size_t) ((c.degree - last.degree + 7) % 7)];
        if (last.degree == 4 && key.leading() >= 0)             // the dominant goes home, not back
            cost += c.degree == 0 ? -5.0f : (c.degree == 3 || c.degree == 1 ? 5.0f : 0.0f);
        return cost;
    }

    //==============================================================================
    // Adds the voices one by one, from high to low. A cost never goes down, so a line that is too dear can stop.
    void place (int voice, int above, float cost, Choice& result)
    {
        const auto count = work.count;
        if (voice >= count || voice >= maxVoices - 1)
        {
            cost += finish();
            if (cost < best)
            {
                best = cost;
                result = { *current, work };
            }
            return;
        }
        const auto bass = voice == count - 1 && count > 1;
        const auto kind = (size_t) settings->spacing;
        static constexpr std::array<int, 3> widest { 9, 12, 16 };
        const auto end = std::max (settings->lowest, above - (bass ? 24 : widest[kind]));
        for (int pitch = above - 1; pitch >= end; --pitch)
            if (((mask >> wrap (pitch)) & 1u) != 0)
            {
                work.pitches[(size_t) voice] = pitch;
                const auto next = cost + weigh (voice, pitch, above, bass);
                if (next < best)
                    place (voice + 1, pitch, next, result);
            }
    }

    float weigh (int voice, int pitch, int above, bool bass) const
    {
        static constexpr std::array<float, 3> gaps { 4.0f, 7.0f, 9.0f }, bassGaps { 5.0f, 11.0f, 16.0f };
        const auto kind = (size_t) settings->spacing;
        const auto gap = above - pitch;
        auto cost = 0.35f * std::abs ((float) gap - (bass ? bassGaps : gaps)[kind]);
        if (gap <= 2)
            cost += gap == 1 ? 6.0f : 2.0f;
        if (pitch < 48 && gap < 7)                       // low notes close together sound muddy
            cost += 6.0f;
        if (pitch < 41 && gap < 12)
            cost += 6.0f;
        if (bass && settings->spacing != Spacing::close)
            cost += 0.15f * (float) std::max (0, pitch - 55);

        const auto old = previous->voicing.pitches[(size_t) voice];
        if (follows)
        {
            const auto distance = (float) std::abs (pitch - old);
            cost += (bass ? 0.2f : 1.5f / (float) std::max (3, work.count)) * (distance + std::max (0.0f, distance - 5.0f));
        }
        for (int other = -1; other < voice; ++other)
        {
            const auto now = other < 0 ? work.melody : work.pitches[(size_t) other];
            if (wrap (now - pitch) == 1)                 // a minor second or ninth
                cost += 5.0f;
            if (! follows || settings->colour == Colour::fifths || work.count == 1)
                continue;
            const auto then = other < 0 ? previous->voicing.melody : previous->voicing.pitches[(size_t) other];
            const auto interval = wrap (now - pitch);
            if ((interval == 0 || interval == 7) && wrap (then - old) == interval && (now - then) * (pitch - old) > 0)
                cost += other < 0 && bass ? 8.0f : 6.0f;
        }
        return cost;
    }

    float finish() const
    {
        const auto& c = *current;
        if (work.count == 1)             // one voice below the melody: thirds and sixths
        {
            static constexpr std::array<float, 12> intervals { 15, 12, 8, 0, 0, 5, 9, 4, 0, 0, 7, 10 };
            const auto fifths = settings->colour == Colour::fifths;
            const auto interval = wrap (work.melody - work.pitches[0]);
            return fifths ? (interval == 7 ? 0.0f : interval == 5 ? 1.0f : 4.0f) : intervals[(size_t) interval];
        }

        std::array<int, 12> used {};
        ++used[(size_t) wrap (work.melody)];
        for (int i = 0; i < work.count; ++i)
            ++used[(size_t) wrap (work.pitches[(size_t) i])];
        const auto times = [&] (int note) { return note < 0 ? 0 : used[(size_t) note]; };
        const auto missing = [&] (int note) { return note >= 0 && used[(size_t) note] == 0; };

        const auto small = work.count == 2;
        auto cost = 0.0f;
        if (missing (c.root))    cost += small ? 6.0f : 20.0f;
        if (missing (c.third))   cost += small ? 12.0f : 20.0f;
        if (missing (c.fifth))   cost += wrap (c.fifth - c.root) == 7 ? 1.0f : 6.0f;
        if (missing (c.seventh)) cost += 5.0f;
        if (missing (c.ninth))   cost += 4.0f;
        if (times (c.third) > 1)     cost += 3.0f * (float) (times (c.third) - 1);
        if (times (c.seventh) > 1)   cost += 6.0f;
        if (times (c.ninth) > 1)     cost += 3.0f;
        if (times (leadingNote) > 1) cost += 6.0f;

        const auto lowest = wrap (work.pitches[(size_t) work.count - 1]);
        const auto rich = c.seventh >= 0 ? 6.0f : 0.0f;          // a seventh or ninth chord needs its root to be clear
        if (lowest == c.third)       cost += rich + (small ? 2.0f : 4.0f);
        else if (lowest == c.fifth)  cost += rich + (small ? 5.0f : 12.0f);
        else if (lowest != c.root)   cost += rich + 10.0f;
        return cost;
    }

    // How much each chord belongs to its scale.
    static constexpr std::array<std::array<float, numDegrees>, numScales> degreeCosts {{
        {{ 0, 3, 6, 1.5f, 0.5f, 2, 3 }},         // major
        {{ 0, 3, 3, 1.5f, 0, 2, 4 }},            // minor
        {{ 0, 3, 2, 1, 2.5f, 1.5f, 1 }},         // natural minor
        {{ 0, 3, 3, 1, 3, 3, 2 }},               // dorian
        {{ 0, 1, 4, 3, 3, 3, 2 }},               // phrygian
        {{ 0, 1, 4, 3, 2, 3, 3 }},               // lydian
        {{ 0, 4, 4, 2, 3, 4, 1 }},               // mixolydian
    }};

    const Settings* settings = nullptr;
    const Choice* previous = nullptr;
    const Chord* current = nullptr;
    unsigned mask = 0;
    int leadingNote = -1;
    bool follows = false;
    float best = 0.0f;
    Voicing work;
};

} // namespace harmonie
