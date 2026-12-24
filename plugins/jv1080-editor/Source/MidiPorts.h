// SPDX-License-Identifier: GPL-3.0-only
// Direct access to the MIDI ports of the Mac. Hosts do not pass SysEx from a plug-in on to a synth reliably, and never
// return the synth's answer, so the plug-in talks to the port itself. CoreMIDI lets the host use the same port.
// Same approach as Total Recall. JUCE's own MIDI devices are not used because they need the message thread.
#pragma once

#include "Protocol.h"

#include <atomic>
#include <functional>
#include <memory>

namespace jv
{

struct Port
{
    std::int32_t id = 0;
    std::string name;
    bool isSet() const { return id != 0 || ! name.empty(); }
    bool operator== (const Port&) const = default;
};

namespace ports
{
    // Call once on the main thread, before listing: CoreMIDI reports new devices on the thread of the first client.
    void initialise();

    std::vector<Port> inputs();
    std::vector<Port> outputs();

    // The connected port with the same id, or else the same name.
    const Port* find (const std::vector<Port>&, const Port& wanted);

    // A short message, such as a note, straight away: it does not wait for a sound that is being sent.
    void sendNow (const Port& output, const Bytes&);
}

// An open connection to one synth. While it exists, other connections to the same output wait.
class PortLink final : public Link
{
public:
    PortLink (const Port& output, const Port& input, const std::atomic<bool>& stop, std::function<void (int, int)> onProgress);
    ~PortLink() override;

    void send (const Bytes&) override;
    bool receiveSysEx (Bytes&, int timeoutMs) override;
    void clearInput() override;
    void wait (int ms) override;
    void progress (int done, int total) override { onProgress (done, total); }

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    const std::atomic<bool>& stop;
    std::function<void (int, int)> onProgress;
};

} // namespace jv
