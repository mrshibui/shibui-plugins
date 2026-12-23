// SPDX-License-Identifier: GPL-3.0-only
// Usage: ruimteplan_host_test <path to .vst3, or an "AudioUnit:..." identifier>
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
    check (plugin->getLatencySamples() == 0, "no latency");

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

    // A range on a slider, as the value from 0 to 1 that the host uses.
    const auto at = [] (float value, float from, float to) { return (value - from) / (to - from); };

    // The hall sounds on after the sound and then really stops, also while the host keeps playing. That is what lets
    // Bounce in Place in Logic end.
    check (play (440.0, 0.0f, 0.0f).first <= -200.0, "silent before the first sound");
    auto loud = 0.0;   // one tone can fall in a dip of the hall, so take several
    for (const auto frequency : { 311.0, 440.0, 587.0, 830.0, 1174.0, 1661.0 })
        loud += play (frequency, 0.5f, 0.5f).first / 6.0;
    check (std::abs (loud + 9.0) < 4.0, "sound comes through: " + juce::String (loud, 1) + " dB");
    const auto secondsUntilSilent = [&]
    {
        juce::AudioBuffer<float> audio (2, 512);
        int last = 0;
        for (int b = 0; b < 20 * 48000 / 512; ++b)
        {
            audio.clear();
            juce::MidiBuffer midi;
            plugin->processBlock (audio, midi);
            transport.position += 512;
            if (audio.getMagnitude (0, 512) > 0.0f)
                last = b + 1;
        }
        return last * 512.0 / 48000.0;
    };
    auto tail = plugin->getTailLengthSeconds();
    auto silent = secondsUntilSilent();
    check (tail > 2.0 && tail < 5.0 && silent > 0.5 && silent < tail,
           "studio hall: exact silence after " + juce::String (silent, 2) + " s, reported " + juce::String (tail, 2) + " s");
    set ("Hall", 1.0f);   // the church, as long as it goes
    set ("Decay", 1.0f);
    set ("Hall amount", 1.0f);
    play (440.0, 0.5f, 0.5f);
    tail = plugin->getTailLengthSeconds();
    silent = secondsUntilSilent();
    check (silent > 5.0 && silent < tail, "church: exact silence after " + juce::String (silent, 2) + " s, reported " + juce::String (tail, 2) + " s");

    // Places, without a hall.
    set ("Hall amount", 0.0f);
    set ("Position", at (-8.0f, -10.0f, 10.0f));
    play (440.0, 0.5f, 0.5f);
    const auto left = play (440.0, 0.5f, 0.5f);
    check (left.first > left.second + 6.0, "on the left: " + juce::String (left.first - left.second, 1) + " dB louder on that side");
    set ("Position", at (8.0f, -10.0f, 10.0f));
    play (440.0, 0.5f, 0.5f);
    const auto right = play (440.0, 0.5f, 0.5f);
    check (std::abs (right.second - left.first) < 0.1 && std::abs (right.first - left.second) < 0.1, "on the right it is the mirror image");

    // A recording on its seat passes sample for sample, with the hall fully open.
    set ("Sound", 1.0f);
    set ("Hall amount", 1.0f);
    set ("Position", at (-2.8f, -10.0f, 10.0f));
    set ("Recorded position", at (-2.8f, -10.0f, 10.0f));
    set ("Depth", at (5.4f, 0.5f, 17.0f));
    set ("Recorded depth", at (5.4f, 0.5f, 17.0f));
    set ("Width", at (4.5f, 0.0f, 14.0f));
    set ("Recorded width", at (4.5f, 0.0f, 14.0f));
    play (440.0, 0.5f, 0.3f);
    {
        juce::Random random (5);
        juce::AudioBuffer<float> audio (2, 512), original;
        auto same = true;
        for (int b = 0; b < 100; ++b)
        {
            for (int i = 0; i < 512; ++i)
                for (int c = 0; c < 2; ++c)
                    audio.setSample (c, i, random.nextFloat() - 0.5f);
            original.makeCopyOf (audio);
            juce::MidiBuffer midi;
            plugin->processBlock (audio, midi);
            for (int c = 0; c < 2; ++c)
                same = same && std::equal (audio.getReadPointer (c), audio.getReadPointer (c) + 512, original.getReadPointer (c));
        }
        check (same, "a recording on its seat is unchanged, sample for sample");
    }
    check (plugin->getTailLengthSeconds() < 0.1, "and reports no hall");

    // Settings survive saving and loading a project.
    set ("Sound", 0.0f);
    play (1000.0, 0.5f, 0.0f);
    const auto wide = play (1000.0, 0.5f, 0.0f);
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    set ("Position", 1.0f);
    set ("Output", 0.0f);
    play (1000.0, 0.5f, 0.0f);
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    play (1000.0, 0.5f, 0.0f);
    const auto restored = play (1000.0, 0.5f, 0.0f);
    check (std::abs (restored.first - wide.first) < 0.1 && std::abs (restored.second - wide.second) < 0.1, "saved settings come back");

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
            const auto fewSteps = steps > 1 && steps <= 20;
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
