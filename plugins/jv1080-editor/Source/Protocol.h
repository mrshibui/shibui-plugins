// SPDX-License-Identifier: GPL-3.0-only
// The messages of the Roland JV-1080, without JUCE, so that they can be tested against a simulated synth.
// Addresses: JV-1080 Owner's Manual, MIDI implementation. Shares its approach with Total Recall.
#pragma once

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace jv
{

using Bytes = std::vector<std::uint8_t>;

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
struct NoReply : Error { using Error::Error; };   // the synth is off or not connected: worth trying again later
struct Stopped : Error { Stopped() : Error ("Stopped.") {} };

class Link
{
public:
    virtual ~Link() = default;
    virtual void send (const Bytes&) = 0;
    virtual bool receiveSysEx (Bytes&, int timeoutMs) = 0;   // false when nothing came in
    virtual void clearInput() = 0;
    virtual void wait (int ms) = 0;                          // throws Stopped when the plug-in closes
    virtual void progress (int done, int total) = 0;
};

constexpr std::uint8_t roland = 0x41, model = 0x6a, rq1 = 0x11, dt1 = 0x12;
enum Mode : std::uint8_t { performanceMode = 0, patchMode = 1 };

// Addresses are four 7-bit bytes. Here they are one number, so that offsets can simply be added.
constexpr std::uint32_t address (std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d)
{
    return (a << 21) | (b << 14) | (c << 7) | d;
}

constexpr auto panelMode = address (0, 0, 0, 0);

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

inline Bytes read (Link& link, std::uint8_t device, std::uint32_t where, std::uint32_t size, int attempts = 3)
{
    Bytes sizeBytes;
    for (int shift = 21; shift >= 0; shift -= 7)
        sizeBytes.push_back ((std::uint8_t) ((size >> shift) & 0x7f));

    for (int attempt = 0; attempt < attempts; ++attempt)
    {
        link.clearInput();
        link.send (message (device, rq1, where, sizeBytes));

        Bytes result (size), incoming;
        std::vector<bool> seen (size);
        while (link.receiveSysEx (incoming, 1200))
        {
            const auto n = incoming.size();
            if (n < 12 || incoming[1] != roland || incoming[2] != device || incoming[3] != model
                || incoming[4] != dt1 || checksum (incoming.data() + 5, n - 7) != incoming[n - 2])
                continue;

            const auto from = address (incoming[5], incoming[6], incoming[7], incoming[8]);
            for (std::size_t i = 9; i < n - 2; ++i)
                if (const auto offset = from + (std::uint32_t) (i - 9) - where; offset < size)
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

// Time on a MIDI cable, plus the pause that Roland synths need: 40 ms after a block, 20 ms after a single control.
inline void sendAndWait (Link& link, const Bytes& m)
{
    link.send (m);
    link.wait ((int) m.size() / 3 + (m.size() > 40 ? 40 : 20));
}

} // namespace jv
