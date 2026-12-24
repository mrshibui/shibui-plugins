// SPDX-License-Identifier: GPL-3.0-only
// Note and chord names, spelled the way they are written in the key.
#pragma once

#include <juce_core/juce_core.h>
#include "Theory.h"

namespace harmonie
{

inline juce::String noteName (const Key& key, int pitch)
{
    static constexpr const char* letters[] { "C", "D", "E", "F", "G", "A", "B" };
    // The major key with the same notes, with at most six sharps or flats.
    static constexpr std::array<int, 12> letterOf { 0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6 };       // C Db D Eb E F F# G Ab A Bb B
    static constexpr std::array<int, 12> degrees { 0, 0, 1, 2, 2, 3, 3, 4, 4, 5, 6, 6 };        // # below 3 and 6, b above

    const auto distance = wrap (pitch - key.parent);
    const auto degree = degrees[(size_t) distance];
    const auto letter = (letterOf[(size_t) key.parent] + degree) % 7;
    const auto shift = (wrap (pitch - Key::majorSteps[(size_t) letter]) + 6) % 12 - 6;
    return juce::String (letters[letter]) + juce::String::repeatedString (shift < 0 ? "b" : "#", std::abs (shift));
}

inline juce::String chordName (const Key& key, const Chord& c, int bass = -1)
{
    if (! c.exists())
        return "--";
    const auto minor = c.third >= 0 && wrap (c.third - c.root) == 3;
    const auto flatFifth = wrap (c.fifth - c.root) == 6;
    auto name = noteName (key, c.root);
    if (c.third < 0)
        return name + (flatFifth ? "b5" : "5") + (bass >= 0 && wrap (bass) != c.root ? "/" + noteName (key, bass) : juce::String());
    if (c.seventh < 0)
        name << (flatFifth ? "dim" : minor ? "m" : "");
    else
        name << (minor ? "m" : "") << (wrap (c.seventh - c.root) == 11 ? "maj" : "") << (c.ninth >= 0 ? "9" : "7") << (flatFifth ? "b5" : "");
    if (bass >= 0 && wrap (bass) != c.root)
        name << "/" << noteName (key, bass);
    return name;
}

inline juce::String degreeName (const Chord& c)
{
    static constexpr const char* names[] { "I", "II", "III", "IV", "V", "VI", "VII" };
    if (c.degree < 0)
        return {};
    const juce::String name (names[c.degree]);
    return c.third >= 0 && wrap (c.third - c.root) == 3 ? name.toLowerCase() : name;
}

} // namespace harmonie
