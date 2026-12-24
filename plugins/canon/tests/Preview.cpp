// SPDX-License-Identifier: GPL-3.0-only
// Usage: canon_preview <output.png>. Without "empty" as second argument, a melody is playing.
#include "PluginProcessor.h"
#include "PluginEditor.h"

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2)
        return 2;

    CanonProcessor processor;
    processor.applyPreset (5);
    processor.setRateAndBufferSizeDetails (48000.0, 512);
    processor.prepareToPlay (48000.0, 512);
    CanonEditor editor (processor);

    if (argc < 3)
    {
        // "Vader Jakob": note, length in eighths.
        const int melody[][2] { { 60, 2 }, { 62, 2 }, { 64, 2 }, { 60, 2 }, { 60, 2 }, { 62, 2 }, { 64, 2 }, { 60, 2 },
                                { 64, 2 }, { 65, 2 }, { 67, 4 }, { 64, 2 }, { 65, 2 }, { 67, 4 },
                                { 67, 1 }, { 69, 1 }, { 67, 1 }, { 65, 1 }, { 64, 2 }, { 60, 2 } };
        juce::AudioBuffer<float> audio (2, 12000);      // an eighth note at 120 bpm
        const auto eighth = [&] (std::initializer_list<std::pair<juce::MidiMessage, int>> events)
        {
            juce::MidiBuffer midi;
            for (const auto& [message, sample] : events)
                midi.addEvent (message, sample);
            processor.processBlock (audio, midi);
            editor.update();
        };
        for (const auto& [note, length] : melody)
            for (int i = 0; i < length; ++i)
            {
                const auto on = juce::MidiMessage::noteOn (1, note, (juce::uint8) 100);
                const auto off = juce::MidiMessage::noteOff (1, note);
                if (length == 1)            eighth ({ { on, 0 }, { off, 11000 } });
                else if (i == 0)            eighth ({ { on, 0 } });
                else if (i == length - 1)   eighth ({ { off, 11000 } });
                else                        eighth ({});
            }
    }
    const auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f);
    const juce::File file { juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])) };
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}
