// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace harmonie;

juce::AudioProcessor::BusesProperties HarmonieProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

HarmonieProcessor::HarmonieProcessor()
    : AudioProcessor (makeBuses()),
      parameters (*this, nullptr, "Harmonie", createLayout()),
      key (parameters.getRawParameterValue ("key")),
      scale (parameters.getRawParameterValue ("scale")),
      colour (parameters.getRawParameterValue ("colour")),
      spacing (parameters.getRawParameterValue ("spacing")),
      voices (parameters.getRawParameterValue ("voices")),
      motion (parameters.getRawParameterValue ("motion")),
      borrow (parameters.getRawParameterValue ("borrow")),
      lowest (parameters.getRawParameterValue ("lowest")),
      change (parameters.getRawParameterValue ("change")),
      velocity (parameters.getRawParameterValue ("velocity")),
      overlap (parameters.getRawParameterValue ("overlap")),
      hold (parameters.getRawParameterValue ("hold")),
      singleLine (parameters.getRawParameterValue ("singleLine")),
      melody (parameters.getRawParameterValue ("melody")),
      keyswitches (parameters.getRawParameterValue ("keyswitches"))
{
    for (std::size_t i = 0; i < chordFor.size(); ++i)
        chordFor[i] = parameters.getRawParameterValue ("chord" + juce::String (i + 1));
}

juce::AudioProcessorValueTreeState::ParameterLayout HarmonieProcessor::createLayout()
{
    const auto& start = stylePresets[0];
    const Settings defaults;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    const auto addChoice = [&layout] (const juce::String& id, const juce::String& name, const juce::StringArray& items, int value)
    {
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, items, value));
    };
    const auto addNumber = [&layout] (const char* id, const char* name, int low, int high, int value, const char* unit, bool isNote = false)
    {
        layout.add (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { id, 1 }, name, low, high, value,
            juce::AudioParameterIntAttributes().withLabel (unit).withStringFromValueFunction (
                [isNote] (int v, int) { return ! isNote ? juce::String (v) : v == 0 ? juce::String ("off") : juce::MidiMessage::getMidiNoteName (v, true, true, 3); })));
    };
    const auto addSwitch = [&layout] (const char* id, const char* name, bool value)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, value));
    };

    addChoice ("key", "Key", { "C", "C# / Db", "D", "D# / Eb", "E", "F", "F# / Gb", "G", "G# / Ab", "A", "A# / Bb", "B" }, defaults.key);
    addChoice ("scale", "Scale", { "Major", "Minor", "Natural minor", "Dorian", "Phrygian", "Lydian", "Mixolydian" }, (int) defaults.scale);
    addChoice ("change", "New chord", { "Every note", "Every beat", "Every 2 beats", "Every bar" }, start.change);
    addChoice ("colour", "Chords", { "Fifths", "Triads", "Sevenths", "Ninths" }, (int) start.colour);
    addChoice ("spacing", "Spacing", { "Close", "Open", "Wide" }, (int) start.spacing);
    for (int i = 1; i <= numDegrees; ++i)
        addChoice ("chord" + juce::String (i), "Chord for note " + juce::String (i), { "Auto", "I", "II", "III", "IV", "V", "VI", "VII" }, 0);
    addNumber ("voices", "Voices", 2, maxVoices, start.voices, "");
    addNumber ("motion", "Motion", 0, 100, start.motion, "%");
    addNumber ("velocity", "Chord velocity", 10, 100, juce::roundToInt (defaults.velocity * 100.0), "%");
    addNumber ("lowest", "Lowest note", 24, 60, defaults.lowest, "", true);
    addNumber ("overlap", "Overlap", 0, 100, juce::roundToInt (defaults.overlapMs), "ms");
    addNumber ("keyswitches", "Keyswitches below", 0, 60, defaults.keyswitchesBelow, "", true);
    addSwitch ("hold", "Hold", defaults.hold);
    addSwitch ("singleLine", "One line", defaults.singleLine);
    addSwitch ("borrow", "Borrow", defaults.borrow);
    addSwitch ("melody", "Melody", defaults.playMelody);
    return layout;
}

void HarmonieProcessor::prepareToPlay (double, int)
{
    engine.reset();
    position = {};
    nextBeat = 0.0;
    clock = 0;
    countShown = 0;
    result.ensureSize (16384);
}

bool HarmonieProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
   #if JucePlugin_IsMidiEffect
    juce::ignoreUnused (layout);
    return true;
   #else
    const auto out = layout.getMainOutputChannelSet();
    return layout.getMainInputChannelSet().isDisabled()
        && (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono());
   #endif
}

Settings HarmonieProcessor::readSettings() const
{
    const auto number = [] (const std::atomic<float>* value) { return juce::roundToInt (value->load()); };
    const auto isOn = [] (const std::atomic<float>* value) { return value->load() >= 0.5f; };
    Settings s;
    s.key = number (key);
    s.scale = (Scale) number (scale);
    s.colour = (Colour) number (colour);
    s.spacing = (Spacing) number (spacing);
    for (std::size_t i = 0; i < chordFor.size(); ++i)
        s.chordFor[i] = number (chordFor[i]);
    s.voices = number (voices);
    s.motion = number (motion) * 0.01;
    s.borrow = isOn (borrow);
    s.lowest = number (lowest);
    s.change = number (change);
    s.velocity = number (velocity) * 0.01;
    s.overlapMs = number (overlap);
    s.hold = isOn (hold);
    s.singleLine = isOn (singleLine);
    s.playMelody = isOn (melody);
    s.keyswitchesBelow = number (keyswitches);
    return s;
}

// Reads where the song is. Returns true when it started, stopped or jumped.
bool HarmonieProcessor::updatePosition (int numSamples)
{
    const auto rate = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    const auto wasPlaying = position.playing;
    auto tempo = 120.0;
    position.time = clock;
    position.playing = false;
    position.beat = nextBeat;

    if (auto* head = getPlayHead())
        if (const auto info = head->getPosition())
        {
            tempo = juce::jlimit (10.0, 1000.0, info->getBpm().orFallback (120.0));
            if (const auto beat = info->getPpqPosition(); beat.hasValue() && info->getIsPlaying())
            {
                const auto signature = info->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature {});
                position.playing = true;
                position.beat = *beat;
                position.barLength = 4.0 * juce::jmax (1, signature.numerator) / juce::jmax (1, signature.denominator);
                position.barStart = info->getPpqPositionOfLastBarStart().orFallback (std::floor (*beat / position.barLength) * position.barLength);
            }
        }
    position.beatsPerSample = tempo / 60.0 / rate;
    const auto moved = position.playing != wasPlaying || std::abs (position.beat - nextBeat) > 0.05;
    nextBeat = position.beat + numSamples * position.beatsPerSample;
    return moved;
}

void HarmonieProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();   // only the VST3 has an audio output, and it is silent
    logicStart.align (*this, midi, audio.getNumSamples());

    if (std::exchange (wasBypassed, false))
        engine.reset();

    result.clear();
    const auto out = [this] (const std::uint8_t* data, int size, std::int64_t time)
    {
        result.addEvent (data, size, (int) (juce::jmax (time, clock) - clock));
    };

    const auto moved = updatePosition (audio.getNumSamples());
    engine.begin (readSettings(), getSampleRate() > 0.0 ? getSampleRate() : 48000.0, position, out);
    if (moved)
        engine.jump (clock, out);
    for (const auto event : midi)
        engine.add (event.data, event.numBytes, clock + event.samplePosition, out);
    engine.render (clock + audio.getNumSamples(), out);
    clock += audio.getNumSamples();
    midi.swapWith (result);
    updateShown();
}

void HarmonieProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    logicStart.align (*this, midi, audio.getNumSamples());
    if (std::exchange (wasBypassed, true))
        return;                  // the MIDI passes as it is

    result.clear();
    engine.silence (clock, [this] (const std::uint8_t* data, int size, std::int64_t) { result.addEvent (data, size, 0); });
    result.addEvents (midi, 0, -1, 0);
    midi.swapWith (result);
    updateShown();
}

void HarmonieProcessor::updateShown()
{
    const juce::SpinLock::ScopedTryLockType lock (shownLock);
    if (! lock.isLocked())
        return;                  // the window is reading; the next block is soon enough
    shown.sounding = engine.isSounding();
    shown.melody = engine.getMelody();
    if (std::exchange (countShown, engine.getCount()) != engine.getCount() && engine.getChoice().chord.exists())
    {
        std::rotate (shown.history.begin(), shown.history.end() - 1, shown.history.end());
        shown.history[0] = engine.getChoice();
        shown.numChords = juce::jmin (shown.numChords + 1, historyLength);
    }
}

void HarmonieProcessor::applyPreset (const StylePreset& preset)
{
    const auto set = [this] (const char* id, int value)
    {
        auto* parameter = parameters.getParameter (id);
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) value));
        parameter->endChangeGesture();
    };
    set ("colour", (int) preset.colour);
    set ("spacing", (int) preset.spacing);
    set ("voices", preset.voices);
    set ("motion", preset.motion);
    set ("change", preset.change);
}

bool HarmonieProcessor::matchesPreset (const StylePreset& preset) const
{
    const auto s = readSettings();
    return s.colour == preset.colour && s.spacing == preset.spacing && s.voices == preset.voices
        && juce::roundToInt (s.motion * 100.0) == preset.motion && s.change == preset.change;
}

void HarmonieProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void HarmonieProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (parameters.state.getType()))
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* HarmonieProcessor::createEditor() { return new HarmonieEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new HarmonieProcessor(); }
