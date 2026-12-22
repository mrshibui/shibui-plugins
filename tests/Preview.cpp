// SPDX-License-Identifier: GPL-3.0-only
// Usage: loop_guard_preview <output.png>
#include "PluginProcessor.h"

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2)
        return 2;

    LoopGuardProcessor processor;
    processor.setRateAndBufferSizeDetails (48000.0, 512);
    processor.prepareToPlay (48000.0, 512);
    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };

    juce::AudioBuffer<float> audio (2, 512);
    for (int i = 0; i < 12; ++i)
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 48 + i, 0.8f), 0);
        midi.addEvent (juce::MidiMessage::noteOn (1, 48 + i, 0.8f), 202);
        processor.processBlock (audio, midi);
    }

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    const juce::File file { juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])) };
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}
