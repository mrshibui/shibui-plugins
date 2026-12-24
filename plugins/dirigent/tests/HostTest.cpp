// SPDX-License-Identifier: GPL-3.0-only
// Usage: dirigent_host_test <path to .vst3, or an "AudioUnit:..." identifier>
// Loads the finished plug-in the way a host does, and reads its arc from another process.
#include <juce_audio_utils/juce_audio_utils.h>
#include "Stand.h"
#include <iostream>

static int listen()
{
    conductor::Stand stand;
    conductor::Score score;
    if (! stand.open() || ! stand.read (0, conductor::Stand::currentTime(), score))
        return 1;
    // The preset ARCH: 64 bars of 4 beats, with the top at 65%.
    return score.conducting && std::abs (score.arc.at (0.65 * 256.0) - 1.0) < 0.001 && std::abs (score.arc.at (256.0) - 0.15) < 0.001 ? 0 : 1;
}

static bool canOthersRead()
{
    juce::ChildProcess other;
    return other.start (juce::StringArray { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(), "--listen" })
        && other.waitForProcessToFinish (10000) && other.getExitCode() == 0;
}

static int run (const juce::String& name)
{
    juce::AudioPluginFormatManager formats;
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
   #if JUCE_MAC
    formats.addFormat (std::make_unique<juce::AudioUnitPluginFormat>());
   #endif
    juce::OwnedArray<juce::PluginDescription> found;
    for (auto* format : formats.getFormats())
        if (format->fileMightContainThisPluginType (name))
            format->findAllTypesForFile (found, name);
    juce::String error = "not found";
    auto plugin = found.isEmpty() ? nullptr : formats.createPluginInstance (*found[0], 48000.0, 512, error);
    if (plugin == nullptr)
    {
        std::cout << "Could not load " << name << ": " << error << "\n";
        return 1;
    }

    auto failures = 0;
    const auto check = [&failures] (bool passed, const juce::String& what)
    {
        std::cout << (passed ? "ok      " : "FAILED  ") << what << std::endl;
        failures += ! passed;
    };
    plugin->prepareToPlay (48000.0, 512);
    juce::Random random (1);
    auto same = true;
    for (int block = 0; block < 100; ++block)
    {
        juce::AudioBuffer<float> audio (2, 512);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                audio.setSample (c, i, random.nextFloat() * 2.0f - 1.0f);
        const juce::AudioBuffer<float> before (audio);
        juce::MidiBuffer midi;
        plugin->processBlock (audio, midi);
        same = same && audio == before;
    }
    check (same && plugin->getLatencySamples() == 0, "The audio passes unchanged and without delay");
    check (canOthersRead(), "Another process reads the arc");

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    plugin = nullptr;
    check (! canOthersRead(), "Closing Dirigent clears the music stand");
    plugin = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    if (plugin != nullptr)
        plugin->setStateInformation (state.getData(), (int) state.getSize());
    check (plugin != nullptr && canOthersRead(), "Opening the project brings the arc back");
    return failures;
}

int main (int argc, char* argv[])
{
    if (argc == 2 && juce::String (argv[1]) == "--listen")
        return listen();
    juce::ScopedJuceInitialiser_GUI gui;
    const auto result = argc < 2 ? 2 : run (juce::String::fromUTF8 (argv[1]));
    std::cout << (result == 0 ? "PASS" : "FAIL") << std::endl;
    return result != 0;
}
