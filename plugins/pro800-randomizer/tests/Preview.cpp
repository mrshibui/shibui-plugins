// SPDX-License-Identifier: GPL-3.0-only
// Usage: pro800_randomizer_preview <output.png>
#include "FakePro800.h"
#include "PluginProcessor.h"

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2)
        return 2;

    using Engine = RandomizerEngine;
    FakePro800 synth (1, "PRO 800");   // sending on opening is off, so nothing reaches a real synth
    RandomizerProcessor processor;
    const std::pair<const char*, int> names[] { { "Glass bass", 1 }, { "Slow sunrise", 4 }, { "Thin lead", 2 }, { "Rubber pluck", 3 }, { "Old siren", 5 }, { "Chorus strings", 4 } };

    juce::String favorites;
    {
        Engine other ([] {});
        int number = 0;
        for (const auto& [name, profile] : names)
        {
            other.changeSettings ([p = profile] (auto& s) { s.profile = p; });
            other.request (Engine::Action::newSound);
            juce::Thread::sleep (100);
            other.keep();
            other.rename (++number, name);
        }
        favorites = other.exportFinds();
    }
    processor.engine.importFinds (favorites);
    processor.engine.request (Engine::Action::showFind, 2);
    juce::Thread::sleep (200);
    auto state = processor.engine.getState();
    for (const auto* p : { "output", "input" })
        state.setProperty (p, "PRO 800", nullptr);
    state.setProperty ("sendOnOpen", false, nullptr);
    state.setProperty ("profile", "pad", nullptr);
    state.setProperty ("when", 2, nullptr);
    state.setProperty ("autoBars", 4, nullptr);
    state.setProperty ("locks", "1000", nullptr);
    processor.engine.setState (state);
    processor.engine.changeSettings ([] (auto& s) { s.sendOnOpen = true; });

    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    const juce::File file { juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])) };
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}
