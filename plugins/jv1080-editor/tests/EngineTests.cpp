// SPDX-License-Identifier: GPL-3.0-only
#include "SimulatedJv.h"
#include "SyncEngine.h"

#include <CoreFoundation/CoreFoundation.h>

using namespace std::chrono_literals;
static const char* const portName = "JV-1080 Editor Engine Test";

struct Plugin   // the engine with a sound, as in the processor
{
    explicit Plugin (int part = -1, bool sendOnOpen = false)
        : engine ([this] { const std::scoped_lock lock (mutex); return image; })
    {
        settings.output.name = settings.input.name = portName;
        settings.part = part;
        settings.sendOnOpen = sendOnOpen;
        settings.performance = part >= 0;
    }
    void set (int offset, int value) { { const std::scoped_lock lock (mutex); image[(std::size_t) offset] = (std::uint8_t) value; } engine.wake(); }
    jv::Image get() { const std::scoped_lock lock (mutex); return image; }
    void load (const jv::Image& i) { engine.load (settings, [&] { const std::scoped_lock lock (mutex); image = i; }); }

    jv::Settings settings;
    std::mutex mutex;
    jv::Image image = jv::initialImage();
    jv::SyncEngine engine;
};

static bool waitFor (std::chrono::milliseconds time, const std::function<bool()>& done)
{
    for (const auto end = std::chrono::steady_clock::now() + time; std::chrono::steady_clock::now() < end;)
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.01, false);
        if (done()) return true;
    }
    return done();
}
static void pause (std::chrono::milliseconds time) { waitFor (time, [] { return false; }); }

int main()
{
    jv::ports::initialise();
    int failures = 0;
    constexpr int cutoff = jv::commonSize + 0x51, resonance = cutoff + 2;

    {
        // Without a synth: nothing breaks, and the sound arrives once it is there.
        Plugin plugin (-1, true);
        const auto sound = SimulatedJv::sound (77);
        plugin.load (sound);
        pause (2500ms);
        failures += check (plugin.engine.getStatus().level == jv::SyncEngine::Level::warning, "says that it waits for the JV-1080");
        SimulatedJv synth (portName, jv::performanceMode);
        if (! synth.isConnected)
        {
            std::cout << "skipped: this machine has no virtual MIDI ports" << std::endl;
            return failures;
        }
        failures += check (waitFor (9s, [&] { return samePatch (synth.image(), sound); }), "sound sent when the synth appears after the project opened");
        failures += check (waitFor (2s, [&] { return plugin.engine.getStatus().text == "Sent and checked."; }), "and checked");
        failures += check (synth.memory[jv::panelMode] == jv::patchMode, "JV switched to Patch mode");

        const auto before = synth.count();
        plugin.load (sound);
        pause (2200ms);
        failures += check (synth.count() == before, "loading the same project state again sends nothing");
        auto other = sound;
        other[cutoff] ^= 1;
        plugin.load (other);
        failures += check (waitFor (1s, [&] { return samePatch (synth.image(), other); }) && synth.count() == before + 1, "an undo in the host sends one message");
        failures += check (synth.isClean(), "no damaged messages, USER memory untouched");
    }

    {
        SimulatedJv synth (portName);
        Plugin plugin;
        plugin.load (plugin.image);
        pause (300ms);
        failures += check (synth.count() == 0, "an unchanged new plug-in sends nothing");

        // A second or more of fast automation of two controls: how long 1000 short pauses take depends on the machine
        const auto from = std::chrono::steady_clock::now();
        for (int i = 0; i < 1000; ++i)
        {
            plugin.set (cutoff, i % 128);
            plugin.set (resonance, (i / 3) % 128);
            std::this_thread::sleep_for (1ms);
        }
        plugin.set (cutoff, 11);
        plugin.set (resonance, 22);
        failures += check (waitFor (300ms, [&] { return synth.image()[cutoff] == 11 && synth.image()[resonance] == 22; }), "the last value arrives quickly");
        const auto seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - from).count();
        std::cout << "        " << synth.count() << " messages for 2000 changes in " << seconds << " s" << std::endl;
        failures += check (synth.count() > 20 && synth.count() < 10 + 45 * seconds, "not more than a MIDI cable can carry");

        // What the JV has from Get is not sent back.
        const auto current = synth.image();
        const auto before = synth.count();
        plugin.engine.change ([&] { const std::scoped_lock lock (plugin.mutex); plugin.image = current; }, true, true);
        pause (300ms);
        failures += check (synth.count() == before, "a sound that was read is not sent back");

        plugin.engine.changeSettings ([] (auto& s) { s.live = false; });
        plugin.set (cutoff, 99);
        pause (200ms);
        failures += check (synth.count() == before, "Live off sends nothing");
        plugin.engine.changeSettings ([] (auto& s) { s.live = true; });
        failures += check (waitFor (1s, [&] { return synth.image()[cutoff] == 99; }), "Live on catches up");

        // Requests from the window
        std::atomic<bool> answered = false;
        std::vector<jv::Bytes> got;
        plugin.engine.read ({ { jv::addressOf (0, -1), jv::commonSize }, { jv::addressOf (2, 4), jv::toneSize } }, [&] (auto data, auto) { got = data; answered = true; });
        failures += check (waitFor (3s, [&] { return answered.load(); }) && got.size() == 2 && got[1].size() == jv::toneSize, "reads blocks");
        synth.isSilent = true;
        std::string error;
        answered = false;
        plugin.engine.read ({ { jv::addressOf (0, -1), jv::commonSize } }, [&] (auto, auto e) { error = e; answered = true; });
        failures += check (waitFor (6s, [&] { return answered.load(); }) && ! error.empty(), "says so when the JV-1080 does not answer");
        synth.isSilent = false;

        plugin.engine.play ({ 0x90, 60, 100 });
        failures += check (waitFor (1s, [&] { return synth.notes == 1; }), "plays a note");
        failures += check (synth.isClean(), "no damaged messages, USER memory untouched");
    }

    {
        // Three tracks, one JV: the track with the performance must not undo the sounds of the other two.
        SimulatedJv synth (portName);
        Plugin partOne (0, true), partFive (4, true), performance (-1, true);
        performance.settings.performance = true;
        const auto one = SimulatedJv::sound (101), five = SimulatedJv::sound (105), whole = SimulatedJv::sound (111);
        auto patchOnly = [] (jv::Image i) { const auto p = jv::initialImage(); std::copy (p.begin() + jv::patchSize, p.end(), i.begin() + jv::patchSize); return i; };
        partOne.load (patchOnly (one));
        partFive.load (patchOnly (five));
        pause (1000ms);
        performance.load (whole);
        failures += check (waitFor (12s, [&] { return samePatch (synth.image (0), one) && samePatch (synth.image (4), five); }), "parts arrive");
        pause (500ms);
        failures += check (samePerformance (synth.image(), whole), "performance arrives");
        failures += check (samePatch (synth.image (0), one) && samePatch (synth.image (4), five), "the performance goes first");
        failures += check (synth.modeChanges == 1 && synth.memory[jv::panelMode] == jv::performanceMode, "the mode changes once");

        partFive.set (cutoff, 3);
        failures += check (waitFor (1s, [&] { return synth.image (4)[cutoff] == 3; }) && synth.image (0)[cutoff] == one[cutoff], "a change goes to its own part only");
        failures += check (synth.isClean(), "no damaged messages, USER memory untouched");
    }

    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures == 0 ? 0 : 1;
}
