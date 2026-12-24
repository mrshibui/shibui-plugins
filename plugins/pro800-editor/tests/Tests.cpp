// SPDX-License-Identifier: GPL-3.0-only
#include "FakeSynth.h"
#include "PluginProcessor.h"

#include <CoreFoundation/CoreFoundation.h>
#include <iostream>

using namespace p8;
using Level = Engine::Level;

static int failures = 0;
#define CHECK(x) do { if (! (x)) { ++failures; std::cout << "FAILED line " << __LINE__ << ": " #x << std::endl; } } while (false)

static bool waitFor (const std::function<bool()>& done, double seconds = 8.0)
{
    for (const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end; juce::Thread::sleep (3))
        if (done())
            return true;
    return false;
}

static int control (const char* id)
{
    for (int i = 0; i < numControls; ++i)
        if (std::string (controls[i].id) == id)
            return i;
    std::abort();
}

static void testFormat()
{
    std::set<int> ccs;
    std::set<std::string> ids;
    std::map<int, int> known;   // the controllers of Total Recall, which were checked on a real PRO-800
    const auto preset = SimulatedPro::preset ("Every control", 3);
    for (const auto& [cc, value] : pro800::asControllers (preset))
        known[cc] = value;
    for (const auto& c : controls)
    {
        CHECK (ccs.insert (c.cc).second && ids.insert (c.id).second && c.max() >= 1 && c.initial <= c.max());
        CHECK (c.cc != 0 && c.cc != 1 && c.cc != 3 && c.cc != 7 && c.cc < 80);
        for (int v = 0; v <= c.max(); ++v)
        {
            auto data = emptyPreset();
            set (data, c, v);
            CHECK (get (data, c) == v && fromCC (c, toCC (c, v)) == v && toCC (c, v) <= 127);
            auto same = emptyPreset();
            for (const auto& other : controls)                  // nothing else moved
                CHECK (other.cc == c.cc || get (data, other) == get (same, other));
        }
        CHECK (known.contains (c.cc));
        if (c.cc != 59 && c.cc != 42)   // Total Recall reads another bit for LFO to amp, and sends the raw bend range
            CHECK (known[c.cc] == toCC (c, get (preset, c)));
    }
    CHECK (known.size() == ccs.size());

    const auto values = valuesOf (preset);
    CHECK (makePreset (preset, values, pro800::presetName (preset)) == preset);   // full precision stays
    auto changed = values;
    changed[(std::size_t) control ("cutoff")] ^= 1;
    const auto edited = makePreset (preset, changed, "Sixteen letters!");
    CHECK (valuesOf (edited) == changed && pro800::presetName (edited) == "Sixteen letters!");
    for (std::size_t i = 98; i < 163; ++i)
        CHECK (i % 8 == 0 || pro800::byteAt (edited, i) == pro800::byteAt (preset, i));   // tuning and unison pattern

    auto old = preset;
    old.resize (190);
    pro800::setByteAt (old, 5, 109);
    old.resize (210, 0);            // as seen on real hardware
    const auto modern = modernised (old);
    CHECK (modern.size() == 198 && pro800::byteAt (modern, 5) == 111 && pro800::presetName (modern) == pro800::presetName (preset));
    CHECK (get (modern, controls[control ("pb_range")]) == 12 && get (modern, controls[control ("f_ref")]) == 3 && get (modern, controls[control ("at_lfo")]) == 0);

    auto file = toSysEx (143, preset);
    const auto second = toSysEx (7, edited);
    file.insert (file.end(), { 0xf0, 0x7e, 0xf7 });
    file.insert (file.end(), second.begin(), second.end());
    const auto found = fromSysEx (file.data(), file.size());
    CHECK (found.size() == 2 && found[0].number == 143 && found[0].data == preset && found[1].number == 7 && found[1].data == edited);
    std::mt19937 random (1);
    for (int i = 0; i < 2000; ++i)   // damaged files
    {
        auto bad = file;
        bad[random() % bad.size()] = (std::uint8_t) random();
        bad.resize (random() % bad.size() + 1);
        for (const auto& p : fromSysEx (bad.data(), bad.size()))
            makePreset (p.data, valuesOf (p.data), "x");
    }
}

struct Rig
{
    EditableSynth synth;
    std::atomic<int> changes { 0 };
    FakeConnection* connection = nullptr;
    std::unique_ptr<Engine> engine;

    Rig()
    {
        synth.pro.presets[143] = SimulatedPro::preset ("Brass", 1);
        synth.pro.presets[144] = SimulatedPro::preset ("Strings", 2);
        synth.pro.select (143);
        start();
    }
    void start()
    {
        engine = std::make_unique<Engine> ([this] { ++changes; }, std::string(), [this] (Connection::Knob k)
        {
            auto c = std::make_unique<FakeConnection> (synth, std::move (k));
            connection = c.get();
            return c;
        });
    }
    static Settings settings()
    {
        Settings s;
        s.output = { 1, "Fake" };
        s.input = { 1, "Fake" };
        return s;
    }
    void connect() { engine->changeSettings ([] (Settings& s) { s = settings(); }); }
    bool finished (const std::string& text) { return waitFor ([&] { return engine->getStatus().text.find (text) != std::string::npos && engine->getStatus().level != Level::busy; }); }
    int cc (int n) { const std::scoped_lock lock (synth.mutex); const auto f = synth.pro.controllers.find (n); return f != synth.pro.controllers.end() ? f->second : -1; }
    int count()    { const std::scoped_lock lock (synth.mutex); return synth.controllersReceived; }
    template <typename F> auto locked (F f) { const std::scoped_lock lock (synth.mutex); return f(); }
    bool synthPlays (const Values& v)
    {
        for (int i = 0; i < numControls; ++i)
        {
            const auto stored = locked ([&] { return synth.pro.presets.contains (synth.pro.loaded) ? valuesOf (synth.pro.presets[synth.pro.loaded])[(std::size_t) i] : -1; });
            const auto now = cc (controls[i].cc);
            if ((now >= 0 ? now : toCC (controls[i], stored)) != toCC (controls[i], v[(std::size_t) i]))
                return false;
        }
        return true;
    }
};

static void testGetAndEdit()
{
    Rig r;
    const auto brass = r.synth.pro.presets[143];
    r.connect();
    juce::Thread::sleep (100);
    CHECK (r.count() == 0);                     // choosing a port sends nothing
    r.engine->get();
    CHECK (r.finished ("Read preset B43"));
    CHECK (r.engine->getSound() == (Sound { valuesOf (brass), brass, 143, "Brass" }) && r.count() == 0);

    const auto cutoff = control ("cutoff");
    const auto last = r.engine->getValue (cutoff) ^ 64;
    for (int v = 0; v < 128; ++v)               // fast automation: the last value arrives
        r.engine->setValue (cutoff, v);
    r.engine->setValue (cutoff, last);
    CHECK (waitFor ([&] { return r.cc (15) == last; }) && r.count() < 60);

    r.engine->loadPreset (144);
    CHECK (r.finished ("Loaded preset B44") && r.synth.pro.loaded == 144 && r.synthPlays (r.engine->getSound().values));
    r.engine->loadPreset (145);
    CHECK (r.finished ("is empty") && r.engine->getSound().number == 144 && r.synth.pro.loaded == 144);

    r.engine->changeSettings ([] (Settings& s) { s.live = false; });
    const auto before = r.count();
    r.engine->setValue (control ("reso"), 12);
    r.engine->setValue (control ("l_target"), 3);
    juce::Thread::sleep (100);
    CHECK (r.count() == before);
    r.engine->send();
    CHECK (r.finished ("with your changes") && r.synthPlays (r.engine->getSound().values) && r.cc (59) == 96);
    CHECK (r.synth.writes == 0 && r.synth.pro.forbidden == 0);
}

static void testSave()
{
    Rig r;
    r.connect();
    r.engine->get();
    CHECK (r.finished ("Read preset"));
    r.engine->setValue (control ("cutoff"), 33);
    std::atomic<int> looked { 0 };
    std::string there;
    r.engine->lookAt (144, [&] (std::string n) { there = n; ++looked; });
    CHECK (waitFor ([&] { return looked == 1; }) && there == "Strings");
    r.engine->lookAt (200, [&] (std::string n) { there = n; ++looked; });
    CHECK (waitFor ([&] { return looked == 2; }) && there.empty());

    r.engine->save (200, "My brass");
    CHECK (r.finished ("Saved to preset C00") && r.synth.writes == 1 && r.synth.pro.loaded == 200);
    const auto stored = r.locked ([&] { return r.synth.pro.presets[200]; });
    CHECK (pro800::presetName (stored) == "My brass" && valuesOf (stored) == r.engine->getSound().values && r.engine->getSound().number == 200);
    CHECK (*r.engine->getNames()[200] == "My brass" && *r.engine->getNames()[144] == "Strings" && ! r.engine->getNames()[1]);

    r.synth.storesWrongly = true;
    r.engine->save (201, "Wrong");
    CHECK (r.finished ("did not store") && r.engine->getStatus().level == Level::error && r.engine->getSound().number == 200);
}

static void testOpening()
{
    Rig r;
    const auto brass = r.synth.pro.presets[143];
    r.synth.pro.select (144);
    Sound sound { valuesOf (brass), brass, 143, "Brass" };
    r.engine->load (Rig::settings(), sound);
    CHECK (r.finished ("unchanged") && r.synth.pro.loaded == 143 && r.count() == 0);   // exact

    r.engine->load (Rig::settings(), sound);     // the host loads the same again
    juce::Thread::sleep (1800);
    CHECK (r.count() == 0);
    sound.values[(std::size_t) control ("cutoff")] ^= 5;
    r.engine->load (Rig::settings(), sound);     // undo in the host: one difference
    CHECK (waitFor ([&] { return r.synthPlays (sound.values); }) && r.count() == 1);

    // Someone replaced the preset, and the synth is still off when the project opens.
    r.start();
    r.locked ([&] { r.synth.pro.presets[143] = SimulatedPro::preset ("Other", 9); r.synth.isOn = false; return 0; });
    r.engine->load (Rig::settings(), sound);
    CHECK (r.finished ("Waiting for the PRO-800"));
    r.locked ([&] { r.synth.isOn = true; return 0; });
    CHECK (r.finished ("is different now") && r.synthPlays (sound.values));

    // The synth does not listen to controllers.
    r.start();
    r.locked ([&] { pro800::setByteAt (r.synth.pro.settings, 21, 1); return 0; });
    const auto before = r.count();
    r.engine->load (Rig::settings(), sound);
    CHECK (r.finished ("MIDI CC Mode") && r.count() == before);

    r.start();                                   // turned off, and a project without a sound
    auto off = Rig::settings();
    off.sendOnOpen = false;
    r.engine->load (off, sound);
    juce::Thread::sleep (1800);
    r.start();
    r.engine->load (Rig::settings(), {});
    juce::Thread::sleep (1800);
    CHECK (r.count() == before && r.synth.writes == 0 && r.synth.pro.forbidden == 0);
}

static void testKnobs()
{
    Rig r;
    r.connect();
    r.engine->get();
    CHECK (r.finished ("Read preset"));
    juce::Thread::sleep (600);
    CHECK (r.connection->listening);
    const auto cutoff = control ("cutoff"), shape = control ("l_shape");

    // The synth passes on what it receives. Late copies must not pull the control back.
    for (int v = 0; v < 100; ++v)
    {
        r.engine->setValue (cutoff, v);
        juce::Thread::sleep (2);
    }
    CHECK (waitFor ([&] { return r.cc (15) == 99; }));
    juce::Thread::sleep (50);
    CHECK (r.engine->getValue (cutoff) == 99);

    const auto sent = r.count();
    const auto changes = r.changes.load();
    r.connection->knob (0, 16, r.engine->getValue (control ("reso")) ^ 1);
    r.connection->knob (0, 57, 90);
    r.connection->knob (3, 15, 1);               // another channel
    r.connection->knob (0, 7, 1);                // the volume is not ours
    CHECK (r.engine->getValue (shape) == 4 && r.engine->getValue (cutoff) == 99 && r.changes == changes + 2);
    juce::Thread::sleep (50);
    CHECK (r.count() == sent);                   // nothing goes back
    r.engine->changeSettings ([] (Settings& s) { s.follow = false; });
    r.connection->knob (0, 57, 0);
    CHECK (r.engine->getValue (shape) == 4 && waitFor ([&] { return ! r.connection->listening; }));
}

static void testNames()
{
    Rig r;
    r.connect();
    r.engine->readNames();
    juce::Thread::sleep (50);
    r.engine->setValue (0, 3);                   // editing goes on meanwhile
    CHECK (waitFor ([&] { return ! r.engine->isReadingNames(); }, 60.0) && r.finished ("names are in"));
    const auto names = r.engine->getNames();
    CHECK (*names[143] == "Brass" && *names[144] == "Strings" && names[0] && names[0]->empty() && names[399] && r.cc (8) == 3);
}

static void testPlugin()
{
    EditableSynth synth;
    synth.pro.presets[143] = SimulatedPro::preset ("Brass", 1);
    synth.pro.select (143);
    const auto make = [&synth] { return std::make_unique<Pro800Processor> ([&synth] (Connection::Knob k) { return std::make_unique<FakeConnection> (synth, std::move (k)); }); };
    const auto pump = [] { CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.1, false); };

    auto plugin = make();
    CHECK ((int) plugin->parameters.size() == numControls && plugin->getParameters().size() == numControls);
    for (auto* p : plugin->parameters)
        for (int v = 0; v <= p->control.max(); ++v)
            CHECK (juce::approximatelyEqual (p->getValueForText (p->getText (p->toNormal (v), 0)), p->toNormal (v)));

    plugin->engine.changeSettings ([] (Settings& s) { s = Rig::settings(); });
    plugin->engine.get();
    CHECK (waitFor ([&] { return plugin->engine.getSound().number == 143; }));
    pump();
    auto* cutoff = plugin->parameters[(std::size_t) control ("cutoff")];
    plugin->rememberForUndo();
    const auto before = plugin->engine.getSound();
    cutoff->setValueNotifyingHost (before.values[(std::size_t) cutoff->index] > 64 ? 0.0f : 1.0f);
    const auto after = plugin->engine.getSound();
    plugin->undo();
    CHECK (plugin->engine.getSound() == before && plugin->canRedo() && ! plugin->canUndo());
    plugin->redo();
    CHECK (plugin->engine.getSound() == after);

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    const auto settings = plugin->engine.getSettings();
    plugin.reset();
    plugin = make();
    struct Listener final : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++told; }
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
        int told = 0;
    } host;
    plugin->addListener (&host);
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    pump();
    CHECK (host.told == 0);                      // otherwise Live switches the automation off when a project opens
    plugin->removeListener (&host);
    CHECK (plugin->engine.getSound() == after && plugin->engine.getSettings() == settings);
    std::mt19937 random (5);
    for (int i = 0; i < 300; ++i)                // damaged projects
    {
        auto bad = state;
        for (int k = 0; k < 8; ++k)
            bad[(int) (random() % bad.getSize())] = (char) random();
        plugin->setStateInformation (bad.getData(), (int) bad.getSize());
    }
    for (int i = 0; i < numControls; ++i)
        CHECK (plugin->engine.getValue (i) >= 0 && plugin->engine.getValue (i) <= controls[i].max());

    for (int i = 0; i < 5; ++i)                  // the window, opened and closed
    {
        const std::unique_ptr<juce::AudioProcessorEditor> editor { plugin->createEditor() };
        pump();
    }
    CHECK (synth.writes == 0);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    setenv ("PRO800_EDITOR_NAMES", juce::File::createTempFile (".txt").getFullPathName().toRawUTF8(), 1);
    testFormat();
    testGetAndEdit();
    testSave();
    testOpening();
    testKnobs();
    testNames();
    testPlugin();
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures;
}
