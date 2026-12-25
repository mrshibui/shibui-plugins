// SPDX-License-Identifier: GPL-3.0-only
// Usage: tune_checker_preview <output.png>. Draws the window after a voice check of the simulated synth.
#include "FakeSynth.h"

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2)
        return 2;
    FakeSynth synth;
    synth.cents = { 1.2, -0.8, 2.1, 11.4, 0.4, -1.9, -7.3, 0.9 };
    synth.release = 0.1;
    TuneCheckerProcessor processor (synth.port());
    FakeHost host (processor, synth);
    processor.changeSettings ([] (auto& s) { s.output = { 1, "Studio MIDI 1" }; });
    juce::Thread::sleep (100);
    for (const auto note : std::initializer_list<std::uint8_t> { 48, 55, 60, 63, 67, 72 })
    {
        synth.receive ({ 0x90, note, 100 });
        juce::Thread::sleep (700);
        synth.receive ({ 0x80, note, 0 });
        juce::Thread::sleep (250);
    }
    processor.engine.startCheck();
    while (processor.engine.getView().check == tune::Engine::Check::running)
        juce::Thread::sleep (20);
    synth.receive ({ 0x90, 57, 100 });
    juce::Thread::sleep (900);

    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };
    for (auto* child : editor->getChildren())        // the port of the simulated synth does not exist
        if (auto* box = dynamic_cast<juce::ComboBox*> (child); box != nullptr && box->getText().contains ("not connected"))
            box->setText ("Studio MIDI 1", juce::dontSendNotification);
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    const juce::File file { juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])) };
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}
