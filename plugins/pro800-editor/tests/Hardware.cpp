// SPDX-License-Identifier: GPL-3.0-only
// For trying the engine on a real PRO-800, by hand. Not an automatic test: it changes the sound that is on the synth.
// It never writes to preset memory.
//
//   pro800_editor_hardware <output> <input> <command>...
//     info              show the settings and the selected preset (reads only)
//     dump <file>       write all presets to a .syx file (reads only, takes minutes)
//     note <n> <ms>     play a note
//     disturb <n>       select a preset behind the engine's back
//     wait <ms>
//   Through the engine, as the plug-in does it:
//     get
//     load <n>          select a preset, counted from A00 as 0, so A01 is 1
//     set <id> <value>  move a control, such as: set cutoff 20
//     as-controllers    send the whole sound as controllers only
//     send
//     reopen            a new engine that opens this sound as a project
#include "Engine.h"

#include <juce_core/juce_core.h>
#include <cstdio>

using namespace p8;

int main (int argc, char** argv)
{
    if (argc < 4)
        return std::printf ("Usage: see Hardware.cpp\n"), 2;
    recall::ports::initialise();
    const juce::StringArray args (argv + 1, argc - 1);
    const auto outs = recall::ports::outputs(), ins = recall::ports::inputs();
    const auto *out = recall::ports::find (outs, { 0, args[0].toStdString() }), *in = recall::ports::find (ins, { 0, args[1].toStdString() });
    if (out == nullptr || in == nullptr)
    {
        for (const auto& p : outs) std::printf ("out: %s\n", p.name.c_str());
        for (const auto& p : ins)  std::printf ("in:  %s\n", p.name.c_str());
        return 1;
    }

    const std::atomic<bool> stop { false };
    const auto started = juce::Time::getMillisecondCounterHiRes();
    const auto log = [&] (const juce::String& text)
    {
        std::printf ("%8.0f %s\n", juce::Time::getMillisecondCounterHiRes() - started, text.toRawUTF8());
        std::fflush (stdout);
    };
    const auto connect = [&] { return std::make_unique<recall::PortLink> (*out, *in, stop, [] (int, int) {}); };   // others wait while it is open
    const auto settings = [&] { Settings s; s.output = *out; s.input = *in; return s; };

    std::unique_ptr<Engine> engine;
    const auto ready = [&]                     // until the engine has done what was asked
    {
        juce::Thread::sleep (150);
        while (engine->getStatus().level == Engine::Level::busy)
            juce::Thread::sleep (10);
        juce::Thread::sleep (300);
        const auto status = engine->getStatus();
        log (juce::String (status.level == Engine::Level::error || status.level == Engine::Level::warning ? "PROBLEM " : "") + status.text);
    };
    const auto fresh = [&]
    {
        engine = std::make_unique<Engine> ([] {});
        engine->changeSettings ([&] (auto& s) { s = settings(); });
    };
    fresh();

    try
    {
        for (int i = 2; i < args.size(); ++i)
        {
            const auto next = [&] { return args[++i]; };
            if (args[i] == "info")
            {
                const auto link = connect();
                const auto s = pro800::readSettings (*link);
                const auto number = pro800::selectedPreset (s);
                const auto data = pro800::readPreset (*link, number);
                log ("preset " + juce::String (pro800::presetLabel (number)) + " (" + juce::String ((int) number) + ") \"" + juce::String (pro800::presetName (data)) + "\", "
                     + juce::String ((int) data.size()) + " bytes, format " + juce::String (pro800::byteAt (data, 5)) + ", channel " + juce::String (pro800::receiveChannel (*link, s) + 1)
                     + ", CC mode " + juce::String (pro800::byteAt (s, 21)));
            }
            else if (args[i] == "dump")
            {
                const auto link = connect();
                juce::MemoryOutputStream file;
                int count = 0;
                std::map<unsigned, int> destinations;
                for (std::uint32_t n = 0; n < pro800::presets; ++n)
                    if (const auto data = pro800::read (*link, n); pro800::isPresetData (data))
                    {
                        const auto message = toSysEx ((int) n, data);
                        file.write (message.data(), message.size());
                        ++count;
                        ++destinations[pro800::byteAt (data, lfoDestination)];
                    }
                juce::File::getCurrentWorkingDirectory().getChildFile (next()).replaceWithData (file.getData(), file.getDataSize());
                log (juce::String (count) + " presets");
                for (const auto& [bits, n] : destinations)
                    log ("LFO destination " + juce::String::toHexString ((int) bits) + ": " + juce::String (n));
            }
            else if (args[i] == "note")
            {
                const auto link = connect();
                const auto note = (std::uint8_t) next().getIntValue();
                const auto channel = (std::uint8_t) (engine->getSettings().channel - 1);
                log ("note " + juce::String (note));
                link->send ({ (std::uint8_t) (0x90 | channel), note, 100 });
                link->wait (next().getIntValue());
                link->send ({ (std::uint8_t) (0x80 | channel), note, 0 });
            }
            else if (args[i] == "disturb")
            {
                const auto link = connect();
                const auto number = (std::uint32_t) next().getIntValue();
                pro800::select (*link, pro800::readSettings (*link), number);
                log ("synth now on " + juce::String (pro800::presetLabel (number)));
            }
            else if (args[i] == "wait")
                juce::Thread::sleep (next().getIntValue());
            else if (args[i] == "get")            { engine->get(); ready(); }
            else if (args[i] == "load")           { engine->loadPreset (next().getIntValue()); ready(); }
            else if (args[i] == "send")           { engine->send(); ready(); }
            else if (args[i] == "set")
            {
                const auto id = next();
                const auto value = next().getIntValue();
                for (int c = 0; c < numControls; ++c)
                    if (id == controls[c].id)
                        engine->setValue (c, juce::jlimit (0, controls[c].max(), value));
                juce::Thread::sleep (50);
            }
            else if (args[i] == "as-controllers")
            {
                auto sound = engine->getSound();
                sound.number = -1;
                engine->setSound (sound);
                engine->send();
                ready();
            }
            else if (args[i] == "reopen")
            {
                const auto sound = engine->getSound();
                engine = std::make_unique<Engine> ([] {});
                engine->load (settings(), sound);
                ready();
            }
            else
                throw recall::Error ("Unknown command: " + args[i].toStdString());
        }
    }
    catch (const std::exception& e)
    {
        log (juce::String ("ERROR ") + e.what());
        return 1;
    }
    return 0;
}
