// SPDX-License-Identifier: GPL-3.0-only
// Hears the control changes that the synth sends when somebody turns a knob on it.
#pragma once

#include "MidiPorts.h"

#include <CoreMIDI/CoreMIDI.h>
#include <functional>

namespace randomizer
{

class KnobListener
{
public:
    // Called on a CoreMIDI thread, with a channel from 0 to 15.
    using Callback = std::function<void (int channel, int controller, int value)>;

    explicit KnobListener (Callback);
    ~KnobListener();

    // Connects to the port, or connects again when it has come back. Returns false when the port is not there.
    bool connect (const recall::Port&);

private:
    static void read (const MIDIPacketList*, void*, void*);

    const Callback callback;
    MIDIClientRef client = 0;
    MIDIPortRef port = 0;
    MIDIEndpointRef source = 0;
};

} // namespace randomizer
