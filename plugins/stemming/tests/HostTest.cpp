// SPDX-License-Identifier: GPL-3.0-only
// Usage: stemming_host_test <path to .vst3, or an "AudioUnit:..." identifier>
#include <juce_audio_utils/juce_audio_utils.h>
#include <libMTSClient.h>
#include <iostream>
#include "Listener.h"
#include "Tuning.h"

static void set (juce::AudioPluginInstance& plugin, const juce::String& name, float value)
{
    for (auto* parameter : plugin.getParameters())
        if (parameter->getName (64) == name)
            return parameter->setValueNotifyingHost (value);
    std::cout << "No parameter " << name << "\n";
    std::exit (1);
}

// Plays the notes together and tells how far each is from equal temperament, in cents.
static juce::String play (juce::AudioPluginInstance& plugin, std::initializer_list<int> keys)
{
    plugin.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> audio (juce::jmax (2, plugin.getTotalNumOutputChannels()), 512);
    Listener listener;
    auto silent = true;
    const auto run = [&] (juce::MidiBuffer midi)
    {
        audio.clear();
        plugin.processBlock (audio, midi);
        silent = silent && audio.getMagnitude (0, 512) <= 0.0f;
        for (const auto event : midi)
            listener.hear (event.data, event.numBytes);
    };
    juce::MidiBuffer on, off;
    for (const auto key : keys)
    {
        on.addEvent (juce::MidiMessage::noteOn (1, key, (juce::uint8) 80), 100);
        off.addEvent (juce::MidiMessage::noteOff (1, key), 100);
    }
    run ({});
    run (on);
    juce::StringArray heard;
    for (const auto& note : listener.notes)
        heard.add (juce::String (note.key) + ":" + juce::String (juce::roundToInt ((listener.pitchOf (note) - note.key) * 100.0)));
    run (off);
    run ({});
    plugin.releaseResources();
    return heard.joinIntoString (" ") + (listener.notes.empty() ? "" : " OPEN NOTES") + (silent ? "" : " NOT SILENT");
}

static void wait (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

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
    auto plugin = formats.createPluginInstance (*found[0], 48000.0, 512, error);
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

    expect ("One line, meantone", play (*plugin, { 61 }), "61:-14");
    set (*plugin, "Method", 0.5f);
    // MPE has steps of 0.6 cents, so this can be a cent away from the exact 10.3, -3.4, 6.8 and -13.7.
    const juce::String chord ("48:11 60:11 64:-4 67:7 61:-13");
    expect ("Chords, meantone", play (*plugin, { 48, 60, 64, 67, 61 }), chord);

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    auto second = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    second->setStateInformation (state.getData(), (int) state.getSize());
    expect ("Second copy with the saved state", play (*second, { 48, 60, 64, 67, 61 }), chord);

    // A real MTS-ESP instrument, when the MTS-ESP library is installed on this computer.
    set (*plugin, "Method", 1.0f);
    wait (300);
    auto* client = MTS_RegisterClient();
    if (! MTS_HasMaster (client))
        std::cout << "MTS-ESP: not installed here, so not tested\n";
    else
    {
        const auto tuning = [client]
        {
            juce::StringArray heard { MTS_GetScaleName (client) };
            for (const char key : { 60, 64, 67, 61, 69 })
                heard.add (juce::String (juce::roundToInt (MTS_RetuningInSemitones (client, key, 0) * 100.0)));
            return heard.joinIntoString (" ");
        };
        expect ("MTS-ESP, meantone", tuning(), "MEANTONE 1/4 10 -3 7 -14 0");
        expect ("The notes go through unchanged", play (*plugin, { 60, 64 }), "60:0 64:0");
        set (*plugin, "Tuning", 0.0f);
        wait (300);
        expect ("MTS-ESP, equal", tuning(), "EQUAL 0 0 0 0 0");

        set (*plugin, "Tuning", 1.0f / 11.0f);
        set (*second, "Method", 1.0f);
        wait (300);
        expect ("A second copy does not interfere", tuning(), "PYTHAGOREAN -6 2 -4 8 0");
        plugin.reset();
        wait (300);
        expect ("It takes over when the first is gone", tuning(), "MEANTONE 1/4 10 -3 7 -14 0");
        second.reset();
        wait (100);
        expect ("Without the plug-in", MTS_HasMaster (client) ? "still a master" : "no master", "no master");
    }
    MTS_DeregisterClient (client);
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
