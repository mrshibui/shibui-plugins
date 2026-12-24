// SPDX-License-Identifier: GPL-3.0-only
// For trying the engine on a real PRO-800, by hand. Not an automatic test: it changes the sound that is on the synth.
// It never writes to preset memory.
//
//   pro800_randomizer_hardware <output> <input> <channel> <command>...
//     info            show the settings (reads only)
//     preset <n>      select a preset, counted from A00 as 0, so A01 is 1
//     cc <n> <value>  send one controller
//     note <n> <ms>   play a note
//     wait <ms>
//     engine <count>  let the engine send this many new sounds, with a note after each
#include "PluginProcessor.h"
#include "Pro800.h"

#include <cstdio>

using namespace recall;

int main (int argc, char** argv)
{
    if (argc < 5)
        return std::printf ("Usage: see Hardware.cpp\n"), 2;
    ports::initialise();
    const juce::StringArray args (argv + 1, argc - 1);
    const Port output { 0, args[0].toStdString() }, input { 0, args[1].toStdString() };
    const auto channel = args[2].getIntValue();
    const auto outs = ports::outputs(), ins = ports::inputs();
    const auto *out = ports::find (outs, output), *in = ports::find (ins, input);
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
    const auto status = [channel] (int s) { return (std::uint8_t) (s | (channel - 1)); };
    auto link = std::make_unique<PortLink> (*out, *in, stop, [] (int, int) {});
    const auto play = [&] (int note, int ms)
    {
        log ("note " + juce::String (note));
        link->send ({ status (0x90), (std::uint8_t) note, 100 });
        link->wait (ms);
        link->send ({ status (0x80), (std::uint8_t) note, 0 });
    };

    try
    {
        for (int i = 3; i < args.size(); ++i)
        {
            const auto next = [&] { return args[++i].getIntValue(); };
            if (args[i] == "info")
            {
                const auto settings = pro800::readSettings (*link);
                const auto number = pro800::selectedPreset (settings);
                const auto data = pro800::readPreset (*link, number);
                log ("preset " + juce::String (pro800::presetLabel (number)) + " \"" + juce::String (pro800::presetName (data))
                     + "\", " + juce::String ((int) data.size()) + " bytes, hash " + juce::String::toHexString (juce::String::toHexString (data.data(), (int) data.size()).hashCode())
                     + ", receives on channel " + juce::String (pro800::receiveChannel (*link, settings) + 1)
                     + ", CC mode " + juce::String ((int) pro800::byteAt (settings, 21)));
            }
            else if (args[i] == "preset")
            {
                const auto number = (std::uint32_t) next();
                pro800::select (*link, pro800::readSettings (*link), number);
                log ("selected " + juce::String (pro800::presetLabel (number)));
            }
            else if (args[i] == "cc")
            {
                const auto cc = next(), value = next();
                link->send ({ status (0xb0), (std::uint8_t) cc, (std::uint8_t) value });
                link->wait (4);
            }
            else if (args[i] == "note")
            {
                const auto note = next();
                play (note, next());
            }
            else if (args[i] == "wait")
                link->wait (next());
            else if (args[i] == "engine")
            {
                const auto count = next();
                RandomizerEngine engine ([] {});
                engine.changeSettings ([&] (auto& s) { s.output = output; s.input = input; s.channel = channel; });
                for (int n = 0; n < count; ++n)
                {
                    const auto before = engine.getView().sound;
                    link.reset();   // other connections to the port wait while this one is open
                    const auto from = juce::Time::getMillisecondCounterHiRes();
                    engine.request (RandomizerEngine::Action::newSound);
                    while ((engine.getView().sound == before || engine.getView().level == RandomizerEngine::Level::busy)
                           && juce::Time::getMillisecondCounterHiRes() < from + 5000)
                        juce::Thread::sleep (2);
                    const auto took = juce::Time::getMillisecondCounterHiRes() - from;
                    const auto sent = *engine.getView().sound;
                    log ("new sound in " + juce::String (took, 0) + " ms: " + engine.getView().status
                         + " cutoff " + juce::String (sent[randomizer::cutoff]) + " envelope " + juce::String (sent[randomizer::envAmt])
                         + " sustain " + juce::String (sent[randomizer::fS]) + " attack " + juce::String (sent[randomizer::vA]));
                    link = std::make_unique<PortLink> (*out, *in, stop, [] (int, int) {});
                    play (48, 900);
                    link->wait (900);
                    if (*engine.getView().sound != sent)
                        log ("the synth reported other values");
                }
            }
            else
                throw Error ("Unknown command: " + args[i].toStdString());
        }
    }
    catch (const std::exception& e)
    {
        log (juce::String ("ERROR ") + e.what());
        return 1;
    }
    return 0;
}
