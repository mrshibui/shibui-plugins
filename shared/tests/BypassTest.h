// SPDX-License-Identifier: GPL-3.0-only
// Random playing while bypass goes on and off. Afterwards every key, pedal and pitch bend must be back at rest, for
// the instrument that hears the output.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <memory>

namespace shibui
{

// Returns a description of the first thing that hangs, or an empty string. A plug-in that tunes with pitch bend may
// leave a bend behind, but not when it is bypassed.
template <typename Processor>
juce::String playWithBypass (int seed, bool useDefaults, bool changeWhilePlaying, bool tunesWithBend = false)
{
    static constexpr int blockSize = 256;
    juce::Random random (seed);
    const auto processor = std::make_unique<Processor>();
    auto& p = *processor;
    const auto change = [&] (juce::AudioProcessorParameter* parameter) { parameter->setValueNotifyingHost (random.nextFloat()); };
    if (! useDefaults)
        for (auto* parameter : p.getParameters())
            if (random.nextInt (2) == 0)
                change (parameter);
    p.setRateAndBufferSizeDetails (48000.0, blockSize);
    p.prepareToPlay (48000.0, blockSize);

    std::array<std::array<bool, 128>, 17> played {}, heard {};
    std::array<int, 17> pedal {}, bend {};
    bend.fill (8192);
    auto bypassed = false;
    juce::AudioBuffer<float> audio (2, blockSize);
    const auto run = [&] (juce::MidiBuffer midi)
    {
        audio.clear();
        bypassed ? p.processBlockBypassed (audio, midi) : p.processBlock (audio, midi);
        for (const auto event : midi)
        {
            const auto m = event.getMessage();
            const auto c = (size_t) m.getChannel();
            if (m.isNoteOnOrOff())
                heard[c][(size_t) m.getNoteNumber()] = m.isNoteOn();
            else if (m.isControllerOfType (64))
                pedal[c] = m.getControllerValue();
            else if (m.isPitchWheel())
                bend[c] = m.getPitchWheelValue();
        }
    };

    for (int block = 0; block < 600; ++block)
    {
        if (random.nextInt (12) == 0)
            bypassed = ! bypassed;
        if (changeWhilePlaying && random.nextInt (20) == 0 && ! p.getParameters().isEmpty())
            change (p.getParameters()[random.nextInt (p.getParameters().size())]);
        juce::MidiBuffer midi;
        for (int position = random.nextInt (400); position < blockSize; position += random.nextInt (200))
        {
            const auto channel = 1 + random.nextInt (2);
            const auto key = random.nextInt (5) == 0 ? random.nextInt (30) : 55 + random.nextInt (20);
            auto& down = played[(size_t) channel][(size_t) key];
            if (const auto kind = random.nextInt (12); kind == 0)
                midi.addEvent (juce::MidiMessage::controllerEvent (channel, 64, random.nextInt (2) * 127), position);
            else if (kind == 1)
                midi.addEvent (juce::MidiMessage::pitchWheel (channel, random.nextInt (16384)), position);
            else
            {
                down = ! down;
                midi.addEvent (down ? juce::MidiMessage::noteOn (channel, key, (juce::uint8) (1 + random.nextInt (127)))
                                    : juce::MidiMessage::noteOff (channel, key), position);
            }
        }
        run (midi);
    }

    // The player lets go of everything. Some of the seeds switch bypass right after that.
    juce::MidiBuffer end;
    for (int channel = 1; channel <= 2; ++channel)
    {
        for (int key = 0; key < 128; ++key)
            if (played[(size_t) channel][(size_t) key])
                end.addEvent (juce::MidiMessage::noteOff (channel, key), 0);
        end.addEvent (juce::MidiMessage::controllerEvent (channel, 64, 0), 0);
        end.addEvent (juce::MidiMessage::pitchWheel (channel, 8192), 0);
    }
    run (end);
    if (seed % 2 != 0)
        bypassed = ! bypassed;
    for (int block = 0; block < 10 * 48000 / blockSize; ++block)
        run ({});

    for (size_t c = 1; c <= 16; ++c)
    {
        for (size_t key = 0; key < 128; ++key)
            if (heard[c][key])
                return "seed " + juce::String (seed) + ": note " + juce::String ((int) key) + " on channel " + juce::String ((int) c);
        if (pedal[c] != 0)
            return "seed " + juce::String (seed) + ": pedal on channel " + juce::String ((int) c);
        if (bend[c] != 8192 && (bypassed || ! tunesWithBend))
            return "seed " + juce::String (seed) + ": pitch bend " + juce::String (bend[c]) + " on channel " + juce::String ((int) c);
    }
    return {};
}

// Tells how many of the random pieces hang, and shows the first.
template <typename Processor>
int countHanging (bool useDefaults, bool changeWhilePlaying, juce::String& first, bool tunesWithBend = false, int numSeeds = 60)
{
    auto hanging = 0;
    for (int seed = 1; seed <= numSeeds; ++seed)
        if (const auto what = playWithBypass<Processor> (seed, useDefaults, changeWhilePlaying, tunesWithBend); what.isNotEmpty())
            if (hanging++ == 0)
                first = what;
    return hanging;
}

} // namespace shibui
