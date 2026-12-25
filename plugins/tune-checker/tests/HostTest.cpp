// SPDX-License-Identifier: GPL-3.0-only
// Usage: tune_checker_host_test <path to .vst3, or an "AudioUnit:..." identifier>. Sends no MIDI.
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>

static int failures = 0;
static void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "ok      " : "FAILED  ") << what << "\n";
    failures += ok ? 0 : 1;
}

static int run (const juce::String& id)
{
    juce::AudioPluginFormatManager formats;
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
    formats.addFormat (std::make_unique<juce::AudioUnitPluginFormat>());
    juce::OwnedArray<juce::PluginDescription> found;
    for (auto* format : formats.getFormats())
        if (format->fileMightContainThisPluginType (id))
            format->findAllTypesForFile (found, id);
    if (found.isEmpty())
        return std::cout << "No plug-in found in " << id << "\n", 1;

    juce::String error;
    const auto load = [&] { return formats.createPluginInstance (*found[0], 48000.0, 512, error); };
    const auto plugin = load();
    if (plugin == nullptr)
        return std::cout << "Could not load: " << error << "\n", 1;
    std::cout << plugin->getPluginDescription().pluginFormatName << " " << plugin->getName() << "\n";

    plugin->prepareToPlay (48000.0, 512);
    check (plugin->getTotalNumInputChannels() == 2 && plugin->getTotalNumOutputChannels() == 2, "stereo in and out");
    check (plugin->getLatencySamples() == 0, "no latency");

    juce::Random random (5);
    juce::AudioBuffer<float> audio (2, 512), before;
    juce::MidiBuffer midi;
    auto same = true;
    for (int block = 0; block < 400; ++block)
    {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                audio.setSample (c, i, random.nextFloat() - 0.5f);
        before.makeCopyOf (audio);
        plugin->processBlock (audio, midi);
        for (int c = 0; c < 2; ++c)
            same = same && std::memcmp (audio.getReadPointer (c), before.getReadPointer (c), 512 * sizeof (float)) == 0;
    }
    check (same, "the sound passes unchanged");

    juce::AudioProcessorParameter* limit = nullptr;
    for (auto* p : plugin->getParameters())
        if (p->getName (100) == "Limit")
            limit = p;
    check (limit != nullptr, "parameter Limit exists");
    if (limit != nullptr)
    {
        limit->setValueNotifyingHost (0.75f);
        plugin->processBlock (audio, midi);
        juce::MemoryBlock state;
        plugin->getStateInformation (state);
        const auto reopened = load();
        reopened->setStateInformation (state.getData(), (int) state.getSize());
        reopened->prepareToPlay (48000.0, 512);
        reopened->processBlock (audio, midi);
        for (auto* p : reopened->getParameters())
            if (p->getName (100) == "Limit")
                check (std::abs (p->getValue() - 0.75f) < 0.02f, "a reopened project has its settings back");
    }

    auto allLoaded = true;
    for (int round = 0; round < 3; ++round)
    {
        juce::OwnedArray<juce::AudioPluginInstance> copies;
        for (int i = 0; i < 12; ++i)
            if (auto copy = load())
            {
                copy->prepareToPlay (48000.0, 512);
                copy->processBlock (audio, midi);
                copies.add (std::move (copy));
            }
            else
                allLoaded = false;
    }
    check (allLoaded, "three times twelve copies open and close");
    plugin->releaseResources();
    return failures == 0 ? 0 : 1;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto result = argc < 2 ? 2 : run (juce::String::fromUTF8 (argv[1]));
    std::cout << (result == 0 ? "PASS" : "FAIL") << std::endl;
    return result;
}
