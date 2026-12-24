// SPDX-License-Identifier: GPL-3.0-only
// Usage: pro800_editor_host_test <path to .vst3>
//        pro800_editor_host_test --audio-unit    the installed Audio Unit, in Apple's separate host process as in Logic
//
// Opens a "project" in the finished plug-in, moves a control as automation does, and checks what a simulated PRO-800
// behind virtual MIDI ports receives. The project names only those ports, so a real synth gets nothing.
#include <juce_audio_utils/juce_audio_utils.h>
#include "Sound.h"
#include "VirtualSynth.h"

#import <AVFoundation/AVFoundation.h>
#include <iostream>

static const char* const portName = "Pro-800 Editor Host Test";

static bool waitFor (double seconds, const std::function<bool()>& done)
{
    for (const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end;)
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.02, false);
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

struct Rig
{
    SimulatedPro pro;
    VirtualSynth synth { pro, portName };

    Rig()
    {
        pro.presets[143] = SimulatedPro::preset ("Brass", 1);
        pro.select (10);
    }
    juce::MemoryBlock project()
    {
        const juce::ValueTree state ("Pro800Editor", { { "version", 1 }, { "output", portName }, { "input", portName }, { "channel", 1 }, { "live", true },
            { "sendOnOpen", true }, { "follow", true }, { "name", "Brass" }, { "preset", 143 },
            { "presetData", juce::String::toHexString (pro.presets[143].data(), (int) pro.presets[143].size(), 0) } });
        juce::MemoryBlock data;
        juce::AudioProcessor::copyXmlToBinary (*state.createXml(), data);
        return data;
    }
    bool isRecalled()  { return synth.whileLocked ([this] { return pro.loaded == 143 && pro.controllers.empty(); }); }
    int cc (int n)     { return synth.whileLocked ([this, n] { return pro.controllers.contains (n) ? pro.controllers[n] : -1; }); }
    int forbidden()    { return synth.whileLocked ([this] { return pro.forbidden; }); }
};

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
    int failures = check (! found[0]->isInstrument, "loads as an audio effect");

    plugin->prepareToPlay (48000.0, 512);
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

    juce::AudioProcessorParameter* cutoff = nullptr;
    int count = 0;
    for (auto* p : plugin->getParameters())
    {
        if (p->getName (50) == "Filter Cutoff") cutoff = p;
        for (const auto& c : p8::controls)
            count += p->getName (50) == c.name;
    }
    failures += check (cutoff != nullptr && count == p8::numControls, "every control is a parameter");

    Rig rig;
    if (! rig.synth.isConnected)
    {
        std::cout << "skipped: this machine has no virtual MIDI ports" << std::endl;
        return failures;
    }

    // A VST3 host in JUCE keeps the plug-in's own state inside its own XML.
    juce::MemoryBlock block;
    plugin->getStateInformation (block);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
    auto* component = xml != nullptr ? xml->getChildByName ("IComponent") : nullptr;
    if (component == nullptr || cutoff == nullptr)
        return failures + check (false, "state has the expected form");
    component->deleteAllTextElements();
    component->addTextElement (rig.project().toBase64Encoding());
    juce::AudioProcessor::copyXmlToBinary (*xml, block);
    plugin->setStateInformation (block.getData(), (int) block.getSize());
    failures += check (waitFor (15.0, [&] { return rig.isRecalled(); }), "the preset comes back when the project opens");

    for (int i = 0; i <= 100; ++i)
    {
        cutoff->setValueNotifyingHost ((float) i / 127.0f);
        plugin->processBlock (audio, midi);
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.003, false);
    }
    failures += check (waitFor (5.0, [&] { return rig.cc (15) == 100; }), "automation of the cutoff arrives");
    failures += check (rig.forbidden() == 0, "nothing written to preset memory");
    return failures;
}

static int testAudioUnit()
{
    Rig rig;
    if (! rig.synth.isConnected)
        return check (false, "virtual MIDI ports");

    AudioComponentDescription description { 'aumi', 'P8Ed', 'Shbu', 0, 0 };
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

    const auto state = rig.project();
    NSMutableDictionary* full = [unit.AUAudioUnit.fullState mutableCopy];
    full[@"jucePluginState"] = [NSData dataWithBytes: state.getData() length: state.getSize()];
    unit.AUAudioUnit.fullState = full;
    failures += check (waitFor (15.0, [&] { return rig.isRecalled(); }), "the preset comes back from the separate process");

    for (AUParameter* p in unit.AUAudioUnit.parameterTree.allParameters)
        if ([p.displayName isEqualToString: @"Filter Cutoff"])
            p.value = p.maxValue * 100.0f / 127.0f;   // whatever range the Audio Unit reports
    failures += check (waitFor (5.0, [&] { return rig.cc (15) == 100; }), "automation of the cutoff arrives");
    failures += check (rig.forbidden() == 0, "nothing written to preset memory");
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
