// SPDX-License-Identifier: GPL-3.0-only
// Stand-ins for the two synths, so that nothing has to be sent to real hardware in a test.
#pragma once

#include "Jv1080.h"
#include "Pro800.h"

#include <map>
#include <random>
#include <utility>

struct SimulatedSynth
{
    virtual ~SimulatedSynth() = default;
    virtual std::vector<recall::Bytes> receive (const recall::Bytes&) = 0;   // returns the replies
    int forbidden = 0;   // messages that must never be sent
};

struct SimulatedJv final : SimulatedSynth
{
    std::map<std::uint32_t, std::uint8_t> memory;
    std::uint8_t device = 0x10;
    int damaged = 0, writes = 0;
    bool splitReplies = false, ignoreWrites = false;

    explicit SimulatedJv (std::uint8_t mode, unsigned seed = 1)
    {
        std::mt19937 random (seed);
        for (auto m : { recall::jv1080::patch, recall::jv1080::performance })
            for (const auto& r : recall::jv1080::layout (m))
                for (std::uint32_t i = 0; i < r.size; ++i)
                    memory[r.address + i] = (std::uint8_t) (random() & 0x7f);
        setName (recall::jv1080::address (3, 0, 0, 0), "Warm Pad    ");
        setName (recall::jv1080::address (1, 0, 0, 0), "Film Score  ");
        memory[recall::jv1080::panelMode] = mode;
    }

    bool holds (const recall::Sound& sound)
    {
        for (const auto& block : sound.blocks)
            for (std::size_t i = 0; i < block.data.size(); ++i)
                if (memory[block.address + (std::uint32_t) i] != block.data[i])
                    return false;
        return forbidden == 0 && damaged == 0;
    }

    void setName (std::uint32_t at, const char* name) { for (std::uint32_t i = 0; i < 12; ++i) memory[at + i] = (std::uint8_t) name[i]; }

    std::vector<recall::Bytes> receive (const recall::Bytes& m) override
    {
        using namespace recall::jv1080;
        const auto n = m.size();
        if (n < 13 - 1 || m[0] != 0xf0 || m[n - 1] != 0xf7 || m[1] != roland || m[3] != model) { ++damaged; return {}; }
        if (m[2] != device) return {};
        if (checksum (m.data() + 5, n - 7) != m[n - 2]) { ++damaged; return {}; }

        const auto at = address (m[5], m[6], m[7], m[8]);
        if (m[4] == dt1)
        {
            ++writes;
            if (m[5] > 3 || (m[5] == 0 && at != panelMode)) ++forbidden;   // USER memory or system settings
            if (! ignoreWrites)
                for (std::size_t i = 9; i < n - 2; ++i)
                    memory[at + (std::uint32_t) (i - 9)] = m[i];
            return {};
        }
        const auto size = address (m[9], m[10], m[11], m[12]);
        recall::Bytes data;
        for (std::uint32_t i = 0; i < size; ++i)
        {
            if (! memory.contains (at + i)) return {};
            data.push_back (memory[at + i]);
        }
        if (splitReplies && size > 100)
            return { message (device, dt1, at, { data.begin(), data.begin() + 64 }),
                     message (device, dt1, at + 64, { data.begin() + 64, data.end() }) };
        return { message (device, dt1, at, data) };
    }
};

struct SimulatedPro final : SimulatedSynth
{
    std::map<std::uint32_t, recall::Bytes> presets;
    recall::Bytes settings = recall::Bytes (recall::pro800::settingsSize, 0);
    std::uint32_t loaded = 0;                       // the preset that sounds
    std::map<int, int> controllers;                 // what came in as CC since the last load
    int channel = 0, requestsToLose = 1, pollsBeforeCommit = 0;
    recall::Bytes pending;

    SimulatedPro()
    {
        recall::pro800::setByteAt (settings, 10, 1);   // channel from the DIP switches
        recall::pro800::setByteAt (settings, 21, 3);
        recall::pro800::setByteAt (settings, 43, 0xff); // transpose -1: must survive a change of preset
    }

    static recall::Bytes preset (const char* name, unsigned seed)
    {
        using namespace recall::pro800;
        std::mt19937 random (seed);
        recall::Bytes data (198, 0);
        for (std::size_t i = 1; i < data.size(); ++i)
            if (i % 8 != 0)
                setByteAt (data, i, i >= 63 && i <= 86 ? random() % 2 : (unsigned) random() & 0xff);
        setByteAt (data, 5, 111);
        for (std::size_t i = 172; i < 190; ++i)
            if (i % 8 != 0)
                setByteAt (data, i, *name != 0 ? (unsigned) *name++ : 0u);
        return data;
    }

    void select (std::uint32_t number)
    {
        recall::pro800::setByteAt (settings, 6, number & 0xff);
        recall::pro800::setByteAt (settings, 7, number >> 8);
        recall::pro800::setByteAt (settings, 23, number / 100);
        loaded = number;
    }

    std::vector<recall::Bytes> receive (const recall::Bytes& m) override
    {
        using namespace recall::pro800;
        if ((m[0] & 0xf0) == 0xb0)
        {
            if ((m[0] & 15) == channel) controllers[m[1]] = m[2];
            requestsToLose = 1;
            return {};
        }
        if (requestsToLose > 0) { --requestsToLose; return {}; }

        const auto address = m.size() > 10 ? (std::uint32_t) (m[9] | (m[10] << 7)) : 0u;
        const auto ok = message ({ 0x01, 0x00, 0x00 });
        switch (m[8])
        {
            case 0x70: return { message ({ 0x71, m[9], (std::uint8_t) (channel & (1 << (m[9] - 0x28))) }) };
            case 0x77:
                if (address == settingsAddress)
                {
                    if (! pending.empty() && --pollsBeforeCommit <= 0) settings = std::exchange (pending, {});
                    return { message ({ 0x78, m[9], m[10] }, settings) };
                }
                if (! presets.contains (address)) return { { 0xf0, 0xf7 } };
                return { message ({ 0x78, m[9], m[10] }, presets[address]) };
            case 0x78:
                if (address != settingsAddress) { ++forbidden; return { ok }; }
                pending = { m.begin() + 11, m.end() - 1 };
                pollsBeforeCommit = 3;
                return { ok };
            case 0x32:
                if (m[9] != 0) ++forbidden;
                loaded = selectedPreset (settings);
                controllers.clear();
                return { ok };
            default: ++forbidden; return {};
        }
    }
};
