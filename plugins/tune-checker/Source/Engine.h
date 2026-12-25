// SPDX-License-Identifier: GPL-3.0-only
// Listens to the sound that passes by and measures it on a thread of its own. For the voice check it also plays notes
// on the synth, through a MIDI port of the Mac: an audio effect cannot send MIDI in Logic.
#pragma once

#include "MidiPorts.h"
#include "Pitch.h"

#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <mutex>

namespace tune
{

// Sends one MIDI message. Replaced in the tests.
using Sender = std::function<void (const recall::Bytes&)>;
using OpenPort = std::function<Sender (const recall::Port&)>;
Sender openMidiPort (const recall::Port&);

class Engine final : private juce::Thread
{
public:
    struct Settings
    {
        recall::Port output;
        int channel = 1;
        bool operator== (const Settings&) const = default;
    };

    enum class Check { none, running, done, failed };

    struct Judged
    {
        int note = -1;
        double cents = 0.0;
        bool operator== (const Judged&) const = default;
    };

    struct View
    {
        Settings settings;
        Reading now;
        std::vector<Judged> recent;                  // the last notes that could be judged, newest last
        Judged worst;                                // the note that was furthest off since Clear
        Check check = Check::none;
        std::array<Voice, numVoices> voices;
        juce::String message;
        bool operator== (const View&) const = default;
    };

    static constexpr std::size_t numRecent = 8;

    explicit Engine (OpenPort = openMidiPort);
    ~Engine() override;

    void prepare (double sampleRate);                          // not while push() runs
    void push (const float* const* channels, int numChannels, int numSamples) noexcept;   // audio thread

    void setTuning (double referenceA, double limitCents) { reference = referenceA; limit = limitCents; }
    void changeSettings (const std::function<void (Settings&)>&);
    void startCheck();
    void stopCheck();
    void clear();                                              // forgets the notes that were judged
    View getView() const;

    static double middleOf (const std::array<Voice, numVoices>&);

private:
    struct Problem : std::runtime_error { using std::runtime_error::runtime_error; };
    struct Cancelled {};

    void run() override;
    bool latest (std::vector<float>&, int size) const;         // false when there is not enough sound yet
    void follow();
    void checkVoices();
    void waitForSound (double seconds);                        // counted in sound that came in, not by the clock
    Reading listenToOneNote();

    const OpenPort openPort;
    std::atomic<double> reference { 440.0 }, limit { 5.0 };
    std::atomic<bool> checkWanted { false }, cancelCheck { false };

    mutable std::mutex ringMutex;                              // guards the size of the ring, not its contents
    std::vector<std::atomic<float>> ring;
    std::atomic<double> rate { 0.0 };
    std::atomic<std::int64_t> written { 0 };

    NoteTracker tracker;
    std::vector<float> work;
    std::int64_t lastSeen = 0;
    bool noteIsListed = false;

    mutable std::mutex viewMutex;
    View view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Engine)
};

} // namespace tune
