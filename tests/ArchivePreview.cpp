// SPDX-License-Identifier: GPL-3.0-only
// Usage: archive_sound_preview <output.png>
//        archive_sound_preview <input.wav> <output folder>     one file per preset
#include "PluginProcessor.h"
#include <iostream>

static juce::File fileFrom (const char* path)
{
    return juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (path));
}

static int drawWindow (const juce::File& file)
{
    ArchiveSoundProcessor processor;
    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}

static int renderPresets (const juce::File& input, const juce::File& folder)
{
    juce::WavAudioFormat wav;
    const std::unique_ptr<juce::AudioFormatReader> reader { wav.createReaderFor (input.createInputStream().release(), true) };
    if (reader == nullptr || ! folder.createDirectory())
        return 1;

    for (size_t i = 0; i < presets.size(); ++i)
    {
        ArchiveSoundProcessor processor;
        processor.applyPreset ((int) i);
        if (processor.findMatchingPreset() != (int) i)
            return 1;
        processor.setRateAndBufferSizeDetails (reader->sampleRate, 512);
        processor.prepareToPlay (reader->sampleRate, 512);

        const auto length = (int) reader->lengthInSamples;
        juce::AudioBuffer<float> audio (2, length);
        reader->read (&audio, 0, length, 0, true, true);
        for (int start = 0; start < length; start += 512)
        {
            juce::AudioBuffer<float> block (audio.getArrayOfWritePointers(), 2, start, juce::jmin (512, length - start));
            juce::MidiBuffer midi;
            processor.processBlock (block, midi);
        }
        std::cout << presets[i].name << ": rms " << juce::Decibels::gainToDecibels (audio.getRMSLevel (0, 0, length))
                  << " dB, peak " << juce::Decibels::gainToDecibels (audio.getMagnitude (0, length)) << " dB\n";

        const auto file = folder.getChildFile (juce::File::createLegalFileName (juce::String (i + 1) + " " + presets[i].name + ".wav"));
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        const auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                             .withSampleRate (reader->sampleRate).withNumChannels (2).withBitsPerSample (24));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (audio, 0, length))
            return 1;
    }
    return 0;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc == 2) return drawWindow (fileFrom (argv[1]));
    if (argc == 3) return renderPresets (fileFrom (argv[1]), fileFrom (argv[2]));
    return 2;
}
