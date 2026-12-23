// SPDX-License-Identifier: GPL-3.0-only
// Puts a simulated synth behind a pair of virtual MIDI ports.
#pragma once

#include "SimulatedSynths.h"

#include <CoreMIDI/CoreMIDI.h>
#include <mutex>

struct VirtualSynth
{
    VirtualSynth (SimulatedSynth& s, const char* portName) : synth (s)
    {
        const auto name = CFStringCreateWithCString (nullptr, portName, kCFStringEncodingUTF8);
        isConnected = MIDIClientCreate (name, nullptr, nullptr, &client) == noErr
            && MIDIDestinationCreate (client, name, &VirtualSynth::read, this, &destination) == noErr
            && MIDISourceCreate (client, name, &source) == noErr;
        CFRelease (name);
    }

    ~VirtualSynth() { if (client != 0) MIDIClientDispose (client); }

    template <typename F>
    auto whileLocked (F f)
    {
        const std::scoped_lock lock (mutex);
        return f();
    }

    bool isConnected = false;
    int received = 0;

private:
    // Logic, when it is open, asks every new MIDI port whether a Mackie controller is behind it.
    static bool isControllerSearch (const recall::Bytes& m)
    {
        return m.size() > 4 && m[0] == 0xf0 && m[1] == 0x00 && m[2] == 0x00 && m[3] == 0x66;
    }

    static void read (const MIDIPacketList* list, void* context, void*)
    {
        auto& self = *static_cast<VirtualSynth*> (context);
        const std::scoped_lock lock (self.mutex);
        const auto* packet = &list->packet[0];
        for (UInt32 p = 0; p < list->numPackets; ++p, packet = MIDIPacketNext (packet))
            for (int i = 0; i < packet->length; ++i)
            {
                self.partial.push_back (packet->data[i]);
                const auto isController = (self.partial[0] & 0xf0) == 0xb0 && self.partial.size() == 3;
                if (packet->data[i] != 0xf7 && ! isController)
                    continue;
                const auto message = std::exchange (self.partial, {});
                if (isControllerSearch (message))
                    continue;
                ++self.received;
                for (const auto& reply : self.synth.receive (message))
                {
                    alignas (MIDIPacketList) std::uint8_t storage[1024];
                    auto* out = reinterpret_cast<MIDIPacketList*> (storage);
                    MIDIPacketListAdd (out, sizeof (storage), MIDIPacketListInit (out), 0, reply.size(), reply.data());
                    MIDIReceived (self.source, out);
                }
            }
    }

    SimulatedSynth& synth;
    std::mutex mutex;
    recall::Bytes partial;
    MIDIClientRef client = 0;
    MIDIEndpointRef destination = 0, source = 0;
};
