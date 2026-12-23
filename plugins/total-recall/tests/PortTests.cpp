// SPDX-License-Identifier: GPL-3.0-only
// Stores and restores through real CoreMIDI, with simulated synths behind virtual ports.
#include "MidiPorts.h"
#include "VirtualSynth.h"

#include <cstdio>
#include <thread>

using namespace recall;

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

static Port named (const std::vector<Port>& available, const char* name)
{
    const auto* found = ports::find (available, { 0, name });
    return found != nullptr ? *found : Port();
}

int main()
{
    ports::initialise();
    SimulatedJv jv (jv1080::performance);
    SimulatedPro pro;
    pro.presets[143] = SimulatedPro::preset ("Brass", 1);
    pro.select (143);
    VirtualSynth virtualJv (jv, "Total Recall Port Test A"), virtualPro (pro, "Total Recall Port Test B");
    if (! virtualJv.isConnected || ! virtualPro.isConnected)
    {
        std::puts ("skipped: this machine has no virtual MIDI ports");
        return 0;
    }

    std::atomic<bool> stop { false };
    const auto open = [&] (const char* name) { return PortLink (named (ports::outputs(), name), named (ports::inputs(), name), stop, [] (int, int) {}); };

    // Both synths at the same time, like two plug-ins in one project.
    std::thread first ([&]
    {
        try
        {
            auto link = open ("Total Recall Port Test A");
            const auto sound = jv1080::capture (link, 0x10);
            CHECK (sound.name == "Film Score" && sound.blocks.size() == 158 && jv.holds (sound));
            virtualJv.whileLocked ([&] { jv.memory = SimulatedJv (jv1080::patch, 9).memory; });
            CHECK (jv1080::restore (link, 0x10, sound, true).exact);
            CHECK (virtualJv.whileLocked ([&] { return jv.holds (sound); }));
        }
        catch (const std::exception& e) { std::printf ("JV-1080: %s\n", e.what()); ++failures; }
    });
    try
    {
        auto link = open ("Total Recall Port Test B");
        const auto sound = pro800::capture (link);
        CHECK (sound.name == "Brass");
        virtualPro.whileLocked ([&] { pro.select (7); });
        CHECK (pro800::restore (link, sound).exact && pro.loaded == 143);
        virtualPro.whileLocked ([&] { pro.presets.clear(); });          // answers with an empty SysEx message
        CHECK (! pro800::restore (link, sound).exact);
        CHECK (virtualPro.whileLocked ([&] { return pro.controllers.size() == 61 && pro.forbidden == 0; }));
    }
    catch (const std::exception& e) { std::printf ("PRO-800: %s\n", e.what()); ++failures; }
    first.join();

    // Closing the plug-in does not wait for a synth that is off.
    virtualPro.whileLocked ([&] { pro.requestsToLose = 1000; });
    std::thread closer ([&] { std::this_thread::sleep_for (std::chrono::milliseconds (300)); stop = true; });
    const auto start = std::chrono::steady_clock::now();
    try { auto link = open ("Total Recall Port Test B"); pro800::capture (link); ++failures; }
    catch (const Stopped&) {}
    catch (const std::exception&) { ++failures; }
    CHECK (std::chrono::steady_clock::now() - start < std::chrono::milliseconds (600));
    closer.join();

    std::printf (failures == 0 ? "PASS\n" : "%d checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
