// SPDX-License-Identifier: GPL-3.0-only
// The tunings, and reading and writing Scala files. No JUCE in here, so that it can be tested on its own.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace stemming
{

using Cents = std::array<double, 12>;      // for C, C#, D ... B: how far each note is from equal temperament

inline constexpr std::array<const char*, 12> noteNames { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B" };

namespace detail
{
    inline double fromRatio (double ratio) { return 1200.0 * std::log2 (ratio); }

    // Eb Bb F C G D A E B F# C# G#, seen from C: eleven equal fifths, and what is left over is the wolf.
    inline Cents fromFifth (double fifth)
    {
        Cents result {};
        for (int i = -3; i <= 8; ++i)
            result[(size_t) ((i * 7 + 84) % 12)] = i * (fifth - 700.0);
        return result;
    }

    inline Cents fromScale (const Cents& scale)
    {
        Cents result {};
        for (size_t i = 0; i < 12; ++i)
            result[i] = scale[i] - 100.0 * (double) i;
        return result;
    }

    inline Cents fromRatios (const Cents& ratios)
    {
        Cents result {};
        for (size_t i = 0; i < 12; ++i)
            result[i] = fromRatio (ratios[i]) - 100.0 * (double) i;
        return result;
    }
}

struct Preset { const char* name; const char* description; Cents cents; };

inline constexpr int numPresets = 11, ownTuning = 11;      // the twelfth choice is the player's own

inline const std::array<Preset, numPresets>& presets()
{
    using namespace detail;
    static const auto justFifth = fromRatio (1.5), comma = fromRatio (81.0 / 80.0), pythagoreanComma = 12.0 * justFifth - 8400.0;
    static const auto sixth = pythagoreanComma / 6.0;
    // Fifths up from C, for the well temperaments that are built from two sizes of fifths.
    static const auto well = [] (int firstTempered, int lastTempered)     // F = -1, C = 0, G = 1 ...
    {
        Cents result {};
        auto cents = 0.0;
        for (int i = 0; i < 11; ++i)
        {
            cents += justFifth - 700.0 - (i >= firstTempered && i <= lastTempered ? sixth : 0.0);
            result[(size_t) (((i + 1) * 7) % 12)] = cents;
        }
        return result;
    };
    static const std::array<Preset, numPresets> all {{
        { "EQUAL", "Every key the same: what you are used to", {} },
        { "PYTHAGOREAN", "Middle Ages: pure fifths, bright thirds", fromFifth (justFifth) },
        { "MEANTONE 1/4", "Renaissance: pure thirds, one key area", fromFifth (justFifth - comma / 4.0) },
        { "MEANTONE 1/6", "Baroque: a milder meantone", fromFifth (justFifth - comma / 6.0) },
        { "WERCKMEISTER III", "Baroque: every key usable, each with its own colour",
          fromScale ({ 0, 90.225, 192.180, 294.135, 390.225, 498.045, 588.270, 696.090, 792.180, 888.270, 996.090, 1092.180 }) },
        { "KIRNBERGER III", "Baroque: a pure third on the home note",
          fromScale ({ 0, 90.225, 193.157, 294.135, 386.314, 498.045, 590.224, 696.578, 792.180, 889.735, 996.090, 1088.269 }) },
        { "VALLOTTI", "18th century: mild, every key usable", well (0, 4) },          // F-C is the twelfth fifth, tempered too
        { "YOUNG", "1800: like Vallotti, one fifth further", well (0, 5) },
        { "JUST", "Pure chords, close to the home note", fromRatios ({ 1.0, 16.0 / 15, 9.0 / 8, 6.0 / 5, 5.0 / 4, 4.0 / 3, 45.0 / 32,
                                                                    3.0 / 2, 8.0 / 5, 5.0 / 3, 9.0 / 5, 15.0 / 8 }) },
        { "HARMONICS", "The overtones of the home note", fromRatios ({ 1.0, 17.0 / 16, 18.0 / 16, 19.0 / 16, 20.0 / 16, 21.0 / 16, 22.0 / 16,
                                                                       24.0 / 16, 26.0 / 16, 27.0 / 16, 28.0 / 16, 30.0 / 16 }) },
        { "RAST", "Arabic: the third and seventh a quarter tone lower", { 0, 0, 0, 0, -50, 0, 0, 0, 0, 0, 0, -50 } },
    }};
    return all;
}

// The tuning on another home note. The A always stays where it is, because the pitch is set there.
inline Cents onKey (const Cents& fromC, int key)
{
    Cents result {};
    for (int i = 0; i < 12; ++i)
        result[(size_t) ((i + key) % 12)] = fromC[(size_t) i];
    const auto a = result[9];
    for (auto& cents : result)
        cents -= a;
    return result;
}

//==============================================================================
struct Scale
{
    std::string name;
    Cents cents {};
    std::optional<int> key;                 // the note of the first degree, if the file says so
};

inline std::string trim (const std::string& text)
{
    const auto first = text.find_first_not_of (" \t\r");
    return first == std::string::npos ? std::string() : text.substr (first, text.find_last_not_of (" \t\r") - first + 1);
}

inline std::optional<double> parseNumber (const std::string& text)
{
    std::istringstream in (text);
    in.imbue (std::locale::classic());
    double value = 0;
    if (! (in >> value) || in.peek() != std::char_traits<char>::eof() || ! std::isfinite (value))
        return {};
    return value;
}

// A pitch in a Scala file: cents when there is a point in it, and otherwise a ratio such as 3/2 or 2.
inline std::optional<double> parsePitch (const std::string& line)
{
    const auto text = trim (line);
    const auto word = text.substr (0, text.find_first_of (" \t"));
    if (word.find ('.') != std::string::npos)
        return parseNumber (word);
    const auto slash = word.find ('/');
    const auto above = parseNumber (word.substr (0, slash));
    const auto below = slash == std::string::npos ? std::optional<double> (1.0) : parseNumber (word.substr (slash + 1));
    if (! above || ! below || *above <= 0 || *below <= 0)
        return {};
    return detail::fromRatio (*above / *below);
}

// Reads .scl and Ableton's .ascl. Without a result, "error" says why.
inline std::optional<Scale> readScala (const std::string& text, std::string& error)
{
    Scale scale;
    std::vector<double> pitches;
    int line = 0, count = 0;
    std::istringstream in (text);
    for (std::string raw; std::getline (in, raw);)
    {
        if (! raw.empty() && raw[0] == '!')
        {
            std::istringstream words (raw.substr (1));
            std::string first, second, note;
            if (words >> first >> second >> note && first == "@ABL" && second == "NOTE_NAMES")
                for (int i = 0; i < 12; ++i)
                    if (note == noteNames[(size_t) i])
                        scale.key = i;
            continue;
        }
        if (line == 0)
            scale.name = trim (raw);
        else if (line == 1)
        {
            const auto number = parseNumber (trim (raw).substr (0, trim (raw).find_first_of (" \t")));
            if (! number)
                return error = "This is not a Scala file.", std::nullopt;
            count = (int) std::clamp (*number, 0.0, 10000.0);
            if (count != 12)
                return error = "This scale has " + std::to_string (count) + " notes. Stemming needs 12, one for each key.", std::nullopt;
        }
        else if ((int) pitches.size() < count)
        {
            const auto pitch = parsePitch (raw);
            if (! pitch)
                return error = "This is not a Scala file.", std::nullopt;
            pitches.push_back (*pitch);
        }
        ++line;
    }
    if (count != 12 || pitches.size() != 12)
        return error = "This is not a Scala file.", std::nullopt;
    if (std::abs (pitches[11] - 1200.0) > 0.5)
        return error = "This scale does not repeat at the octave, so it does not fit on the keyboard.", std::nullopt;
    for (size_t i = 0; i < 11; ++i)
        scale.cents[i + 1] = pitches[i] - 100.0 * (double) (i + 1);
    for (int key = 0; key < 12; ++key)
        for (const auto cents : onKey (scale.cents, key))
            if (std::abs (cents) > 100.0)
                return error = "Some notes of this scale are more than a semitone away from their key.", std::nullopt;
    return scale;
}

// Writes the tuning from C up. With "pitch" the file also gets the extra lines of Ableton's .ascl.
inline std::string writeScala (const std::string& name, const Cents& cents, std::optional<double> pitch)
{
    const auto number = [] (double value, int decimals)
    {
        std::ostringstream out;
        out.imbue (std::locale::classic());
        out.setf (std::ios::fixed);
        out.precision (decimals);
        out << value;
        return out.str();
    };
    std::string text = "! Made with Stemming, music-tools.shibui.nl\n!\n" + name + "\n 12\n!\n";
    for (size_t i = 1; i < 12; ++i)
        text += " " + number (100.0 * (double) i + cents[i] - cents[0], 5) + "\n";
    text += " 2/1\n!\n";
    text += "! @ABL NOTE_NAMES";
    for (const auto* note : noteNames)
        text += " " + std::string (note);
    text += "\n";
    if (pitch)
        text += "! @ABL REFERENCE_PITCH 4 9 " + number (*pitch * std::exp2 (cents[9] / 1200.0), 5) + "\n";
    return text;
}

} // namespace stemming
