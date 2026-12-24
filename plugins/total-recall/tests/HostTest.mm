// SPDX-License-Identifier: GPL-3.0-only
// Usage: total_recall_host_test <path to .vst3>
//        total_recall_host_test --audio-unit      the installed Audio Unit, in Apple's separate host process as in Logic
//
// Opens a "project" with a stored sound in the real plug-in, and checks that a simulated synth behind virtual MIDI
// ports receives it. The state names only those virtual ports, so real synths get nothing.
#include <juce_audio_utils/juce_audio_utils.h>
#include "VirtualSynth.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreAudioKit/CoreAudioKit.h>
#include <iostream>

static const char* const portName = "Total Recall Test Synth";

static recall::Sound makeSound()
{
    SimulatedJv other (recall::jv1080::patch, 7);
    recall::Sound sound { recall::SynthType::jv1080, "Warm Pad", "Patch", {} };
    for (const auto& r : recall::jv1080::layout (recall::jv1080::patch))
    {
        sound.blocks.push_back ({ r.address, {} });
        for (std::uint32_t i = 0; i < r.size; ++i)
            sound.blocks.back().data.push_back (other.memory[r.address + i]);
    }
    return sound;
}

static juce::MemoryBlock makeState (const recall::Sound& sound)
{
    juce::ValueTree state ("TotalRecall", { { "version", 1 }, { "synth", "jv1080" }, { "unit", 17 }, { "output", portName },
                                            { "input", portName }, { "sendOnOpen", true } });
    juce::ValueTree stored ("Sound", { { "synth", "jv1080" }, { "name", "Warm Pad" }, { "kind", "Patch" }, { "time", "2026-12-23 12:00" } });
    for (const auto& b : sound.blocks)
        stored.appendChild ({ "Block", { { "address", (int) b.address },
                                         { "data", juce::String::toHexString (b.data.data(), (int) b.data.size(), 0) } } }, nullptr);
    state.appendChild (stored, nullptr);
    juce::MemoryBlock data;
    juce::AudioProcessor::copyXmlToBinary (*state.createXml(), data);
    return data;
}

// A VST3 host in JUCE keeps the plug-in's own state inside its own XML.
static juce::MemoryBlock wrapForVst3 (juce::AudioPluginInstance& plugin, const juce::MemoryBlock& state)
{
    juce::MemoryBlock block;
    plugin.getStateInformation (block);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
    if (xml == nullptr || xml->getChildByName ("IComponent") == nullptr)
        return {};
    auto* component = xml->getChildByName ("IComponent");
    component->deleteAllTextElements();
    component->addTextElement (state.toBase64Encoding());
    juce::AudioProcessor::copyXmlToBinary (*xml, block);
    return block;
}

static juce::String storedState (juce::AudioPluginInstance& plugin)
{
    juce::MemoryBlock block, inner;
    plugin.getStateInformation (block);
    if (const auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize()))
        inner.fromBase64Encoding (xml->getChildElementAllSubText ("IComponent", {}));
    const auto own = juce::AudioProcessor::getXmlFromBinary (inner.getData(), (int) inner.getSize());
    return own != nullptr ? own->toString() : juce::String();
}

static bool waitFor (double seconds, const std::function<bool()>& done)
{
    for (const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end;)
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.05, false);
        if (done())
            return true;
    }
    return false;
}

static int check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "ok      " : "FAILED  ") << what << std::endl;
    return ok ? 0 : 1;
}

static int testVst3 (const juce::String& path)
{
    juce::AudioPluginFormatManager formats;
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
    juce::OwnedArray<juce::PluginDescription> found;
    formats.getFormat (0)->findAllTypesForFile (found, path);
    if (found.isEmpty())
        return check (false, "plug-in found in " + path);

    juce::String error;
    const auto plugin = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    if (plugin == nullptr)
        return check (false, "loads: " + error);
    plugin->prepareToPlay (48000.0, 512);

    int failures = check (! found[0]->isInstrument, "loads as an audio effect");
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < 512; ++i)
        for (int c = 0; c < 2; ++c)
            audio.setSample (c, i, std::sin ((float) (i + c)));
    const juce::AudioBuffer<float> before (audio);
    plugin->processBlock (audio, midi);
    bool same = true;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
            same = same && juce::exactlyEqual (audio.getSample (c, i), before.getSample (c, i));
    failures += check (same, "audio passes unchanged");

    // This program exports JUCE's symbols, as some hosts do. A plug-in that shares them crashes when a project lacks settings.
    juce::MemoryBlock withoutSettings;
    juce::AudioProcessor::copyXmlToBinary (*juce::ValueTree ("TotalRecall").createXml(), withoutSettings);
    const auto incomplete = wrapForVst3 (*plugin, withoutSettings);
    plugin->setStateInformation (incomplete.getData(), (int) incomplete.getSize());
    failures += check (! incomplete.isEmpty(), "a project without settings loads");

    // The project opens before the synth is there: the plug-in waits for it.
    const auto sound = makeSound();
    const auto state = wrapForVst3 (*plugin, makeState (sound));
    failures += check (! state.isEmpty(), "state has the expected form");
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    waitFor (3.0, [] { return false; });

    SimulatedJv jv (recall::jv1080::performance, 42);
    VirtualSynth synth (jv, portName);
    if (! synth.isConnected)
    {
        std::cout << "skipped: this machine has no virtual MIDI ports" << std::endl;
        return failures;
    }
    failures += check (waitFor (15.0, [&] { return synth.whileLocked ([&] { return jv.holds (sound); }); }), "sound sent when the synth appears after the project opened");
    waitFor (1.0, [] { return false; });

    // Loading the same state again, as an undo does, must not send it twice.
    const auto count = [&] { return synth.whileLocked ([&] { return synth.received; }); };
    const auto receivedBefore = count();
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    waitFor (3.0, [] { return false; });
    failures += check (count() == receivedBefore, "same state again sends nothing");

    const auto saved = storedState (*plugin);
    failures += check (saved.contains ("Warm Pad")
                           && saved.contains (juce::String::toHexString (sound.blocks.back().data.data(), (int) sound.blocks.back().data.size(), 0)),
                       "sound is in the saved project");
    return failures;
}

static int testAudioUnit()
{
    SimulatedJv jv (recall::jv1080::performance, 42);
    VirtualSynth synth (jv, portName);
    if (! synth.isConnected)
        return check (false, "virtual MIDI ports");

    AudioComponentDescription description { 'aumi', 'TtRc', 'Shbu', 0, 0 };
    static AVAudioUnit* unit = nil;
    static bool answered = false;
    [AVAudioUnit instantiateWithComponentDescription: description
                                             options: kAudioComponentInstantiation_LoadOutOfProcess
                                   completionHandler: ^(AVAudioUnit* u, NSError* e)
    {
        unit = [u retain];
        if (e != nil) std::cout << e.localizedDescription.UTF8String << std::endl;
        answered = true;
    }];
    waitFor (20.0, [] { return answered; });
    if (unit == nil)
        return check (false, "Audio Unit loads in a separate process");
    int failures = check (! unit.AUAudioUnit.isLoadedInProcess, "Audio Unit runs in a separate process");

    const auto sound = makeSound();
    const auto state = makeState (sound);
    NSMutableDictionary* full = [unit.AUAudioUnit.fullState mutableCopy];
    full[@"jucePluginState"] = [NSData dataWithBytes: state.getData() length: state.getSize()];
    unit.AUAudioUnit.fullState = full;
    failures += check (waitFor (15.0, [&] { return synth.whileLocked ([&] { return jv.holds (sound); }); }), "sound sent from the separate process");
    return failures;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    @autoreleasepool
    {
        const juce::String argument (argc > 1 ? argv[1] : "");
        const auto failures = argument == "--audio-unit" ? testAudioUnit() : testVst3 (argument);
        std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
        return failures;
    }
}
