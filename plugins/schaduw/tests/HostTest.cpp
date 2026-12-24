// SPDX-License-Identifier: GPL-3.0-only
// Usage: schaduw_host_test <path to .vst3, or an "AudioUnit:..." identifier>
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>

struct PlayHead final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setBpm (120.0);
        info.setPpqPosition (beat);
        info.setPpqPositionOfLastBarStart (std::floor (beat / 4.0) * 4.0);
        info.setTimeSignature (TimeSignature { 4, 4 });
        info.setTimeInSamples ((juce::int64) (beat * 24000.0));
        info.setTimeInSeconds (beat * 0.5);
        return info;
    }
    bool playing = false;
    double beat = 0.0;
};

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

    // Plays a chord of C4 and E4 and moves the modulation wheel, and tells what came out.
    const auto play = [] (juce::AudioPluginInstance& plugin)
    {
        PlayHead head;
        plugin.setPlayHead (&head);
        plugin.prepareToPlay (48000.0, 480);          // a block is 10 ms
        juce::AudioBuffer<float> audio (juce::jmax (2, plugin.getTotalNumOutputChannels()), 480);
        juce::String heard;
        head.playing = true;
        for (int i = 0; i < 60; ++i, head.beat += 0.02)
        {
            juce::MidiBuffer midi;
            if (i == 5)
                midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, 100), 0);
            for (const auto note : { 72, 76 })
            {
                if (i == 10) midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
                if (i == 30) midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
            }
            audio.clear();
            plugin.processBlock (audio, midi);
            if (audio.getMagnitude (0, 480) > 0.0f)
                heard << "SOUND ";
            for (const auto event : midi)
            {
                const auto m = event.getMessage();
                if (m.isNoteOnOrOff())
                    heard << (m.isNoteOn() ? "+" : "-") << m.getNoteNumber() << "/" << m.getChannel();
                else if (m.isController())
                    heard << "c" << m.getControllerNumber() << "=" << m.getControllerValue() << "/" << m.getChannel();
                else
                    continue;
                heard << "@" << i * 10 << " ";
            }
        }
        plugin.setPlayHead (nullptr);
        plugin.releaseResources();
        return heard.trim();
    };

    juce::String error;
    const auto plugin = formats.createPluginInstance (*found[0], 48000.0, 480, error);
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
    const auto set = [&] (const juce::String& name, float value)
    {
        for (auto* p : plugin->getParameters())
            if (p->getName (64) == name)
                return p->setValueNotifyingHost (value);
        std::cout << "No parameter " << name << "\n";
        ok = false;
    };

    expect ("Default", play (*plugin), "c1=70/1@70 +76/1@120 -76/1@320");
    set ("Plays", 1.0f);
    set ("Shadow Channel", 2.0f / 16.0f);
    const juce::String both = "c1=100/1@50 c1=70/2@70 +72/1@100 +76/1@100 +76/2@120 -72/1@300 -76/1@300 -76/2@320";
    expect ("Melody and shadow", play (*plugin), both);

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    const auto second = formats.createPluginInstance (*found[0], 48000.0, 480, error);
    second->setStateInformation (state.getData(), (int) state.getSize());
    expect ("Second copy with the saved state", play (*second), both);
    set ("Shadow", 0.0f);
    expect ("Shadow off", play (*plugin), "c1=100/1@50 +72/1@100 +76/1@100 -72/1@300 -76/1@300");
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
