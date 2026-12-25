// SPDX-License-Identifier: GPL-3.0-only
#include "FakeSynth.h"
#include <iostream>

using Engine = tune::Engine;
using Check = Engine::Check;

static int failures = 0;
#define CHECK(x) do { if (! (x)) { ++failures; std::cout << "FAILED line " << __LINE__ << ": " #x << std::endl; } } while (false)

static bool waitFor (const std::function<bool()>& done, double seconds = 20.0)
{
    for (const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end; juce::Thread::sleep (3))
        if (done())
            return true;
    return false;
}

struct Rig
{
    explicit Rig (double rate = 48000.0, int size = 256) : processor (synth.port()), host (processor, synth, rate, size)
    {
        processor.engine.changeSettings ([] (auto& s) { s.output = { 1, "synth" }; });
        waitFor ([this] { return synth.time > 0.2; });
    }
    Engine::View check()
    {
        processor.engine.startCheck();
        CHECK (waitFor ([this] { return processor.engine.getView().check != Check::running; }));
        const std::scoped_lock lock (synth.mutex);
        CHECK (synth.notesOn == synth.notesOff);
        return processor.engine.getView();
    }
    FakeSynth synth;
    TuneCheckerProcessor processor;
    FakeHost host;
};

static void testVoiceCheck (FakeSynth::Order order)
{
    // Whatever the order in which the synth uses its voices, every voice is measured once.
    const std::array<double, 8> errors { 1.0, -2.0, 14.0, 0.0, -9.0, 3.0, 2.0, -1.0 };
    auto sorted = errors;
    std::sort (sorted.begin(), sorted.end());
        for (const auto transpose : { 0.0, -24.0, 12.0, 7.0 })
            for (const auto rate : { 44100.0, 96000.0 })
            {
                Rig rig (rate, transpose == 7.0 ? 1024 : 128);
                rig.synth.order = order;
                rig.synth.transpose = transpose;
                rig.synth.release = 3.0;
                rig.synth.cents = errors;
                const auto view = rig.check();
                CHECK (view.check == Check::done);
                CHECK (view.message.startsWith ("2 voices differ"));
                std::vector<double> measured;
                for (const auto& v : view.voices)
                {
                    CHECK (v.found);
                    measured.push_back (v.cents);
                }
                std::sort (measured.begin(), measured.end());
                for (std::size_t i = 0; i < 8; ++i)
                    CHECK (std::abs (measured[i] - sorted[i]) < 0.7);
                CHECK (! rig.host.changedSound);
            }
}

static void testOutcomes()
{
    {
        Rig rig;
        CHECK (rig.check().message == "All eight voices are in tune.");
        rig.synth.common = -18.0;
        const auto view = rig.check();
        CHECK (view.message.contains ("18.0 cents low") && view.message.contains ("MASTER TUNE"));
    }
    {
        Rig rig;
        rig.synth.broken[4] = true;
        const auto view = rig.check();
        CHECK (view.message.startsWith ("Only 7 of 8"));
        CHECK (std::count_if (view.voices.begin(), view.voices.end(), [] (const auto& v) { return v.found; }) == 7);
    }
    {
        Rig rig;
        rig.synth.unison = true;
        CHECK (rig.check().message.startsWith ("Only 1 of 8"));
    }
    {
        Rig rig;
        rig.synth.channel = 2;                       // the plug-in sends on channel 1
        rig.processor.engine.startCheck();
        CHECK (waitFor ([&] { return rig.processor.engine.getView().check == Check::failed; }));
        CHECK (rig.processor.engine.getView().message.contains ("not heard"));
        rig.processor.changeSettings ([] (auto& s) { s.channel = 2; });
        CHECK (rig.check().check == Check::done);
        rig.processor.changeSettings ([] (auto& s) { s.output = { 2, "gone" }; });
        CHECK (rig.check().message == "gone is not connected.");
        rig.processor.changeSettings ([] (auto& s) { s.output = {}; });
        CHECK (rig.check().message.startsWith ("Choose the MIDI port"));
    }
    {
        Rig rig;                                     // stopped halfway: no note may hang
        rig.processor.engine.startCheck();
        CHECK (waitFor ([&] { return rig.synth.notesOn == 9; }));
        rig.processor.engine.stopCheck();
        CHECK (waitFor ([&] { return rig.processor.engine.getView().check == Check::none; }));
        CHECK (rig.synth.notesOff == 9);
        CHECK (rig.check().check == Check::done);
        rig.processor.engine.startCheck();           // the host stops its audio
        CHECK (waitFor ([&] { return rig.processor.engine.getView().message.startsWith ("Measuring"); }));
        rig.host.stopThread (2000);
        CHECK (waitFor ([&] { return rig.processor.engine.getView().check == Check::failed; }));
        CHECK (rig.processor.engine.getView().message.startsWith ("No audio"));
        CHECK (rig.synth.notesOn == rig.synth.notesOff);
    }
    {
        FakeSynth synth;                             // closed in the middle of a check
        {
            TuneCheckerProcessor processor (synth.port());
            FakeHost host (processor, synth);
            processor.changeSettings ([] (auto& s) { s.output = { 1, "synth" }; });
            waitFor ([&] { return synth.time > 0.2; });
            processor.engine.startCheck();
            CHECK (waitFor ([&] { return synth.notesOn == 9; }));
            host.stopThread (2000);
        }
        CHECK (synth.notesOff == 9);
    }
}

static void testPlaying()
{
    Rig rig;
    auto& engine = rig.processor.engine;
    rig.synth.cents.fill (8.0);
    rig.synth.receive ({ 0x90, 57, 100 });
    CHECK (waitFor ([&] { return engine.getView().now.steady; }));
    auto view = engine.getView();
    CHECK (view.now.note == 57 && std::abs (view.now.cents - 8.0) < 0.3);
    CHECK (view.recent.size() == 1 && view.worst.note == 57);
    rig.synth.receive ({ 0x80, 57, 0 });
    CHECK (waitFor ([&] { return engine.getView().now.note < 0; }));

    rig.synth.receive ({ 0x90, 60, 100 });           // the next note is listed next to the first
    CHECK (waitFor ([&] { return engine.getView().recent.size() == 2; }));
    rig.synth.receive ({ 0x90, 64, 100 });           // a chord is not judged
    rig.synth.receive ({ 0x90, 67, 100 });
    juce::Thread::sleep (300);
    engine.clear();
    juce::Thread::sleep (400);
    CHECK (engine.getView().recent.empty() && engine.getView().worst.note < 0);
    for (const auto n : std::initializer_list<std::uint8_t> { 60, 64, 67 })
        rig.synth.receive ({ 0x80, n, 0 });
    CHECK (waitFor ([&] { return engine.getView().now.note < 0; }));
}

static void testState()
{
    FakeSynth synth;
    TuneCheckerProcessor first (synth.port()), second (synth.port());
    first.changeSettings ([] (auto& s) { s = { { 42, "Express  128 Port 6" }, 7 }; });
    first.parameters.getParameter ("limit")->setValueNotifyingHost (1.0f);
    juce::MemoryBlock state;
    first.getStateInformation (state);
    second.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (second.engine.getView().settings == first.engine.getView().settings);
    CHECK (std::abs (second.getLimit() - 25.0) < 0.01);
    second.setStateInformation ("rubbish", 7);
    CHECK (second.engine.getView().settings.channel == 7);
}

// Usage: tune_checker_tests [cycle | first-free | other]. Without a word it runs everything.
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::String part (argc > 1 ? argv[1] : "");
    if (part.isEmpty() || part == "other")
    {
        testState();
        testPlaying();
        testOutcomes();
    }
    if (part.isEmpty() || part == "cycle")      testVoiceCheck (FakeSynth::Order::cycle);
    if (part.isEmpty() || part == "first-free") testVoiceCheck (FakeSynth::Order::firstFree);
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures == 0 ? 0 : 1;
}
