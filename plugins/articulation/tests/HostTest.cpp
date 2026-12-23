// SPDX-License-Identifier: GPL-3.0-only
// Usage: articulation_host_test <path to .vst3, or an "AudioUnit:..." identifier>
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>

// Plays a held note, an overlapping one, a short one and a soft short one. Tells the keyswitches and the notes that came out.
static juce::String play (juce::AudioPluginInstance& plugin)
{
    plugin.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> audio (juce::jmax (2, plugin.getTotalNumOutputChannels()), 512);
    struct Step { int block; bool on; int note, velocity; };
    static constexpr Step steps[] { { 10, true, 60, 80 }, { 60, true, 62, 80 }, { 62, false, 60, 0 }, { 110, false, 62, 0 },
                                    { 130, true, 64, 80 }, { 135, false, 64, 0 }, { 150, true, 65, 30 }, { 155, false, 65, 0 },
                                    { 170, true, 60, 80 }, { 170, true, 64, 80 }, { 230, false, 60, 0 }, { 230, false, 64, 0 } };
    juce::StringArray heard;
    auto open = 0, firstNote = -1;
    auto silent = true;
    for (int block = 0; block < 280; ++block)
    {
        juce::MidiBuffer midi;
        for (const auto& s : steps)
            if (s.block == block)
                midi.addEvent (s.on ? juce::MidiMessage::noteOn (1, s.note, (juce::uint8) s.velocity) : juce::MidiMessage::noteOff (1, s.note), 0);
        audio.clear();
        plugin.processBlock (audio, midi);
        silent = silent && audio.getMagnitude (0, 512) <= 0.0f;
        for (const auto event : midi)
        {
            const auto m = event.getMessage();
            if (m.isNoteOn())
            {
                heard.add ((m.getNoteNumber() < 24 ? "k" : "") + juce::String (m.getNoteNumber()));
                ++open;
                if (firstNote < 0 && m.getNoteNumber() >= 24)
                    firstNote = (block - 10) * 512 + event.samplePosition;
            }
            else if (m.isNoteOff())
                --open;
        }
    }
    plugin.releaseResources();
    return heard.joinIntoString (" ") + (open == 0 ? "" : " OPEN NOTES") + (silent ? "" : " NOT SILENT")
         + " after " + juce::String (firstNote) + " samples";
}

static int run (const juce::StringArray& args)
{
    juce::AudioPluginFormatManager formats;
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
   #if JUCE_MAC
    formats.addFormat (std::make_unique<juce::AudioUnitPluginFormat>());
   #endif

    juce::OwnedArray<juce::PluginDescription> found;
    for (auto* format : formats.getFormats())
        if (format->fileMightContainThisPluginType (args[0]))
            format->findAllTypesForFile (found, args[0]);
    if (found.isEmpty())
    {
        std::cout << "No plug-in found in " << args[0] << "\n";
        return 1;
    }

    juce::String error;
    const auto plugin = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    if (plugin == nullptr)
    {
        std::cout << "Could not load: " << error << "\n";
        return 1;
    }
    auto ok = true;
    const auto expect = [&] (const char* what, const juce::String& heard, const juce::String& expected)
    {
        std::cout << what << ": " << heard << (heard == expected ? "" : "   EXPECTED: " + expected) << "\n";
        ok = ok && heard == expected;
    };
    // Legato, legato, spiccato, pizzicato and long, with 150 + 5 ms of delay. JUCE's Audio Unit host drops the sample
    // position of outgoing MIDI, so there the delay is rounded down to a block.
    const auto isAudioUnit = plugin->getPluginDescription().pluginFormatName == "AudioUnit";
    const juce::String delay (isAudioUnit ? " after 7168 samples" : " after 7440 samples");
    expect ("Look ahead", play (*plugin), "k0 60 62 k4 64 k6 65 k1 60 64" + delay);

    for (auto* parameter : plugin->getParameters())
        if (parameter->getName (64) == "Lines start with legato")
            parameter->setValueNotifyingHost (0.0f);
    const auto changed = "k1 60 k0 62 k4 64 k6 65 k1 60 64" + delay;
    expect ("Lines start with long", play (*plugin), changed);

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    const auto second = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    second->setStateInformation (state.getData(), (int) state.getSize());
    expect ("Second copy with the saved state", play (*second), changed);
    return ok ? 0 : 1;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));
    const auto result = args.isEmpty() ? 2 : run (args);
    std::cout << (result == 0 ? "PASS" : "FAIL") << std::endl;
    return result;
}
