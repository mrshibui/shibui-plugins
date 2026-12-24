// SPDX-License-Identifier: GPL-3.0-only
// Usage: adem_host_test <path to .vst3, or an "AudioUnit:..." identifier>
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>

struct Transport final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (true);
        info.setBpm (60.0);
        info.setTimeInSamples (samples);
        info.setTimeInSeconds ((double) samples / 48000.0);
        info.setPpqPosition ((double) samples / 48000.0);
        return info;
    }
    juce::int64 samples = 0;
};

struct Heard { juce::MidiMessage message; juce::int64 time; };

// One note of four beats, at 60 bpm.
static std::vector<Heard> play (juce::AudioPluginInstance& plugin)
{
    Transport transport;
    plugin.setPlayHead (&transport);
    plugin.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> audio (juce::jmax (2, plugin.getTotalNumOutputChannels()), 512);
    std::vector<Heard> heard;
    for (; transport.samples < 6 * 48000; transport.samples += 512)
    {
        juce::MidiBuffer midi;
        const auto add = [&] (const juce::MidiMessage& message, juce::int64 time)
        {
            if (time >= transport.samples && time < transport.samples + 512)
                midi.addEvent (message, (int) (time - transport.samples));
        };
        add (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 100);
        add (juce::MidiMessage::noteOff (1, 60), 4 * 48000);
        audio.clear();
        plugin.processBlock (audio, midi);
        for (const auto event : midi)
            heard.push_back ({ event.getMessage(), transport.samples + event.samplePosition });
    }
    plugin.setPlayHead (nullptr);
    plugin.releaseResources();
    return heard;
}

static int valueAt (const std::vector<Heard>& heard, int number, double seconds)
{
    auto value = -1;
    for (const auto& h : heard)
        if (h.time <= (juce::int64) (seconds * 48000.0) && h.message.isControllerOfType (number))
            value = h.message.getControllerValue();
    return value;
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

    juce::String error = "not found";
    const auto plugin = found.isEmpty() ? nullptr : formats.createPluginInstance (*found[0], 48000.0, 512, error);
    if (plugin == nullptr)
    {
        std::cout << "Could not load " << args[0] << ": " << error << "\n";
        return 1;
    }
    std::cout << plugin->getPluginDescription().pluginFormatName << " " << plugin->getName()
              << ", MIDI out: " << plugin->producesMidi() << "\n";

    auto failures = 0;
    const auto check = [&failures] (bool passed, const juce::String& what)
    {
        std::cout << (passed ? "ok      " : "FAILED  ") << what << "\n";
        failures += passed ? 0 : 1;
    };
    const auto isNear = [] (int value, int wanted) { return std::abs (value - wanted) <= 2; };

    const auto heard = play (*plugin);
    auto ons = 0, offs = 0;
    for (const auto& h : heard) { ons += h.message.isNoteOn(); offs += h.message.isNoteOff(); }
    check (ons == 1 && offs == 1, "the note passes");
    // Not in the first block: JUCE's Audio Unit host drops the sample position of outgoing MIDI.
    check (isNear (valueAt (heard, 1, 0.02), 35) && isNear (valueAt (heard, 1, 2.0), 95) && isNear (valueAt (heard, 1, 5.5), 35),
           "CC 1 goes " + juce::String (valueAt (heard, 1, 0.02)) + ", " + juce::String (valueAt (heard, 1, 2.0)) + ", " + juce::String (valueAt (heard, 1, 5.5)));
    check (isNear (valueAt (heard, 11, 0.02), 80) && isNear (valueAt (heard, 11, 2.0), 115) && isNear (valueAt (heard, 11, 5.5), 80),
           "CC 11 goes " + juce::String (valueAt (heard, 11, 0.02)) + ", " + juce::String (valueAt (heard, 11, 2.0)) + ", " + juce::String (valueAt (heard, 11, 5.5)));

    for (auto* parameter : plugin->getParameters())
        if (parameter->getName (64) == "Length")
            parameter->setValueNotifyingHost ((2.0f - 0.5f) / 15.5f);
    const auto shorter = play (*plugin);
    check (isNear (valueAt (shorter, 1, 1.0), 95) && isNear (valueAt (shorter, 1, 2.5), 35), "Length 2 is twice as fast");

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    const auto other = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    if (other != nullptr)
        other->setStateInformation (state.getData(), (int) state.getSize());
    check (other != nullptr && isNear (valueAt (play (*other), 1, 1.0), 95), "a saved project plays the same again");
    return failures == 0 ? 0 : 1;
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
