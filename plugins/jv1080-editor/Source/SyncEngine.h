// SPDX-License-Identifier: GPL-3.0-only
// Keeps the JV-1080 equal to the sound in the plug-in. It remembers what the synth has and sends what differs, so fast
// automation never builds up a queue: a control that moved ten times is sent once, with its last value.
// All MIDI happens on the engine's own thread, never on the audio thread.
#pragma once

#include "MidiPorts.h"
#include "SoundImage.h"

#include <chrono>
#include <deque>
#include <dispatch/dispatch.h>
#include <mutex>
#include <optional>
#include <thread>

namespace jv
{

struct Settings
{
    int unit = 17;              // System > MIDI > Unit number, 17 to 32
    Port output, input;
    bool live = true, sendOnOpen = true;
    bool chosen = false;        // someone picked the ports
    bool performance = false;   // the window shows the performance
    int part = -1;              // where the patch goes: -1 for Patch mode, or part 0 to 15 of the performance
    bool operator== (const Settings&) const = default;
};

class SyncEngine
{
public:
    enum class Level { idle, busy, good, warning, error };

    struct Status
    {
        Level level = Level::idle;
        std::string text;
        int percent = 0;
        bool operator== (const Status&) const = default;
    };

    struct BlockRequest { std::uint32_t address = 0, size = 0; };
    using ReadDone = std::function<void (std::vector<Bytes>, std::string error)>;   // called on the engine's thread
    using Done = std::function<void (std::string message, std::string error)>;

    explicit SyncEngine (std::function<Image()> currentImage);   // also called on the engine's thread
    ~SyncEngine();
    void shutdown();

    // A control moved. Safe on the audio thread.
    void wake() noexcept { dispatch_semaphore_signal (semaphore); }

    // Change the sound as one step. onSynth: the JV-1080 already has this patch or performance, so nothing is sent.
    void change (const std::function<void()>& apply, bool patchOnSynth, bool perfOnSynth);

    // The host loaded a project: change the sound, and send all of it if the settings say so.
    void load (const Settings&, const std::function<void()>& apply);

    Settings getSettings() const;
    void changeSettings (const std::function<void (Settings&)>&);
    Status getStatus() const;

    void sendAll (bool performance, bool switchMode, Done);
    void read (std::vector<BlockRequest>, ReadDone);
    void write (std::vector<Bytes>, Done);
    void play (const Bytes& shortMessage);

private:
    using Clock = std::chrono::steady_clock;
    struct Plan { bool patch = false, performance = false, switchMode = true, opening = false; };

    void run();
    void sendDifferences();
    void sendWhenOpened();
    std::string send (const Plan&, const Settings&);
    std::unique_ptr<PortLink> open (const Settings&, bool withInput);
    void setStatus (Level, std::string);
    void addJob (std::function<void()>);
    void cancelOpening();                       // call with the mutex locked
    Plan planFor (const Settings&, const Image&) const;

    const std::function<Image()> currentImage;
    mutable std::mutex mutex;
    Settings settings;
    Status status;
    Clock::time_point statusEnds = Clock::time_point::max();
    std::deque<std::function<void()>> jobs;

    Image known;                                // what the JV-1080 has, as far as we know
    int cursor = 0;                             // where the next search for differences starts, so that every control gets its turn
    bool complete = false;                      // the JV-1080 has the whole sound, not only changes
    Clock::time_point retryLive;

    struct Opening { Clock::time_point due, giveUp; std::string performancePort; };
    std::optional<Opening> opening;

    dispatch_semaphore_t semaphore;
    std::atomic<bool> stop { false };
    std::thread thread;
};

} // namespace jv
