// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>
#include <utility>

namespace shibui
{

// Logic starts up to a few hundredths of a second before the place where you press Play or where a bounce begins, and
// hands an Audio Unit MIDI effect the first notes at the start of that block: about 10 ms too early. (Measured in Logic
// Pro 12: the block starts at beat -0.024 with the note of bar 1 at sample 0. All later notes are on time.)
// This holds them until the beat. Call it first in every block. In other hosts it does nothing.
class LogicStart
{
public:
    LogicStart()
    {
        held.ensureSize (1024);
        moved.ensureSize (4096);
    }

    void align (juce::AudioProcessor& plugin, juce::MidiBuffer& midi, int numSamples)
    {
        if (plugin.wrapperType != juce::AudioProcessor::wrapperType_AudioUnit)
            return;
        const auto* head = plugin.getPlayHead();
        align (head != nullptr ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>(), plugin.getSampleRate(), midi, numSamples);
    }

    void align (const juce::Optional<juce::AudioPlayHead::PositionInfo>& position, double sampleRate, juce::MidiBuffer& midi, int numSamples)
    {
        const auto playing = position.hasValue() && position->getIsPlaying();
        const auto starts = ! std::exchange (wasPlaying, playing) && playing;
        if (starts)
            wait = samplesToGrid (position->getPpqPosition().orFallback (0.0), position->getBpm().orFallback (0.0), sampleRate);
        else if (! playing)
            wait = 0;
        if (wait == 0 && held.isEmpty())
            return;

        if (wait >= numSamples)   // small blocks: the beat comes later
        {
            held.addEvents (midi, 0, -1, 0);
            midi.clear();
            wait -= numSamples;
            return;
        }
        moved.clear();
        for (const auto event : held)
            moved.addEvent (event.data, event.numBytes, wait);
        for (const auto event : midi)
            moved.addEvent (event.data, event.numBytes, juce::jmax (event.samplePosition, wait));
        held.clear();
        midi.swapWith (moved);
        wait = 0;
    }

    // The distance to the next sixteenth note, or 0 when that is not just ahead.
    static int samplesToGrid (double beat, double bpm, double sampleRate) noexcept
    {
        if (bpm <= 0.0 || sampleRate <= 0.0 || ! std::isfinite (beat))
            return 0;
        const auto seconds = (std::ceil (beat * 4.0 - 1.0e-6) / 4.0 - beat) * 60.0 / bpm;
        return seconds < 0.02 ? juce::jmax (0, (int) std::lround (seconds * sampleRate)) : 0;
    }

private:
    bool wasPlaying = false;
    int wait = 0;   // samples from the start of this block to the beat
    juce::MidiBuffer held, moved;
};

}
