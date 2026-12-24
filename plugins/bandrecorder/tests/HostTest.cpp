// SPDX-License-Identifier: GPL-3.0-only
// Usage: bandrecorder_host_test <path to .vst3, or an "AudioUnit:..." identifier>
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>

struct Transport final : juce::AudioPlayHead
{
    bool playing = true;
    juce::int64 position = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setTimeInSamples (position);
        info.setTimeInSeconds ((double) position / 48000.0);
        info.setBpm (120.0);
        info.setPpqPosition ((double) position / 24000.0);
        return info;
    }
};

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

    Transport transport;
    plugin->setPlayHead (&transport);
    plugin->prepareToPlay (48000.0, 512);
    check (plugin->getTotalNumInputChannels() == 2 && plugin->getTotalNumOutputChannels() == 2, "stereo in and out");
    check (plugin->getLatencySamples() == 192, "latency of 4 ms is reported");

    const auto set = [&] (const juce::String& name, float value)
    {
        for (auto* p : plugin->getParameters())
            if (p->getName (100) == name)
                return p->setValueNotifyingHost (value);
        check (false, "parameter " + name + " exists");
    };

    // Plays for a while; returns the level left and right over the second half.
    double phase = 0.0;
    const auto play = [&] (double frequency, float leftLevel, float rightLevel)
    {
        juce::AudioBuffer<float> audio (2, 512);
        double sum[2] {};
        constexpr int blocks = 400;
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const auto x = (float) std::sin (phase);
                phase = std::fmod (phase + juce::MathConstants<double>::twoPi * frequency / 48000.0, juce::MathConstants<double>::twoPi);
                audio.setSample (0, i, x * leftLevel);
                audio.setSample (1, i, x * rightLevel);
            }
            juce::MidiBuffer midi;
            plugin->processBlock (audio, midi);
            transport.position += 512;
            if (b >= blocks / 2)
                for (int c = 0; c < 2; ++c)
                    sum[c] += juce::square (audio.getRMSLevel (c, 0, 512));
        }
        return std::pair { juce::Decibels::gainToDecibels (std::sqrt (sum[0] / (blocks / 2)), -200.0),
                           juce::Decibels::gainToDecibels (std::sqrt (sum[1] / (blocks / 2)), -200.0) };
    };

    // The tape sounds on for a moment after the sound and then really stops, also while the host keeps playing. That is
    // what lets Bounce in Place in Logic end.
    check (play (440.0, 0.0f, 0.0f).first <= -200.0, "silent before the first sound");
    const auto loud = play (440.0, 0.25f, 0.25f).first;
    check (std::abs (loud + 15.05) < 1.0, "loudness stays the same: " + juce::String (loud, 2) + " dB");

    const auto secondsUntilSilent = [&]
    {
        juce::AudioBuffer<float> audio (2, 512);
        int last = 0;
        for (int b = 0; b < 15 * 48000 / 512; ++b)
        {
            audio.clear();
            juce::MidiBuffer midi;
            plugin->processBlock (audio, midi);
            transport.position += 512;
            if (audio.getMagnitude (0, 512) > 0.0f)
                last = b;
        }
        return last * 512.0 / 48000.0;
    };
    const auto withoutHiss = secondsUntilSilent();
    check (withoutHiss <= plugin->getTailLengthSeconds() && withoutHiss <= 1.0, "without hiss: exact silence after " + juce::String (withoutHiss, 2) + " s");
    set ("Hiss", 1.0f);
    play (440.0, 0.25f, 0.25f);
    const auto withHiss = secondsUntilSilent();
    check (withHiss > 2.0 && withHiss <= plugin->getTailLengthSeconds(), "with hiss: exact silence after " + juce::String (withHiss, 2) + " s, reported "
                                                                            + juce::String (plugin->getTailLengthSeconds(), 2) + " s");
    set ("Hiss", 0.0f);

    play (1000.0, 0.5f, 0.0f);
    const auto wide = play (1000.0, 0.5f, 0.0f);
    check (wide.first > -13.0 && wide.second < -100.0, "the sides stay apart");
    set ("Drive", 1.0f);
    play (60.0, 0.9f, 0.9f);
    const auto driven = play (60.0, 0.9f, 0.9f).first;
    check (driven < -5.0, "drive squeezes a loud tone: " + juce::String (driven, 1) + " dB");
    set ("Mix", 0.0f);
    play (60.0, 0.5f, 0.5f);
    check (std::abs (play (60.0, 0.5f, 0.5f).first + 9.03) < 0.1, "mix at zero is the original");
    set ("Mix", 1.0f);
    set ("Drive", 0.35f);
    play (1000.0, 0.5f, 0.0f);

    // Settings survive saving and loading a project.
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    set ("Tape speed", 0.0f);
    set ("Output", 0.0f);
    play (1000.0, 0.5f, 0.0f);
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    play (1000.0, 0.5f, 0.0f);
    const auto restored = play (1000.0, 0.5f, 0.0f);
    check (std::abs (restored.first - wide.first) < 0.1 && restored.second < -100.0, "saved settings come back");

    // The same with a fresh copy of the plug-in, as when a project is opened again. Each round has other settings.
    juce::Random random (78);
    auto allBack = true;
    int compared = 0;
    for (int round = 0; round < 10; ++round)
    {
        for (auto* p : plugin->getParameters())
        {
            // Menus and switches have a few fixed values.
            const auto steps = p->getNumSteps();
            const auto fewSteps = steps > 1 && steps <= 16;
            p->setValueNotifyingHost (fewSteps ? (float) random.nextInt (steps) / (float) (steps - 1) : random.nextFloat());
        }
        play (1000.0, 0.1f, 0.1f);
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
            // user reads, and allow less than one step (3.3 % for Flutter, which has 30) in the raw value.
            if (match == nullptr || match->getText (match->getValue(), 100) != p->getText (p->getValue(), 100)
                || std::abs (match->getValue() - p->getValue()) > 0.017f)
            {
                allBack = false;
                std::cout << "        round " << round << ", " << name << ": saved " << p->getText (p->getValue(), 100) << " (" << p->getValue()
                          << "), back " << (match != nullptr ? match->getText (match->getValue(), 100) : juce::String ("nothing"))
                          << " (" << (match != nullptr ? match->getValue() : -1.0f) << ")\n";
            }
        }
        reopened->releaseResources();
    }
    check (allBack && compared >= 90, "a reopened project has every setting back (" + juce::String (compared) + " values)");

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
