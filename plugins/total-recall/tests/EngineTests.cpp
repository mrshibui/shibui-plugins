// SPDX-License-Identifier: GPL-3.0-only
// The engine with a simulated JV-1080 behind virtual MIDI ports: what happens when a host loads one state after another.
#include "RecallEngine.h"
#include "VirtualSynth.h"

#include <cstdio>

using Level = RecallEngine::Level;

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

template <typename Done>
static bool waitFor (double seconds, Done done)
{
    for (const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end;)
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, false);
        if (done())
            return true;
    }
    return done();
}

int main()
{
    recall::ports::initialise();
    constexpr auto mode = recall::jv1080::performance;   // takes eleven seconds to send, so there is time to interrupt it
    const char* name = "Total Recall Engine Test";
    SimulatedJv jv (mode, 1);
    const auto soundA = jv.memory;
    const auto soundB = SimulatedJv (mode, 2).memory;
    VirtualSynth synth (jv, name);
    if (! synth.isConnected)
    {
        std::puts ("skipped: this machine has no virtual MIDI ports");
        return 0;
    }

    RecallEngine engine ([] {});
    CHECK (waitFor (3.0, [&] { return recall::ports::find (recall::ports::outputs(), { 0, name }) != nullptr
                                   && recall::ports::find (recall::ports::inputs(), { 0, name }) != nullptr; }));
    engine.changeSettings ([name] (auto& s) { s.output = { 0, name }; s.input = s.output; });

    const auto finished = [&] { const auto v = engine.getView(); return ! v.busy && v.level != Level::busy; };
    const auto storeNow = [&]
    {
        engine.store();
        CHECK (waitFor (30.0, [&] { return finished() && engine.getView().level == Level::good; }));
        return engine.getState();
    };
    const auto plays = [&] (const auto& sound) { return synth.whileLocked ([&] { return jv.memory == sound; }); };
    const auto halfway = [&] { return engine.getView().busy && engine.getView().percent > 20; };

    const auto stateA = storeNow();
    synth.whileLocked ([&] { jv.memory = soundB; });
    const auto stateB = storeNow();

    // The sound that is already on the synth is not sent again.
    const auto writes = synth.whileLocked ([&] { return jv.writes; });
    engine.setState (stateB);
    waitFor (2.0, [] { return false; });
    CHECK (synth.whileLocked ([&] { return jv.writes; }) == writes);

    // Back to B while A is on its way: the synth ends on B, the sound that the project shows.
    engine.setState (stateA);
    CHECK (waitFor (10.0, halfway));
    engine.setState (stateB);
    CHECK (waitFor (40.0, [&] { return finished() && plays (soundB); }));

    // The same when A never arrived in full, because the synth stopped answering.
    engine.setState (stateA);
    CHECK (waitFor (10.0, halfway));
    synth.whileLocked ([&] { jv.device = 0x11; });
    CHECK (waitFor (25.0, [&] { return ! engine.getView().busy; }));
    synth.whileLocked ([&] { jv.device = 0x10; });
    CHECK (! plays (soundA) && ! plays (soundB));
    engine.setState (stateB);
    CHECK (waitFor (30.0, [&] { return finished() && plays (soundB); }));

    CHECK (jv.forbidden == 0 && jv.damaged == 0);
    std::puts (failures == 0 ? "PASS" : "FAIL");
    return failures != 0;
}
