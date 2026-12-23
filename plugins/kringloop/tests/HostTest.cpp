// SPDX-License-Identifier: GPL-3.0-only
// Usage: kringloop_host_test <path to .vst3, or an "AudioUnit:..." identifier>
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

    // Plays two bars and tells how many notes came on each channel.
    const auto play = [] (juce::AudioPluginInstance& plugin)
    {
        PlayHead head;
        plugin.setPlayHead (&head);
        plugin.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> audio (juce::jmax (2, plugin.getTotalNumOutputChannels()), 512);
        std::map<int, int> ons;
        auto offs = 0;
        const auto block = [&]
        {
            juce::MidiBuffer midi;
            audio.clear();
            plugin.processBlock (audio, midi);
            for (const auto event : midi)
                event.getMessage().isNoteOn() ? ++ons[event.getMessage().getChannel()] : ++offs;
        };
        for (int i = 0; i < 20; ++i) block();
        const auto silent = ons.empty();
        head.playing = true;
        for (int i = 0; i < 375; ++i, head.beat += 512.0 / 24000.0) block();     // 192000 samples = two bars
        head.playing = false;
        for (int i = 0; i < 20; ++i) block();
        plugin.setPlayHead (nullptr);
        plugin.releaseResources();

        juce::String result = silent ? "" : "NOT SILENT ";
        auto total = 0;
        for (const auto& [channel, count] : ons)
        {
            result << "ch" << channel << ":" << (channel == 3 ? juce::String ("hats") : juce::String (count)) << " ";   // the hats have a chance step
            total += count;
        }
        return result + (total == offs ? "closed" : "OPEN NOTES");
    };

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

    const juce::String all ("ch1:8 ch2:4 ch3:hats ch4:12 closed"), kick ("ch1:8 closed");
    expect ("All rings", play (*plugin), all);

    const auto parameter = [] (juce::AudioPluginInstance& p, const juce::String& name)
    {
        for (auto* x : p.getParameters())
            if (x->getName (64) == name)
                return x;
        return (juce::AudioProcessorParameter*) nullptr;
    };
    auto* output = parameter (*plugin, "Output");
    auto* scene = parameter (*plugin, "Scene");
    if (output == nullptr || scene == nullptr)
        return 1;
    output->setValueNotifyingHost (0.25f);        // the second of five choices: ring 1
    expect ("Only ring 1", play (*plugin), kick);

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    const auto second = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    second->setStateInformation (state.getData(), (int) state.getSize());
    expect ("Second copy with the saved state", play (*second), kick);

    scene->setValueNotifyingHost (1.0f);          // scene H has no hits
    expect ("Empty scene", play (*plugin), "closed");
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
