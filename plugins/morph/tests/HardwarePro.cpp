// SPDX-License-Identifier: GPL-3.0-only
// The engine on a real PRO-800, by hand. Not an automatic test: it changes the sound that is being edited, and loads the
// preset that was selected again at the end, also after an error or Ctrl-C. It never writes to preset memory.
// The synth cannot report its edit buffer, so what arrives has to be recorded: the log gives the time of every note.
//
//   morph_hardware_pro <port to synth> <port from synth> <channel> <command>...
//     info                        what is selected, and how the synth is set (reads only)
//     list <from> <to>            presets, counted from A00 as 0 (reads only)
//     preset <n>                  load a preset
//     leave <n>                   load this preset at the end instead of the one from before
//     cc <n> <value>              one controller
//     raw <preset>                the exact stored values of the oscillators (reads only)
//     note <n>                    a note of 1.2 seconds with the sound that is there
//     pair <a> <b> <note>         store two presets as A and B, and play each as preset and as end of the morph
//     each <preset> <note>        send a preset to itself, one controller at a time, with a note after each
//     state <a> <b> <file>        store them, and write what a project would keep, to make a test project for a host
//     hold <a> <b> <seconds>      hold a chord during a morph from A to B
#include "MorphEngine.h"

#include <CoreFoundation/CoreFoundation.h>
#include <csignal>
#include <cstdio>

using namespace recall;
namespace pro = recall::pro800;

static int failures = 0;
static double started = 0.0;
static void log (const juce::String& text)
{
    std::printf ("%8.0f  %s\n", juce::Time::getMillisecondCounterHiRes() - started, text.toRawUTF8());
    std::fflush (stdout);
}
static void check (bool ok, const juce::String& text)
{
    failures += ok ? 0 : 1;
    log ((ok ? "ok      " : "FAILED  ") + text);
}

static volatile std::sig_atomic_t interrupted = 0;

template <typename Done>
static bool waitFor (double seconds, Done done)
{
    for (const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end;)
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, false);
        if (interrupted != 0)
            throw Error ("interrupted");
        if (done())
            return true;
    }
    return done();
}
static void pause (double seconds) { waitFor (seconds, [] { return false; }); }

struct Synth
{
    Port to, from;
    int channel = 1;
    juce::MidiOutput* notes = nullptr;   // another connection to the same port, as a host has
    inline static const std::atomic<bool> stop { false };

    PortLink open() const
    {
        const auto outs = ports::outputs(), ins = ports::inputs();
        const auto *out = ports::find (outs, to), *in = ports::find (ins, from);
        if (out == nullptr || in == nullptr)
            throw Error ("not connected");
        return PortLink (*out, *in, stop, [] (int, int) {});
    }
    void select (std::uint32_t number) const
    {
        auto link = open();
        pro::select (link, pro::readSettings (link), number);
        link.wait (300);
    }
    Bytes read (std::uint32_t number) const
    {
        auto link = open();
        return pro::readPreset (link, number);
    }
    std::uint32_t selected() const
    {
        auto link = open();
        return pro::selectedPreset (pro::readSettings (link));
    }
    void on (int n) const  { notes->sendMessageNow (juce::MidiMessage::noteOn (channel, n, (juce::uint8) 100)); }
    void off (int n) const { notes->sendMessageNow (juce::MidiMessage::noteOff (channel, n)); }
    void play (int n, const juce::String& what) const
    {
        log ("NOTE " + what);
        on (n);
        pause (1.2);
        off (n);
        pause (1.3);
    }
};

static juce::String describe (std::uint32_t number, const Bytes& p)
{
    if (p.empty())
        return juce::String (pro::presetLabel (number)) + " empty";
    auto text = juce::String (pro::presetLabel (number)) + " \"" + juce::String (pro::presetName (p)) + "\" envelope speeds "
              + juce::String ((int) pro::byteAt (p, 79)) + "/" + juce::String ((int) pro::byteAt (p, 170)) + ", cc";
    for (const auto& [cc, value] : morph::pro::controllersOf (p))
        text << " " << cc << ":" << value;
    return text;
}

struct Session
{
    Session (const Synth& s, std::uint32_t a, std::uint32_t b) : synth (s), engine ([] {})
    {
        engine.changeSettings ([&] (auto& x) { x.synth = SynthType::pro800; x.output = s.to; x.input = s.from; });
        for (int side = 0; side < 2; ++side)
        {
            synth.select (side == 0 ? a : b);
            engine.store (side);
            const juce::String wanted (side == 0 ? "A stored" : "B stored");
            // After B the engine goes on at once, and says "Ready."
            if (! waitFor (20.0, [&] { const auto v = engine.getView(); return v.hasSound[(std::size_t) side] && ! v.busy; }))
                throw Error ("not stored: " + engine.getView().status.toStdString());
            log (wanted + ": " + engine.getView().names[(std::size_t) side]);
        }
        ready();
        log ("note of the plug-in: " + engine.getView().note);
    }
    void ready()
    {
        if (! waitFor (20.0, [&] { const auto v = engine.getView(); return v.hasPlan && ! v.busy && v.status.startsWith ("Ready"); }))
            throw Error ("not ready: " + engine.getView().status.toStdString());
        check (engine.getView().level == MorphEngine::Level::good, engine.getView().status);
    }
    void go (double p) { engine.setPosition (p); pause (1.2); }
    void travel (double seconds)
    {
        engine.clock.bars = 1;
        engine.transport ({ false, 0.0, 0.0, 4.0, 240.0 / seconds }, 0.0);
        engine.go();
        waitFor (100.0, [&] { return ! engine.clock.isMoving(); });
    }
    const Synth& synth;
    MorphEngine engine;
};

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    started = juce::Time::getMillisecondCounterHiRes();
    const juce::StringArray args (argv + 1, argc - 1);
    if (args.size() < 4)
        return std::puts ("Usage: see HardwarePro.cpp"), 2;
    ports::initialise();
    std::signal (SIGINT, [] (int) { interrupted = 1; });
    std::signal (SIGTERM, [] (int) { interrupted = 1; });
    std::unique_ptr<juce::MidiOutput> notes;
    for (const auto& d : juce::MidiOutput::getAvailableDevices())
        if (d.name.endsWith (args[0]))
            notes = juce::MidiOutput::openDevice (d.identifier);
    const Synth synth { { 0, args[0].toStdString() }, { 0, args[1].toStdString() }, args[2].getIntValue(), notes.get() };
    std::optional<std::uint32_t> before;
    try
    {
        if (notes == nullptr)
            throw Error ("no output for notes");
        for (int i = 3; i < args.size(); ++i)
        {
            const auto command = args[i];
            const auto next = [&] { return args[++i].getIntValue(); };
            if (command == "info")
            {
                auto link = synth.open();
                const auto settings = pro::readSettings (link);
                log ("selected " + juce::String (pro::presetLabel (pro::selectedPreset (settings))) + ", channel "
                     + juce::String (pro::receiveChannel (link, settings) + 1) + ", CC mode " + juce::String ((int) pro::byteAt (settings, 21)));
                continue;
            }
            if (command == "list")
            {
                const auto from = next(), to = next();
                for (int n = from; n <= to; ++n)
                    log (describe ((std::uint32_t) n, synth.read ((std::uint32_t) n)));
                continue;
            }
            if (command == "note")
            {
                const auto n = next();
                synth.play (n, "n" + juce::String (i));
                continue;
            }
            if (! before)
                before = synth.selected();
            if (command == "leave")
            {
                before = (std::uint32_t) next();
                continue;
            }
            if (command == "preset")
            {
                synth.select ((std::uint32_t) next());
                continue;
            }
            if (command == "cc")
            {
                const auto cc = next();
                notes->sendMessageNow (juce::MidiMessage::controllerEvent (synth.channel, cc, next()));
                pause (0.05);
                continue;
            }
            if (command == "raw")
            {
                const auto number = (std::uint32_t) next();
                const auto data = synth.read (number);
                juce::String text (pro::presetLabel (number));
                for (const auto& c : pro::controllers)
                    if (c.steps == 0)
                        text << "  " << (int) c.cc << ":" << juce::String (pro::wordAt (data, c.position) / 512.0, 3);
                log (text + "  modes " + juce::String ((int) pro::byteAt (data, 77)) + "/" + juce::String ((int) pro::byteAt (data, 78)));
                continue;
            }
            if (command == "each")
            {
                const auto number = (std::uint32_t) next();
                const auto note = next();
                const auto data = synth.read (number);
                synth.select (number);
                const auto brief = [&] (const juce::String& what)
                {
                    log ("NOTE " + what);
                    synth.on (note);  pause (0.45);
                    synth.off (note); pause (0.3);
                };
                brief ("preset");
                brief ("preset again");
                for (const auto& [cc, value] : morph::pro::controllersOf (data))
                {
                    notes->sendMessageNow (juce::MidiMessage::controllerEvent (synth.channel, cc, value));
                    pause (0.05);
                    brief ("cc " + juce::String (cc) + " = " + juce::String (value));
                }
                continue;
            }
            if (command == "state")
            {
                const auto a = (std::uint32_t) next(), b = (std::uint32_t) next();
                Session s (synth, a, b);
                s.go (0.0);
                check (s.engine.getState().createXml()->writeTo (juce::File (args[++i])), "written");
                continue;
            }
            if (command == "pair" || command == "hold")
            {
                const auto a = (std::uint32_t) next(), b = (std::uint32_t) next();
                const auto last = next();
                const auto dataA = synth.read (a), dataB = synth.read (b);
                Session s (synth, a, b);
                if (command == "pair")
                {
                    s.go (0.0);  synth.play (last, "morph at A");
                    s.go (1.0);  synth.play (last, "morph at B");
                    s.go (0.0);  synth.play (last, "back at A");
                    s.go (0.5);  synth.play (last, "halfway");
                    for (int speed = 0; speed < 3; ++speed)
                    {
                        s.engine.changeSettings ([&] (auto& x) { x.speed = speed; });
                        juce::Random random (speed);
                        for (int n = 0; n < 100; ++n)
                        {
                            s.engine.setPosition (random.nextInt (1001) / 1000.0);
                            if (n % 5 == 0) synth.on (last);
                            if (n % 5 == 3) synth.off (last);
                            pause (0.01);
                        }
                        s.go (1.0);
                        synth.play (last, "at B after wild automation, speed " + juce::String (speed));
                    }
                    s.engine.shutdown();
                    synth.select (a);  synth.play (last, "preset A itself");
                    synth.select (b);  synth.play (last, "preset B itself");
                }
                else
                {
                    s.go (0.0);
                    const int chord[] { 48, 55, 60, 64 };
                    for (int n : chord) synth.on (n);
                    log ("chord on");
                    pause (1.5);
                    log ("morph starts");
                    s.travel (last);
                    log ("morph ends");
                    pause (1.5);
                    for (int n : chord) synth.off (n);
                    log ("chord off");
                    pause (1.0);
                }
                s.engine.shutdown();
                check (synth.read (a) == dataA && synth.read (b) == dataB, "both presets in memory are unchanged");
            }
            else
                throw Error ("unknown command: " + command.toStdString());
        }
    }
    catch (const std::exception& e) { check (false, e.what()); }
    interrupted = 0;
    if (notes != nullptr)
        for (int n = 0; n < 128; ++n)
            notes->sendMessageNow (juce::MidiMessage::noteOff (synth.channel, n));
    if (before)
        try
        {
            synth.select (*before);
            check (synth.selected() == *before, "preset " + juce::String (pro::presetLabel (*before)) + " is selected and loaded again");
        }
        catch (const std::exception& e) { check (false, juce::String ("the preset of before is NOT back: ") + e.what()); }
    std::puts (failures == 0 ? "PASS" : "FAIL");
    return failures != 0;
}
