// SPDX-License-Identifier: GPL-3.0-only
// Reads and restores the sound that a Roland JV-1080 is playing. Only the temporary area is written:
// USER memory on the synth is never touched. Addresses: JV-1080 Owner's Manual, MIDI implementation.
#pragma once

#include "Synth.h"

#include <algorithm>

namespace recall::jv1080
{

constexpr std::uint8_t roland = 0x41, model = 0x6a, rq1 = 0x11, dt1 = 0x12;
enum Mode : std::uint8_t { performance = 0, patch = 1, generalMidi = 2 };

// Addresses are four 7-bit bytes. Here they are one number, so that offsets can simply be added.
constexpr std::uint32_t address (std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d)
{
    return (a << 21) | (b << 14) | (c << 7) | d;
}

constexpr auto panelMode = address (0, 0, 0, 0);

struct Range { std::uint32_t address, size; };

inline void addPatch (std::vector<Range>& ranges, std::uint32_t base)
{
    ranges.push_back ({ base, 0x48 });
    for (std::uint32_t tone = 0; tone < 4; ++tone)
        ranges.push_back ({ base + address (0, 0, 0x10 + 2 * tone, 0), 0x81 });
}

// Everything that makes up the current sound, in the order in which it has to be sent.
inline std::vector<Range> layout (std::uint8_t mode)
{
    std::vector<Range> ranges { { panelMode, 1 } };
    if (mode == patch)
    {
        addPatch (ranges, address (3, 0, 0, 0));
        return ranges;
    }

    const auto common = address (1, 0, 0, 0);
    ranges.push_back ({ common, 0x40 });
    for (std::uint32_t part = 0; part < 16; ++part)
        ranges.push_back ({ common + address (0, 0, 0x10 + part, 0), 0x13 });

    // A part's patch number makes the JV load that patch, so the edited patches come after the parts.
    for (std::uint32_t part = 0; part < 16; ++part)
    {
        const auto base = address (2, part, 0, 0);
        if (part != 9)
        {
            addPatch (ranges, base);
            continue;
        }
        ranges.push_back ({ base, 0x0c });                                   // part 10 is the rhythm set
        for (std::uint32_t key = 35; key <= 98; ++key)
            ranges.push_back ({ base + address (0, 0, key, 0), 0x3a });
    }
    return ranges;
}

inline std::uint8_t checksum (const std::uint8_t* data, std::size_t size)
{
    unsigned sum = 0;
    for (std::size_t i = 0; i < size; ++i)
        sum += data[i];
    return (std::uint8_t) ((128 - sum % 128) % 128);
}

inline Bytes message (std::uint8_t device, std::uint8_t command, std::uint32_t where, const Bytes& body)
{
    Bytes m { 0xf0, roland, device, model, command };
    for (int shift = 21; shift >= 0; shift -= 7)
        m.push_back ((std::uint8_t) ((where >> shift) & 0x7f));
    m.insert (m.end(), body.begin(), body.end());
    m.push_back (checksum (m.data() + 5, m.size() - 5));
    m.push_back (0xf7);
    return m;
}

inline Bytes request (std::uint8_t device, Range r)
{
    Bytes size;
    for (int shift = 21; shift >= 0; shift -= 7)
        size.push_back ((std::uint8_t) ((r.size >> shift) & 0x7f));
    return message (device, rq1, r.address, size);
}

// A stored sound comes from a project file, so check it before anything goes to the synth.
inline bool isValid (const Sound& sound)
{
    if (sound.synth != SynthType::jv1080 || sound.blocks.empty() || sound.blocks[0].data.size() != 1
        || sound.blocks[0].data[0] > patch)
        return false;

    const auto ranges = layout (sound.blocks[0].data[0]);
    return std::equal (ranges.begin(), ranges.end(), sound.blocks.begin(), sound.blocks.end(),
                       [] (const Range& r, const Block& b)
                       {
                           return r.address == b.address && r.size == b.data.size()
                               && std::all_of (b.data.begin(), b.data.end(), [] (auto v) { return v < 0x80; });
                       });
}

inline Bytes read (Link& link, std::uint8_t device, Range r, int attempts = 3)
{
    for (int attempt = 0; attempt < attempts; ++attempt)
    {
        link.clearInput();
        link.send (request (device, r));

        Bytes result (r.size), incoming;
        std::vector<bool> seen (r.size);
        while (link.receiveSysEx (incoming, 1200))
        {
            const auto size = incoming.size();
            if (size < 12 || incoming[1] != roland || incoming[2] != device || incoming[3] != model
                || incoming[4] != dt1 || checksum (incoming.data() + 5, size - 7) != incoming[size - 2])
                continue;

            const auto from = address (incoming[5], incoming[6], incoming[7], incoming[8]);
            for (std::size_t i = 9; i < size - 2; ++i)
                if (const auto offset = from + (std::uint32_t) (i - 9) - r.address; offset < r.size)
                {
                    result[offset] = incoming[i];
                    seen[offset] = true;
                }
            if (std::all_of (seen.begin(), seen.end(), [] (bool b) { return b; }))
                return result;
        }
    }
    throw NoReply ("No reply from the JV-1080. Check both ports, the unit number and Rx.Exc.");
}

inline void write (Link& link, std::uint8_t device, const Block& block)
{
    const auto m = message (device, dt1, block.address, block.data);
    link.send (m);
    link.wait ((int) m.size() / 3 + 40);   // time on a MIDI cable, plus the pause Roland synths need
}

inline Sound capture (Link& link, std::uint8_t device)
{
    const auto mode = read (link, device, { panelMode, 1 })[0];
    if (mode > patch)
        throw Error ("The JV-1080 is in GM mode. Press PATCH or PERFORM on the synth, then store again.");

    Sound sound { SynthType::jv1080, {}, mode == patch ? "Patch" : "Performance", { { panelMode, { mode } } } };
    const auto ranges = layout (mode);
    for (std::size_t i = 1; i < ranges.size(); ++i)
    {
        sound.blocks.push_back ({ ranges[i].address, read (link, device, ranges[i]) });
        link.progress ((int) i, (int) ranges.size() - 1);
    }
    if (read (link, device, { panelMode, 1 })[0] != mode)
        throw Error ("The JV-1080 changed mode while it was being read. Store again.");

    const auto& common = sound.blocks[1].data;
    sound.name = trimmed ({ common.begin(), common.begin() + 12 });
    return sound;
}

inline Outcome restore (Link& link, std::uint8_t device, const Sound& sound, bool canReceive)
{
    if (! isValid (sound))
        throw Error ("The sound stored in this project is damaged. Nothing was sent.");

    const auto& mode = sound.blocks[0];
    if (! canReceive || read (link, device, { panelMode, 1 }, 2) != mode.data)
    {
        write (link, device, mode);
        link.wait (400);   // the JV loads its own patch or performance first
    }
    for (std::size_t i = 1; i < sound.blocks.size(); ++i)
    {
        write (link, device, sound.blocks[i]);
        link.progress ((int) i, (int) sound.blocks.size() - 1);
    }

    if (! canReceive)
        return { true, "Sent. Choose a From port to have it checked." };

    for (const auto* block : { &sound.blocks[1], &sound.blocks.back() })
        if (read (link, device, { block->address, (std::uint32_t) block->data.size() }) != block->data)
            return { false, "Sent, but the JV-1080 reports a different sound. Send it again." };
    return { true, "Recalled and checked." };
}

} // namespace recall::jv1080
