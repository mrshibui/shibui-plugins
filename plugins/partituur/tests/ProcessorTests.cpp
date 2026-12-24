// SPDX-License-Identifier: GPL-3.0-only
// Tests of recording from a host, saving and linked copies. Usage for a picture of the window:
// partituur_processor_tests <output.png>
#include "PluginProcessor.h"
#include "../../../shared/tests/BypassTest.h"
#include <iostream>

using namespace partituur;

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
    failures += ! ok;
}

static constexpr int blockSize = 512;
static constexpr double rate = 48000.0;

struct Transport final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setBpm (bpm);
        info.setTimeSignature (TimeSignature { num, den });
        info.setPpqPosition (position);
        info.setPpqPositionOfLastBarStart (barStart);
        return info;
    }
    bool playing = true;
    double position = 0, bpm = 120, barStart = 0;
    int num = 4, den = 4;
};

struct Played { double start, length; int pitch, channel = 1, velocity = 80; };

// Plays notes to a plug-in the way a host does, from one place in the song to another.
static void play (PartituurProcessor& p, const std::vector<Played>& notes, double from, double to, double bpm = 120.0)
{
    Transport transport;
    transport.bpm = bpm;
    transport.position = from;
    p.setPlayHead (&transport);
    p.setRateAndBufferSizeDetails (rate, blockSize);
    p.prepareToPlay (rate, blockSize);
    const auto perSample = bpm / (60.0 * rate);
    while (transport.position < to)
    {
        juce::MidiBuffer midi;
        const auto add = [&] (double position, const juce::MidiMessage& m)
        {
            const auto sample = (int) std::floor ((position - transport.position) / perSample + 0.5);
            if (sample >= 0 && sample < blockSize)
                midi.addEvent (m, sample);
        };
        for (const auto& n : notes)
            add (n.start + n.length, juce::MidiMessage::noteOff (n.channel, n.pitch));
        for (const auto& n : notes)
            add (n.start, juce::MidiMessage::noteOn (n.channel, n.pitch, (juce::uint8) n.velocity));
        juce::AudioBuffer<float> audio (2, blockSize);
        transport.barStart = std::floor (transport.position / 4.0) * 4.0;
        p.processBlock (audio, midi);
        transport.position += blockSize * perSample;
    }
    transport.playing = false;
    juce::AudioBuffer<float> audio (2, blockSize);
    juce::MidiBuffer none;
    p.processBlock (audio, none);
    p.setPlayHead (nullptr);
    p.collect();
}

static juce::MemoryBlock save (PartituurProcessor& p)
{
    juce::MemoryBlock state;
    p.getStateInformation (state);
    return state;
}

static void load (PartituurProcessor& p, const juce::MemoryBlock& state) { p.setStateInformation (state.getData(), (int) state.getSize()); }

static std::string xml (const PartituurProcessor& p) { return MusicXmlWriter::write (p.getScore(), "Test"); }

static void setPart (PartituurProcessor& p, int part)
{
    auto* parameter = p.parameters.getParameter ("writes");
    parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) part));
}

// Four bars for strings, as Divisi sends them: a channel for each section, 30 ms late.
static std::vector<Played> strings (bool channels, double late = 0.06)
{
    static constexpr int melody[] { 69, 71, 72, 74, 76, 74, 72, 71, 72, 71, 69, 68, 69 };
    static constexpr int others[4][4] { { 64, 60, 57, 45 }, { 67, 64, 60, 48 }, { 64, 59, 56, 40 }, { 64, 60, 57, 45 } };
    std::vector<Played> notes;
    for (int i = 0; i < 13; ++i)
        notes.push_back ({ i + late, i == 12 ? 3.8 : 0.95, melody[i], 1, 55 + 3 * i });
    for (int bar = 0; bar < 4; ++bar)
        for (int s = 0; s < 4; ++s)
            for (int half = 0; half < (s < 2 ? 2 : 1); ++half)
                notes.push_back ({ bar * 4 + 2 * half + late, s < 2 ? 1.95 : 3.95, others[bar][s] + (half ? (s == 0 ? 3 : 0) : 0), channels ? s + 2 : 1, 60 });
    return notes;
}

static int drawWindow (const juce::File& file)
{
    PartituurProcessor p;
    play (p, strings (true), 0, 16.2);
    const std::unique_ptr<juce::AudioProcessorEditor> editor { p.createEditor() };
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return juce::PNGImageFormat().writeImageToStream (image, stream) ? 0 : 1;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 1)
        return drawWindow (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])));

    PartituurProcessor one;
    play (one, strings (true), 0, 16.2);
    const auto expected = xml (one);
    {
        const auto score = one.getScore();
        check (score.bars.size() == 4 && score.parts.size() == 5 && score.notes == 37 && score.fifths == 0, "Records four bars with five parts");
        check (score.parts[0].bars[0].voices[0][0].size() == 4 && score.parts[3].bars[0].voices[0][0].size() == 1, "The delay of Divisi does not show");
    }
    {
        PartituurProcessor copy;
        load (copy, save (one));
        check (xml (copy) == expected && copy.getSettings() == one.getSettings(), "Saving and opening keeps the score");
        copy.edit ([] (Settings& s) { applyTemplate (s, 2); s.key = -3; s.shortest = 32; s.triplets = s.fewRests = s.dynamics = false; s.ignoreBelow = 0; s.parts[4] = { 31, 16 }; });
        PartituurProcessor again;
        load (again, save (copy));
        check (again.getSettings() == copy.getSettings() && xml (again) == xml (copy), "and all settings");
        const char broken[] = "not a state";
        load (again, { broken, sizeof (broken) });
        check (xml (again) == xml (copy), "A broken state changes nothing");
    }
    {
        // As in Live: a copy for each section, all of them on channel 1.
        std::array<PartituurProcessor, 5> copies;
        const auto all = strings (true);
        for (int i = 0; i < 5; ++i)
        {
            copies[(size_t) i].setLinkLetter (1);
            setPart (copies[(size_t) i], i + 1);
        }
        for (int round = 0; round < 2; ++round)
            for (int i = 0; i < 5; ++i)
            {
                std::vector<Played> mine;
                for (auto n : all)
                    if (std::exchange (n.channel, 1) == i + 1)
                        mine.push_back (n);
                play (copies[(size_t) i], mine, 0, 16.2);
            }
        check (xml (copies[0]) == expected && xml (copies[4]) == expected, "Five linked copies write the same score as one, also the second time");

        const auto older = save (copies[1]);
        copies[2].clear();
        check (copies[0].getScore().notes == 0, "Clear counts for all linked copies");
        load (copies[1], older);
        check (copies[0].getScore().notes == 0 && copies[1].getLinkLetter() == 1, "An older copy does not overwrite a newer score");
        copies[1].setLinkLetter (0);
        play (copies[1], { { 0, 4, 60 } }, 0, 4);
        check (copies[0].getScore().notes == 0 && copies[1].getScore().notes == 1, "A copy that leaves is on its own");
    }
    {
        PartituurProcessor p;
        play (p, { { 0, 1, 60 }, { 1, 1, 62 }, { 2, 2, 64 } }, 0, 4.1);
        p.parameters.getParameter ("listen")->setValueNotifyingHost (0.0f);
        play (p, { { 0, 4, 72 } }, 0, 4.1);
        check (p.getScore().notes == 3, "LISTEN off leaves the score as it is");
        p.parameters.getParameter ("listen")->setValueNotifyingHost (1.0f);
        play (p, { { 0, 4, 72 } }, 0, 4.1);
        check (p.getScore().notes == 1, "Playing it again replaces it");
    }
    {
        // A bounce, without the timer: 40.000 notes do not fit in the queue at once.
        PartituurProcessor p;
        p.setNonRealtime (true);
        std::vector<Played> many;
        for (int i = 0; i < 40000; ++i)
            many.push_back ({ i * 0.0078125, 0.007, 40 + i % 60, 1 });
        Transport transport;
        p.setPlayHead (&transport);
        p.setRateAndBufferSizeDetails (rate, blockSize);
        size_t next = 0;
        for (; next < many.size(); transport.position += blockSize / 24000.0)
        {
            juce::MidiBuffer midi;
            for (; next < many.size() && many[next].start < transport.position + blockSize / 24000.0; ++next)
            {
                midi.addEvent (juce::MidiMessage::noteOn (1, many[next].pitch, (juce::uint8) 80), 0);
                midi.addEvent (juce::MidiMessage::noteOff (1, many[next].pitch), 100);
            }
            juce::AudioBuffer<float> audio (2, blockSize);
            p.processBlock (audio, midi);
        }
        p.setPlayHead (nullptr);
        p.collect();
        check (p.getTake().notes.size() == many.size(), "A fast bounce loses no notes");
    }
    {
        const juce::TemporaryFile file ("musicxml");
        check (one.save (file.getFile()) && file.getFile().loadFileAsString().contains ("<work-title>"), "Saves a file");
        PartituurProcessor empty;
        check (! empty.save (file.getFile()), "but not an empty score");
    }
    for (const auto& [defaults, changing, what] : { std::tuple { true, false, "Nothing hangs when bypass goes on and off" },
                                                    std::tuple { false, false, "nor with other settings" },
                                                    std::tuple { false, true, "nor when the settings change while playing" } })
    {
        juce::String first;
        const auto hanging = shibui::countHanging<PartituurProcessor> (defaults, changing, first);
        check (hanging == 0, what);
        if (hanging > 0)
            std::cout << "      " << hanging << " of 60, " << first << "\n";
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures != 0;
}
