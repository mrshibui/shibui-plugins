// SPDX-License-Identifier: GPL-3.0-only
// Usage: morph_preview <output.png>
#include "PluginProcessor.h"
#include "TestSounds.h"
#include "VirtualSynth.h"

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2)
        return 2;

    // Sending on opening is off, so nothing reaches a real synth.
    juce::ValueTree state ("Morph", { { "version", 1 }, { "synth", "jv1080" }, { "output", "JV-1080" }, { "input", "JV-1080" }, { "sendOnOpen", false }, { "position", 0.36 } });
    for (const auto& [side, name, seed, tones] : { std::tuple ("A", "Night Choir ", 7u, 0b0111), { "B", "Glass Rain  ", 8u, 0b0111 } })
    {
        auto patch = sounds::jvPatch (seed, tones);
        std::copy_n (name, 12, patch.begin());
        juce::ValueTree sound ("Sound", { { "side", side }, { "synth", "jv1080" }, { "name", juce::String (name).trim() }, { "kind", "Patch" } });
        const auto add = [&sound] (std::uint32_t address, const std::uint8_t* data, int size)
        {
            sound.appendChild ({ "Block", { { "address", (int) address }, { "data", juce::String::toHexString (data, size, 0) } } }, nullptr);
        };
        const std::uint8_t mode = 1;
        add (0, &mode, 1);
        for (int b = 0; b < 5; ++b)
            add ((3u << 21) | (b == 0 ? 0u : (0x10u + 2u * (unsigned) (b - 1)) << 7), patch.data() + morph::jv::blockStart (b), morph::jv::blockSize (b));
        state.appendChild (sound, nullptr);
    }
    SimulatedJv jv (recall::jv1080::patch);
    VirtualSynth synth (jv, "JV-1080");
    MorphProcessor processor;
    processor.engine.setState (state);
    processor.engine.changeSettings ([] (auto& s) { s.sendOnOpen = true; });   // nothing moves, so this sends nothing

    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    const juce::File file { juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])) };
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}
