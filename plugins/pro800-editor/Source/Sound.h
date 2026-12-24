// SPDX-License-Identifier: GPL-3.0-only
// The controls of a PRO-800 sound: where each one sits in a stored preset, and which MIDI controller changes it.
// Plain C++ without JUCE. The preset format and its sources are described in Total Recall's Pro800.h.
#pragma once

#include "Pro800.h"

#include <array>

namespace p8
{

using recall::Bytes;
namespace pro800 = recall::pro800;

enum class Kind : std::uint8_t
{
    amount,       // 0 to 127, two bytes in a preset
    centred,      // the same, with "none" in the middle
    choice,       // one byte
    semitones,    // 0 to 31, the top five bits of two bytes
    lfoBit,       // one bit of the LFO destination
    lfoTarget     // the other bits of the LFO destination
};

enum Group { oscA, oscB, mixer, filter, filterEnv, ampEnv, polyMod, lfo, vibrato, unison, wheel, glide, velocity, aftertouch, bend, numGroups };

struct Control
{
    const char* id;       // stored in projects: never change these
    const char* name;     // in the host
    const char* brief;    // in the window
    Group group;
    std::uint8_t cc, position;
    Kind kind;
    int initial;
    std::array<const char*, 6> texts {};

    constexpr int choices() const
    {
        int n = 0;
        for (const auto* t : texts)
            n += t != nullptr;
        return n;
    }
    constexpr int max() const { return kind == Kind::semitones ? 31 : kind == Kind::amount || kind == Kind::centred ? 127 : choices() - 1; }
    constexpr bool isKnob() const { return choices() == 0; }
    constexpr bool isSwitch() const { return choices() == 2 && texts[1][0] == 'O' && texts[1][1] == 'n'; }
};

#define P8_SWITCH { "Off", "On" }
#define P8_MODES { "Free", "Semi", "Octave", "Fixed" }

inline constexpr Control controls[] {
    { "a_freq",    "Osc A Frequency",      "FREQ",   oscA,       8,  6,   Kind::amount, 64 },
    { "a_mode",    "Osc A Freq Mode",      "STEP",   oscA,       68, 85,  Kind::choice, 1, P8_MODES },
    { "a_saw",     "Osc A Saw",            "SAW",    oscA,       48, 63,  Kind::choice, 1, P8_SWITCH },
    { "a_tri",     "Osc A Triangle",       "TRI",    oscA,       49, 65,  Kind::choice, 0, P8_SWITCH },
    { "a_pulse",   "Osc A Pulse",          "PULSE",  oscA,       50, 66,  Kind::choice, 0, P8_SWITCH },
    { "a_width",   "Osc A Pulse Width",    "WIDTH",  oscA,       10, 11,  Kind::amount, 64 },
    { "a_sync",    "Osc A Sync",           "SYNC",   oscA,       54, 70,  Kind::choice, 0, P8_SWITCH },

    { "b_freq",    "Osc B Frequency",      "FREQ",   oscB,       11, 13,  Kind::amount, 64 },
    { "b_mode",    "Osc B Freq Mode",      "STEP",   oscB,       69, 86,  Kind::choice, 1, P8_MODES },
    { "b_fine",    "Osc B Fine",           "FINE",   oscB,       14, 20,  Kind::amount, 0 },
    { "b_saw",     "Osc B Saw",            "SAW",    oscB,       51, 67,  Kind::choice, 1, P8_SWITCH },
    { "b_tri",     "Osc B Triangle",       "TRI",    oscB,       52, 68,  Kind::choice, 0, P8_SWITCH },
    { "b_pulse",   "Osc B Pulse",          "PULSE",  oscB,       53, 69,  Kind::choice, 0, P8_SWITCH },
    { "b_width",   "Osc B Pulse Width",    "WIDTH",  oscB,       13, 18,  Kind::amount, 64 },

    { "a_level",   "Osc A Level",          "OSC A",  mixer,      9,  9,   Kind::amount, 100 },
    { "b_level",   "Osc B Level",          "OSC B",  mixer,      12, 15,  Kind::amount, 0 },
    { "noise",     "Noise Level",          "NOISE",  mixer,      37, 163, Kind::amount, 0 },

    { "cutoff",    "Filter Cutoff",        "CUTOFF", filter,     15, 22,  Kind::amount, 100 },
    { "reso",      "Filter Resonance",     "RES",    filter,     16, 25,  Kind::amount, 0 },
    { "f_env",     "Filter Env Amount",    "ENV",    filter,     17, 27,  Kind::centred, 64 },
    { "f_track",   "Filter Tracking",      "TRACK",  filter,     60, 77,  Kind::choice, 0, { "Off", "Half", "Full" } },
    { "f_ref",     "Filter Track Ref",     "REF",    filter,     78, 194, Kind::choice, 3, { "C1", "C2", "C3", "C4" } },

    { "f_attack",  "Filter Attack",        "ATT",    filterEnv,  21, 36,  Kind::amount, 0 },
    { "f_decay",   "Filter Decay",         "DEC",    filterEnv,  20, 34,  Kind::amount, 64 },
    { "f_sustain", "Filter Sustain",       "SUS",    filterEnv,  19, 31,  Kind::amount, 64 },
    { "f_release", "Filter Release",       "REL",    filterEnv,  18, 29,  Kind::amount, 40 },
    { "f_shape",   "Filter Env Shape",     "SHAPE",  filterEnv,  61, 78,  Kind::choice, 1, { "Linear", "Exp" } },
    { "f_speed",   "Filter Env Speed",     "SPEED",  filterEnv,  62, 79,  Kind::choice, 0, { "Fast", "Slow" } },

    { "v_attack",  "Amp Attack",           "ATT",    ampEnv,     25, 45,  Kind::amount, 0 },
    { "v_decay",   "Amp Decay",            "DEC",    ampEnv,     24, 43,  Kind::amount, 64 },
    { "v_sustain", "Amp Sustain",          "SUS",    ampEnv,     23, 41,  Kind::amount, 127 },
    { "v_release", "Amp Release",          "REL",    ampEnv,     22, 38,  Kind::amount, 40 },
    { "v_shape",   "Amp Env Shape",        "SHAPE",  ampEnv,     63, 81,  Kind::choice, 1, { "Linear", "Exp" } },
    { "v_speed",   "Amp Env Speed",        "SPEED",  ampEnv,     72, 170, Kind::choice, 0, { "Fast", "Slow" } },

    { "pm_env",    "Poly-Mod Filter Env",  "F.ENV",  polyMod,    26, 47,  Kind::amount, 0 },
    { "pm_oscb",   "Poly-Mod Osc B",       "OSC B",  polyMod,    27, 50,  Kind::amount, 0 },
    { "pm_freq",   "Poly-Mod to Freq A",   "FREQ A", polyMod,    55, 71,  Kind::choice, 0, P8_SWITCH },
    { "pm_filter", "Poly-Mod to Filter",   "FILTER", polyMod,    56, 73,  Kind::choice, 0, P8_SWITCH },

    { "l_freq",    "LFO Frequency",        "FREQ",   lfo,        28, 52,  Kind::amount, 64 },
    { "l_amount",  "LFO Amount",           "AMOUNT", lfo,        29, 54,  Kind::amount, 0 },
    { "l_shape",   "LFO Shape",            "SHAPE",  lfo,        57, 74,  Kind::choice, 1, { "Pulse", "Tri", "Random", "Sine", "Noise", "Saw" } },
    { "l_range",   "LFO Range",            "RANGE",  lfo,        58, 75,  Kind::choice, 0, { "Slow", "Fast" } },
    { "l_tofreq",  "LFO to Frequency",     "FREQ",   lfo,        74, 0,   Kind::lfoBit, 0, P8_SWITCH },
    { "l_towidth", "LFO to Pulse Width",   "WIDTH",  lfo,        76, 2,   Kind::lfoBit, 0, P8_SWITCH },
    { "l_tofilt",  "LFO to Filter",        "FILTER", lfo,        75, 1,   Kind::lfoBit, 0, P8_SWITCH },
    { "l_target",  "LFO Target",           "TARGET", lfo,        59, 0,   Kind::lfoTarget, 0, { "A+B", "A", "B", "Amp" } },

    { "vib_rate",  "Vibrato Speed",        "SPEED",  vibrato,    34, 90,  Kind::amount, 64 },
    { "vib_depth", "Vibrato Amount",       "AMOUNT", vibrato,    35, 92,  Kind::amount, 0 },

    { "unison",    "Unison",               "ON",     unison,     65, 82,  Kind::choice, 0, P8_SWITCH },
    { "detune",    "Unison Detune",        "DETUNE", unison,     36, 94,  Kind::amount, 0 },
    { "spread",    "Voice Spread",         "SPREAD", unison,     77, 193, Kind::choice, 0, P8_SWITCH },

    { "mw_amount", "Mod Wheel Amount",     "AMOUNT", wheel,      67, 84,  Kind::choice, 2, { "Min", "Low", "High", "Full" } },
    { "mw_target", "Mod Wheel Target",     "TARGET", wheel,      70, 97,  Kind::choice, 0, { "LFO", "Vibr" } },
    { "mod_delay", "Modulation Delay",     "DELAY",  wheel,      33, 87,  Kind::amount, 0 },

    { "glide",     "Glide Time",           "TIME",   glide,      30, 57,  Kind::amount, 0 },
    { "gl_mode",   "Glide Mode",           "MODE",   glide,      79, 195, Kind::choice, 0, { "Time", "Speed" } },

    { "vel_amp",   "Amp Velocity",         "AMP",    velocity,   31, 59,  Kind::amount, 64 },
    { "vel_filt",  "Filter Velocity",      "FILTER", velocity,   32, 61,  Kind::amount, 0 },

    { "at_amp",    "Amp Aftertouch",       "AMP",    aftertouch, 39, 165, Kind::amount, 0 },
    { "at_filt",   "Filter Aftertouch",    "FILTER", aftertouch, 40, 167, Kind::amount, 0 },
    { "at_lfo",    "LFO Aftertouch",       "LFO",    aftertouch, 41, 190, Kind::amount, 0 },

    { "pb_target", "Pitch Bend Target",    "TARGET", bend,       66, 83,  Kind::choice, 1, { "Off", "Pitch", "Filter", "Volume" } },
    { "pb_range",  "Pitch Bend Range",     "SEMI",   bend,       42, 196, Kind::semitones, 12 },
};

#undef P8_SWITCH
#undef P8_MODES

constexpr int numControls = (int) std::size (controls);
constexpr int presetSize = 198;          // without address, in the newest format
constexpr unsigned presetVersion = 111;
constexpr int lfoDestination = 76;       // bit 0 frequency, 1 filter, 2 width, 3 only A, 4 only B, 5 amplifier
constexpr int nameLength = 16;

using Values = std::array<int, numControls>;

constexpr Values initialValues()
{
    Values v {};
    for (int i = 0; i < numControls; ++i)
        v[(std::size_t) i] = controls[i].initial;
    return v;
}

constexpr int indexOfCC (int cc)
{
    for (int i = 0; i < numControls; ++i)
        if (controls[i].cc == cc)
            return i;
    return -1;
}

//==============================================================================
constexpr int toCC (const Control& c, int value)
{
    if (c.isKnob())
        return c.kind == Kind::semitones ? value * 4 : value;
    return value * (127 / c.choices() + 1);
}

constexpr int fromCC (const Control& c, int cc)
{
    if (c.isKnob())
        return c.kind == Kind::semitones ? cc / 4 : cc;
    return std::min (cc / (127 / c.choices() + 1), c.max());
}

inline int get (const Bytes& data, const Control& c)
{
    const auto position = (std::size_t) c.position;
    switch (c.kind)
    {
        case Kind::amount:
        case Kind::centred:   return (int) (pro800::wordAt (data, position) >> 9);
        case Kind::semitones: return (int) (pro800::wordAt (data, position) >> 11);
        case Kind::choice:    return std::min ((int) pro800::byteAt (data, position), c.max());
        case Kind::lfoBit:    return (int) (pro800::byteAt (data, lfoDestination) >> position) & 1;
        case Kind::lfoTarget: break;
    }
    const auto bits = pro800::byteAt (data, lfoDestination);
    return (bits & 0x20) != 0 ? 3 : (bits & 0x18) == 0x08 ? 1 : (bits & 0x18) == 0x10 ? 2 : 0;
}

inline void set (Bytes& data, const Control& c, int value)
{
    const auto position = (std::size_t) c.position;
    if (c.isKnob())
    {
        const auto cc = (unsigned) toCC (c, value);
        const auto word = cc == 0 ? 0u : cc * 516u + 3u;   // as the synth stores a controller
        pro800::setByteAt (data, position, word & 0xff);
        pro800::setByteAt (data, position + ((position + 1) % 8 == 0 ? 2 : 1), word >> 8);
        return;
    }
    if (c.kind == Kind::choice)
        return pro800::setByteAt (data, position, (unsigned) value);

    auto bits = pro800::byteAt (data, lfoDestination);
    if (c.kind == Kind::lfoBit)
        bits = (bits & ~(1u << position)) | ((unsigned) value << position);
    else
        bits = (bits & ~0x38u) | (value == 0 ? 0u : 4u << value);   // 8, 16 or 32
    pro800::setByteAt (data, lfoDestination, bits);
}

// Older presets miss the last few controls. This fills them in as the synth itself does.
inline Bytes modernised (Bytes data)
{
    const auto version = pro800::byteAt (data, 5);
    if (version >= presetVersion)
    {
        data.resize (std::max<std::size_t> (data.size(), presetSize), 0);
        return data;
    }
    data.resize (presetSize, 0);
    for (std::size_t i = version >= 110 ? 193 : 190; i < presetSize; ++i)
        if (i % 8 != 0)
            pro800::setByteAt (data, i, 0);
    pro800::setByteAt (data, 5, presetVersion);
    pro800::setByteAt (data, 194, 3);          // tracking from C4
    pro800::setByteAt (data, 197, 12 << 3);    // bend range of 12 semitones
    return data;
}

inline void setName (Bytes& data, const std::string& name)
{
    std::size_t next = 0;
    for (std::size_t i = 172; i < 190; ++i)
        if (i % 8 != 0)
        {
            const auto c = next < name.size() ? (unsigned char) name[next++] : 0u;
            pro800::setByteAt (data, i, c == 0 || (c >= 0x20 && c <= 0x7e) ? c : (unsigned) '_');
        }
}

inline Values valuesOf (const Bytes& data)
{
    const auto modern = modernised (data);
    Values v {};
    for (int i = 0; i < numControls; ++i)
        v[(std::size_t) i] = get (modern, controls[i]);
    return v;
}

inline Bytes emptyPreset()
{
    Bytes data (presetSize, 0);
    const unsigned start[] { 0xa5, 0x16, 0x61, 0x00, presetVersion };   // the storage code that every preset has
    for (std::size_t i = 0; i < std::size (start); ++i)
        pro800::setByteAt (data, i + 1, start[i]);
    return data;
}

// A preset with these values. What did not change keeps its full precision, and what has no control stays as it was:
// tuning per note, the unison pattern and the arpeggiator mode.
inline Bytes makePreset (const Bytes& base, const Values& values, const std::string& name)
{
    auto data = modernised (base.empty() ? emptyPreset() : base);
    for (int i = 0; i < numControls; ++i)
        if (get (data, controls[i]) != values[(std::size_t) i])
            set (data, controls[i], values[(std::size_t) i]);
    if (pro800::presetName (data) != name)
        setName (data, name);
    return data;
}

//==============================================================================
struct StoredPreset { int number = 0; Bytes data; };

// Every preset in a .syx file: one, or a whole bank.
inline std::vector<StoredPreset> fromSysEx (const std::uint8_t* bytes, std::size_t size)
{
    std::vector<StoredPreset> result;
    const auto header = pro800::message ({ 0x78 });
    const auto length = header.size() - 1;
    for (std::size_t i = 0; i < size; ++i)
    {
        if (bytes[i] != 0xf0)
            continue;
        const auto end = (std::size_t) (std::find (bytes + i, bytes + size, 0xf7) - bytes);
        if (end == size)
            break;
        if (end > i + length + 2 && std::equal (header.begin(), header.end() - 1, bytes + i))
        {
            StoredPreset p { bytes[i + length] | (bytes[i + length + 1] << 7), Bytes (bytes + i + length + 2, bytes + end) };
            if (p.number < (int) pro800::presets && pro800::isPresetData (p.data))
                result.push_back (std::move (p));
        }
        i = end;
    }
    return result;
}

inline Bytes toSysEx (int number, const Bytes& data)
{
    return pro800::message ({ 0x78, pro800::low ((std::uint32_t) number), pro800::high ((std::uint32_t) number) }, data);
}

} // namespace p8
