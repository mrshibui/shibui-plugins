// SPDX-License-Identifier: GPL-3.0-only
// Usage: bevries_preview <output.png>
//        bevries_preview --presets                       checks that presets survive saving and reopening
//        bevries_preview <input.wav> <output folder>     one file per preset
#include "PluginProcessor.h"
#include <iostream>

static juce::File fileFrom (const char* path)
{
    return juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (path));
}

static int drawWindow (const juce::File& file)
{
    BevriesProcessor processor;
    processor.setRateAndBufferSizeDetails (48000.0, 480);
    processor.prepareToPlay (48000.0, 480);
    juce::AudioBuffer<float> audio (2, 480);
    for (int b = 0; b < 300; ++b)   // a chord, held after a second
    {
        if (b == 100)
            processor.parameters.getParameter ("freeze")->setValueNotifyingHost (1.0f);
        audio.clear();
        for (int i = 0; b < 100 && i < 480; ++i)
        {
            const auto t = ((double) b * 480.0 + i) / 48000.0;
            auto x = 0.0;
            for (const auto hz : { 110.0, 164.8, 220.0, 277.2, 329.6 })
                for (int n = 1; n < 30; ++n)
                    x += 0.05 / std::pow (n, 1.5) * std::sin (juce::MathConstants<double>::twoPi * hz * n * t);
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
        BevriesProcessor processor;
        processor.applyPreset ((int) i);
        if (processor.findMatchingPreset() != (int) i)
            return 1;
        processor.setRateAndBufferSizeDetails (reader->sampleRate, 512);
        processor.prepareToPlay (reader->sampleRate, 512);

        const auto length = (int) reader->lengthInSamples + (int) (15.0 * reader->sampleRate);   // hear the cloud alone
        juce::AudioBuffer<float> audio (2, length);
        audio.clear();
        reader->read (&audio, 0, (int) reader->lengthInSamples, 0, true, true);
        for (int start = 0; start < length; start += 512)
        {
            // Freeze goes on during the last second of the sound and off 5 seconds before the end.
            const auto on = start > (int) reader->lengthInSamples - (int) reader->sampleRate && start < length - (int) (5.0 * reader->sampleRate);
            processor.parameters.getParameter ("freeze")->setValueNotifyingHost (on || presets[i].follow ? 1.0f : 0.0f);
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
static juce::String shownPreset (BevriesProcessor& processor)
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
    const auto reopen = [&] (BevriesProcessor& original, int expected, const juce::String& name)
    {
        juce::MemoryBlock saved;
        original.getStateInformation (saved);
        BevriesProcessor reopened;
        reopened.applyPreset (expected == 3 ? 4 : 3);   // so that the default cannot pass by accident
        reopened.setStateInformation (saved.getData(), (int) saved.getSize());
        const auto shown = shownPreset (reopened);
        const auto ok = reopened.findMatchingPreset() == expected && shown == name;
        std::cout << (ok ? "ok      " : "FAILED  ") << name << " comes back as " << shown << "\n";
        failures += ok ? 0 : 1;
    };
    for (size_t i = 0; i < presets.size(); ++i)
    {
        BevriesProcessor processor;
        processor.applyPreset ((int) i);
        reopen (processor, (int) i, presets[i].name);
    }
    BevriesProcessor changed;
    changed.applyPreset (2);
    changed.parameters.getParameter ("octave")->setValueNotifyingHost (0.11f);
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
