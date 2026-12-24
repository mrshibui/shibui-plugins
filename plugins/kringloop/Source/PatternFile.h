// SPDX-License-Identifier: GPL-3.0-only
// Reads and writes the sequence files (.json) of the web version, and writes MIDI files.
#pragma once

#include "Presets.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace kringloop
{

juce::String toJson (const Document&, int activeScene, double bpm);

// Returns false, and leaves the document alone, when the text is not a Kringloop sequence.
bool fromJson (const juce::String& text, Document&, int& activeScene);

// "AABC" or "A2 B8 C": a letter is a scene, a number is how many bars it lasts (4 when left out).
juce::String songToText (const Document&);
bool songFromText (const juce::String&, Document&);

// One track per ring. Four full cycles, at most 64 bars.
juce::MidiFile toMidiFile (const Scene&, double bpm, std::uint64_t seed);

} // namespace kringloop
