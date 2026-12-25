// SPDX-License-Identifier: GPL-3.0-only
// The engine with a simulated JV-1080 and PRO-800 behind virtual MIDI ports: storing, morphing in time, and what the
// synth gets on the way. Nothing goes to a real synth. Takes about a minute.
#include "MorphEngine.h"
#include "TestSounds.h"
#include "VirtualSynth.h"

#include <cstdio>

using Level = MorphEngine::Level;
using recall::SynthType;

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

static void pause (double seconds)
{
    for (const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end;)
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, false);
}

// The seconds are enough on a normal Mac. The Macs of GitHub are a lot slower, so there is more time before it is wrong.
template <typename Done>
static bool waitFor (double seconds, Done done)
{
    for (const auto end = juce::Time::getMillisecondCounterHiRes() + 5.0 * seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end;)
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, false);
        if (done())
            return true;
    }
    return done();
}

// A JV-1080 that also notices when a tone changes its filter type while it can be heard, and how busy the cable is.
struct WatchedJv final : SimulatedSynth
{
    explicit WatchedJv (int partToUse) : jv (partToUse < 0 ? recall::jv1080::patch : recall::jv1080::performance),
        base (partToUse < 0 ? recall::jv1080::address (3, 0, 0, 0) : recall::jv1080::address (2, (std::uint32_t) partToUse, 0, 0)) {}

    std::uint32_t addressOf (int block) const { return base + (block == 0 ? 0u : recall::jv1080::address (0, 0, 0x10 + 2 * (std::uint32_t) (block - 1), 0)); }

    void put (const morph::jv::Patch& p)
    {
        for (int b = 0; b < 5; ++b)
            for (int i = 0; i < morph::jv::blockSize (b); ++i)
                jv.memory[addressOf (b) + (std::uint32_t) i] = p[(std::size_t) (morph::jv::blockStart (b) + i)];
    }

    morph::Image image()
    {
        morph::Image result;
        for (int b = 0; b < 5; ++b)
            for (int i = 0; i < morph::jv::blockSize (b); ++i)
                result.push_back (jv.memory[addressOf (b) + (std::uint32_t) i]);
        return result;
    }

    std::vector<recall::Bytes> receive (const recall::Bytes& m) override
    {
        using namespace morph::jv;
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto before = image();
        auto reply = jv.receive (m);
        const auto after = image();
        if (m.size() > 4 && m[4] == recall::jv1080::dt1)
        {
            bytes += (int) m.size();
            longest = std::max (longest, (int) m.size());
            if (lastEnd > 0.0)
                shortestPause = std::min (shortestPause, now - lastEnd);
            lastEnd = now + (double) m.size() / 3.125;   // when the cable is free again
        }
        for (int t = 0; t < 4; ++t)
        {
            const auto at = [t] (const morph::Image& i, int o) { return i[(std::size_t) (toneStart (t) + o)]; };
            if (at (before, toneOn) != 0 && at (before, toneLevel) > 0)
                audibleJumps += at (before, filterType) != at (after, filterType) ? 1 : 0;   // the rest waits for the next note
        }
        forbidden = jv.forbidden;
        return reply;
    }

    void reset() { bytes = longest = audibleJumps = 0; jv.writes = 0; shortestPause = 1.0e9; lastEnd = 0.0; }

    SimulatedJv jv;
    const std::uint32_t base;
    int bytes = 0, longest = 0, audibleJumps = 0;
    double shortestPause = 1.0e9, lastEnd = 0.0;
};

struct Host   // plays blocks of 10 ms in real time, at 240 beats per minute: a bar takes a second
{
    explicit Host (MorphEngine& e) : engine (e) {}

    void play (double seconds, const std::function<void()>& each = {})
    {
        for (const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end;)
        {
            const auto now = juce::Time::getMillisecondCounterHiRes();
            const auto passed = last > 0.0 ? std::min (0.1, (now - last) / 1000.0) : 0.01;
            last = now;
            host.barStart = std::floor (host.beat / 4.0) * 4.0;
            engine.transport (host, passed);
            host.beat += passed * 4.0;
            CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.008, false);
            if (each)
                each();
        }
        last = 0.0;
    }

    MorphEngine& engine;
    morph::MorphClock::Host host { true, 0.0, 0.0, 4.0, 240.0 };
    double last = 0.0;
};

static bool finished (const MorphEngine& engine) { const auto v = engine.getView(); return ! v.busy && v.level != Level::busy; }

static bool storeNow (MorphEngine& engine, int side)
{
    engine.store (side);
    return waitFor (30.0, [&] { return finished (engine) && engine.getView().status.startsWith (side == 0 ? "A stored" : "B stored"); });
}

static bool waitForPorts (const char* name)
{
    return waitFor (3.0, [&] { return recall::ports::find (recall::ports::outputs(), { 0, name }) != nullptr
                                   && recall::ports::find (recall::ports::inputs(), { 0, name }) != nullptr; });
}

//==============================================================================
static bool testJv (int part, unsigned seed, int tonesA, int tonesB)
{
    const auto* name = "Morph Engine Test JV";
    WatchedJv jv (part);
    VirtualSynth synth (jv, name);
    if (! synth.isConnected)
        return false;
    CHECK (waitForPorts (name));

    const auto a = sounds::jvPatch (seed, tonesA), b = sounds::jvPatch (seed + 1, tonesB);
    const auto plan = morph::jv::makePlan (a, b, false);
    const auto others = [&]   // everything but the patch that is morphed
    {
        auto memory = jv.jv.memory;
        for (int block = 0; block < 5; ++block)
            for (int i = 0; i < morph::jv::blockSize (block); ++i)
                memory.erase (jv.addressOf (block) + (std::uint32_t) i);
        return memory;
    };
    const auto othersBefore = others();
    const auto plays = [&] (double p) { return synth.whileLocked ([&] { return jv.image() == plan.at (p, false); }); };

    std::atomic<int> changes { 0 };
    MorphEngine engine ([&changes] { ++changes; });
    engine.changeSettings ([&] (auto& s) { s.output = { 0, name }; s.input = s.output; s.part = part; });
    pause (0.1);
    synth.whileLocked ([&] { jv.put (a); });
    CHECK (storeNow (engine, 0));
    CHECK (synth.whileLocked ([&] { return jv.jv.writes; }) == 0);
    synth.whileLocked ([&] { jv.put (b); });
    CHECK (storeNow (engine, 1));
    CHECK (engine.getView().hasPlan && engine.clock.position() >= 1.0);
    CHECK (waitFor (5.0, [&] { return plays (1.0); }));

    // Back to A in two bars of the song, from the next bar line.
    synth.whileLocked ([&] { jv.reset(); });
    engine.clock.bars = 2;
    Host host (engine);
    host.host.beat = 1.0;
    engine.go();
    host.play (0.6);
    CHECK (engine.clock.isWaiting() && synth.whileLocked ([&] { return jv.jv.writes; }) == 0);

    // The synth keeps up: how far is each value behind?
    auto worst = 0;
    host.play (2.4, [&]
    {
        const auto image = synth.whileLocked ([&] { return jv.image(); });
        const auto p = engine.clock.position();
        for (int i = morph::jv::efxType; i < morph::jv::patchSize; ++i)
        {
            const auto cell = (std::size_t) i;
            auto nearest = 1000;
            for (const auto d : { 0.0, 0.05, 0.1, 0.15, 0.2, 0.25 })
                nearest = std::min (nearest, std::abs (image[cell] - plan.at (std::min (1.0, p + d))[cell]));
            if (plan.weight[cell] < 1.0f)
                worst = std::max (worst, nearest);
        }
    });
    for (int i = 0; i < 20 && engine.clock.isMoving(); ++i)   // on a slow machine
        host.play (0.1);
    CHECK (engine.clock.position() <= 0.0);
    CHECK (waitFor (3.0, [&] { return plays (0.0); }));
    synth.whileLocked ([&]
    {
        std::printf ("JV-1080 part %d, tones %d to %d: %d messages, %d bytes, longest %d, shortest pause %.1f ms, up to %d steps behind, %d audible jumps\n",
                     part + 1, tonesB, tonesA, jv.jv.writes, jv.bytes, jv.longest, jv.shortestPause, worst, jv.audibleJumps);
        CHECK (jv.audibleJumps == 0);
        CHECK (jv.longest <= 11 + 32 + 13);
        CHECK (jv.shortestPause > 15.0);   // 20 ms asked for, and this machine's clock is not exact
        CHECK (jv.forbidden == 0 && jv.jv.damaged == 0);
    });

    // At rest nothing is sent.
    const auto count = synth.whileLocked ([&] { return jv.jv.writes; });
    host.play (0.5);
    CHECK (synth.whileLocked ([&] { return jv.jv.writes; }) == count);

    // The other plug-ins of the host do not run: the morph moves by itself.
    engine.go();
    CHECK (waitFor (4.0, [&] { return plays (1.0) && ! engine.clock.isMoving(); }));

    // Automation that jumps around: the last value counts.
    std::mt19937 random (seed);
    for (int i = 0; i < 200; ++i)
    {
        engine.setPosition ((random() % 1001) / 1000.0);
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.004, false);
    }
    engine.setPosition (0.37);
    CHECK (waitFor (5.0, [&] { return plays (0.37); }));

    // Swap leaves the synth alone in what is heard: the same sounds, seen from the other side.
    engine.swap();
    CHECK (std::abs (engine.clock.position() - 0.63) < 1.0e-9);
    engine.setPosition (0.0);
    const auto reversed = morph::jv::makePlan (b, a, false);
    CHECK (waitFor (5.0, [&] { return synth.whileLocked ([&] { return jv.image() == reversed.at (0.0, false); }); }));
    engine.swap();
    engine.setPosition (0.5);
    CHECK (waitFor (5.0, [&] { return plays (0.5); }));

    // A project that opens: the synth has something else and gets everything.
    const auto state = engine.getState();
    synth.whileLocked ([&] { jv.put (sounds::jvPatch (99, 15)); });
    {
        MorphEngine other ([] {});
        other.setState (state);
        CHECK (waitFor (10.0, [&] { return plays (0.5) && finished (other); }));
        CHECK (other.getView().level == Level::good && other.getState().isEquivalentTo (state));
        const auto writes = synth.whileLocked ([&] { return jv.jv.writes; });
        other.setState (state);   // an undo that changes nothing
        pause (2.0);
        CHECK (synth.whileLocked ([&] { return jv.jv.writes; }) == writes);
    }

    // The same with a synth that is switched on later.
    synth.whileLocked ([&] { jv.put (b); jv.jv.device = 0x11; });
    {
        MorphEngine other ([] {});
        other.setState (state);
        CHECK (waitFor (10.0, [&] { return other.getView().level == Level::warning; }));
        CHECK (synth.whileLocked ([&] { return jv.image(); }) != plan.at (0.5, false));
        synth.whileLocked ([&] { jv.jv.device = 0x10; });
        CHECK (waitFor (12.0, [&] { return plays (0.5); }));
    }
    CHECK (changes > 0 && othersBefore == synth.whileLocked (others));
    CHECK (jv.forbidden == 0 && jv.jv.damaged == 0);

    // Closed in the middle of a quick morph, and while a whole sound is on its way: the synth keeps a sound that is heard.
    const auto closes = [&] (double after, bool moves)
    {
        double position = 0.0;
        {
            MorphEngine other ([] {});
            other.setState (state);
            if (moves)
            {
                CHECK (waitFor (10.0, [&] { return plays (0.5) && finished (other) && other.getView().level == Level::good; }));
                other.setPosition (0.0);
                pause (0.02);
                other.setPosition (0.49);
            }
            else
            {
                synth.whileLocked ([&] { jv.put (sounds::jvPatch (98, 15)); jv.reset(); });
                waitFor (10.0, [&] { return synth.whileLocked ([&] { return jv.jv.writes; }) > 0; });
            }
            pause (after);
            position = other.clock.position();
            const auto from = juce::Time::getMillisecondCounterHiRes();
            other.shutdown();
            CHECK (juce::Time::getMillisecondCounterHiRes() - from < 1600.0);
        }
        pause (0.05);
        CHECK (plays (position));
    };
    for (const auto after : { 0.0, 0.05, 0.15, 0.4 })
        closes (after, true);
    closes (0.0, false);
    closes (0.12, false);

    // Nothing to repair: another sound that was chosen on the synth stays.
    {
        MorphEngine other ([] {});
        other.setState (state);
        CHECK (waitFor (10.0, [&] { return plays (0.5) && finished (other) && other.getView().level == Level::good; }));
        pause (0.6);
        synth.whileLocked ([&] { jv.put (sounds::jvPatch (97, 15)); jv.reset(); });
        other.shutdown();
        CHECK (synth.whileLocked ([&] { return jv.jv.writes; }) == 0);
    }

    // The wrong mode is an error with an explanation, and leaves the stored sound as it was.
    synth.whileLocked ([&] { jv.jv.memory[recall::jv1080::panelMode] = part < 0 ? recall::jv1080::performance : recall::jv1080::patch; });
    engine.store (0);
    CHECK (waitFor (5.0, [&] { return engine.getView().level == Level::error; }));
    CHECK (engine.getState().getChildWithName ("Sound").isEquivalentTo (state.getChildWithName ("Sound")));
    return true;
}

//==============================================================================
static void testPro()
{
    const auto* name = "Morph Engine Test Pro";
    SimulatedPro pro;
    pro.channel = 5;
    const auto a = sounds::proPreset ("Soft", 21);
    auto b = sounds::proPreset ("Hard", 22);
    b.resize (210, 0);   // a real PRO-800 pads many presets with zeros
    pro.presets[103] = a;
    pro.presets[250] = b;
    pro.select (103);
    VirtualSynth synth (pro, name);
    CHECK (waitForPorts (name));

    MorphEngine engine ([] {});
    engine.changeSettings ([&] (auto& s) { s.synth = SynthType::pro800; s.output = { 0, name }; s.input = s.output; });
    const auto plan = morph::pro::makePlan (morph::pro::controllersOf (a), morph::pro::controllersOf (b), false);
    const auto plays = [&] (double p)
    {
        return synth.whileLocked ([&]
        {
            const auto wanted = plan.at (p, false);
            for (std::size_t cc = 0; cc < wanted.size(); ++cc)
                if (wanted[cc] >= 0 && (! pro.controllers.contains ((int) cc) || pro.controllers[(int) cc] != wanted[cc]))
                    return false;
            return pro.loaded == 103;
        });
    };

    CHECK (storeNow (engine, 0));
    synth.whileLocked ([&] { pro.select (250); });
    engine.store (1);
    CHECK (waitFor (20.0, [&] { return plays (1.0); }));
    CHECK (waitFor (2.0, [&] { return engine.getView().status == "Ready."; }));

    engine.clock.bars = 2;
    Host host (engine);
    engine.go();
    const auto before = synth.whileLocked ([&] { return synth.received; });
    host.play (2.3);
    for (int i = 0; i < 20 && engine.clock.isMoving(); ++i)
        host.play (0.1);
    CHECK (engine.clock.position() <= 0.0);
    CHECK (waitFor (1.0, [&] { return plays (0.0); }));
    std::printf ("PRO-800: %d controllers in two seconds\n", synth.whileLocked ([&] { return synth.received; }) - before);

    engine.setPosition (0.42);
    CHECK (waitFor (2.0, [&] { return plays (0.42); }));

    // Closed on the way: the synth has what belongs to that place, and every voice is heard.
    {
        MorphEngine other ([] {});
        other.setState (engine.getState());
        CHECK (waitFor (15.0, [&] { return plays (0.42) && finished (other) && other.getView().level == Level::good; }));
        other.setPosition (0.9);
        pause (0.02);
        other.shutdown();
        pause (0.05);
        CHECK (plays (0.9));
    }
    engine.setPosition (0.9);
    engine.setPosition (0.42);
    engine.send();
    CHECK (waitFor (15.0, [&] { return finished (engine) && plays (0.42); }));

    // Preset A was changed since: the controllers still arrive, and the window says that it is not exact.
    synth.whileLocked ([&] { pro.presets[103] = sounds::proPreset ("Other", 5); });
    engine.send();
    CHECK (waitFor (15.0, [&] { return finished (engine) && engine.getView().level == Level::warning && plays (0.42); }));

    // The synth does not listen to controllers.
    synth.whileLocked ([&] { recall::pro800::setByteAt (pro.settings, 21, 1); });
    engine.send();
    CHECK (waitFor (10.0, [&] { return engine.getView().level == Level::error; }));
    CHECK (pro.forbidden == 0);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    recall::ports::initialise();
    if (! testJv (-1, 31, 0b0011, 0b0001))
    {
        std::puts ("skipped: this machine has no virtual MIDI ports");
        return 0;
    }
    testJv (4, 41, 0b1111, 0b1111);
    testPro();
    std::puts (failures == 0 ? "PASS" : "FAIL");
    return failures != 0;
}
