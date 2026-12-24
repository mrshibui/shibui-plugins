// SPDX-License-Identifier: GPL-3.0-only
// Usage: jv1080_editor_host_test <path to .vst3>
//        jv1080_editor_host_test --audio-unit      the installed Audio Unit, in Apple's separate host process as in Logic
//
// Opens a "project" in the finished plug-in, moves its controls as automation does, and checks what a simulated JV-1080
// behind virtual MIDI ports receives. The project names only those virtual ports, so a real synth gets nothing.
#include <juce_audio_utils/juce_audio_utils.h>
#include "SimulatedJv.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreAudioKit/CoreAudioKit.h>

static const char* const portName = "JV-1080 Editor Host Test";
constexpr int cutoffOfTone2 = jv::commonSize + jv::toneSize + 0x51;

static juce::MemoryBlock makeState (const jv::Image& image)
{
    const juce::ValueTree state ("Jv1080Editor", { { "version", 1 }, { "unit", 17 }, { "output", portName }, { "input", portName }, { "live", true },
        { "sendOnOpen", true }, { "part", -1 },
        { "patchData", juce::String::toHexString (image.data(), jv::patchSize, 0) },
        { "performanceData", juce::String::toHexString (image.data() + jv::patchSize, jv::perfSize, 0) } });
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

static int testVst3 (const juce::String& path)
{
    juce::AudioPluginFormatManager formats;
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
    juce::OwnedArray<juce::PluginDescription> found;
    formats.getFormat (0)->findAllTypesForFile (found, path);
    if (found.isEmpty())
        return check (false, "plug-in found");

    juce::String error;
    auto plugin = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    if (plugin == nullptr)
        return check (false, "loads");
    plugin->prepareToPlay (48000.0, 512);
    int failures = check (! found[0]->isInstrument, "loads as an audio effect");

    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
            audio.setSample (c, i, std::sin ((float) (i + c)));
    const juce::AudioBuffer<float> before (audio);
    plugin->processBlock (audio, midi);
    bool same = true;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
            same = same && juce::exactlyEqual (audio.getSample (c, i), before.getSample (c, i));
    failures += check (same, "audio passes unchanged");

    juce::AudioProcessorParameter* cutoff = nullptr;
    int controls = 0, wrongDefaults = 0, silentTones = 0;
    for (auto* p : plugin->getParameters())
    {
        // Bypass and MIDI parameters of the wrapper take part as well; their defaults have to be right too
        if (std::abs (p->getValue() - p->getDefaultValue()) > 0.001f)
        {
            ++wrongDefaults;
            std::cout << "        " << p->getName (64) << " is " << p->getValue() << ", default " << p->getDefaultValue() << std::endl;
        }
        silentTones += p->getName (64).endsWith ("Tone switch") && p->getValue() < 0.5f ? 1 : 0;
        controls += p->getName (64).startsWith ("T") || p->getName (64).startsWith ("EFX") ? 1 : 0;
        if (p->getName (64) == "T2 Cutoff")
            cutoff = p;
    }
    failures += check (wrongDefaults == 0, "a new plug-in has every control at its default");
    failures += check (silentTones == 3, "tones 2 to 4 are off in a new plug-in");
    std::cout << "        " << plugin->getParameters().size() << " parameters" << std::endl;
    if (cutoff == nullptr || controls < 500)
        return failures + check (false, "the host sees the controls");

    SimulatedJv synth (portName, jv::performanceMode);
    if (! synth.isConnected)
    {
        std::cout << "skipped: this machine has no virtual MIDI ports" << std::endl;
        return failures;
    }
    const auto sound = SimulatedJv::sound (77);
    const auto state = wrapForVst3 (*plugin, makeState (sound));
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    failures += check (waitFor (8.0, [&] { return samePatch (synth.image(), sound); }), "sound sent when the project opens");
    failures += check (juce::roundToInt (cutoff->getValue() * 127.0f) == sound[cutoffOfTone2], "the host sees the value from the project");
    waitFor (0.8, [] { return false; });

    // Automation reaches a VST3 with the audio
    const auto start = synth.count();
    for (int i = 0; i <= 100; ++i)
    {
        cutoff->setValue ((float) i / 127.0f);
        plugin->processBlock (audio, midi);
        waitFor (0.01, [] { return false; });
    }
    failures += check (waitFor (1.0, [&] { return synth.image()[cutoffOfTone2] == 100; }), "automation reaches the synth");
    std::cout << "        " << synth.count() - start << " messages for 100 steps" << std::endl;

    juce::MemoryBlock saved;
    plugin->getStateInformation (saved);
    plugin.reset();
    synth.put (-1, 0, jv::numBlocks, jv::initialImage());
    plugin = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    plugin->setStateInformation (saved.getData(), (int) saved.getSize());
    auto expected = sound;
    expected[cutoffOfTone2] = 100;
    failures += check (waitFor (8.0, [&] { return samePatch (synth.image(), expected); }), "the saved project brings back the automated sound");
    failures += check (synth.isClean(), "no damaged messages, USER memory untouched");
    return failures;
}

static int testAudioUnit()
{
    SimulatedJv synth (portName, jv::performanceMode);
    if (! synth.isConnected)
        return check (false, "virtual MIDI ports");

    AudioComponentDescription description { 'aumi', 'JvEd', 'Shbu', 0, 0 };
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

    int wrongDefaults = 0, silentTones = 0;
    for (AUParameter* p in unit.AUAudioUnit.parameterTree.allParameters)
    {
        AudioUnitParameterInfo info {};
        UInt32 size = sizeof (info);
        AudioUnitParameterValue value = -1.0f;
        const auto id = (AudioUnitParameterID) p.address;
        const auto known = AudioUnitGetProperty (unit.audioUnit, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global, id, &info, &size) == noErr
                        && AudioUnitGetParameter (unit.audioUnit, id, kAudioUnitScope_Global, 0, &value) == noErr;
        if (! known || std::abs (value - info.defaultValue) > 0.001f)
        {
            ++wrongDefaults;
            std::cout << "        " << p.displayName.UTF8String << " is " << value << ", default " << info.defaultValue << std::endl;
        }
        silentTones += [p.displayName hasSuffix: @"Tone switch"] && value < 0.5f ? 1 : 0;
    }
    failures += check (wrongDefaults == 0, "a new plug-in has every control at its default");
    failures += check (silentTones == 3, "tones 2 to 4 are off in a new plug-in");

    const auto sound = SimulatedJv::sound (77);
    const auto state = makeState (sound);
    NSMutableDictionary* full = [unit.AUAudioUnit.fullState mutableCopy];
    full[@"jucePluginState"] = [NSData dataWithBytes: state.getData() length: state.getSize()];
    unit.AUAudioUnit.fullState = full;
    failures += check (waitFor (8.0, [&] { return samePatch (synth.image(), sound); }), "sound sent when the project opens");
    waitFor (0.8, [] { return false; });

    AUParameter* cutoff = nil;
    for (AUParameter* p in unit.AUAudioUnit.parameterTree.allParameters)
        if ([p.displayName isEqualToString: @"T2 Cutoff"])
            cutoff = p;
    std::cout << "        " << unit.AUAudioUnit.parameterTree.allParameters.count << " parameters" << std::endl;
    if (cutoff == nil)
        return failures + check (false, "the host sees the controls");
    for (int i = 0; i <= 100; ++i)
    {
        cutoff.value = cutoff.minValue + (cutoff.maxValue - cutoff.minValue) * (float) i / 127.0f;
        waitFor (0.01, [] { return false; });
    }
    failures += check (waitFor (1.0, [&] { return synth.image()[cutoffOfTone2] == 100; }), "automation reaches the synth");
    failures += check (synth.isClean(), "no damaged messages, USER memory untouched");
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
