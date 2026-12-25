// SPDX-License-Identifier: GPL-3.0-only
// An analogue synth in memory with eight voices that are each a little off, connected to the plug-in without MIDI ports.
#pragma once

#include "PluginProcessor.h"

struct FakeSynth
{
    enum class Order { cycle, firstFree };   // the two ways in the GliGli firmware for the Prophet-600

    struct VoiceState { int note = -1; bool held = false; double level = 0.0, phase = 0.0; std::int64_t started = 0; };

    std::mutex mutex;
    std::array<VoiceState, 8> voices;
    std::array<double, 8> cents {};          // the error of each voice
    std::array<bool, 8> broken {};
    Order order = Order::cycle;
    double common = 0.0, transpose = 0.0, release = 0.3, vibrato = 0.0, hold = 1.0;
    int channel = 1, notesOn = 0, notesOff = 0;
    bool unison = false, isOn = true;
    std::int64_t clock = 0;
    double time = 0.0;

    void receive (const recall::Bytes& m)
    {
        const std::scoped_lock lock (mutex);
        if (! isOn || (m[0] & 15) != channel - 1)
            return;
        const int note = m[1];
        if ((m[0] & 0xf0) == 0x80)
        {
            ++notesOff;
            for (auto& v : voices)
                if (v.note == note) v.held = false;
            return;
        }
        ++notesOn;
        ++clock;
        if (unison)
        {
            for (auto& v : voices) start (v, note);
            return;
        }
        VoiceState* chosen = nullptr;
        for (auto& v : voices)
            if (v.level < 0.001 && ! v.held && (chosen == nullptr || (order == Order::cycle && v.started < chosen->started)))
                chosen = &v;
        if (chosen == nullptr)               // steal: first a voice that was released, then the oldest
            for (auto& v : voices)
                if (chosen == nullptr || std::pair (v.held, v.started) < std::pair (chosen->held, chosen->started))
                    chosen = &v;
        start (*chosen, note);
    }

    void start (VoiceState& v, int note) { v.note = note; v.held = true; v.level = 1.0; v.started = clock; }

    void render (juce::AudioBuffer<float>& audio, double rate)
    {
        const std::scoped_lock lock (mutex);
        audio.clear();
        for (int i = 0; i < audio.getNumSamples(); ++i, time += 1.0 / rate)
        {
            auto x = 0.0;
            for (std::size_t n = 0; n < voices.size(); ++n)
            {
                auto& v = voices[n];
                if (v.note < 0)
                    continue;
                const auto off = common + cents[n] + vibrato * std::sin (2.0 * tune::pi * 5.5 * time);
                v.phase += tune::noteToHz (v.note + transpose + off / 100.0, 440.0) / rate;
                v.level *= v.held ? hold : std::exp (-5.0 / (release * rate));
                if (! broken[n])
                    for (int h = 1; h <= 8; ++h)
                        x += v.level * 0.05 / h * std::sin (2.0 * tune::pi * h * v.phase);
            }
            for (int c = 0; c < audio.getNumChannels(); ++c)
                audio.setSample (c, i, (float) x);
        }
    }

    tune::OpenPort port()
    {
        return [this] (const recall::Port& p) -> tune::Sender
        {
            if (p.name == "gone")
                throw recall::NoReply ("gone is not connected.");
            return [this] (const recall::Bytes& m) { receive (m); };
        };
    }
};

// Plays the part of the host: a thread that keeps calling the plug-in, faster than real time.
struct FakeHost final : juce::Thread
{
    FakeHost (TuneCheckerProcessor& p, FakeSynth& s, double r = 48000.0, int size = 256)
        : Thread ("audio"), processor (p), synth (s), rate (r), blockSize (size)
    {
        processor.setPlayConfigDetails (2, 2, rate, blockSize);
        processor.prepareToPlay (rate, blockSize);
        startThread();
    }
    ~FakeHost() override { stopThread (2000); }

    void run() override
    {
        juce::AudioBuffer<float> audio (2, blockSize), before;
        juce::MidiBuffer midi;
        const auto pause = (int) (1.0e6 * blockSize / rate / 3.0);
        while (! threadShouldExit())
        {
            synth.render (audio, rate);
            before.makeCopyOf (audio);
            processor.processBlock (audio, midi);
            for (int c = 0; c < 2; ++c)
                if (std::memcmp (audio.getReadPointer (c), before.getReadPointer (c), sizeof (float) * (std::size_t) blockSize) != 0)
                    changedSound = true;
            std::this_thread::sleep_for (std::chrono::microseconds (pause));
        }
    }

    TuneCheckerProcessor& processor;
    FakeSynth& synth;
    const double rate;
    const int blockSize;
    std::atomic<bool> changedSound { false };
};
