// SPDX-License-Identifier: GPL-3.0-only
// Usage: schaduw_preview <output.png> [empty | hidden]. Without a second argument, a melody is playing.
#include "PluginProcessor.h"
#include "PluginEditor.h"

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2)
        return 2;
    const juce::String mode { argc > 2 ? argv[2] : "" };

    SchaduwProcessor processor;
    processor.setRateAndBufferSizeDetails (48000.0, 512);
    processor.prepareToPlay (48000.0, 512);
    if (mode == "hidden")
        processor.parameters.getParameter ("plays")->setValueNotifyingHost (1.0f);
    SchaduwEditor editor (processor);

    if (mode.isEmpty())
    {
        // A violin line that climbs and comes down again, over a few held notes: note, begin and end in tenths of a second.
        const int melody[][3] { { 60, 0, 18 }, { 64, 0, 18 }, { 67, 0, 5 }, { 69, 5, 10 }, { 71, 10, 14 }, { 72, 14, 18 },
                                { 65, 18, 38 }, { 76, 18, 27 }, { 74, 27, 30 }, { 72, 30, 33 }, { 77, 33, 38 },
                                { 64, 38, 56 }, { 79, 38, 47 }, { 77, 47, 50 }, { 76, 50, 53 }, { 71, 53, 56 },
                                { 62, 56, 72 }, { 74, 56, 64 }, { 72, 64, 68 }, { 69, 68, 72 }, { 60, 72, 90 }, { 67, 72, 90 } };
        juce::AudioBuffer<float> audio (2, 4800);
        for (int i = 0; i < 78; ++i)
        {
            juce::MidiBuffer midi;
            for (const auto& [note, begin, end] : melody)
                if (end == i) midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
            for (const auto& [note, begin, end] : melody)
                if (begin == i) midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
            processor.processBlock (audio, midi);
            editor.update();
        }
    }
    const auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f);
    const juce::File file { juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])) };
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}
