// SPDX-License-Identifier: GPL-3.0-only
// Stands in for a PRO-800, behind a pair of virtual MIDI ports. Nothing in the tests names a real port.
#pragma once

#include <CoreMIDI/CoreMIDI.h>
#include <array>
#include <functional>
#include <mutex>

class FakePro800
{
public:
    static constexpr auto portName = "Pro-800 Randomizer Test Synth";

    explicit FakePro800 (int channelToHear = 1, const char* name = portName) : channel (channelToHear - 1)
    {
        controllers.fill (-1);
        const auto text = CFStringCreateWithCString (nullptr, name, kCFStringEncodingUTF8);
        isConnected = MIDIClientCreate (text, nullptr, nullptr, &client) == noErr
            && MIDIDestinationCreate (client, text, &FakePro800::read, this, &destination) == noErr
            && MIDISourceCreate (client, text, &source) == noErr;
        CFRelease (text);
    }

    ~FakePro800() { if (client != 0) MIDIClientDispose (client); }

    void turnKnob (int controller, int value)
    {
        const Byte message[] { (Byte) (0xb0 | channel), (Byte) controller, (Byte) value };
        MIDIPacketList list;
        MIDIPacketListAdd (&list, sizeof (list), MIDIPacketListInit (&list), 0, 3, message);
        MIDIReceived (source, &list);
    }

    int value (int controller) const { const std::scoped_lock lock (mutex); return controllers[(std::size_t) controller]; }
    int received() const             { const std::scoped_lock lock (mutex); return count; }
    int unexpected() const           { const std::scoped_lock lock (mutex); return wrong; }

    bool isConnected = false;

private:
    static void read (const MIDIPacketList* list, void* context, void*)
    {
        auto& self = *static_cast<FakePro800*> (context);
        const std::scoped_lock lock (self.mutex);
        const auto* packet = &list->packet[0];
        for (UInt32 p = 0; p < list->numPackets; ++p, packet = MIDIPacketNext (packet))
            self.take (packet->data, packet->length);
    }

    void take (const Byte* data, int size)
    {
        // Logic, when it is open, asks every new MIDI port whether a Mackie controller is behind it.
        if (inControllerSearch || (size > 3 && data[0] == 0xf0 && data[1] == 0 && data[2] == 0 && data[3] == 0x66))
        {
            inControllerSearch = data[size - 1] != 0xf7;
            return;
        }
        if (size % 3 != 0)
        {
            ++wrong;
            return;
        }
        for (int i = 0; i < size; i += 3)
            if (data[i] == (0xb0 | channel) && data[i + 1] != 7)
            {
                controllers[data[i + 1]] = data[i + 2];
                ++count;
            }
            else
                ++wrong;
    }

    const int channel;
    mutable std::mutex mutex;
    std::array<int, 128> controllers;
    int count = 0, wrong = 0;
    bool inControllerSearch = false;
    MIDIClientRef client = 0;
    MIDIEndpointRef destination = 0, source = 0;
};
