// SPDX-License-Identifier: GPL-3.0-only
// Usage: pro800_editor_preview <output.png>
#include "FakeSynth.h"
#include "PluginProcessor.h"

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2)
        return 2;
    setenv ("PRO800_EDITOR_NAMES", juce::File::createTempFile (".txt").getFullPathName().toRawUTF8(), 1);

    EditableSynth synth;
    auto values = p8::initialValues();
    const std::pair<const char*, int> changes[] { { "b_fine", 22 }, { "b_level", 96 }, { "b_pulse", 1 }, { "b_width", 80 }, { "cutoff", 71 }, { "reso", 38 }, { "f_env", 92 },
        { "f_track", 1 }, { "f_attack", 30 }, { "f_decay", 77 }, { "v_attack", 41 }, { "v_release", 74 }, { "l_freq", 52 }, { "l_amount", 18 }, { "l_shape", 3 },
        { "l_towidth", 1 }, { "vib_depth", 14 }, { "vel_filt", 35 }, { "at_filt", 28 }, { "glide", 9 }, { "pm_oscb", 6 } };
    for (const auto& [id, value] : changes)
        for (int i = 0; i < p8::numControls; ++i)
            if (std::string (p8::controls[i].id) == id)
                values[(std::size_t) i] = value;
    synth.pro.presets[107] = p8::makePreset ({}, values, "Slow brass");
    synth.pro.select (107);

    Pro800Processor processor ([&synth] (p8::Connection::Knob k) { return std::make_unique<FakeConnection> (synth, std::move (k)); });
    processor.engine.changeSettings ([] (auto& s) { s.output = s.input = { 0, "PRO 800" }; });
    processor.engine.get();
    for (int i = 0; i < 200 && processor.engine.getSound().number != 107; ++i)
        juce::Thread::sleep (10);
    juce::Thread::sleep (100);

    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    const juce::File file { juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])) };
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}
