// SPDX-License-Identifier: GPL-3.0-only
// Usage: tape_loop_host_test <path to .vst3, or an "AudioUnit:..." identifier>
#include <juce_audio_utils/juce_audio_utils.h>
#include <cstring>
#include <iostream>

struct Transport final : juce::AudioPlayHead
{
    bool playing = true;
    double bpm = 120.0;
    int numerator = 4;
    juce::int64 position = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setTimeInSamples (position);
        info.setTimeInSeconds ((double) position / 48000.0);
        info.setBpm (bpm);
        info.setTimeSignature (TimeSignature { numerator, 4 });
        info.setPpqPosition ((double) position / 48000.0 * bpm / 60.0);
        return info;
    }
};

static int failures = 0;
static void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "ok      " : "FAILED  ") << what << "\n";
    failures += ok ? 0 : 1;
}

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

static int run (const juce::String& id)
{
    juce::AudioPluginFormatManager formats;
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
   #if JUCE_MAC
    formats.addFormat (std::make_unique<juce::AudioUnitPluginFormat>());
   #endif
    juce::OwnedArray<juce::PluginDescription> found;
    for (auto* format : formats.getFormats())
        if (format->fileMightContainThisPluginType (id))
            format->findAllTypesForFile (found, id);
    if (found.isEmpty())
    {
        std::cout << "No plug-in found in " << id << "\n";
        return 1;
    }

    juce::String error;
    const auto plugin = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    if (plugin == nullptr)
    {
        std::cout << "Could not load: " << error << "\n";
        return 1;
    }
    std::cout << plugin->getPluginDescription().pluginFormatName << " " << plugin->getName() << "\n";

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

    Transport transport;
    plugin->setPlayHead (&transport);
    plugin->prepareToPlay (48000.0, 512);
    check (plugin->getTotalNumInputChannels() == 2 && plugin->getTotalNumOutputChannels() == 2, "stereo in and out");
    check (plugin->getLatencySamples() == 0, "no latency");

    const auto set = [&] (const juce::String& name, float value)
    {
        for (auto* p : plugin->getParameters())
            if (p->getName (100) == name)
                return p->setValueNotifyingHost (value);
        check (false, "parameter " + name + " exists");
    };

    // Sends a sine for a while, then silence; returns the level of every half second in dB, left and right added.
    double phase = 0.0;
    const auto play = [&] (double soundSeconds, double totalSeconds, float level = 0.25f)
    {
        juce::AudioBuffer<float> audio (2, 480);
        std::vector<double> halves ((size_t) (totalSeconds * 2.0), 0.0);
        for (int b = 0; b < (int) (totalSeconds * 100.0); ++b)
        {
            for (int i = 0; i < 480; ++i)
            {
                const auto on = b < (int) (soundSeconds * 100.0);
                phase = on ? std::fmod (phase + juce::MathConstants<double>::twoPi * 440.0 / 48000.0, juce::MathConstants<double>::twoPi) : 0.0;
                const auto x = on ? level * (float) std::sin (phase) : 0.0f;
                audio.setSample (0, i, x);
                audio.setSample (1, i, x);
            }
            juce::MidiBuffer midi;
            plugin->processBlock (audio, midi);
            transport.position += 480;
            if (const auto half = (size_t) (b / 50); half < halves.size())
                halves[half] += juce::square (audio.getRMSLevel (0, 0, 480)) + juce::square (audio.getRMSLevel (1, 0, 480));
        }
        for (auto& h : halves)
            h = juce::Decibels::gainToDecibels (std::sqrt (h / 50.0), -200.0);
        return halves;
    };

    for (const auto* name : { "Dulling", "Dropouts", "Wobble", "Hiss", "Drive" })
        set (name, 0.0f);
    set ("Mix", 1.0f);
    // The loop follows the tempo: 2 bars of 4/4 at 120 BPM are 4 seconds.
    const auto four = play (0.5, 6.0);
    check (four[0] < -150.0 && four[7] < -150.0, "tape only: silent until the loop comes round");
    check (four[8] > -20.0, "back after 4 seconds at 120 BPM: " + juce::String (four[8], 1) + " dB");
    transport.playing = false;
    check (play (0.0, 3.0)[5] < -150.0, "Stop wipes the tape");
    // An instrument that sounds on for 3 seconds after Stop, in a host that goes on processing.
    set ("Hiss", 0.25f);
    transport.playing = true;
    play (2.0, 2.0);
    transport.playing = false;
    const auto stopped = play (3.0, 12.0);
    check (*std::max_element (stopped.begin() + 5, stopped.end()) < -150.0, "no hiss after Stop while an instrument rings out");
    set ("Hiss", 0.0f);
    transport.playing = true;
    transport.bpm = 60.0;
    transport.numerator = 3;
    const auto six = play (0.5, 8.0);
    check (six[8] < -150.0 && six[12] > -20.0, "back after 6 seconds in 3/4 at 60 BPM");
    transport.bpm = 120.0;
    transport.numerator = 4;

    set ("Sync", 0.0f);
    set ("Loop seconds", 0.0f);
    set ("Repeats", 1.0f);
    set ("Ends after", 0.0f);
    play (0.0, 8.0);
    for (const auto* name : { "Dropouts", "Wobble", "Hiss", "Drive" })
        set (name, 1.0f);
    const auto ending = play (0.5, 7.0);
    check (ending[4] > -80.0 && ending[12] < -150.0, "silent 5 seconds after the last sound, so a bounce ends");
    check (std::abs (plugin->getTailLengthSeconds() - 5.0) < 0.1, "the host knows the tail: " + juce::String (plugin->getTailLengthSeconds(), 1) + " s");
    set ("Mix", 0.0f);
    check (std::abs (play (1.0, 1.0)[1] + 12.04) < 0.2, "mix at zero gives the input");

    // Settings in a fresh copy of the plug-in, as when a project is opened again. Each round has other settings.
    juce::Random random (9);
    auto allBack = true;
    int compared = 0;
    for (int round = 0; round < 10; ++round)
    {
        for (auto* p : plugin->getParameters())
            p->setValueNotifyingHost (p->isBoolean() || p->getNumSteps() == 2 ? (float) random.nextInt (2) : random.nextFloat());
        play (0.05, 0.1);
        juce::MemoryBlock saved;
        plugin->getStateInformation (saved);

        const auto reopened = formats.createPluginInstance (*found[0], 48000.0, 512, error);
        if (reopened == nullptr)
        {
            check (false, "a second copy loads: " + error);
            break;
        }
        // Hosts restore before or after they start the audio.
        if (round % 2 == 0)
            reopened->prepareToPlay (48000.0, 512);
        reopened->setStateInformation (saved.getData(), (int) saved.getSize());
        if (round % 2 == 1)
            reopened->prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> audio (2, 512);
        audio.clear();
        juce::MidiBuffer midi;
        reopened->processBlock (audio, midi);

        for (auto* p : plugin->getParameters())
        {
            // The wrapper adds parameters of its own, such as Bypass; those are compared too.
            const auto name = p->getName (100);
            const juce::AudioProcessorParameter* match = nullptr;
            for (auto* q : reopened->getParameters())
                if (q->getName (100) == name)
                    match = q;
            ++compared;
            // The random values lie between two steps of a slider and the plug-in rounds them. So compare what the
            // user reads here, and the exact values below.
            if (match == nullptr || match->getText (match->getValue(), 100) != p->getText (p->getValue(), 100))
            {
                allBack = false;
                std::cout << "        round " << round << ", " << name << ": saved " << p->getText (p->getValue(), 100) << " (" << p->getValue()
                          << "), back " << (match != nullptr ? match->getText (match->getValue(), 100) : juce::String ("nothing"))
                          << " (" << (match != nullptr ? match->getValue() : -1.0f) << ")\n";
            }
        }
        juce::MemoryBlock again;
        reopened->getStateInformation (again);
        if (again != saved)
        {
            allBack = false;
            std::cout << "        round " << round << ": saving again gives another project\n";
        }
        reopened->releaseResources();
    }
    check (allBack && compared >= 120, "a reopened project has every setting back (" + juce::String (compared) + " values)");

    plugin->releaseResources();
    plugin->setPlayHead (nullptr);
    return failures == 0 ? 0 : 1;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto result = argc < 2 ? 2 : run (juce::String::fromUTF8 (argv[1]));
    std::cout << (result == 0 ? "PASS" : "FAIL") << std::endl;
    return result;
}
