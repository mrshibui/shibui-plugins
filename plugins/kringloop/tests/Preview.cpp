// SPDX-License-Identifier: GPL-3.0-only
// Usage: kringloop_preview <output.png> [stopped | off | notcalled]
#include "PluginProcessor.h"
#include "Presets.h"

struct PlayHead final : juce::AudioPlayHead
{
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setBpm (124.0);
        info.setPpqPosition (18.6);
        return info;
    }
};

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2)
        return 2;

    const juce::String state { argc > 2 ? argv[2] : "" };
    KringloopProcessor processor;
    PlayHead head;
    head.playing = state.isEmpty();
    processor.setPlayHead (&head);
    processor.edit ({}, [] (kringloop::Document& doc)
    {
        for (size_t i = 1; i < 4; ++i)
            doc.scenes[i] = kringloop::makeScene (kringloop::patternPresets()[i]);
        doc.scenes[0].rings[3] = kringloop::makeRing (kringloop::patternPresets()[6].rings[2], 3);
        doc.scenes[0].rings[2].steps[6].ratchet = 2;
        doc.scenes[0].rings[1].length = 12;
    });
    processor.setRateAndBufferSizeDetails (48000.0, 512);
    processor.prepareToPlay (48000.0, 512);

    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    if (state == "off")
        processor.processBlockBypassed (audio, midi);
    else if (state != "notcalled")
        processor.processBlock (audio, midi);
    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    const juce::File file { juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])) };
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}
