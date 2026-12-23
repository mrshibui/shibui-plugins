// SPDX-License-Identifier: GPL-3.0-only
// Usage: adem_processor_tests [output.png]
#include "PluginProcessor.h"
#include "../../../shared/tests/BypassTest.h"
#include <iostream>

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
    failures += ! ok;
}

static juce::MidiBuffer process (AdemProcessor& processor, std::initializer_list<juce::MidiMessage> messages = {}, bool bypassed = false)
{
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    for (const auto& message : messages)
        midi.addEvent (message, 0);
    if (bypassed) processor.processBlockBypassed (audio, midi); else processor.processBlock (audio, midi);
    return midi;
}

static void prepare (AdemProcessor& processor)
{
    processor.setRateAndBufferSizeDetails (48000.0, 512);
    processor.prepareToPlay (48000.0, 512);
}

static int savePicture (const juce::String& path)
{
    AdemProcessor processor;
    prepare (processor);
    process (processor, { juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127) });
    for (int i = 0; i < 118; ++i)
        process (processor);
    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (path);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 1)
        return savePicture (juce::String::fromUTF8 (argv[1]));

    AdemProcessor a, b;
    check (a.matchesPreset (shapePresets[0]), "The first preset is the start");
    for (const auto& preset : shapePresets)
    {
        a.applyPreset (preset);
        auto matches = 0;
        for (const auto& other : shapePresets) matches += a.matchesPreset (other);
        check (a.matchesPreset (preset) && matches == 1, preset.name);
    }

    auto* low = a.parameters.getParameter ("cc1Low");
    low->setValueNotifyingHost (low->convertTo0to1 (12.0f));
    juce::MemoryBlock state;
    a.getStateInformation (state);
    b.setStateInformation (state.getData(), (int) state.getSize());
    check (b.matchesPreset (shapePresets.back()) && b.readSettings().ranges[0].low == 12, "Saving and opening keeps the settings");

    prepare (a);
    check (process (a, { juce::MidiMessage::noteOn (1, 60, 1.0f) }).getNumEvents() >= 3, "A note brings two controllers");
    check (process (a, { juce::MidiMessage::noteOff (1, 60) }, true).getNumEvents() == 1, "Bypass lets notes through as they are");
    const auto after = process (a);
    check (after.isEmpty(), "and forgets the phrase");
    const juce::uint8 sysex[] { 1, 2, 3, 4 };
    check (process (a, { juce::MidiMessage::createSysExMessage (sysex, 4) }).getNumEvents() == 1, "SysEx passes");
    for (const auto& [defaults, changing, what] : { std::tuple { true, false, "Nothing hangs when bypass goes on and off" },
                                                    std::tuple { false, false, "nor with other settings" },
                                                    std::tuple { false, true, "nor when the settings change while playing" } })
    {
        juce::String first;
        const auto hanging = shibui::countHanging<AdemProcessor> (defaults, changing, first);
        check (hanging == 0, what);
        if (hanging > 0)
            std::cout << "      " << hanging << " of 60, " << first << "\n";
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures != 0;
}
