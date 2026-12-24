// SPDX-License-Identifier: GPL-3.0-only
// Stands in for the JV-1080 behind a pair of virtual MIDI ports, so that no test sends anything to real hardware.
#pragma once

#include "MidiPorts.h"
#include "SoundImage.h"

#include <CoreMIDI/CoreMIDI.h>
#include <iostream>
#include <map>
#include <mutex>

struct SimulatedJv
{
    explicit SimulatedJv (const char* portName, std::uint8_t mode = jv::patchMode)
    {
        // Every place holds a sound that differs from the plug-in's initial one.
        for (int part = -1; part < 16; ++part)
            if (part != 9)
                put (part, 0, jv::firstPerfBlock, sound (part + 2));
        put (-1, jv::firstPerfBlock, jv::numBlocks, sound (40));
        memory[jv::panelMode] = mode;

        const auto name = CFStringCreateWithCString (nullptr, portName, kCFStringEncodingUTF8);
        isConnected = MIDIClientCreate (name, nullptr, nullptr, &client) == noErr
            && MIDIDestinationCreate (client, name, &SimulatedJv::readPackets, this, &destination) == noErr
            && MIDISourceCreate (client, name, &source) == noErr;
        CFRelease (name);
    }

    ~SimulatedJv() { if (client != 0) MIDIClientDispose (client); }

    static jv::Image sound (int seed)
    {
        auto image = jv::initialImage();
        for (int i = 0; i < jv::imageSize; ++i)
            if (seed != 0 && (i * 7 + seed) % 5 == 0)
                image[(std::size_t) i] = (std::uint8_t) ((i * 31 + seed * 17) & 0x7f);
        jv::makeValid (image);
        return image;
    }

    void put (int part, int firstBlock, int endBlock, const jv::Image& image)
    {
        for (int b = firstBlock; b < endBlock; ++b)
            for (int i = 0; i < jv::blockAt (b).size; ++i)
                memory[jv::addressOf (b, part) + (std::uint32_t) i] = image[(std::size_t) (jv::blockAt (b).start + i)];
    }

    // The patch at one place, together with the performance
    jv::Image image (int part = -1)
    {
        const std::scoped_lock lock (mutex);
        jv::Image result;
        for (int b = 0; b < jv::numBlocks; ++b)
            for (int i = 0; i < jv::blockAt (b).size; ++i)
                result[(std::size_t) (jv::blockAt (b).start + i)] = memory[jv::addressOf (b, part) + (std::uint32_t) i];
        return result;
    }

    int count() { const std::scoped_lock lock (mutex); return writes; }
    bool isClean() { const std::scoped_lock lock (mutex); return damaged == 0 && userWrites == 0; }

    bool isConnected = false, isSilent = false;
    int writes = 0, damaged = 0, userWrites = 0, modeChanges = 0, notes = 0;
    std::map<std::uint32_t, std::uint8_t> memory;
    std::mutex mutex;

private:
    static void readPackets (const MIDIPacketList* list, void* context, void*)
    {
        auto& self = *static_cast<SimulatedJv*> (context);
        const std::scoped_lock lock (self.mutex);
        const auto* packet = &list->packet[0];
        for (UInt32 p = 0; p < list->numPackets; ++p, packet = MIDIPacketNext (packet))
            for (int i = 0; i < packet->length; ++i)
            {
                self.partial.push_back (packet->data[i]);
                const auto isShort = self.partial[0] >= 0x80 && self.partial[0] < 0xc0;
                if (isShort ? self.partial.size() == 3 : packet->data[i] == 0xf7)
                    self.receive (std::exchange (self.partial, {}));
            }
    }

    void receive (const jv::Bytes& m)
    {
        const auto n = m.size();
        if (n == 3) { ++notes; return; }
        if (n > 4 && m[1] == 0 && m[2] == 0 && m[3] == 0x66)
            return;   // Logic, when it is open, asks every new port whether a Mackie controller is behind it
        if (n < 12 || m[0] != 0xf0 || m[1] != jv::roland || m[3] != jv::model || jv::checksum (m.data() + 5, n - 7) != m[n - 2]) { ++damaged; return; }
        if (m[2] != 0x10 || isSilent) return;

        const auto at = jv::address (m[5], m[6], m[7], m[8]);
        if (m[4] == jv::dt1)
        {
            ++writes;
            if (m[5] >= 0x10) ++userWrites;
            for (std::size_t i = 9; i < n - 2; ++i)
                memory[at + (std::uint32_t) (i - 9)] = m[i];
            if (at == jv::panelMode)
                ++modeChanges;
            if (at >= jv::address (1, 0, 0, 0) && at < jv::address (1, 0, 0x10, 0) && n > 40)   // a whole performance: loads its own patches
                for (int part = 0; part < 16; ++part)
                    if (part != 9)
                        put (part, 0, jv::firstPerfBlock, sound (part + 2));
            return;
        }
        const auto size = jv::address (m[9], m[10], m[11], m[12]);
        jv::Bytes data;
        for (std::uint32_t i = 0; i < size; ++i)
        {
            if (! memory.contains (at + i)) return;
            data.push_back (memory[at + i]);
        }
        const auto reply = jv::message (0x10, jv::dt1, at, data);
        alignas (MIDIPacketList) std::uint8_t storage[1024];
        auto* out = reinterpret_cast<MIDIPacketList*> (storage);
        MIDIPacketListAdd (out, sizeof (storage), MIDIPacketListInit (out), 0, reply.size(), reply.data());
        MIDIReceived (source, out);
    }

    jv::Bytes partial;
    MIDIClientRef client = 0;
    MIDIEndpointRef destination = 0, source = 0;
};

inline int check (bool ok, const char* what)
{
    std::cout << (ok ? "ok      " : "FAILED  ") << what << std::endl;
    return ok ? 0 : 1;
}

inline bool samePatch (const jv::Image& a, const jv::Image& b)       { return std::equal (a.begin(), a.begin() + jv::patchSize, b.begin()); }
inline bool samePerformance (const jv::Image& a, const jv::Image& b) { return std::equal (a.begin() + jv::patchSize, a.end(), b.begin() + jv::patchSize); }
