// SPDX-License-Identifier: GPL-3.0-only
// Usage: pro800_randomizer_host_test <path to .vst3>
//        pro800_randomizer_host_test --audio-unit    the installed Audio Unit, in Apple's separate host process as in Logic
//
// Opens a "project" in the real plug-in and checks what a simulated PRO-800 behind virtual MIDI ports receives. The
// project names only that virtual port, so a real synth gets nothing.
#include <juce_audio_utils/juce_audio_utils.h>
#include "FakePro800.h"
#include "Sound.h"

#import <AVFoundation/AVFoundation.h>
#include <iostream>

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

static juce::String text (const randomizer::Sound& sound)
{
    juce::StringArray parts;
    for (std::size_t i = 0; i < randomizer::numKeys; ++i)
        parts.add (juce::String (randomizer::parameters[i].cc) + "=" + juce::String (sound[i]));
    return parts.joinIntoString (" ");
}

static bool plays (const FakePro800& synth, const randomizer::Sound& sound)
{
    for (std::size_t i = 0; i < randomizer::numKeys; ++i)
        if (synth.value (randomizer::parameters[i].cc) != sound[i])
            return false;
    return true;
}

static const auto currentSound = randomizer::newSound (11, 4), keptSound = randomizer::newSound (12, 1);

static juce::MemoryBlock makeProject (int autoBars)
{
    juce::ValueTree state ("Pro800Randomizer", { { "version", 1 }, { "output", FakePro800::portName }, { "input", FakePro800::portName }, { "channel", 1 },
        { "sendOnOpen", true }, { "autoBars", autoBars }, { "sound", text (currentSound) }, { "label", "New: Pad" } });
    state.appendChild ({ "Find", { { "number", 7 }, { "name", "Bass 7" }, { "sound", text (keptSound) } } }, nullptr);
    juce::MemoryBlock data;
    juce::AudioProcessor::copyXmlToBinary (*state.createXml(), data);
    return data;
}

struct Song final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (playing);
        p.setBpm (120.0);
        p.setTimeSignature (TimeSignature { 4, 4 });
        p.setPpqPosition (beat);
        p.setPpqPositionOfLastBarStart (std::floor (beat / 4.0) * 4.0);
        p.setTimeInSamples ((juce::int64) (beat * 24000.0));
        return p;
    }
    bool playing = false;
    double beat = 0.0;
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

    Song song;
    plugin->setPlayHead (&song);
    plugin->prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    const auto play = [&] (double beats)             // about ten times as fast as real time
    {
        song.playing = true;
        for (const auto end = song.beat + beats; song.beat < end; song.beat += 512.0 / 24000.0)
        {
            plugin->processBlock (audio, midi);
            CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.001, false);
        }
    };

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

    FakePro800 synth;
    if (! synth.isConnected)
    {
        std::cout << "skipped: this machine has no virtual MIDI ports" << std::endl;
        return failures;
    }

    // A VST3 host in JUCE keeps the plug-in's own state inside its own XML.
    juce::MemoryBlock block;
    plugin->getStateInformation (block);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
    auto* component = xml != nullptr ? xml->getChildByName ("IComponent") : nullptr;
    if (component == nullptr)
        return failures + check (false, "state has the expected form");
    component->deleteAllTextElements();
    component->addTextElement (makeProject (2).toBase64Encoding());
    juce::AudioProcessor::copyXmlToBinary (*xml, block);
    plugin->setStateInformation (block.getData(), (int) block.getSize());
    failures += check (waitFor (5.0, [&] { return plays (synth, currentSound); }), "current sound sent when the project opens");

    juce::AudioProcessorParameter *newSound = nullptr, *find = nullptr;
    for (auto* p : plugin->getParameters())
    {
        if (p->getName (50) == "New Sound") newSound = p;
        if (p->getName (50) == "Find")      find = p;
    }
    if (newSound == nullptr || find == nullptr)
        return failures + check (false, "parameters for automation");
    find->setValueNotifyingHost (7.0f / 64.0f);
    plugin->processBlock (audio, midi);
    failures += check (waitFor (3.0, [&] { return plays (synth, keptSound); }), "automation of Find sends find 7");
    newSound->setValueNotifyingHost (1.0f);
    plugin->processBlock (audio, midi);
    failures += check (waitFor (3.0, [&] { return ! plays (synth, keptSound); }), "automation of New Sound sends another sound");
    waitFor (0.5, [] { return false; });

    const auto count = synth.received();
    play (7.9);
    failures += check (synth.received() == count, "Auto waits for two bars");
    play (0.3);
    failures += check (waitFor (2.0, [&] { return synth.received() == count + randomizer::numKeys + 1; }), "Auto sends a new sound after two bars");
    failures += check (synth.unexpected() == 0, "nothing but control changes, and never the volume");
    plugin->setPlayHead (nullptr);
    return failures;
}

static int testAudioUnit()
{
    FakePro800 synth;
    if (! synth.isConnected)
        return check (false, "virtual MIDI ports");

    AudioComponentDescription description { 'aumi', 'P8Rn', 'Shbu', 0, 0 };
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

    const auto state = makeProject (0);
    NSMutableDictionary* full = [unit.AUAudioUnit.fullState mutableCopy];
    full[@"jucePluginState"] = [NSData dataWithBytes: state.getData() length: state.getSize()];
    unit.AUAudioUnit.fullState = full;
    failures += check (waitFor (15.0, [&] { return plays (synth, currentSound); }), "current sound sent from the separate process");

    std::cout << "debug count " << unit.AUAudioUnit.parameterTree.allParameters.count << std::endl;
    for (AUParameter* p in unit.AUAudioUnit.parameterTree.allParameters)
        if ([p.displayName isEqualToString: @"Find"])
            p.value = 7;
            std::cout << "debug " << p.address << " max " << p.maxValue << " value " << p.value << " writable " << !!(p.flags & kAudioUnitParameterFlag_IsWritable) << std::endl;
    failures += check (waitFor (5.0, [&] { return plays (synth, keptSound); }), "automation of Find sends find 7");
    failures += check (synth.unexpected() == 0, "nothing but control changes, and never the volume");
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
