// SPDX-License-Identifier: GPL-3.0-only
// Usage: harmonie_processor_tests [output.png]
#include "PluginProcessor.h"
#include "../../../shared/tests/BypassTest.h"
#include "Names.h"
#include <iostream>

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
    failures += ! ok;
}

static juce::MidiBuffer process (HarmonieProcessor& processor, std::initializer_list<juce::MidiMessage> messages = {}, bool bypassed = false)
{
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    for (const auto& message : messages)
        midi.addEvent (message, 0);
    if (bypassed) processor.processBlockBypassed (audio, midi); else processor.processBlock (audio, midi);
    return midi;
}

static void prepare (HarmonieProcessor& processor)
{
    processor.setRateAndBufferSizeDetails (48000.0, 512);
    processor.prepareToPlay (48000.0, 512);
}

static int savePicture (const juce::String& path)
{
    HarmonieProcessor processor;
    prepare (processor);
    processor.parameters.getParameter ("key")->setValueNotifyingHost (processor.parameters.getParameter ("key")->convertTo0to1 (9.0f));
    processor.parameters.getParameter ("scale")->setValueNotifyingHost (processor.parameters.getParameter ("scale")->convertTo0to1 (1.0f));
    for (const auto note : { 69, 72, 74, 76, 77, 76 })
    {
        process (processor, { juce::MidiMessage::noteOn (1, note, (juce::uint8) 100) });
        for (int i = 0; i < 10; ++i)
            process (processor);
        if (note == 76 && processor.getShown().numChords == HarmonieProcessor::historyLength)
            break;
        process (processor, { juce::MidiMessage::noteOff (1, note) });
    }
    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (path);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}

static void testNames()
{
    using namespace harmonie;
    check (noteName (Key (9, Scale::minor), 8) == "G#" && noteName (Key (5, Scale::major), 10) == "Bb"
           && noteName (Key (0, Scale::minor), 3) == "Eb" && noteName (Key (6, Scale::major), 5) == "E#"
           && noteName (Key (10, Scale::minor), 1) == "Db", "Notes are spelled as in the key");
    const auto name = [] (int tonic, Scale s, int degree, Colour c, int melody) { const Key k (tonic, s); return chordName (k, makeChord (k, degree, c, melody)); };
    check (name (0, Scale::major, 6, Colour::triads, 11) == "Bdim" && name (0, Scale::major, 0, Colour::sevenths, 0) == "Cmaj7"
           && name (9, Scale::minor, 4, Colour::ninths, 11) == "E7" && name (2, Scale::dorian, 3, Colour::ninths, 7) == "G9"
           && name (0, Scale::major, 1, Colour::fifths, 2) == "D5", "Chords have their usual names");
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 1)
        return savePicture (juce::String::fromUTF8 (argv[1]));

    HarmonieProcessor a, b;
    check (a.matchesPreset (stylePresets[0]), "The first preset is the start");
    for (const auto& preset : stylePresets)
    {
        a.applyPreset (preset);
        auto matches = 0;
        for (const auto& other : stylePresets) matches += a.matchesPreset (other);
        check (a.matchesPreset (preset) && matches == 1, preset.name);
    }

    auto* chosen = a.parameters.getParameter ("chord2");
    chosen->setValueNotifyingHost (chosen->convertTo0to1 (5.0f));
    juce::MemoryBlock state;
    a.getStateInformation (state);
    b.setStateInformation (state.getData(), (int) state.getSize());
    check (b.matchesPreset (stylePresets.back()) && b.readSettings() == a.readSettings() && b.readSettings().chordFor[1] == 5,
           "Saving and opening keeps the settings");
    testNames();

    a.applyPreset (stylePresets[0]);
    prepare (a);
    check (process (a, { juce::MidiMessage::noteOn (1, 72, 1.0f) }).getNumEvents() == 4 && a.getShown().sounding, "A note brings a chord of four");
    check (process (a, {}, true).getNumEvents() == 3, "Bypass ends the chord");
    check (process (a, { juce::MidiMessage::noteOff (1, 72) }, true).getNumEvents() == 1, "and lets notes through as they are");
    check (process (a).isEmpty(), "Nothing is left after bypass");
    const juce::uint8 sysex[] { 1, 2, 3, 4 };
    check (process (a, { juce::MidiMessage::createSysExMessage (sysex, 4) }).getNumEvents() == 1, "SysEx passes");
    for (const auto& [defaults, changing, what] : { std::tuple { true, false, "Nothing hangs when bypass goes on and off" },
                                                    std::tuple { false, false, "nor with other settings" },
                                                    std::tuple { false, true, "nor when the settings change while playing" } })
    {
        juce::String first;
        const auto hanging = shibui::countHanging<HarmonieProcessor> (defaults, changing, first);
        check (hanging == 0, what);
        if (hanging > 0)
            std::cout << "      " << hanging << " of 60, " << first << "\n";
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures != 0;
}
