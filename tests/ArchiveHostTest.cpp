// SPDX-License-Identifier: GPL-3.0-only
// Usage: archive_sound_host_test <path to .vst3, or an "AudioUnit:..." identifier>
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
    formats.addFormat (std::make_unique<juce::AudioUnitPluginFormat>());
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

    // Reading a setting that is not there crashes when the plug-in shares JUCE's symbols with the host.
    juce::MemoryBlock project;
    plugin->getStateInformation (project);
    auto damaged = project;
    check (removeNames (damaged), "the saved project holds settings");
    plugin->setStateInformation (damaged.getData(), (int) damaged.getSize());
    plugin->setStateInformation (project.getData(), (int) project.getSize());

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

    const auto noisy = play (440.0, 0.0f, 0.0f).first;
    check (noisy > -70.0, "noise while the host plays: " + juce::String (noisy, 1) + " dB");
    transport.playing = false;
    const auto stopped = play (440.0, 0.0f, 0.0f).first;
    check (stopped < -120.0, "silent when the host stops: " + juce::String (stopped, 1) + " dB");
    transport.playing = true;

    // Each play() lasts 4.3 seconds. Noise leads in without an end, but stops 10 seconds after the last sound.
    for (int i = 0; i < 3; ++i)
        play (440.0, 0.0f, 0.0f);
    check (play (440.0, 0.0f, 0.0f).first > -70.0, "noise before the first sound goes on");
    play (440.0, 0.5f, 0.5f);
    check (play (440.0, 0.0f, 0.0f).first > -70.0, "noise in a short gap");
    play (440.0, 0.0f, 0.0f);
    play (440.0, 0.0f, 0.0f);
    const auto ended = play (440.0, 0.0f, 0.0f).first;
    check (ended < -120.0, "silent after a long gap, so a bounce ends: " + juce::String (ended, 1) + " dB");
    play (440.0, 0.5f, 0.5f);
    check (play (440.0, 0.0f, 0.0f).first > -70.0, "noise is back after new sound");

    for (const auto* name : { "Noise", "Crackle", "Wow", "Flutter", "Horn", "Drive", "Compression", "Wear", "Room" })
        set (name, 0.0f);
    set ("Output", 24.0f / 36.0f);   // 0 dB on a scale from -24 to +12, whatever the first preset uses
    play (1000.0, 0.0f, 0.0f);
    check (play (1000.0, 0.0f, 0.0f).first < -120.0, "noise and crackle at zero are silent");

    const auto middle = play (1000.0, 0.5f, 0.0f);
    check (std::abs (middle.first - middle.second) < 0.01, "mono: both sides equal");
    check (std::abs (middle.first + 15.05) < 0.5, "a sine on the left comes out at half level: " + juce::String (middle.first, 1) + " dB");
    check (play (30.0, 0.5f, 0.5f).first < -45.0, "low cut works");
    check (play (15000.0, 0.5f, 0.5f).first < -40.0, "high cut works");
    set ("Mono", 0.0f);
    play (1000.0, 0.5f, 0.0f);
    const auto wide = play (1000.0, 0.5f, 0.0f);
    check (wide.first > -10.0 && wide.second < -100.0, "mono off keeps the sides apart");

    // Settings survive saving and loading a project.
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    set ("Mono", 1.0f);
    set ("Low cut", 1.0f);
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
            // A choice of a few must get one of its own values; the sliders get anything.
            const auto steps = p->isBoolean() ? 2 : p->getNumSteps();
            p->setValueNotifyingHost (steps <= 4 ? (float) random.nextInt (steps) / (float) (steps - 1) : random.nextFloat());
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
            // user reads, and allow less than one step (1 % at most) in the raw value.
            if (match == nullptr || match->getText (match->getValue(), 100) != p->getText (p->getValue(), 100)
                || std::abs (match->getValue() - p->getValue()) > 0.01f)
            {
                allBack = false;
                std::cout << "        round " << round << ", " << name << ": saved " << p->getText (p->getValue(), 100) << " (" << p->getValue()
                          << "), back " << (match != nullptr ? match->getText (match->getValue(), 100) : juce::String ("nothing"))
                          << " (" << (match != nullptr ? match->getValue() : -1.0f) << ")\n";
            }
        }
        reopened->releaseResources();
    }
    check (allBack && compared >= 120, "a reopened project has every setting back (" + juce::String (compared) + " values)");

    // Many copies at once, closed again while still prepared, as when a host quits. A crash here ends the test.
    auto allLoaded = true;
    for (int round = 0; round < 5; ++round)
    {
        juce::OwnedArray<juce::AudioPluginInstance> copies;
        for (int i = 0; i < 12; ++i)
        {
            auto copy = formats.createPluginInstance (*found[0], 48000.0, 512, error);
            if (copy == nullptr)
            {
                allLoaded = false;
                continue;
            }
            copy->prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> audio (2, 512);
            audio.clear();
            juce::MidiBuffer midi;
            copy->processBlock (audio, midi);
            copies.add (std::move (copy));
        }
    }
    check (allLoaded, "five times twelve copies open and close");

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
