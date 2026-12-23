// SPDX-License-Identifier: GPL-3.0-only
// Tests of saving, bypass and linked copies. Usage for a picture of the window: divisi_processor_tests <output.png>
#include "PluginProcessor.h"
#include <iostream>

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
    failures += ! ok;
}

static juce::MidiBuffer process (DivisiProcessor& p, juce::MidiBuffer midi = {}, bool bypassed = false)
{
    juce::AudioBuffer<float> audio (2, 512);
    bypassed ? p.processBlockBypassed (audio, midi) : p.processBlock (audio, midi);
    return midi;
}

static juce::MidiBuffer chord (std::initializer_list<int> notes)
{
    juce::MidiBuffer midi;
    for (const auto n : notes)
        midi.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 80), 0);
    return midi;
}

static void prepare (DivisiProcessor& p)
{
    p.setRateAndBufferSizeDetails (48000.0, 512);
    p.prepareToPlay (48000.0, 512);
}

static juce::MemoryBlock save (DivisiProcessor& p)
{
    juce::MemoryBlock state;
    p.getStateInformation (state);
    return state;
}

static void load (DivisiProcessor& p, const juce::MemoryBlock& state) { p.setStateInformation (state.getData(), (int) state.getSize()); }

static int drawWindow (const juce::File& file)
{
    DivisiProcessor p;
    prepare (p);
    process (p, chord ({ 48, 55, 64, 67, 72 }));
    for (int i = 0; i < 5; ++i)
        process (p);
    const std::unique_ptr<juce::AudioProcessorEditor> editor { p.createEditor() };
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 1)
        return drawWindow (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])));

    const auto change = [] (divisi::Settings& s)
    {
        s.family = 2;
        s.sections = divisi::families[2].values;
        s.sections[1] = { divisi::Role::off, 12, 40, 70 };
        s.doubleNotes = false;
        s.maxNotes = 2;
        s.windowMs = 55;
        s.keyswitchesBelow = 0;
    };
    {
        DivisiProcessor a, b;
        a.edit (change);
        load (b, save (a));
        check (a.getSettings() == b.getSettings() && b.getSettings().sections[1].channel == 12, "Saving and opening keeps all settings");
        load (b, save (b));
        check (a.getSettings() == b.getSettings(), "also the second time");
    }
    {
        DivisiProcessor a, b;
        a.edit (change);
        a.setLinkLetter (1);
        b.setLinkLetter (1);
        check (b.getSettings() == a.getSettings(), "A copy that joins takes over the settings");
        const auto older = save (a);
        b.edit ([] (divisi::Settings& s) { s.windowMs = 10; });
        check (a.getSettings().windowMs == 10, "A change in one copy counts for all");
        const auto newer = save (b);
        b.setLinkLetter (0);
        b.edit ([] (divisi::Settings& s) { s.windowMs = 20; });
        check (a.getSettings().windowMs == 10 && b.getSettings().windowMs == 20, "A copy that leaves is on its own");

        DivisiProcessor other;
        load (other, newer);
        check (other.getLinkLetter() == 1 && other.getSettings().windowMs == 10, "Opening finds the link again");
        load (other, older);
        check (a.getSettings().windowMs == 10, "An older copy does not overwrite newer settings");
    }
    {
        DivisiProcessor a;
        prepare (a);
        auto ons = 0, offs = 0;
        const auto count = [&] (const juce::MidiBuffer& midi)
        {
            for (const auto event : midi)
            {
                ons += event.getMessage().isNoteOn();
                offs += event.getMessage().isNoteOff();
            }
        };
        count (process (a, chord ({ 60, 64, 67, 72 })));
        for (int i = 0; i < 5; ++i)
            count (process (a));
        check (ons == 5 && a.isShown (0, 72) && a.isShown (4, 48), "The window shows the notes");
        count (process (a, {}, true));
        check (offs == 5 && ! a.isShown (0, 72), "Bypass ends the notes");
        check (process (a, chord ({ 60 }), true).getNumEvents() == 1, "and lets new notes through as they are");
    }
    {
        // Hosts can load several states between two audio blocks. The last one has to count for the notes too.
        const auto stateFor = [] (int channel)
        {
            DivisiProcessor p;
            p.edit ([channel] (divisi::Settings& s) { s.windowMs = 0; for (auto& section : s.sections) section.channel = channel; });
            return save (p);
        };
        std::vector<juce::MemoryBlock> states;
        for (int channel = 1; channel <= 16; ++channel)
            states.push_back (stateFor (channel));
        DivisiProcessor a;
        prepare (a);
        auto right = true;
        for (int channel = 1; channel <= 14; ++channel)
        {
            for (int c = channel; c < channel + 3; ++c)
                load (a, states[(size_t) c - 1]);
            for (const auto event : process (a, chord ({ 60, 64, 67, 72 })))
                right = right && (! event.getMessage().isNoteOn() || event.getMessage().getChannel() == channel + 2);
            process (a, {}, true);
        }
        check (right, "The last state that was loaded counts for the notes");
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures != 0;
}
