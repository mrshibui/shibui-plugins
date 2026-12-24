// SPDX-License-Identifier: GPL-3.0-only
// Usage: partituur_host_test <path to .vst3, or an "AudioUnit:..." identifier>
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>

struct Transport final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setBpm (120.0);
        info.setTimeSignature (TimeSignature { 4, 4 });
        info.setPpqPosition (position);
        info.setPpqPositionOfLastBarStart (std::floor (position / 4.0) * 4.0);
        info.setTimeInSamples ((juce::int64) (position * 24000.0));
        info.setTimeInSeconds (position * 0.5);
        return info;
    }
    bool playing = true;
    double position = 0;
};

// Plays five notes, each on its own channel, during one second. Returns whether they came through unchanged.
static bool play (juce::AudioPluginInstance& plugin, bool playing)
{
    Transport transport;
    transport.playing = playing;
    plugin.setPlayHead (&transport);
    plugin.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> audio (juce::jmax (2, plugin.getTotalNumOutputChannels()), 512);
    // JUCE's Audio Unit host drops the sample position of outgoing MIDI.
    const auto wanted = plugin.getPluginDescription().pluginFormatName == "AudioUnit" ? 0 : 7;
    auto ons = 0, offs = 0;
    auto silent = true;
    for (int block = 0; block < 120; ++block)
    {
        juce::MidiBuffer midi;
        if (block == 0 || block == 94)
            for (int channel = 1; channel <= 5; ++channel)
                midi.addEvent (block == 0 ? juce::MidiMessage::noteOn (channel, 76 - 6 * channel, (juce::uint8) 80)
                                          : juce::MidiMessage::noteOff (channel, 76 - 6 * channel), 7);
        audio.clear();
        plugin.processBlock (audio, midi);
        silent = silent && audio.getMagnitude (0, 512) <= 0.0f;
        for (const auto event : midi)
        {
            const auto m = event.getMessage();
            const auto same = m.getNoteNumber() == 76 - 6 * m.getChannel() && event.samplePosition == wanted;
            ons += m.isNoteOn() && same;
            offs += m.isNoteOff() && same;
        }
        transport.position += 512.0 / 24000.0;
    }
    plugin.releaseResources();
    plugin.setPlayHead (nullptr);
    return ons == 5 && offs == 5 && silent;
}

static juce::MemoryBlock save (juce::AudioPluginInstance& plugin)
{
    juce::MemoryBlock state;
    plugin.getStateInformation (state);
    return state;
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
    const auto check = [&] (bool right, const char* what)
    {
        std::cout << (right ? "ok    " : "FAIL  ") << what << "\n";
        ok = ok && right;
    };
    const auto empty = save (*plugin);
    check (play (*plugin, false), "The MIDI goes through unchanged, without sound");
    check (save (*plugin) == empty, "Nothing is written while the song stands still");
    check (play (*plugin, true), "The MIDI goes through while it writes");
    const auto written = save (*plugin);
    check (written != empty, "The project holds the score");

    const auto second = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    second->setStateInformation (written.getData(), (int) written.getSize());
    check (save (*second) == written, "A second copy opens the same score");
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
