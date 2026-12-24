// SPDX-License-Identifier: GPL-3.0-only
#include "MidiPorts.h"

#include <CoreMIDI/CoreMIDI.h>
#import <Foundation/Foundation.h>
#include <pthread.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

namespace jv
{

static MIDIClientRef client()
{
    static const MIDIClientRef ref = []
    {
        MIDIClientRef c = 0;
        MIDIClientCreate (CFSTR ("JV-1080 Editor"), nullptr, nullptr, &c);
        return c;
    }();
    return ref;
}

static Port describe (MIDIEndpointRef endpoint)
{
    Port port;
    MIDIObjectGetIntegerProperty (endpoint, kMIDIPropertyUniqueID, &port.id);
    CFStringRef name = nullptr;
    if (MIDIObjectGetStringProperty (endpoint, kMIDIPropertyDisplayName, &name) == noErr && name != nullptr)
    {
        char text[512] {};
        if (CFStringGetCString (name, text, sizeof (text), kCFStringEncodingUTF8))
            port.name = text;
        CFRelease (name);
    }
    return port;
}

template <typename Count, typename Get>
static std::vector<Port> list (Count count, Get get)
{
    client();
    std::vector<Port> result;
    for (ItemCount i = 0, n = count(); i < n; ++i)
        if (const auto endpoint = get (i))
            result.push_back (describe (endpoint));
    return result;
}

void ports::initialise()           { client(); }
std::vector<Port> ports::inputs()  { return list (MIDIGetNumberOfSources, MIDIGetSource); }
std::vector<Port> ports::outputs() { return list (MIDIGetNumberOfDestinations, MIDIGetDestination); }

const Port* ports::find (const std::vector<Port>& available, const Port& wanted)
{
    for (const auto& p : available)
        if (wanted.id != 0 && p.id == wanted.id)
            return &p;
    for (const auto& p : available)
        if (! wanted.name.empty() && p.name == wanted.name)
            return &p;
    return nullptr;
}

template <typename Count, typename Get>
static MIDIEndpointRef endpointFor (const Port& port, Count count, Get get)
{
    for (ItemCount i = 0, n = count(); i < n; ++i)
        if (const auto endpoint = get (i); endpoint != 0 && describe (endpoint) == port)
            return endpoint;
    throw NoReply (port.name + " is not connected.");
}

static std::shared_ptr<std::timed_mutex> lockFor (const Port& port)
{
    static std::mutex guard;
    static std::map<std::int32_t, std::shared_ptr<std::timed_mutex>> locks;
    const std::scoped_lock lock (guard);
    auto& entry = locks[port.id];
    if (entry == nullptr)
        entry = std::make_shared<std::timed_mutex>();
    return entry;
}

// macOS stretches short pauses to seconds in an app that it considers idle. That would make a recall take minutes.
struct KeepTiming
{
    KeepTiming()
    {
        @autoreleasepool
        {
            pthread_set_qos_class_self_np (QOS_CLASS_USER_INITIATED, 0);
            activity = [[[NSProcessInfo processInfo] beginActivityWithOptions: NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical
                                                                       reason: @"Talking to a synth"] retain];
        }
    }

    ~KeepTiming()
    {
        @autoreleasepool
        {
            [[NSProcessInfo processInfo] endActivity: activity];
            [activity release];
        }
    }

    KeepTiming (const KeepTiming&) = delete;
    KeepTiming& operator= (const KeepTiming&) = delete;
    id<NSObject> activity;
};

struct PortLink::Impl
{
    KeepTiming keepTiming;
    std::shared_ptr<std::timed_mutex> portMutex;
    std::unique_lock<std::timed_mutex> portLock;
    MIDIEndpointRef destination = 0, source = 0;
    MIDIPortRef outPort = 0, inPort = 0;

    std::mutex mutex;
    std::condition_variable arrived;
    std::deque<Bytes> messages;
    Bytes partial;               // a SysEx message can be spread over several packets
    bool inSysEx = false;

    ~Impl()
    {
        if (inPort != 0)  MIDIPortDispose (inPort);
        if (outPort != 0) MIDIPortDispose (outPort);
    }

    void take (const std::uint8_t* data, std::size_t size)
    {
        const std::scoped_lock lock (mutex);
        for (std::size_t i = 0; i < size; ++i)
        {
            const auto b = data[i];
            if (b >= 0xf8)
                continue;                                    // clock and active sensing may sit inside SysEx
            if (b == 0xf0)
            {
                partial.clear();
                inSysEx = true;
            }
            if (! inSysEx)
                continue;
            if (b >= 0x80 && b != 0xf0 && b != 0xf7)
            {
                inSysEx = false;                             // cut off by another message
                continue;
            }
            partial.push_back (b);
            if (b == 0xf7 || partial.size() > 4096)
            {
                inSysEx = false;
                if (b == 0xf7 && messages.size() < 64)
                    messages.push_back (partial);
                arrived.notify_one();
            }
        }
    }

    static void read (const MIDIPacketList* packets, void* context, void*)
    {
        const auto* packet = &packets->packet[0];
        for (UInt32 i = 0; i < packets->numPackets; ++i, packet = MIDIPacketNext (packet))
            static_cast<Impl*> (context)->take (packet->data, packet->length);
    }
};

static void sendPackets (MIDIPortRef port, MIDIEndpointRef destination, const Bytes& message)
{
    // One list, in packets of at most 256 bytes.
    std::vector<std::uint8_t> storage (sizeof (MIDIPacketList) + message.size() + (message.size() / 256 + 1) * sizeof (MIDIPacket));
    auto* packets = reinterpret_cast<MIDIPacketList*> (storage.data());
    auto* packet = MIDIPacketListInit (packets);
    for (std::size_t i = 0; i < message.size() && packet != nullptr; i += 256)
        packet = MIDIPacketListAdd (packets, storage.size(), packet, 0, std::min<std::size_t> (256, message.size() - i), message.data() + i);
    if (packet == nullptr || MIDISend (port, destination, packets) != noErr)
        throw NoReply ("macOS could not send to the MIDI port.");
}

void ports::sendNow (const Port& output, const Bytes& message)
{
    static const MIDIPortRef port = []
    {
        MIDIPortRef p = 0;
        MIDIOutputPortCreate (client(), CFSTR ("Keys"), &p);
        return p;
    }();
    const auto available = outputs();
    if (const auto* found = find (available, output))
        sendPackets (port, endpointFor (*found, MIDIGetNumberOfDestinations, MIDIGetDestination), message);
}

PortLink::PortLink (const Port& output, const Port& input, const std::atomic<bool>& stopFlag, std::function<void (int, int)> progressCallback)
    : impl (std::make_unique<Impl>()), stop (stopFlag), onProgress (std::move (progressCallback))
{
    impl->portMutex = lockFor (output);
    impl->portLock = std::unique_lock (*impl->portMutex, std::defer_lock);
    while (! impl->portLock.try_lock_for (std::chrono::milliseconds (50)))
        if (stop)
            throw Stopped();

    impl->destination = endpointFor (output, MIDIGetNumberOfDestinations, MIDIGetDestination);
    if (MIDIOutputPortCreate (client(), CFSTR ("Out"), &impl->outPort) != noErr)
        throw NoReply ("macOS did not open the MIDI output.");

    if (input.isSet())
    {
        impl->source = endpointFor (input, MIDIGetNumberOfSources, MIDIGetSource);
        if (MIDIInputPortCreate (client(), CFSTR ("In"), &Impl::read, impl.get(), &impl->inPort) != noErr
            || MIDIPortConnectSource (impl->inPort, impl->source, nullptr) != noErr)
            throw NoReply ("macOS did not open the MIDI input.");
    }
}

PortLink::~PortLink() = default;

void PortLink::send (const Bytes& message)
{
    if (stop)
        throw Stopped();

    sendPackets (impl->outPort, impl->destination, message);
}

bool PortLink::receiveSysEx (Bytes& message, int timeoutMs)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds (timeoutMs);
    std::unique_lock lock (impl->mutex);
    while (impl->messages.empty())
    {
        if (stop)
            throw Stopped();
        const auto now = std::chrono::steady_clock::now();
        if (now >= end)
            return false;
        impl->arrived.wait_until (lock, std::min (end, now + std::chrono::milliseconds (50)));
    }
    message = std::move (impl->messages.front());
    impl->messages.pop_front();
    return true;
}

void PortLink::clearInput()
{
    const std::scoped_lock lock (impl->mutex);
    impl->messages.clear();
}

void PortLink::wait (int ms)
{
    for (const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds (ms);;)
    {
        if (stop)
            throw Stopped();
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds> (end - std::chrono::steady_clock::now());
        if (left.count() <= 0)
            return;
        std::this_thread::sleep_for (std::min (left, std::chrono::milliseconds (50)));
    }
}

} // namespace jv
