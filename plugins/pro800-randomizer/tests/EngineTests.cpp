// SPDX-License-Identifier: GPL-3.0-only
// The engine and the processor, with a simulated PRO-800 behind virtual MIDI ports.
#include "FakePro800.h"
#include "PluginProcessor.h"

#include <cstdio>

using namespace randomizer;
using Engine = RandomizerEngine;
using Action = Engine::Action;

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

static void pause (double seconds)
{
    for (const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end;)
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, false);
}

// The seconds are enough on a normal Mac. The Macs of GitHub are a lot slower, so there is more time before it is wrong.
static bool waitFor (double seconds, const std::function<bool()>& done)
{
    for (const auto end = juce::Time::getMillisecondCounterHiRes() + 5.0 * seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end;)
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, false);
        if (done())
            return true;
    }
    return done();
}

static bool plays (const FakePro800& synth, const Engine& engine)
{
    const auto sound = engine.getView().sound;
    if (! sound || synth.value (unisonCC) != 0)
        return false;
    for (std::size_t i = 0; i < numKeys; ++i)
        if (synth.value (parameters[i].cc) != (*sound)[i])
            return false;
    return true;
}

static void connect (Engine& engine, int channel = 1)
{
    engine.changeSettings ([channel] (auto& s)
    {
        s.output = { 0, FakePro800::portName };
        s.input = s.output;
        s.channel = channel;
    });
}

static void sending()
{
    FakePro800 synth (5);
    Engine engine ([] {});
    engine.request (Action::newSound);
    CHECK (waitFor (2.0, [&] { return engine.getView().level == Engine::Level::warning; }));   // no port chosen
    CHECK (synth.received() == 0);

    connect (engine, 5);
    pause (0.2);
    CHECK (synth.received() == 0);   // choosing a port sends nothing
    engine.request (Action::newSound);
    CHECK (waitFor (3.0, [&] { return plays (synth, engine); }));
    CHECK (waitFor (1.0, [&] { return engine.getView().status == "Sent."; }));
    CHECK (synth.received() == numKeys + 1);

    // One knob in the window: one message, and one step back undoes the whole turn.
    const auto first = *engine.getView().sound;
    for (int v = 40; v < 60; ++v)
        engine.setValue (cutoff, v);
    CHECK (waitFor (1.0, [&] { return synth.value (15) == 59; }));
    CHECK (synth.received() <= numKeys + 1 + 20);
    engine.request (Action::back);
    CHECK (waitFor (2.0, [&] { return engine.getView().sound == first && plays (synth, engine); }));
    engine.request (Action::forward);                // the cutoff goes first, so wait for the rest too
    CHECK (waitFor (2.0, [&] { return synth.value (15) == 59 && plays (synth, engine) && engine.getView().status == "Sent."; }));

    // A knob on the synth changes the window, and is not sent back.
    CHECK (waitFor (3.0, [&] { return engine.getView().hearsSynth; }));
    pause (0.3);
    const auto count = synth.received();
    synth.turnKnob (16, 99);
    synth.turnKnob (54, 127);
    synth.turnKnob (7, 3);
    CHECK (waitFor (1.0, [&] { const auto s = *engine.getView().sound; return s[reso] == 99 && s[oscSync] == on; }));
    pause (0.2);
    CHECK (synth.received() == count);
    CHECK (engine.getView().label.endsWith (", edited"));

    // Locks and a new part.
    const auto before = *engine.getView().sound;
    engine.changeSettings ([] (auto& s) { s.locks[oscillators] = true; });
    engine.request (Action::newSound);
    CHECK (waitFor (2.0, [&] { return *engine.getView().sound != before; }));
    CHECK ((*engine.getView().sound)[aFreq] == before[aFreq] && (*engine.getView().sound)[bFine] == before[bFine]);
    CHECK (waitFor (2.0, [&] { return plays (synth, engine); }));
    CHECK (synth.unexpected() == 0);
}

static void finds()
{
    Engine engine ([] {});
    const auto make = [&]
    {
        const auto before = engine.getView().sound;
        engine.request (Action::newSound);
        CHECK (waitFor (1.0, [&] { return engine.getView().sound != before; }));
        engine.keep();
        return *engine.getView().sound;
    };
    const auto a = make(), b = make(), c = make();
    CHECK (engine.getView().finds.size() == 3 && engine.getFind() == 3);
    engine.keep();                                   // already kept
    CHECK (engine.getView().finds.size() == 3);

    engine.rename (2, juce::String::fromUTF8 ("  Zilver & \"Goud\" é "));
    engine.remove (1);
    CHECK (engine.getView().finds.size() == 2 && engine.getView().finds.at (2).name == juce::String::fromUTF8 ("Zilver & \"Goud\" é"));
    CHECK (engine.getView().finds.at (2).sound == b && engine.getView().finds.at (3).sound == c);
    engine.undelete();
    CHECK (engine.getView().finds.at (1).sound == a && ! engine.getView().canUndelete);

    engine.request (Action::showFind, 2);
    CHECK (waitFor (1.0, [&] { return engine.getFind() == 2 && engine.getView().sound == b; }));
    engine.request (Action::breed);
    CHECK (waitFor (1.0, [&] { return engine.getView().label.contains (" x "); }));

    // The file of the web version, there and back.
    const auto file = engine.exportFinds();
    Engine other ([] {});
    CHECK (other.importFinds (file) == 3 && other.getView().finds == engine.getView().finds);
    CHECK (other.importFinds ("{}") == -1 && other.importFinds ("nonsense") == -1);
    CHECK (other.importFinds (file.replace ("\"cutoff\"", "\"other\"")) == 0);
    // Each value has to reach the synth on the same controller as from the web version, where CC 75 is lfoPwAB.
    const auto json = juce::JSON::parse (file);
    CHECK ((int) json["favorites"][0]["sound"]["lfoPwAB"] == a[*keyForCC (75)]);
    CHECK ((int) json["favorites"][0]["sound"]["lfoFilter"] == a[*keyForCC (76)]);
    for (int i = 0; i < 30; ++i)
        other.importFinds (file);
    CHECK ((int) other.getView().finds.size() == Engine::maxFinds);
}

static void timing()
{
    FakePro800 synth;
    Engine engine ([] {});
    connect (engine);
    engine.changeSettings ([] (auto& s) { s.when = Engine::When::bar; });
    engine.request (Action::newSound);               // the host is not playing: at once
    CHECK (waitFor (2.0, [&] { return plays (synth, engine); }));

    auto sound = engine.getView().sound;
    const auto isSame = [&] { return engine.getView().sound == sound; };
    const auto roll = [&] (bool beat, bool bar) { engine.transport (true, beat, bar); pause (0.06); };
    roll (false, false);
    engine.request (Action::newSound);
    roll (false, false);
    CHECK (isSame() && engine.getView().isWaiting);
    roll (true, false);
    CHECK (isSame());
    roll (true, true);
    CHECK (! isSame() && ! engine.getView().isWaiting);
    CHECK (waitFor (1.0, [&] { return plays (synth, engine); }));

    // The host stops while a sound waits.
    sound = engine.getView().sound;
    roll (false, false);
    engine.request (Action::newSound);
    pause (0.05);
    CHECK (isSame());
    engine.transport (false, false, false);
    CHECK (waitFor (1.0, [&] { return ! isSame(); }));

    // Every two bars, until Back.
    const auto isSent = [&] { return plays (synth, engine) && engine.getView().status == "Sent."; };
    CHECK (waitFor (2.0, isSent));
    engine.changeSettings ([] (auto& s) { s.autoBars = 2; });
    roll (false, false);
    sound = engine.getView().sound;
    roll (true, true);
    CHECK (isSame());
    roll (true, true);
    CHECK (! isSame());
    const auto second = engine.getView().sound;
    engine.request (Action::back);
    CHECK (waitFor (1.0, isSame));
    CHECK (engine.getView().settings.autoBars == 0 && second != sound);
    for (int i = 0; i < 5; ++i)
        roll (true, true);
    CHECK (isSame());
}

static void projects()
{
    juce::MemoryBlock project;
    std::optional<Sound> sound;
    {
        FakePro800 synth;
        RandomizerProcessor processor;
        auto& engine = processor.engine;
        connect (engine);
        engine.changeSettings ([] (auto& s) { s.profile = 4; s.amount = 2; s.locks[filter] = true; s.when = Engine::When::beat; s.autoBars = 4; s.autoVaries = true; });
        for (int i = 0; i < 2; ++i)
        {
            const auto before = engine.getView().sound;
            engine.request (Action::newSound);
            CHECK (waitFor (1.0, [&] { return engine.getView().sound != before; }));
            engine.keep();
        }
        sound = engine.getView().sound;
        CHECK (waitFor (2.0, [&] { return plays (synth, engine); }));
        auto* find = dynamic_cast<juce::AudioParameterInt*> (processor.getParameters()[2]);
        CHECK (waitFor (1.0, [&] { return find->get() == 2; }));        // the host sees which find plays

        // Automation: another find, a button, and the same find again.
        *find = 1;
        CHECK (waitFor (1.0, [&] { return engine.getFind() == 1 && plays (synth, engine); }));
        auto* button = dynamic_cast<juce::AudioParameterBool*> (processor.getParameters()[0]);
        *button = true;
        CHECK (waitFor (1.0, [&] { return engine.getFind() == 0 && ! button->get() && find->get() == 0; }));
        *find = 2;
        CHECK (waitFor (2.0, [&] { return engine.getView().sound == sound && plays (synth, engine) && engine.getView().status == "Sent."; }));

        processor.getStateInformation (project);
        const auto count = synth.received();
        processor.setStateInformation (project.getData(), (int) project.getSize());
        pause (2.0);
        CHECK (synth.received() == count);           // an undo to the sound that plays already
    }
    {
        RandomizerProcessor processor;
        const auto settings = [&] { return processor.engine.getView().settings; };
        processor.setStateInformation (project.getData(), (int) project.getSize());
        const auto view = processor.engine.getView();
        CHECK (view.sound == sound && view.find == 2 && view.finds.size() == 2);
        CHECK (settings().profile == 4 && settings().amount == 2 && settings().locks[filter] && ! settings().locks[oscillators]);
        CHECK (settings().when == Engine::When::beat && settings().autoBars == 4 && settings().autoVaries && settings().sendOnOpen);
        juce::MemoryBlock again;
        processor.getStateInformation (again);
        CHECK (again == project);

        CHECK (waitFor (3.0, [&] { return processor.engine.getView().status.startsWith ("Waiting for the synth"); }));
        FakePro800 synth;                            // switched on after the project opened
        CHECK (waitFor (8.0, [&] { return plays (synth, processor.engine); }));
        CHECK (synth.unexpected() == 0);
    }
    {
        FakePro800 synth;
        RandomizerProcessor processor;
        auto tree = juce::ValueTree::fromXml (*juce::AudioProcessor::getXmlFromBinary (project.getData(), (int) project.getSize()));
        tree.setProperty ("sendOnOpen", false, nullptr);
        processor.engine.setState (tree);
        pause (2.0);
        CHECK (synth.received() == 0);
        tree.setProperty ("sound", "8=1 9=2", nullptr);              // damaged
        processor.engine.setState (tree);
        CHECK (! processor.engine.getView().sound && processor.engine.getView().finds.size() == 2);
    }
    {
        // A project with only the most needed settings, and one find with a high number.
        FakePro800 synth;
        RandomizerProcessor processor;
        const auto full = juce::ValueTree::fromXml (*juce::AudioProcessor::getXmlFromBinary (project.getData(), (int) project.getSize()));
        juce::ValueTree tree (full.getType());
        for (const auto* name : { "version", "output", "sound" })
            tree.setProperty (name, full[name], nullptr);
        tree.appendChild (full.getChild (0).createCopy().setProperty ("number", 7, nullptr), nullptr);
        for (int i = 0; i < 3; ++i)
            processor.engine.setState (tree);
        CHECK (waitFor (4.0, [&] { return plays (synth, processor.engine); }));
        *dynamic_cast<juce::AudioParameterInt*> (processor.getParameters()[2]) = 7;
        CHECK (waitFor (2.0, [&] { return processor.engine.getFind() == 7 && plays (synth, processor.engine); }));
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    recall::ports::initialise();
    if (! FakePro800 (1, "Pro-800 Randomizer Probe").isConnected)
    {
        std::puts ("skipped: this machine has no virtual MIDI ports");
        return 0;
    }
    finds();
    sending();
    timing();
    projects();
    std::puts (failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
