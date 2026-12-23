// SPDX-License-Identifier: GPL-3.0-only
// Usage: canon_host_test <path to .vst3, or an "AudioUnit:..." identifier>
#include <juce_audio_utils/juce_audio_utils.h>
#include <cstring>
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

// Gives every setting in a saved project an unknown name, so that the plug-in reads settings that are not there.
static bool removeNames (juce::MemoryBlock& state)
{
    auto changed = false;
    const auto rename = [&changed] (juce::MemoryBlock& block)
    {
        auto* bytes = static_cast<char*> (block.getData());
        for (std::size_t i = 0; i + 4 <= block.getSize(); ++i)
            if (std::memcmp (bytes + i, " id=", 4) == 0)
            {
                bytes[i + 2] = 'x';
                changed = true;
            }
    };

    if (const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize()))
    {
        for (auto* part : xml->getChildIterator())   // a VST3 host keeps the project as Base64 inside XML
        {
            juce::MemoryBlock inner;
            if (! inner.fromBase64Encoding (part->getAllSubText()))
                continue;
            rename (inner);
            part->deleteAllChildElements();
            part->addTextElement (inner.toBase64Encoding());
        }
        juce::AudioProcessor::copyXmlToBinary (*xml, state);
    }
    else
    {
        rename (state);
    }
    return changed;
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

    // Plays C3 for half a beat at the start and tells which notes came out in the four beats after that.
    const auto play = [] (juce::AudioPluginInstance& plugin)
    {
        PlayHead head;
        plugin.setPlayHead (&head);
        plugin.prepareToPlay (48000.0, 500);          // 48 blocks in a beat
        juce::AudioBuffer<float> audio (juce::jmax (2, plugin.getTotalNumOutputChannels()), 500);
        juce::String heard;
        head.playing = true;
        for (int i = 0; i < 6 * 48; ++i, head.beat += 1.0 / 48.0)
        {
            juce::MidiBuffer midi;
            if (i == 0)  midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            if (i == 24) midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            audio.clear();
            plugin.processBlock (audio, midi);
            for (const auto event : midi)
                if (const auto m = event.getMessage(); m.isNoteOnOrOff())
                    heard << (m.isNoteOn() ? "+" : "-") << m.getNoteNumber() << "/" << m.getChannel()
                          << "@" << juce::String (i / 48.0, 1) << " ";
        }
        plugin.setPlayHead (nullptr);
        plugin.releaseResources();
        return heard.trim();
    };

    juce::String error;
    const auto plugin = formats.createPluginInstance (*found[0], 48000.0, 500, error);
    if (plugin == nullptr)
    {
        std::cout << "Could not load: " << error << "\n";
        return 1;
    }

    // This program exports JUCE's symbols, as some hosts do. A plug-in that shares them crashes here.
    juce::MemoryBlock project;
    plugin->getStateInformation (project);
    auto damaged = project;
    if (! removeNames (damaged))
    {
        std::cout << "Found no settings in the saved project\n";
        return 1;
    }
    plugin->setStateInformation (damaged.getData(), (int) damaged.getSize());
    plugin->setStateInformation (project.getData(), (int) project.getSize());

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

    expect ("Default", play (*plugin), "+60/1@0.0 -60/1@0.5 +72/1@4.0 -72/1@4.5");
    set ("Channels", 1.0f);
    expect ("A channel per voice", play (*plugin), "+60/1@0.0 -60/1@0.5 +72/2@4.0 -72/2@4.5");
    set ("Channels", 0.0f);
    set ("Plays", 0.5f);                          // the third of five choices: voice 2
    expect ("Only voice 2", play (*plugin), "+72/1@4.0 -72/1@4.5");

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    const auto second = formats.createPluginInstance (*found[0], 48000.0, 500, error);
    second->setStateInformation (state.getData(), (int) state.getSize());
    expect ("Second copy with the saved state", play (*second), "+72/1@4.0 -72/1@4.5");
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
