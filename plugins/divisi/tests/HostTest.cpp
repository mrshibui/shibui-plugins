// SPDX-License-Identifier: GPL-3.0-only
// Usage: divisi_host_test <path to .vst3, or an "AudioUnit:..." identifier>
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>

// Plays a chord of four notes and tells which notes came out, per channel.
static juce::String play (juce::AudioPluginInstance& plugin)
{
    // JUCE's Audio Unit host drops the sample position of outgoing MIDI, so there the time is rounded to a block.
    const auto expectedStart = plugin.getPluginDescription().pluginFormatName == "AudioUnit" ? 1024 : 1440;
    plugin.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> audio (juce::jmax (2, plugin.getTotalNumOutputChannels()), 512);
    std::map<int, juce::String> heard;
    auto open = 0, firstOn = -1;
    auto silent = true;
    for (int block = 0; block < 100; ++block)
    {
        juce::MidiBuffer midi;
        if (block == 10 || block == 60)
            for (const auto note : { 60, 64, 67, 72 })
                midi.addEvent (block == 10 ? juce::MidiMessage::noteOn (1, note, (juce::uint8) 80) : juce::MidiMessage::noteOff (1, note), 0);
        audio.clear();
        plugin.processBlock (audio, midi);
        silent = silent && audio.getMagnitude (0, 512) <= 0.0f;
        for (const auto event : midi)
        {
            const auto m = event.getMessage();
            if (m.isNoteOn())
            {
                heard[m.getChannel()] << " " << m.getNoteNumber();
                ++open;
                if (firstOn < 0)
                    firstOn = block * 512 + event.samplePosition - 10 * 512;
            }
            else if (m.isNoteOff())
                --open;
        }
    }
    plugin.releaseResources();
    juce::String text;
    for (const auto& [channel, notes] : heard)
        text << "ch" << channel << ":" << notes.trim() << " ";
    return text + (open == 0 ? "closed" : "OPEN NOTES") + (silent ? "" : " NOT SILENT") + (firstOn == expectedStart ? " after 30 ms" : " after " + juce::String (firstOn) + " samples");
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
    expect ("All sections", play (*plugin), "ch1:72 ch2:67 ch3:64 ch4:60 ch5:48 closed after 30 ms");

    for (auto* parameter : plugin->getParameters())
        if (parameter->getName (64) == "Plays")
            parameter->setValueNotifyingHost (0.6f);        // the fourth of six choices: section 3
    expect ("Only the violas", play (*plugin), "ch3:64 closed after 30 ms");

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    const auto second = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    second->setStateInformation (state.getData(), (int) state.getSize());
    expect ("Second copy with the saved state", play (*second), "ch3:64 closed after 30 ms");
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
