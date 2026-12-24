// SPDX-License-Identifier: GPL-3.0-only
#include "KnobListener.h"

namespace randomizer
{

KnobListener::KnobListener (Callback c) : callback (std::move (c)) {}

KnobListener::~KnobListener()
{
    if (client != 0)
        MIDIClientDispose (client);
}

bool KnobListener::connect (const recall::Port& wanted)
{
    MIDIEndpointRef found = 0;
    if (wanted.isSet())
    {
        const auto available = recall::ports::inputs();
        MIDIObjectType type {};
        if (const auto* p = recall::ports::find (available, wanted))
            if (MIDIObjectFindByUniqueID (p->id, &found, &type) != noErr || type != kMIDIObjectType_Source)
                found = 0;
    }
    if (found == source)
        return source != 0;

    if (client == 0 && MIDIClientCreate (CFSTR ("Pro-800 Randomizer"), nullptr, nullptr, &client) != noErr)
        return false;
    if (port == 0 && MIDIInputPortCreate (client, CFSTR ("Knobs"), &KnobListener::read, this, &port) != noErr)
        return false;
    if (source != 0)
        MIDIPortDisconnectSource (port, source);
    source = found != 0 && MIDIPortConnectSource (port, found, nullptr) == noErr ? found : 0;
    return source != 0;
}

void KnobListener::read (const MIDIPacketList* packets, void* context, void*)
{
    const auto& self = *static_cast<const KnobListener*> (context);
    const auto* packet = &packets->packet[0];
    for (UInt32 p = 0; p < packets->numPackets; ++p, packet = MIDIPacketNext (packet))
        for (int i = 0; i + 2 < packet->length;)
        {
            // CoreMIDI does not use running status, so everything else can be skipped byte by byte.
            const auto* m = packet->data + i;
            if ((m[0] & 0xf0) == 0xb0 && m[1] < 0x80 && m[2] < 0x80)
            {
                self.callback (m[0] & 0x0f, m[1], m[2]);
                i += 3;
            }
            else
                ++i;
        }
}

} // namespace randomizer
