// SPDX-License-Identifier: GPL-3.0-only
// Usage: morph_host_test <path to .vst3>
//        morph_host_test --audio-unit    the installed Audio Unit, in Apple's separate host process as in Logic
//
// Opens a "project" in the real plug-in and checks what a simulated JV-1080 behind virtual MIDI ports receives. The
// project names only that virtual port, so a real synth gets nothing.
#include <juce_audio_utils/juce_audio_utils.h>
#include "TestSounds.h"
#include "VirtualSynth.h"

#ifdef __OBJC__
 #import <AVFoundation/AVFoundation.h>
#endif
#include <iostream>

static const char* const portName = "Morph Host Test";

static bool waitFor (double seconds, const std::function<bool()>& done)
{
    for (const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0; juce::Time::getMillisecondCounterHiRes() < end;)
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.01, false);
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

static const auto soundA = sounds::jvPatch (51, 0b0011), soundB = sounds::jvPatch (52, 0b0111);
static const auto plan = morph::jv::makePlan (soundA, soundB, false);

static std::uint32_t addressOf (int block)
{
    return recall::jv1080::address (3, 0, 0, 0) + (block == 0 ? 0u : recall::jv1080::address (0, 0, 0x10 + 2 * (std::uint32_t) (block - 1), 0));
}

static juce::MemoryBlock makeProject (double position, bool followsSong)
{
    juce::ValueTree state ("Morph", { { "version", 1 }, { "synth", "jv1080" }, { "output", portName }, { "input", portName }, { "sendOnOpen", true },
                                      { "bars", 1 }, { "smooth", false }, { "position", position }, { "followsSong", followsSong } });
    for (const auto& [side, patch] : { std::pair ("A", &soundA), { "B", &soundB } })
    {
        juce::ValueTree sound ("Sound", { { "side", side }, { "synth", "jv1080" }, { "name", side }, { "kind", "Patch" } });
        const std::uint8_t mode = recall::jv1080::patch;
        sound.appendChild ({ "Block", { { "address", 0 }, { "data", juce::String::toHexString (&mode, 1, 0) } } }, nullptr);
        for (int b = 0; b < 5; ++b)
            sound.appendChild ({ "Block", { { "address", (int) addressOf (b) },
                                            { "data", juce::String::toHexString (patch->data() + morph::jv::blockStart (b), morph::jv::blockSize (b), 0) } } }, nullptr);
        state.appendChild (sound, nullptr);
    }
    juce::MemoryBlock data;
    juce::AudioProcessor::copyXmlToBinary (*state.createXml(), data);
    return data;
}

struct Bench
{
    SimulatedJv jv { recall::jv1080::patch };
    VirtualSynth synth { jv, portName };

    bool plays (double p)
    {
        return synth.whileLocked ([&]
        {
            const auto wanted = plan.at (p);
            for (int b = 0; b < 5; ++b)
                for (int i = 0; i < morph::jv::blockSize (b); ++i)
                    if (jv.memory[addressOf (b) + (std::uint32_t) i] != wanted[(std::size_t) (morph::jv::blockStart (b) + i)])
                        return false;
            return true;
        });
    }
};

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
    const auto play = [&] (double beats)   // in about real time
    {
        song.playing = true;
        const auto start = juce::Time::getMillisecondCounterHiRes();
        for (double done = 0.0; done < beats; done += 512.0 / 24000.0, song.beat += 512.0 / 24000.0)
        {
            plugin->processBlock (audio, midi);
            waitFor ((start + done * 500.0 - juce::Time::getMillisecondCounterHiRes()) / 1000.0, [] { return false; });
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

    Bench bench;
    if (! bench.synth.isConnected)
    {
        std::cout << "skipped: this machine has no virtual MIDI ports" << std::endl;
        return failures;
    }

    const auto open = [&] (double position, bool followsSong)
    {
        // A VST3 host in JUCE keeps the plug-in's own state inside its own XML.
        juce::MemoryBlock block;
        plugin->getStateInformation (block);
        const auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
        auto* component = xml != nullptr ? xml->getChildByName ("IComponent") : nullptr;
        if (component == nullptr)
            return false;
        component->deleteAllTextElements();
        component->addTextElement (makeProject (position, followsSong).toBase64Encoding());
        juce::AudioProcessor::copyXmlToBinary (*xml, block);
        plugin->setStateInformation (block.getData(), (int) block.getSize());
        return true;
    };
    failures += check (open (0.25, false), "state has the expected form");
    failures += check (waitFor (8.0, [&] { return bench.plays (0.25); }), "the morph at 25 % is sent when the project opens");

    juce::AudioProcessorParameter *morph = nullptr, *go = nullptr;
    for (auto* p : plugin->getParameters())
    {
        if (p->getName (50) == "Morph") morph = p;
        if (p->getName (50) == "Go")    go = p;
    }
    if (morph == nullptr || go == nullptr)
        return failures + check (false, "parameters for automation");
    failures += check (std::abs (morph->getValue() - 0.25f) < 0.001f, "the parameter shows the position of the project");

    for (int i = 0; i <= 100; ++i)
    {
        morph->setValueNotifyingHost ((float) i / 100.0f);
        plugin->processBlock (audio, midi);
        waitFor (0.005, [] { return false; });
    }
    failures += check (waitFor (4.0, [&] { return bench.plays (1.0); }), "automation of Morph arrives at B");

    song.beat = 2.0;
    go->setValueNotifyingHost (1.0f);
    play (1.8);
    failures += check (bench.plays (1.0), "Go waits for the next bar");
    play (4.4);
    failures += check (waitFor (2.0, [&] { return bench.plays (0.0); }), "Go takes one bar to A");
    failures += check (waitFor (1.0, [&] { plugin->processBlock (audio, midi); return morph->getValue() < 0.001f && go->getValue() < 0.5f; }), "the parameters follow");

    song.playing = false;
    failures += check (open (0.0, true) && waitFor (8.0, [&] { return bench.plays (0.0); }), "a project that moves with the song opens");
    song.beat = 0.0;
    play (4.0);
    song.playing = false;
    const auto expected = song.beat - 512.0 / 24000.0;   // the last block that played
    failures += check (waitFor (3.0, [&] { return bench.plays (1.0 - std::abs (1.0 - expected / 4.0)); }), "with the song: at B after one bar");
    failures += check (bench.jv.forbidden == 0 && bench.jv.damaged == 0, "nothing but the current patch is written");
    plugin->setPlayHead (nullptr);
    return failures;
}

#ifdef __OBJC__
static int testAudioUnit()
{
    Bench bench;
    if (! bench.synth.isConnected)
        return check (false, "virtual MIDI ports");

    AudioComponentDescription description { 'aumi', 'Mrph', 'Shbu', 0, 0 };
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

    const auto state = makeProject (0.25, false);
    NSMutableDictionary* full = [unit.AUAudioUnit.fullState mutableCopy];
    full[@"jucePluginState"] = [NSData dataWithBytes: state.getData() length: state.getSize()];
    unit.AUAudioUnit.fullState = full;
    failures += check (waitFor (15.0, [&] { return bench.plays (0.25); }), "the morph at 25 % is sent from the separate process");

    for (AUParameter* p in unit.AUAudioUnit.parameterTree.allParameters)
        if ([p.displayName isEqualToString: @"Morph"])
            p.value = p.maxValue;
    failures += check (waitFor (5.0, [&] { return bench.plays (1.0); }), "automation of Morph arrives at B");
    failures += check (bench.jv.forbidden == 0 && bench.jv.damaged == 0, "nothing but the current patch is written");
    return failures;
}
#endif

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::String argument (argc > 1 ? argv[1] : "");
   #ifdef __OBJC__
    @autoreleasepool
    {
        const auto failures = argument == "--audio-unit" ? testAudioUnit() : testVst3 (argument);
        std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
        return failures;
    }
   #else
    const auto failures = testVst3 (argument);
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures;
   #endif
}
