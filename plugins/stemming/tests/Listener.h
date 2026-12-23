// SPDX-License-Identifier: GPL-3.0-only
// An instrument for tests: it works out how high every note sounds, in semitones, from the MIDI it gets.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

struct Listener
{
    struct Note { int channel, key; };

    void hear (const std::uint8_t* d, int size)
    {
        const auto channel = d[0] & 15;
        auto& c = channels[(size_t) channel];
        const auto kind = d[0] & 0xf0;
        const auto end = [&] { return std::erase_if (notes, [&] (const Note& n) { return n.channel == channel && n.key == d[1]; }) > 0; };
        if (kind == 0x90 && size == 3 && d[2] > 0)
        {
            if (end())
                ++doubled;
            notes.push_back ({ channel, d[1] });
        }
        else if (kind == 0x80 || kind == 0x90)
            stray += ! end();
        else if (kind == 0xe0)
            c.bend = (d[1] | (d[2] << 7)) - 8192;
        else if (kind == 0xb0 && d[1] == 101) c.rpnHigh = d[2];
        else if (kind == 0xb0 && d[1] == 100) c.rpnLow = d[2];
        else if (kind == 0xb0 && d[1] == 6 && c.rpnHigh == 0 && c.rpnLow == 0) c.range = d[2];
        else if (kind == 0xb0 && d[1] == 6 && c.rpnHigh == 0 && c.rpnLow == 6) mpe = d[2] > 0;
    }

    double pitchOf (const Note& n) const
    {
        const auto& c = channels[(size_t) n.channel];
        return n.key + c.bend / 8192.0 * c.range + (mpe && n.channel > 0 ? channels[0].bend / 8192.0 * 2.0 : 0.0);
    }

    struct Channel { int bend = 0, range = 2, rpnHigh = 127, rpnLow = 127; };
    std::array<Channel, 16> channels {};
    std::vector<Note> notes;
    bool mpe = false;
    int doubled = 0, stray = 0;
};
