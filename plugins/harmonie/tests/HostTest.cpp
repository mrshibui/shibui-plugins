// SPDX-License-Identifier: GPL-3.0-only
// Usage: harmonie_host_test <path to .vst3, or an "AudioUnit:..." identifier>
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
#include <set>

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

// C, F sharp, G and C, one second each.
static std::vector<Heard> play (juce::AudioPluginInstance& plugin)
{
    Transport transport;
    plugin.setPlayHead (&transport);
    plugin.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> audio (juce::jmax (2, plugin.getTotalNumOutputChannels()), 512);
    std::vector<Heard> heard;
    const int melody[] { 72, 78, 79, 72 };
    for (; transport.samples < 6 * 48000; transport.samples += 512)
    {
        juce::MidiBuffer midi;
        const auto add = [&] (const juce::MidiMessage& message, juce::int64 time)
        {
            if (time >= transport.samples && time < transport.samples + 512)
                midi.addEvent (message, (int) (time - transport.samples));
        };
        for (int i = 0; i < 4; ++i)
        {
            add (juce::MidiMessage::noteOn (1, melody[i], (juce::uint8) 100), i * 48000 + 100);
            add (juce::MidiMessage::noteOff (1, melody[i]), (i + 1) * 48000 - 2000);
        }
        audio.clear();
        plugin.processBlock (audio, midi);
        for (const auto event : midi)
            heard.push_back ({ event.getMessage(), transport.samples + event.samplePosition });
    }
    plugin.setPlayHead (nullptr);
    plugin.releaseResources();
    return heard;
}

// The notes that sound, from low to high, such as "C E G".
static juce::String notesAt (const std::vector<Heard>& heard, double seconds)
{
    std::set<int> notes;
    for (const auto& h : heard)
        if (h.time <= (juce::int64) (seconds * 48000.0))
        {
            if (h.message.isNoteOn()) notes.insert (h.message.getNoteNumber());
            if (h.message.isNoteOff()) notes.erase (h.message.getNoteNumber());
        }
    juce::StringArray names;
    for (const auto note : notes)
        names.add (juce::MidiMessage::getMidiNoteName (note, true, false, 3));
    return names.joinIntoString (" ");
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

    const auto heard = play (*plugin);
    auto ons = 0, offs = 0;
    for (const auto& h : heard) { ons += h.message.isNoteOn(); offs += h.message.isNoteOff(); }
    check (ons == 16 && offs == 16, "four notes become sixteen, and all of them end");
    check (notesAt (heard, 0.5).startsWith ("C") && notesAt (heard, 0.5).endsWith ("C") && notesAt (heard, 0.5).contains ("E"),
           "C gets " + notesAt (heard, 0.5));
    check (notesAt (heard, 1.5).startsWith ("D") && notesAt (heard, 2.5).startsWith ("G"),
           "F# and G get " + notesAt (heard, 1.5) + ", " + notesAt (heard, 2.5));
    check (notesAt (heard, 0.98).isEmpty(), "silence between the notes");

    for (auto* parameter : plugin->getParameters())
        if (parameter->getName (64) == "Scale")
            parameter->setValueNotifyingHost (1.0f / 6.0f);
    check (notesAt (play (*plugin), 0.5).contains ("D#"), "in C minor C gets " + notesAt (play (*plugin), 0.5));

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    const auto other = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    if (other != nullptr)
        other->setStateInformation (state.getData(), (int) state.getSize());
    check (other != nullptr && notesAt (play (*other), 0.5) == notesAt (play (*plugin), 0.5), "a saved project plays the same again");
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
