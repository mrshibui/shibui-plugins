// SPDX-License-Identifier: GPL-3.0-only
// Reads and restores a preset of the Behringer PRO-800.
//
// The synth cannot report the sound in its edit buffer, only presets in its memory. So a stored sound is a preset.
// Recall never writes to preset memory: if the preset is still the same the synth selects it, which is exact. If it
// was changed since, the stored values go to the edit buffer as MIDI CC, which is close but not exact.
//
// The protocol is not published by Behringer. This follows the measurements in github.com/samstaton/pro800 and
// github.com/steinachim/pro800_manager_plugin (firmware 1.4.6). Some message types can reset or lock up the synth,
// so this file sends only 0x70 and 0x77 (read), 0x78 to the settings address, and 0x32 00 (reload preset).
#pragma once

#include "Synth.h"

#include <algorithm>

namespace recall::pro800
{

constexpr std::uint32_t settingsAddress = 510, presets = 400;
constexpr std::size_t settingsSize = 46;
constexpr int pauseMs = 150;   // the synth can freeze when it is asked too much too fast

inline Bytes message (std::initializer_list<std::uint8_t> body, const Bytes& payload = {})
{
    Bytes m { 0xf0, 0x00, 0x20, 0x32, 0x00, 0x01, 0x24, 0x00 };
    m.insert (m.end(), body);
    m.insert (m.end(), payload.begin(), payload.end());
    m.push_back (0xf7);
    return m;
}

constexpr std::uint8_t low (std::uint32_t n)  { return (std::uint8_t) (n & 0x7f); }
constexpr std::uint8_t high (std::uint32_t n) { return (std::uint8_t) ((n >> 7) & 0x7f); }

// Every eighth byte of the data holds the top bits of the seven bytes after it.
inline unsigned byteAt (const Bytes& data, std::size_t position)
{
    if (position >= data.size())
        return 0;
    return data[position] | (((data[position & ~(std::size_t) 7] >> ((position & 7) - 1)) & 1u) << 7);
}

inline unsigned wordAt (const Bytes& data, std::size_t position)
{
    const auto next = position + ((position + 1) % 8 == 0 ? 2 : 1);
    return byteAt (data, position) | (byteAt (data, next) << 8);
}

inline void setByteAt (Bytes& data, std::size_t position, unsigned value)
{
    data[position] = (std::uint8_t) (value & 0x7f);
    auto& top = data[position & ~(std::size_t) 7];
    const auto bit = 1u << ((position & 7) - 1);
    top = (std::uint8_t) ((value & 0x80) != 0 ? top | bit : top & ~bit);
}

// The length says little: a preset ends after its name, but many are padded with zeros (210 bytes for a 189-byte
// format 109 preset, seen on real hardware).
inline bool isPresetData (const Bytes& data)
{
    if (data.size() < 172 || data.size() > 256 || std::any_of (data.begin(), data.end(), [] (auto v) { return v > 0x7f; }))
        return false;
    const auto version = byteAt (data, 5);
    return version >= 109 && version <= 111;
}

inline bool isValid (const Sound& sound)
{
    return sound.synth == SynthType::pro800 && sound.blocks.size() == 1
        && sound.blocks[0].address < presets && isPresetData (sound.blocks[0].data);
}

inline std::string presetLabel (std::uint32_t number)
{
    const auto slot = number % 100;
    return { (char) ('A' + number / 100), (char) ('0' + slot / 10), (char) ('0' + slot % 10) };
}

inline std::string presetName (const Bytes& data)
{
    std::string name;
    for (std::size_t i = 172; i < 190; ++i)
    {
        if (i % 8 == 0)
            continue;
        const auto c = byteAt (data, i);
        if (c < 0x20 || c > 0x7e)
            break;
        name += (char) c;
    }
    return trimmed (name);
}

struct Reply
{
    std::uint8_t type = 0;   // 0 for the bare F0 F7 that stands for an empty preset
    Bytes body;
};

// Sends a request and returns the first reply that `accepts` takes. The synth regularly misses the first request
// after a pause or after other MIDI, so asking again is normal.
template <typename Accepts>
Reply exchange (Link& link, const Bytes& request, Accepts accepts, int attempts = 4)
{
    for (int attempt = 0; attempt < attempts; ++attempt)
    {
        link.clearInput();
        link.send (request);
        Bytes incoming;
        while (link.receiveSysEx (incoming, 700))
        {
            Reply reply;
            if (incoming.size() > 2)
            {
                const auto header = message ({});
                if (incoming.size() < 10 || ! std::equal (header.begin(), header.end() - 1, incoming.begin()))
                    continue;
                reply = { incoming[8], { incoming.begin() + 9, incoming.end() - 1 } };
            }
            if (accepts (reply))
            {
                link.wait (pauseMs);
                return reply;
            }
        }
    }
    throw NoReply ("No reply from the PRO-800. Check both ports and the USB cable.");
}

inline bool isStatus (const Reply& r) { return r.type == 0x01 && r.body.size() == 2; }

// The data at an address, or nothing when the preset is empty.
inline Bytes read (Link& link, std::uint32_t address)
{
    const auto reply = exchange (link, message ({ 0x77, low (address), high (address) }), [address] (const Reply& r)
    {
        return r.type == 0 || isStatus (r)
            || (r.type == 0x78 && r.body.size() >= 2 && r.body[0] == low (address) && r.body[1] == high (address));
    });
    if (reply.type == 0x01)
        throw Error ("The PRO-800 refused the request.");
    return reply.type == 0 ? Bytes() : Bytes (reply.body.begin() + 2, reply.body.end());
}

// Another program that reads the synth at the same time can mix up replies, so read until two in a row agree.
inline Bytes readPreset (Link& link, std::uint32_t number)
{
    auto previous = read (link, number);
    for (int i = 0; i < 3; ++i)
    {
        auto again = read (link, number);
        if (again == previous && (again.empty() || isPresetData (again)))
            return again;
        previous = std::move (again);
    }
    throw Error ("The PRO-800 sent a preset that is not readable. Close other PRO-800 software and try again.");
}

inline Bytes readSettings (Link& link)
{
    auto settings = read (link, settingsAddress);
    if (settings.size() != settingsSize)
        throw Error ("This PRO-800 firmware reports its settings in an unknown form.");
    return settings;
}

inline std::uint32_t selectedPreset (const Bytes& settings)
{
    return std::min (byteAt (settings, 23), 3u) * 100 + wordAt (settings, 6) % 100;
}

inline void command (Link& link, const Bytes& request)
{
    if (const auto reply = exchange (link, request, isStatus); reply.body[1] != 0)
        throw Error ("The PRO-800 refused a command.");
}

// Points the synth at a preset and loads it. Changes nothing in preset memory.
inline void select (Link& link, Bytes settings, std::uint32_t number)
{
    if (selectedPreset (settings) != number)
    {
        setByteAt (settings, 6, number & 0xff);
        setByteAt (settings, 7, number >> 8);
        setByteAt (settings, 23, number / 100);
        command (link, message ({ 0x78, low (settingsAddress), high (settingsAddress) }, settings));

        // The synth takes up to two seconds to apply this.
        int polls = 0;
        while (selectedPreset (readSettings (link)) != number)
        {
            if (++polls == 8)
                throw Error ("The PRO-800 did not switch to preset " + presetLabel (number) + ".");
            link.wait (300);
        }
    }
    command (link, message ({ 0x32, 0x00 }));
}

struct Controller { std::uint8_t position, cc, steps; };   // steps 0: a 16-bit value, otherwise a choice

// Left out: everything without a CC (unison pattern, tuning per note, arpeggiator mode, name). Others report that the
// envelope speeds (62 and 72) are reversed; on a real PRO-800 with firmware 1.4.6 the CC value matched the stored one.
constexpr Controller controllers[] {
    { 6, 8, 0 },   { 9, 9, 0 },   { 11, 10, 0 }, { 13, 11, 0 }, { 15, 12, 0 }, { 18, 13, 0 }, { 20, 14, 0 },   // oscillators
    { 22, 15, 0 }, { 25, 16, 0 }, { 27, 17, 0 }, { 29, 18, 0 }, { 31, 19, 0 }, { 34, 20, 0 }, { 36, 21, 0 },   // filter
    { 38, 22, 0 }, { 41, 23, 0 }, { 43, 24, 0 }, { 45, 25, 0 },                                                // amp
    { 47, 26, 0 }, { 50, 27, 0 }, { 52, 28, 0 }, { 54, 29, 0 }, { 57, 30, 0 }, { 59, 31, 0 }, { 61, 32, 0 },   // poly mod, LFO, glide, velocity
    { 63, 48, 2 }, { 65, 49, 2 }, { 66, 50, 2 }, { 67, 51, 2 }, { 68, 52, 2 }, { 69, 53, 2 },                  // wave shapes
    { 70, 54, 2 }, { 71, 55, 2 }, { 73, 56, 2 }, { 74, 57, 6 }, { 75, 58, 2 }, { 77, 60, 3 }, { 78, 61, 2 }, { 79, 62, 2 },
    { 81, 63, 2 }, { 82, 65, 2 }, { 83, 66, 4 }, { 84, 67, 4 }, { 85, 68, 4 }, { 86, 69, 4 },
    { 87, 33, 0 }, { 90, 34, 0 }, { 92, 35, 0 }, { 94, 36, 0 }, { 97, 70, 2 },                                 // modulation
    { 163, 37, 0 }, { 165, 39, 0 }, { 167, 40, 0 }, { 170, 72, 2 } };
constexpr Controller controllers110[] { { 190, 41, 0 } };
constexpr Controller controllers111[] { { 193, 77, 2 }, { 194, 78, 4 }, { 195, 79, 2 }, { 196, 42, 0 } };

inline std::vector<std::pair<std::uint8_t, std::uint8_t>> asControllers (const Bytes& data)
{
    std::vector<std::pair<std::uint8_t, std::uint8_t>> result;
    const auto add = [&] (unsigned cc, unsigned value) { result.emplace_back ((std::uint8_t) cc, (std::uint8_t) std::min (value, 127u)); };
    const auto addAll = [&] (const auto& table)
    {
        for (const auto& c : table)
            if (c.steps == 0)
                add (c.cc, wordAt (data, c.position) >> 9);
            else
                add (c.cc, std::min (byteAt (data, c.position), c.steps - 1u) * (127u / c.steps + 1u));
    };
    addAll (controllers);

    const auto target = byteAt (data, 76);   // LFO destination, one bit per choice; 0x20 (amp) was checked on a real PRO-800
    add (74, (target & 1) != 0 ? 64 : 0);    // frequency
    add (75, (target & 2) != 0 ? 64 : 0);    // filter
    add (76, (target & 4) != 0 ? 64 : 0);    // pulse width
    const auto oscillators = target & 0x18;
    add (59, (target & 0x20) != 0 ? 99 : oscillators == 0x08 ? 33 : oscillators == 0x10 ? 66 : 0);

    const auto version = byteAt (data, 5);
    if (version >= 110) addAll (controllers110);
    if (version >= 111) addAll (controllers111);
    return result;
}

// The channel the synth listens to, 0 to 15.
inline std::uint8_t receiveChannel (Link& link, const Bytes& settings)
{
    const auto setting = byteAt (settings, 10);
    if (setting == 0)
        return 0;
    if (setting > 17)
        throw Error ("The preset on the synth was changed, and MIDI RX Channel is off, so the sound cannot be sent.");
    if (setting > 1)
        return (std::uint8_t) (setting - 2);

    unsigned channel = 0;   // set with the DIP switches on the back
    for (std::uint8_t index = 0x28; index <= 0x2b; ++index)
        channel += exchange (link, message ({ 0x70, index }), [index] (const Reply& r)
                             { return r.type == 0x71 && r.body.size() == 2 && r.body[0] == index; }).body[1];
    return (std::uint8_t) (channel & 15);
}

inline Sound capture (Link& link)
{
    const auto number = selectedPreset (readSettings (link));
    link.progress (1, 3);
    auto data = readPreset (link, number);
    if (data.empty())
        throw Error ("Preset " + presetLabel (number) + " is empty. Save your sound on the synth first.");
    link.progress (3, 3);

    auto name = presetName (data);
    return { SynthType::pro800, name.empty() ? "(no name)" : name, "Preset " + presetLabel (number), { { number, std::move (data) } } };
}

inline Outcome restore (Link& link, const Sound& sound)
{
    if (! isValid (sound))
        throw Error ("The sound stored in this project is damaged. Nothing was sent.");

    const auto& [number, data] = sound.blocks[0];
    const auto settings = readSettings (link);
    const auto onSynth = readPreset (link, number);
    link.progress (1, 3);
    if (onSynth == data)
    {
        select (link, settings, number);
        link.progress (3, 3);
        return { true, "Recalled: preset " + presetLabel (number) + " is unchanged." };
    }

    if ((byteAt (settings, 21) & 2) == 0)
        throw Error ("Preset " + presetLabel (number) + " was changed. Set MIDI CC Mode to RX to send the stored sound.");
    const auto channel = receiveChannel (link, settings);
    if (! onSynth.empty())
        select (link, settings, number);   // the best starting point for what has no CC
    link.progress (2, 3);
    link.wait (300);
    for (const auto& [cc, value] : asControllers (data))
    {
        link.send ({ (std::uint8_t) (0xb0 | channel), cc, value });
        link.wait (8);
    }
    link.progress (3, 3);
    return { false, "Preset " + presetLabel (number) + " was changed on the synth: sent a close copy, saved nothing." };
}

} // namespace recall::pro800
