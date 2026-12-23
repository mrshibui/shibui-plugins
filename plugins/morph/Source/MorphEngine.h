// SPDX-License-Identifier: GPL-3.0-only
// Keeps the two sounds, and keeps the synth equal to the morph between them. It remembers what the synth has and sends
// what differs most, so a fast morph never builds up a queue. All MIDI happens on the engine's own thread.
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "JvMorph.h"
#include "MidiPorts.h"
#include "MorphClock.h"
#include "ProMorph.h"

#include <array>
#include <dispatch/dispatch.h>
#include <mutex>
#include <optional>
#include <thread>

class MorphEngine
{
public:
    enum class Level { idle, busy, good, warning, error };

    struct Settings
    {
        recall::SynthType synth = recall::SynthType::jv1080;
        int unit = 17;                 // JV-1080: System > MIDI > Unit number, 17 to 32
        int part = -1;                 // JV-1080: -1 for Patch mode, or part 0 to 15 of the performance
        recall::Port output, input;
        int speed = 1;                 // 0 calm, 1 normal, 2 fast: the pause after each message
        bool pitchGlides = false;
        bool sendOnOpen = true;
        bool operator== (const Settings&) const = default;
    };

    struct View   // everything the window shows, except the position
    {
        Settings settings;
        std::array<juce::String, 2> names, details;
        std::array<bool, 2> hasSound {};
        juce::String status, note;
        Level level = Level::idle;
        std::vector<double> marks;
        bool hasPlan = false, busy = false;
        bool operator== (const View&) const = default;
    };

    explicit MorphEngine (std::function<void()> onChanged);   // the project changed; called on any thread
    ~MorphEngine();
    void shutdown();   // stops the thread; onChanged is not called by the engine's thread after this

    View getView() const;
    void changeSettings (const std::function<void (Settings&)>&);
    void store (int side);             // 0 is A, 1 is B
    void send();
    void swap();

    // The morph itself. transport and setPosition are safe on the audio thread.
    morph::MorphClock clock;
    void transport (const morph::MorphClock::Host&, double seconds);
    void setPosition (double);
    void go();

    juce::ValueTree getState() const;
    void setState (const juce::ValueTree&);

private:
    using Clock = std::chrono::steady_clock;
    using Sides = std::array<std::optional<recall::Sound>, 2>;

    void run();
    void wake() { dispatch_semaphore_signal (semaphore); }
    void moved();
    Sides& sides()             { return sounds[(std::size_t) settings.synth]; }
    const Sides& sides() const { return sounds[(std::size_t) settings.synth]; }
    void makePlan();                                   // these are called with the mutex locked
    void prepareSoon (Clock::duration delay);
    void capture (int side, const Settings&, std::uint32_t epoch);   // and these without
    void prepare (const Settings&, std::uint32_t epoch);
    bool sendDifferences();
    bool moveWithoutHost();
    std::unique_ptr<recall::PortLink> open (const Settings&, bool withInput);
    void failed (const std::exception&, bool tryAgain, std::uint32_t epoch);

    const std::function<void()> onChanged;
    mutable std::mutex mutex;
    dispatch_semaphore_t semaphore = dispatch_semaphore_create (0);

    Settings settings;
    std::array<Sides, 2> sounds;       // for each synth, so that trying the other one loses nothing
    std::optional<morph::Plan> plan;
    morph::Image known;                // what the synth has, when it is prepared
    std::uint8_t channel = 0;          // PRO-800: found while preparing
    bool prepared = false;             // the synth has the whole sound, so that differences are enough
    bool gaveUp = false;               // until the person does something
    bool busy = false;
    int storeRequest = -1;
    std::optional<Clock::time_point> prepareAt;
    std::optional<Clock::time_point> giveUp;
    std::uint32_t epoch = 0;           // changes when the sounds or the connection change
    juce::String status;
    Level level = Level::idle;

    std::optional<Clock::time_point> ownTime;          // only used by the engine's thread
    std::atomic<double> lastBpm { 120.0 }, lastBarLength { 4.0 };
    std::atomic<std::uint32_t> lastBlock { 0 };
    std::atomic<bool> hasMoved { false };
    std::atomic<bool> stop { false };
    std::thread thread;
};
