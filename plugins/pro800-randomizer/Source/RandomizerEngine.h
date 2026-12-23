// SPDX-License-Identifier: GPL-3.0-only
// Makes the sounds, keeps the finds, and sends to the synth. The work happens on its own thread. The audio thread only
// reports beats, bars and automation, through atomics.
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "KnobListener.h"
#include "Sound.h"

#include <deque>
#include <dispatch/dispatch.h>
#include <map>
#include <mutex>
#include <random>
#include <thread>

class RandomizerEngine
{
public:
    static constexpr int maxFinds = 64;

    enum class Level { idle, busy, good, warning, error };
    enum class When { now, beat, bar };
    enum class Action { newSound, vary, newGroup, breed, showFind, back, forward, resend };

    struct Settings
    {
        recall::Port output, input;
        int channel = 1;               // 1 to 16
        bool sendOnOpen = true;

        int profile = 0, amount = 1;   // amount: subtle, medium, wild
        randomizer::Locks locks {};
        When when = When::now;
        int autoBars = 0;              // 0 is off
        bool autoVaries = false;       // otherwise a new sound each time
        bool operator== (const Settings&) const = default;
    };

    struct Find
    {
        juce::String name;
        randomizer::Sound sound;
        bool operator== (const Find&) const = default;
    };
    using Finds = std::map<int, Find>;   // the number stays the same when another find is deleted: automation uses it

    struct View   // everything the window shows
    {
        Settings settings;
        std::optional<randomizer::Sound> sound;
        juce::String label, status;
        Level level = Level::idle;
        Finds finds;
        int find = 0;                  // the find that is the current sound, or 0
        bool canGoBack = false, canGoForward = false, canUndelete = false, isWaiting = false, hearsSynth = false;
        bool operator== (const View&) const = default;
    };

    explicit RandomizerEngine (std::function<void()> onChanged);   // called on any thread
    ~RandomizerEngine();
    void shutdown();   // stops the thread; onChanged is not called by the engine's thread after this

    View getView() const;
    int getFind() const;
    void changeSettings (const std::function<void (Settings&)>&);
    void request (Action, int argument = 0);
    void setValue (randomizer::Key, int value);

    void keep();
    void rename (int find, const juce::String&);
    void remove (int find);
    void undelete();
    int importFinds (const juce::String& json);      // the web version's favorites file; returns how many were added, or -1
    juce::String exportFinds() const;

    juce::ValueTree getState() const;
    void setState (const juce::ValueTree&);

    // For the audio thread and for host automation: no locks.
    void transport (bool isPlaying, bool beat, bool bar);
    void trigger (Action);           // newSound or vary
    void automateFind (int find);

private:
    using Clock = std::chrono::steady_clock;
    struct Request { Action action; int argument; };
    struct Entry
    {
        randomizer::Sound sound;
        juce::String label;
        int find = 0;
        bool operator== (const Entry&) const = default;
    };
    struct Work
    {
        std::optional<randomizer::Sound> sound;
        std::vector<std::pair<randomizer::Key, std::uint8_t>> values;
        bool isOpening = false;
    };

    void run();
    void sleep (std::optional<Clock::duration>);
    void signal() { dispatch_semaphore_signal (semaphore); }
    Work collect();                                  // these are called with the mutex locked
    void perform (const Request&, Work&);
    void show (Entry, Work&);
    const Entry* current() const { return history.empty() ? nullptr : &history[position]; }
    Entry& entryForEdit();
    void deliver (const Work&, const Settings&);     // and this one without
    bool isPlaying() const;

    const std::function<void()> onChanged;
    mutable std::mutex mutex;
    dispatch_semaphore_t semaphore = dispatch_semaphore_create (0);

    Settings settings;
    Finds finds;
    std::optional<std::pair<int, Find>> deleted;
    std::vector<Entry> history;
    std::size_t position = 0;
    bool editing = false;                            // the current entry is one that is being changed knob by knob
    juce::String status;
    Level level = Level::idle;

    std::deque<Request> requests;
    std::optional<Request> waiting;                  // for the next beat or bar
    std::map<randomizer::Key, std::uint8_t> edits;   // to send
    std::vector<std::pair<int, int>> heard;          // controllers from the synth
    std::optional<randomizer::Sound> lastSent;
    std::optional<Clock::time_point> openAt;
    Clock::time_point giveUp;
    std::uint32_t generation = 0;                    // changes when the host loads another state
    bool hearsSynth = false, wasPlaying = false;
    int barsPassed = 0;
    std::uint32_t beatsSeen = 0, barsSeen = 0, newSeen = 0, varySeen = 0;
    std::mt19937 random { std::random_device{}() };

    std::atomic<std::uint32_t> beats { 0 }, bars { 0 }, newCount { 0 }, varyCount { 0 }, lastBlock { 0 };
    std::atomic<bool> playing { false };
    std::atomic<int> automatedFind { 0 };

    std::atomic<bool> stop { false };
    std::thread thread;
};
