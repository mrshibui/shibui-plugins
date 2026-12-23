// SPDX-License-Identifier: GPL-3.0-only
// Usage: total_recall_preview <output.png>
#include "PluginProcessor.h"
#include "Jv1080.h"

#include <CoreMIDI/CoreMIDI.h>

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2)
        return 2;

    // Automatic sending is off, and the ports are made here, so nothing reaches a real synth.
    MIDIClientRef client = 0;
    MIDIEndpointRef destination = 0, source = 0;
    MIDIClientCreate (CFSTR ("Preview"), nullptr, nullptr, &client);
    MIDIDestinationCreate (client, CFSTR ("Studio MIDI 1"), [] (const MIDIPacketList*, void*, void*) {}, nullptr, &destination);
    MIDISourceCreate (client, CFSTR ("Studio MIDI 1"), &source);

    juce::ValueTree state ("TotalRecall", { { "synth", "jv1080" }, { "unit", 17 }, { "output", "Studio MIDI 1" }, { "input", "Studio MIDI 1" }, { "sendOnOpen", false } });
    juce::ValueTree sound ("Sound", { { "synth", "jv1080" }, { "name", "Warm Pad" }, { "kind", "Patch" }, { "time", "2026-12-23 12:00" } });
    for (const auto& r : recall::jv1080::layout (recall::jv1080::patch))
    {
        const recall::Bytes data (r.size, 1);
        sound.appendChild ({ "Block", { { "address", (int) r.address }, { "data", juce::String::toHexString (data.data(), (int) data.size(), 0) } } }, nullptr);
    }
    state.appendChild (sound, nullptr);

    TotalRecallProcessor processor;
    processor.engine.setState (state);
    processor.changeSettings ([] (auto& s) { s.sendOnOpen = true; });
    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    const juce::File file { juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])) };
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}
