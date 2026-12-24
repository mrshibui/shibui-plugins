// SPDX-License-Identifier: GPL-3.0-only
// Usage: tape_loop_preview <output.png>
//        tape_loop_preview --presets                       checks that presets survive saving and reopening
//        tape_loop_preview <input.wav> <output folder>     one file per preset
#include "PluginProcessor.h"
#include <iostream>

static juce::File fileFrom (const char* path)
{
    return juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (path));
}

static int drawWindow (const juce::File& file)
{
    TapeLoopProcessor processor;
    processor.setRateAndBufferSizeDetails (48000.0, 480);
    processor.prepareToPlay (48000.0, 480);
    juce::AudioBuffer<float> audio (2, 480);
    for (int b = 0; b < 1450; ++b)   // short notes, so that there is something on the tape
    {
        for (int i = 0; i < 480; ++i)
        {
            const auto beat = std::fmod (((double) b * 480.0 + i) / 48000.0, 0.75);
            const auto x = b < 330 ? 0.6 * std::exp (-6.0 * beat) * std::sin (beat * 2764.0) : 0.0;
            audio.setSample (0, i, (float) x);
            audio.setSample (1, i, (float) x);
        }
        juce::MidiBuffer midi;
        processor.processBlock (audio, midi);
    }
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
        TapeLoopProcessor processor;
        processor.applyPreset ((int) i);
        if (processor.findMatchingPreset() != (int) i)
            return 1;
        processor.setRateAndBufferSizeDetails (reader->sampleRate, 512);
        processor.prepareToPlay (reader->sampleRate, 512);

        const auto length = (int) reader->lengthInSamples + (int) (30.0 * reader->sampleRate);   // hear it wear out
        juce::AudioBuffer<float> audio (2, length);
        audio.clear();
        reader->read (&audio, 0, (int) reader->lengthInSamples, 0, true, true);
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

// What the preset menu of a newly opened window shows.
static juce::String shownPreset (TapeLoopProcessor& processor)
{
    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };
    for (auto* child : editor->getChildren())
        if (const auto* menu = dynamic_cast<juce::ComboBox*> (child))
            return menu->getSelectedId() == 0 ? menu->getTextWhenNothingSelected() : menu->getText();
    return "no menu";
}

static int checkPresets()
{
    auto failures = 0;
    const auto reopen = [&] (TapeLoopProcessor& original, int expected, const juce::String& name)
    {
        juce::MemoryBlock saved;
        original.getStateInformation (saved);
        TapeLoopProcessor reopened;
        reopened.applyPreset (expected == 3 ? 4 : 3);   // so that the default cannot pass by accident
        reopened.setStateInformation (saved.getData(), (int) saved.getSize());
        const auto shown = shownPreset (reopened);
        const auto ok = reopened.findMatchingPreset() == expected && shown == name;
        std::cout << (ok ? "ok      " : "FAILED  ") << name << " comes back as " << shown << "\n";
        failures += ok ? 0 : 1;
    };
    for (size_t i = 0; i < presets.size(); ++i)
    {
        TapeLoopProcessor processor;
        processor.applyPreset ((int) i);
        reopen (processor, (int) i, presets[i].name);
    }
    TapeLoopProcessor changed;
    changed.applyPreset (2);
    changed.parameters.getParameter ("hiss")->setValueNotifyingHost (0.11f);
    reopen (changed, -1, "Own setting");
    return failures == 0 ? 0 : 1;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc == 2 && juce::String (argv[1]) == "--presets") return checkPresets();
    if (argc == 2) return drawWindow (fileFrom (argv[1]));
    if (argc == 3) return renderPresets (fileFrom (argv[1]), fileFrom (argv[2]));
    return 2;
}
