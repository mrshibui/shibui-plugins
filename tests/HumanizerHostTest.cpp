// SPDX-License-Identifier: GPL-3.0-only
// Usage: humanizer_host_test <path to .vst3, or an "AudioUnit:..." identifier>
#include <juce_audio_utils/juce_audio_utils.h>
#include <cstring>
#include <iostream>
#include <map>

// Playback from beat 0 at 120 bpm.
struct Transport final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (true);
        info.setBpm (120.0);
        info.setTimeInSamples (samples);
        info.setTimeInSeconds ((double) samples / 48000.0);
        info.setPpqPosition ((double) samples / 24000.0);
        return info;
    }
    juce::int64 samples = 0;
};

struct Heard { bool on; int note, velocity; juce::int64 time; };

static constexpr int numNotes = 64;

// One note every half beat, plus a keyswitch before every eighth note.
static std::vector<Heard> play (juce::AudioPluginInstance& plugin)
{
    Transport transport;
    plugin.setPlayHead (&transport);
    plugin.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> audio (juce::jmax (2, plugin.getTotalNumOutputChannels()), 512);
    std::vector<Heard> heard;

    std::map<juce::int64, std::vector<juce::MidiMessage>> song;
    for (int i = 0; i < numNotes; ++i)
    {
        const juce::int64 start = 12000 * i + 100;
        if (i % 8 == 0)
        {
            song[start].push_back (juce::MidiMessage::noteOn (1, 12, (juce::uint8) 100));
            song[start + 50].push_back (juce::MidiMessage::noteOff (1, 12));
        }
        song[start].push_back (juce::MidiMessage::noteOn (1, 60 + i % 12, (juce::uint8) 80));
        song[start + 9000].push_back (juce::MidiMessage::noteOff (1, 60 + i % 12));
    }

    for (; transport.samples < 12000 * (numNotes + 1); transport.samples += 512)
    {
        juce::MidiBuffer midi;
        for (auto e = song.lower_bound (transport.samples); e != song.end() && e->first < transport.samples + 512; ++e)
            for (const auto& message : e->second)
                midi.addEvent (message, (int) (e->first - transport.samples));
        audio.clear();
        plugin.processBlock (audio, midi);
        for (const auto event : midi)
            if (const auto m = event.getMessage(); m.isNoteOnOrOff())
                heard.push_back ({ m.isNoteOn(), m.getNoteNumber(), m.getVelocity(), transport.samples + event.samplePosition });
    }
    plugin.setPlayHead (nullptr);
    plugin.releaseResources();
    return heard;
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

// The plug-in starts subtle. This turns the random part up, by parameter name, as a host would.
static bool turnUp (juce::AudioPluginInstance& plugin)
{
    int found = 0;
    for (auto* parameter : plugin.getParameters())
        if (const auto name = parameter->getName (64); name == "Timing" || name == "Velocity")
        {
            parameter->setValue (name == "Timing" ? 0.7f : 0.4f);
            ++found;
        }
    return found == 2;
}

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

    juce::String error = "not found";
    const auto plugin = found.isEmpty() ? nullptr : formats.createPluginInstance (*found[0], 48000.0, 512, error);
    if (plugin == nullptr)
    {
        std::cout << "Could not load " << args[0] << ": " << error << "\n";
        return 1;
    }
    std::cout << plugin->getPluginDescription().pluginFormatName << " " << plugin->getName()
              << ", MIDI out: " << plugin->producesMidi() << "\n";

    int failures = 0;
    const auto check = [&failures] (bool passed, const juce::String& what)
    {
        std::cout << (passed ? "ok      " : "FAILED  ") << what << "\n";
        failures += passed ? 0 : 1;
    };

    // JUCE's Audio Unit host drops the sample position of outgoing MIDI, so there times are rounded to a block.
    const auto tolerance = plugin->getPluginDescription().pluginFormatName == "AudioUnit" ? 512 : 2;
    {
        auto untouched = true;
        juce::int64 low = 1 << 30, high = 0;
        int n = 0;
        for (const auto& h : play (*plugin))
            if (h.on && h.note != 12)
            {
                const auto delay = h.time - (12000 * n++ + 100);
                low = juce::jmin (low, delay);
                high = juce::jmax (high, delay);
                untouched = untouched && h.velocity == 80;
            }
        check (n == numNotes && untouched, "as it starts: no note louder or softer");
        check (low >= 52 * 48 - tolerance && high <= 68 * 48 + tolerance,
               "as it starts: delay from " + juce::String ((double) low / 48.0, 1) + " to " + juce::String ((double) high / 48.0, 1) + " ms");
    }
    check (turnUp (*plugin), "found Timing and Velocity");
    const auto first = play (*plugin);
    int ons = 0, offs = 0, keyswitches = 0, keyswitchOns = 0, louder = 0, softer = 0;
    juce::int64 earliest = 1 << 30, latest = 0, keyswitchDelay = 0;
    for (const auto& h : first)
    {
        if (h.note == 12)
        {
            ++keyswitches;
            // Rounded to a block, a keyswitch can seem to come before its own time.
            if (h.on) keyswitchDelay = juce::jmax (keyswitchDelay, std::abs (h.time - (96000 * keyswitchOns++ + 100)));
            continue;
        }
        if (! h.on) { ++offs; continue; }
        const auto delay = h.time - (12000 * ons++ + 100);
        earliest = juce::jmin (earliest, delay);
        latest = juce::jmax (latest, delay);
        louder += h.velocity > 80 ? 1 : 0;
        softer += h.velocity < 80 ? 1 : 0;
    }
    check (ons == numNotes && offs == numNotes, juce::String (ons) + " notes on, " + juce::String (offs) + " off");
    check (keyswitches == 16 && keyswitchDelay <= tolerance, "keyswitches are not delayed");
    check (earliest >= 18 * 48 - tolerance && latest <= 102 * 48 + tolerance && latest - earliest > 25 * 48,
           "delay from " + juce::String ((double) earliest / 48.0, 1) + " to " + juce::String ((double) latest / 48.0, 1) + " ms");
    check (louder > 10 && softer > 10, juce::String (louder) + " louder, " + juce::String (softer) + " softer");

    const auto isSame = [tolerance] (const std::vector<Heard>& a, const std::vector<Heard>& b)
    {
        return a.size() == b.size() && std::equal (a.begin(), a.end(), b.begin(), [tolerance] (const Heard& x, const Heard& y)
        {
            return x.on == y.on && x.note == y.note && x.velocity == y.velocity && std::abs (x.time - y.time) <= tolerance;
        });
    };
    check (isSame (first, play (*plugin)), "a second playback is the same");

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    // Loading a project with unknown settings crashes when the plug-in shares JUCE's symbols with the host.
    auto damaged = state;
    check (removeNames (damaged), "found the settings in the saved project");
    plugin->setStateInformation (damaged.getData(), (int) damaged.getSize());
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    check (isSame (first, play (*plugin)), "a project with unknown settings does no harm");

    const auto other = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    if (other != nullptr)
        turnUp (*other);
    check (other != nullptr && ! isSame (first, play (*other)), "another copy plays differently");
    if (other != nullptr)
    {
        other->setStateInformation (state.getData(), (int) state.getSize());
        check (isSame (first, play (*other)), "a saved project plays the same again");
    }
    return failures == 0 ? 0 : 1;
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
