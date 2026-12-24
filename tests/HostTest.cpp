// SPDX-License-Identifier: GPL-3.0-only
// Usage: loop_guard_host_test <path to .vst3, or an "AudioUnit:..." identifier>
#include <juce_audio_utils/juce_audio_utils.h>
#include <cstring>
#include <iostream>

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
    formats.addFormat (std::make_unique<juce::AudioUnitPluginFormat>());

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
    std::cout << plugin->getPluginDescription().pluginFormatName << " " << plugin->getName()
              << ", MIDI out: " << plugin->producesMidi() << "\n";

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

    plugin->prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> audio (juce::jmax (2, plugin->getTotalNumOutputChannels()), 512);
    juce::StringArray heard;
    // JUCE's Audio Unit host drops the sample position of outgoing MIDI, so only the VST3 is checked on timing.
    const auto hasPositions = plugin->getPluginDescription().pluginFormatName != "AudioUnit";
    const auto at = [hasPositions] (int position) { return hasPositions ? " @" + juce::String (position) : juce::String(); };

    const auto play = [&] (std::initializer_list<std::pair<juce::MidiMessage, int>> events)
    {
        juce::MidiBuffer midi;
        for (const auto& [message, position] : events)
            midi.addEvent (message, position);
        audio.clear();
        plugin->processBlock (audio, midi);
        for (const auto event : midi)
            heard.add (juce::String (event.getMessage().isNoteOn() ? "on " : event.getMessage().isNoteOff() ? "off " : "other ")
                       + juce::String (event.getMessage().getNoteNumber()) + at (event.samplePosition));
    };

    // Default window: 10 ms, which is 480 samples.
    play ({ { juce::MidiMessage::noteOn (1, 60, 0.8f), 10 }, { juce::MidiMessage::noteOn (1, 60, 0.8f), 200 },
            { juce::MidiMessage::noteOn (1, 64, 0.8f), 210 } });
    play ({ { juce::MidiMessage::noteOn (1, 64, 0.8f), 100 } });                 // doubled across a block border
    for (int i = 0; i < 20; ++i) play ({});
    play ({ { juce::MidiMessage::noteOff (1, 60), 5 }, { juce::MidiMessage::noteOff (1, 60), 100 } });
    play ({ { juce::MidiMessage::noteOn (1, 60, 0.8f), 0 } });
    for (int i = 0; i < 20; ++i) play ({});
    // The way Ableton Live delivers a doubled note: the second Note On is preceded by a Note Off.
    play ({ { juce::MidiMessage::noteOn (1, 67, 0.8f), 0 }, { juce::MidiMessage::noteOff (1, 67), 240 },
            { juce::MidiMessage::noteOn (1, 67, 0.8f), 240 } });
    for (int i = 0; i < 20; ++i) play ({});
    play ({ { juce::MidiMessage::noteOff (1, 67), 7 } });

    const juce::StringArray expected { "on 60" + at (10), "on 64" + at (210), "off 60" + at (5), "on 60" + at (0),
                                       "on 67" + at (0), "off 67" + at (7) };
    std::cout << "Heard:    " << heard.joinIntoString (", ") << "\nExpected: " << expected.joinIntoString (", ") << "\n";
    plugin->releaseResources();
    return heard == expected ? 0 : 1;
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
