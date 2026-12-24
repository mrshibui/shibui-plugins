// SPDX-License-Identifier: GPL-3.0-only
// Holds the sound and keeps the PRO-800 equal to it. It remembers what the synth has and sends what differs, so fast
// automation never builds up a queue. All MIDI goes out on the engine's own thread, never on the audio thread.
#pragma once

#include "MidiPorts.h"
#include "Sound.h"

#include <chrono>
#include <deque>
#include <dispatch/dispatch.h>
#include <mutex>
#include <optional>
#include <thread>

namespace p8
{

using recall::Link;
using recall::Port;

// The way to the MIDI ports. The tests put a simulated synth here.
class Connection
{
public:
    using Knob = std::function<void (int channel, int controller, int value)>;   // channel 0 to 15

    virtual ~Connection() = default;
    // input: not set when nothing has to come back. Throws recall::NoReply when a port is not there.
    virtual std::unique_ptr<Link> open (const Port& output, const Port& input, const std::atomic<bool>& stop, std::function<void (int, int)> progress) = 0;
    // Hears the controllers from this port until another is chosen. False when it is not there.
    virtual bool listen (const Port& input) = 0;
    virtual void stopListening() = 0;

    static std::unique_ptr<Connection> toMidiPorts (Knob);
};

struct Settings
{
    Port output, input;
    int channel = 1;
    bool live = true, sendOnOpen = true, follow = true;
    bool operator== (const Settings&) const = default;
};

struct Sound
{
    Values values = initialValues();
    Bytes base;                       // the preset it came from, as it was read; empty for a new sound
    int number = -1;                  // where that preset is in the synth, or -1
    std::string name = "New sound";
    bool operator== (const Sound&) const = default;
};

class Engine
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

    using Names = std::array<std::optional<std::string>, pro800::presets>;   // an empty text is an empty preset
    using Connect = std::function<std::unique_ptr<Connection> (Connection::Knob)>;

    // onChanged: the sound changed, but not through setValue. Called on any thread, except the audio thread.
    explicit Engine (std::function<void()> onChanged, std::string namesFile = {}, Connect = &Connection::toMidiPorts);
    ~Engine();
    void shutdown();

    // Safe on the audio thread.
    int getValue (int control) const noexcept { return values[(std::size_t) control].load (std::memory_order_relaxed); }
    void setValue (int control, int value) noexcept;

    Sound getSound() const;
    void setSound (const Sound&);                    // for undo, a new sound or a file: only the differences are sent
    void load (const Settings&, const Sound&);       // the host loaded a project

    Settings getSettings() const;
    void changeSettings (const std::function<void (Settings&)>&);
    Status getStatus() const;
    void show (Level, std::string);                  // a message from the window

    void get();                                      // reads the preset that is selected on the synth
    void loadPreset (int number);                    // selects it on the synth and reads it
    void send();                                     // makes the synth equal to the sound
    void save (int number, std::string name);        // writes to preset memory
    void lookAt (int number, std::function<void (std::string nameOnSynth)>);   // empty: nothing there. Not called after an error

    Names getNames() const;
    void readNames();                                // all 400, between other work
    void stopReadingNames();
    bool isReadingNames() const { return nextName >= 0; }

private:
    using Clock = std::chrono::steady_clock;
    struct Opening { Clock::time_point due, giveUp; };
    struct Sent { Clock::time_point time; int cc, value; };

    void run();
    void sendDifferences();
    void sendWhenOpened();
    void readSomeNames();
    void updateListening();
    void knobMoved (int channel, int cc, int value);

    void addJob (std::string busyText, std::function<std::string (Link&, const Settings&, std::uint32_t)>);
    std::unique_ptr<Link> open (const Settings&, bool withInput);
    bool sendOne (Link&, const Settings&);
    std::string match (Link&, Settings, std::uint32_t startedAt);
    std::string checkReception (Link&, const Bytes& synthSettings, Settings&);
    void setStatus (Level, std::string);

    // With the mutex locked:
    Values currentValues() const;
    void store (const Values&);
    int nextDifference() const;
    void checkStill (const Settings&, std::uint32_t startedAt) const;
    void setPresetName (int number, std::string name);
    void saveNames() const;

    const std::function<void()> onChanged;
    const std::string namesFile;
    mutable std::mutex mutex;
    std::array<std::atomic<int>, numControls> values;
    Sound source;                               // everything of the sound except its values
    Settings settings;
    Status status;
    Clock::time_point statusEnds = Clock::time_point::max();
    std::deque<std::function<void()>> jobs;
    Names names;

    Values known;                               // what the synth has, as far as we know; -1 when we do not
    int cursor = 0;                             // where the next search starts, so that every control gets its turn
    bool complete = false;                      // the synth has the whole sound, not only changes
    bool busy = false;
    std::uint32_t generation = 0;               // changes when the sound is replaced
    Clock::time_point retryLive;
    std::optional<Opening> opening;

    std::vector<Sent> recentlySent;             // the PRO-800 passes on what it receives
    bool listening = false;
    Clock::time_point listenFrom, nextListenCheck;

    std::atomic<int> nextName { -1 };
    dispatch_semaphore_t semaphore;
    std::atomic<bool> stop { false };
    std::unique_ptr<Connection> connection;
    std::thread thread;
};

} // namespace p8
