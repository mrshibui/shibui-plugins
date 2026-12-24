// SPDX-License-Identifier: GPL-3.0-only
// Holds the stored sound and does the slow work (reading and sending) on its own thread, never on the audio thread.
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "MidiPorts.h"

#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

class RecallEngine
{
public:
    enum class Level { idle, busy, good, warning, error };

    struct Settings
    {
        recall::SynthType synth = recall::SynthType::jv1080;
        int unit = 17;                 // JV-1080: System > MIDI > Unit number, 17 to 32
        recall::Port output, input;
        bool sendOnOpen = true;
        bool operator== (const Settings&) const = default;
    };

    struct View   // everything the window shows
    {
        Settings settings;
        juce::String name, details, status;
        Level level = Level::idle;
        int percent = 0;
        bool hasSound = false, busy = false;
        bool operator== (const View&) const = default;
    };

    explicit RecallEngine (std::function<void()> onStored);   // called on the engine's thread
    ~RecallEngine();
    void shutdown();   // stops the thread; onStored is not called after this

    View getView() const;
    void changeSettings (const std::function<void (Settings&)>&);
    void store();
    void send();

    juce::ValueTree getState() const;
    void setState (const juce::ValueTree&);

private:
    enum class Job { none, store, send, sendOnOpen };
    using Clock = std::chrono::steady_clock;

    struct Stored
    {
        recall::Sound sound;
        juce::String time;
    };

    void run();
    void perform (Job, const Settings&, const std::optional<Stored>&, std::uint32_t startedAt);
    void start (Job);
    void setStatus (Level, juce::String);

    const std::function<void()> onStored;
    mutable std::mutex mutex;
    std::condition_variable wake;

    Settings settings;
    std::optional<Stored> stored;
    juce::String status;
    Level level = Level::idle;
    int percent = 0;
    bool busy = false;

    Job job = Job::none;
    Clock::time_point due, giveUp;
    std::vector<recall::Block> lastSent;   // so that an undo in the host does not send the same sound again
    std::uint32_t generation = 0;          // changes when the host loads another state

    std::atomic<bool> stop { false };
    std::thread thread;
};
