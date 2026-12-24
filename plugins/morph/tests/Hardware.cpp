// SPDX-License-Identifier: GPL-3.0-only
// The engine on a real JV-1080, by hand. Not an automatic test: it changes the sound that is being edited. It puts that
// sound back at the end, also after an error or Ctrl-C, and never writes to stored patches.
//
//   morph_hardware <port> <unit> <command>...
//     mode <0 or 1>                            Performance or Patch mode. This is not put back
//     part <n>                                 use part n of the performance, for all that follows. Must come first
//     patch <bank> <n>                         select a patch: bank 3 is PR-A, 4 PR-B, 5 PR-C; n counts from 1
//     pair <bank> <n> <bank> <n>               store these as A and B, and check the synth at every stage, at each speed
//     state <bank> <n> <bank> <n> <file>       store them, and write what a project would keep, for a test project
//     check <file> <percent>                   does the synth have this place of the morph in that file? (reads only)
//     notes <bank> <n> <bank> <n> <seconds>    hold a chord on channel 1 during a morph from A to B
//     close <bank> <n> <bank> <n>              close the engine at awkward moments, and check that a sound is left
//     stream <bank> <n> <bank> <n>             a note every 50 ms while it morphs 4 times in 4 seconds, at speed Fast
//     system                                   show the system settings (reads only)
//     on <note>, off <note>, wait <ms>         a note on channel 1
//     byte <position> <value>                  one value of the patch, counted from the start of the common part
#include "Jv1080.h"
#include "MorphEngine.h"

#include <CoreFoundation/CoreFoundation.h>
#include <csignal>
#include <cstdio>

using namespace recall;
namespace jv = recall::jv1080;

static int failures = 0;
static void log (const juce::String& text)
{
    static const auto started = juce::Time::getMillisecondCounterHiRes();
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
    Port port;
    std::uint8_t device;
    int part = -1;                         // -1 is Patch mode
    inline static const std::atomic<bool> stop { false };

    PortLink open() const
    {
        const auto outs = ports::outputs(), ins = ports::inputs();
        const auto *out = ports::find (outs, port), *in = ports::find (ins, port);
        if (out == nullptr || in == nullptr)
            throw Error ("not connected: " + port.name);
        return PortLink (*out, *in, stop, [] (int, int) {});
    }

    std::uint32_t block (int b) const
    {
        return (part < 0 ? jv::address (3, 0, 0, 0) : jv::address (2, (std::uint32_t) part, 0, 0)) + (b == 0 ? 0u : jv::address (0, 0, 0x10 + 2 * (std::uint32_t) (b - 1), 0));
    }
    std::uint8_t mode() const { return part < 0 ? jv::patch : jv::performance; }
    // Where the number of the patch is chosen: four bytes, the kind of bank first.
    std::uint32_t choice() const { return part < 0 ? jv::address (0, 0, 0, 2) : jv::address (1, 0, 0x10 + (std::uint32_t) part, 2); }

    void checkMode (PortLink& link) const
    {
        if (jv::read (link, device, { jv::panelMode, 1 })[0] != mode())
            throw Error ("the synth is in another mode");
    }

    morph::jv::Patch read() const
    {
        auto link = open();
        checkMode (link);
        morph::jv::Patch patch {};
        for (int b = 0; b < 5; ++b)
        {
            const auto data = jv::read (link, device, { block (b), (std::uint32_t) morph::jv::blockSize (b) });
            std::copy (data.begin(), data.end(), patch.begin() + morph::jv::blockStart (b));
        }
        return patch;
    }

    morph::jv::Patch select (int bank, int number) const
    {
        {
            auto link = open();
            checkMode (link);
            const auto n = number - 1;
            jv::write (link, device, { choice(), { 0, (std::uint8_t) bank, (std::uint8_t) (n >> 4), (std::uint8_t) (n & 15) } });
            link.wait (500);
        }
        const auto patch = read();
        juce::String tones;
        for (int t = 0; t < 4; ++t)
            tones << (morph::jv::isOn (patch, t) ? "1" : "0");
        log ("patch " + juce::String (bank) + ":" + juce::String (number) + " \"" + juce::String (std::string (patch.begin(), patch.begin() + 12)) + "\" tones " + tones);
        return patch;
    }
};

// Puts the sound back that the synth had.
struct Restore
{
    explicit Restore (const Synth& s) : synth (s), patch (s.read())
    {
        auto link = synth.open();
        chosen = jv::read (link, synth.device, { synth.choice(), 4 });
    }
    ~Restore()
    {
        interrupted = 0;
        try
        {
            {
                auto link = synth.open();
                if (jv::read (link, synth.device, { synth.choice(), 4 }) != chosen)
                {
                    jv::write (link, synth.device, { synth.choice(), chosen });
                    link.wait (500);
                }
                for (int b = 0; b < 5; ++b)
                    jv::write (link, synth.device, { synth.block (b), Bytes (patch.begin() + morph::jv::blockStart (b), patch.begin() + morph::jv::blockStart (b) + morph::jv::blockSize (b)) });
            }
            check (synth.read() == patch, "the sound of before is back");
        }
        catch (const std::exception& e) { check (false, juce::String ("the sound of before is NOT back: ") + e.what()); }
    }
    const Synth synth;
    const morph::jv::Patch patch;
    Bytes chosen;
};

static int different (const morph::jv::Patch& has, const morph::Image& wanted, bool print = true)
{
    int count = 0;
    for (std::size_t i = 0; i < has.size(); ++i)
        if (has[i] != wanted[i] && ++count <= 12 && print)
            log ("        byte " + juce::String ((int) i) + ": wanted " + juce::String (wanted[i]) + ", has " + juce::String (has[i]));
    return count;
}

struct Session
{
    Session (const Synth& s, int bankA, int a, int bankB, int b) : synth (s), engine ([] {})
    {
        engine.changeSettings ([&] (auto& x) { x.output = x.input = synth.port; x.unit = synth.device + 1; x.part = synth.part; });
        soundA = synth.select (bankA, a);
        store (0);
        soundB = synth.select (bankB, b);
        store (1);
        plan = morph::jv::makePlan (soundA, soundB, false);
        log (engine.getView().note);
    }
    void store (int side)
    {
        engine.store (side);
        const auto ready = waitFor (20.0, [&] { return engine.getView().status.startsWith (side == 0 ? "A stored" : "B stored"); });
        if (! ready)
            throw Error ("not stored: " + engine.getView().status.toStdString());
    }
    void arrives (double p, const juce::String& text)
    {
        // Reading waits for the engine's messages. The time is until the synth has everything.
        const auto from = juce::Time::getMillisecondCounterHiRes();
        const auto wanted = plan.at (p, false);
        auto patch = synth.read();
        while (different (patch, wanted, false) > 0 && juce::Time::getMillisecondCounterHiRes() < from + 6000.0)
        {
            pause (0.05);
            patch = synth.read();
        }
        const auto took = juce::Time::getMillisecondCounterHiRes() - from;
        const auto wrong = different (patch, wanted);
        check (wrong == 0, text + ": " + juce::String (wrong) + " bytes differ, after " + juce::String (took, 0) + " ms");
    }
    void travel (int bars, double bpm)   // without a host: the engine moves by itself
    {
        engine.clock.bars = bars;
        engine.transport ({ false, 0.0, 0.0, 4.0, bpm }, 0.0);
        engine.go();
        waitFor (100.0, [&] { return ! engine.clock.isMoving(); });
    }

    const Synth& synth;
    MorphEngine engine;
    morph::jv::Patch soundA, soundB;
    morph::Plan plan;
};

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::StringArray args (argv + 1, argc - 1);
    if (args.size() < 3)
        return std::puts ("Usage: see Hardware.cpp"), 2;
    ports::initialise();
    Synth synth { { 0, args[0].toStdString() }, (std::uint8_t) (args[1].getIntValue() - 1) };
    std::signal (SIGINT, [] (int) { interrupted = 1; });
    std::signal (SIGTERM, [] (int) { interrupted = 1; });
    std::unique_ptr<Restore> restore;
    std::unique_ptr<juce::MidiOutput> notes;   // another connection to the same port, as a host has
    for (const auto& d : juce::MidiOutput::getAvailableDevices())
        if (d.name.endsWith (args[0]))
            notes = juce::MidiOutput::openDevice (d.identifier);
    try
    {
        if (notes == nullptr)
            throw Error ("no output for notes");
        for (int i = 2; i < args.size(); ++i)
        {
            const auto command = args[i];
            const auto next = [&] { return args[++i].getIntValue(); };
            if (command == "part")
            {
                synth.part = next() - 1;
                continue;
            }
            if (command == "mode")
            {
                auto link = synth.open();
                jv::write (link, synth.device, { jv::panelMode, { (std::uint8_t) (next() != 0 ? jv::patch : jv::performance) } });
                link.wait (1000);
                continue;
            }
            if (command == "check")
            {
                const auto file = juce::parseXML (juce::File (args[++i]));
                std::array<morph::jv::Patch, 2> patches {};
                for (const auto* sound : file->getChildWithTagNameIterator ("Sound"))
                {
                    auto& patch = patches[sound->getStringAttribute ("side") == "A" ? 0 : 1];
                    std::size_t n = 0;
                    for (const auto* block : sound->getChildWithTagNameIterator ("Block"))
                    {
                        juce::MemoryBlock bytes;
                        bytes.loadFromHexString (block->getStringAttribute ("data"));
                        for (std::size_t k = 0; bytes.getSize() > 1 && k < bytes.getSize() && n < patch.size(); ++k)   // one byte: the mode
                            patch[n++] = (std::uint8_t) bytes[k];
                    }
                }
                const auto percent = next();
                const auto wrong = different (synth.read(), morph::jv::makePlan (patches[0], patches[1], false).at (percent / 100.0, false));
                check (wrong == 0, "at " + juce::String (percent) + " %: " + juce::String (wrong) + " bytes differ");
                continue;
            }
            if (restore == nullptr && ! juce::StringArray { "on", "off", "wait" }.contains (command))
                restore = std::make_unique<Restore> (synth);
            if (command == "patch")
            {
                const auto bank = next();
                synth.select (bank, next());
            }
            else if (command == "pair")
            {
                const auto bankA = next(), a = next(), bankB = next(), b = next();
                Session s (synth, bankA, a, bankB, b);
                s.arrives (1.0, "B, with its tones in their new places");
                for (int speed = 0; speed < 3; ++speed)
                {
                    const juce::String name (speed == 0 ? "Calm" : speed == 1 ? "Normal" : "Fast");
                    s.engine.changeSettings ([&] (auto& x) { x.speed = speed; });
                    s.travel (1, 120.0);
                    s.arrives (0.0, name + ", 2 seconds to A");
                    s.travel (1, 60.0);
                    s.arrives (1.0, name + ", 4 seconds to B");
                    juce::Random random (speed);
                    for (int n = 0; n < 100; ++n)
                    {
                        s.engine.setPosition (random.nextInt (1001) / 1000.0);
                        pause (0.01);
                    }
                    s.engine.setPosition (0.25 + 0.25 * speed);
                    s.arrives (0.25 + 0.25 * speed, name + ", after wild automation");
                    s.engine.setPosition (1.0);
                    s.arrives (1.0, name + ", back at B");
                }
            }
            else if (command == "state")
            {
                const auto bankA = next(), a = next(), bankB = next(), b = next();
                Session s (synth, bankA, a, bankB, b);
                s.engine.setPosition (0.0);
                s.arrives (0.0, "A");
                check (s.engine.getState().createXml()->writeTo (juce::File (args[++i])), "written");
            }
            else if (command == "notes")
            {
                const auto bankA = next(), a = next(), bankB = next(), b = next(), seconds = next();
                Session s (synth, bankA, a, bankB, b);
                s.engine.setPosition (0.0);
                s.arrives (0.0, "A");
                const int chord[] { 48, 55, 60, 64 };
                for (int n : chord) notes->sendMessageNow (juce::MidiMessage::noteOn (1, n, (juce::uint8) 90));
                log ("chord on");
                pause (1.5);
                log ("morph starts");
                s.travel (1, 240.0 / seconds);
                log ("morph ends");
                pause (1.5);
                for (int n : chord) notes->sendMessageNow (juce::MidiMessage::noteOff (1, n));
                log ("chord off");
                s.arrives (1.0, "B");
            }
            else if (command == "stream")
            {
                const auto bankA = next(), a = next(), bankB = next(), b = next();
                Session s (synth, bankA, a, bankB, b);
                s.engine.changeSettings ([] (auto& x) { x.speed = 2; });
                std::atomic<bool> done { false };
                int sent = 0;
                std::thread player ([&]
                {
                    for (; ! done; ++sent)
                    {
                        const auto note = 48 + sent * 5 % 24;
                        notes->sendMessageNow (juce::MidiMessage::noteOn (1, note, (juce::uint8) 50));
                        juce::Thread::sleep (50);
                        notes->sendMessageNow (juce::MidiMessage::noteOff (1, note));
                    }
                });
                for (int n = 0; n < 4; ++n)
                    s.travel (1, 60.0);
                done = true;
                player.join();
                s.arrives (1.0, juce::String (sent) + " notes in between");
            }
            else if (command == "close")
            {
                const auto bankA = next(), a = next(), bankB = next(), b = next();
                Session s (synth, bankA, a, bankB, b);
                const auto state = s.engine.getState();
                for (int ms : { 0, 40, 120, 300, 700, 1600, 1700, 1900 })
                {
                    MorphEngine other ([] {});
                    other.setState (state);   // sends the whole sound after a second and a half
                    if (ms < 1600)
                    {
                        waitFor (10.0, [&] { return other.getView().level == MorphEngine::Level::good; });
                        other.setPosition (ms % 80 == 0 ? 0.02 : 0.98);
                        pause (0.03);
                        other.setPosition (0.5);
                    }
                    pause (ms / 1000.0);
                    other.shutdown();
                    s.arrives (other.clock.position(), "closed after " + juce::String (ms) + " ms");
                }
            }
            else if (command == "system")
            {
                auto link = synth.open();
                const auto data = jv::read (link, synth.device, { 0, 0x28 });
                juce::String line;
                for (std::size_t n = 0; n < data.size(); ++n)
                    line << juce::String::toHexString ((int) n) << ":" << (int) data[n] << " ";
                log (line);
            }
            else if (command == "on")
            {
                log ("on");
                notes->sendMessageNow (juce::MidiMessage::noteOn (1, next(), (juce::uint8) 90));
            }
            else if (command == "off")
                notes->sendMessageNow (juce::MidiMessage::noteOff (1, next()));
            else if (command == "wait")
                pause (next() / 1000.0);
            else if (command == "byte")
            {
                const auto position = juce::jlimit (0, morph::jv::patchSize - 1, next()), value = next();
                auto b = 4;
                while (position < morph::jv::blockStart (b))
                    --b;
                auto link = synth.open();
                jv::write (link, synth.device, { synth.block (b) + (std::uint32_t) (position - morph::jv::blockStart (b)), { (std::uint8_t) (value & 0x7f) } });
                log ("byte " + juce::String (position) + " = " + juce::String (value));
            }
            else
                throw Error ("unknown command: " + command.toStdString());
        }
    }
    catch (const std::exception& e) { check (false, e.what()); }
    if (notes != nullptr)
        for (int n = 0; n < 128; ++n)
            notes->sendMessageNow (juce::MidiMessage::noteOff (1, n));
    restore.reset();
    std::puts (failures == 0 ? "PASS" : "FAIL");
    return failures != 0;
}
