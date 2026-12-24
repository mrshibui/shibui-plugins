// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"

using namespace schaduw;

juce::AudioProcessor::BusesProperties SchaduwProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

SchaduwProcessor::SchaduwProcessor()
    : AudioProcessor (makeBuses()),
      parameters (*this, nullptr, "Schaduw", createLayout()),
      on (parameters.getRawParameterValue ("on")),
      plays (parameters.getRawParameterValue ("plays")),
      channel (parameters.getRawParameterValue ("channel")),
      follow (parameters.getRawParameterValue ("follow")),
      low (parameters.getRawParameterValue ("low")),
      high (parameters.getRawParameterValue ("high")),
      margin (parameters.getRawParameterValue ("margin")),
      fromVelocity (parameters.getRawParameterValue ("fromVelocity")),
      skip (parameters.getRawParameterValue ("skip")),
      shift (parameters.getRawParameterValue ("shift")),
      later (parameters.getRawParameterValue ("later")),
      velocity (parameters.getRawParameterValue ("velocity")),
      dynamics (parameters.getRawParameterValue ("dynamics"))
{
}

juce::String SchaduwProcessor::describeShift (int semitones)
{
    if (semitones == 0)
        return "same pitch";
    const auto number = (semitones > 0 ? "+" : "-") + juce::String (std::abs (semitones));
    return std::abs (semitones) % 12 == 0 ? number + " (" + juce::String (std::abs (semitones) / 12) + " oct)" : number;
}

juce::AudioProcessorValueTreeState::ParameterLayout SchaduwProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    const Settings d;

    const auto addInt = [&layout] (const char* id, const char* name, int from, int to, int value, const char* label)
    {
        layout.add (std::make_unique<AudioParameterInt> (ParameterID { id, 1 }, name, from, to, value, AudioParameterIntAttributes().withLabel (label)));
    };
    const auto addNote = [&layout] (const char* id, const char* name, int value)
    {
        layout.add (std::make_unique<AudioParameterInt> (ParameterID { id, 1 }, name, 0, 127, value,
            AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return MidiMessage::getMidiNoteName (v, true, true, 3); })));
    };
    StringArray channels { "As played" };
    for (int i = 1; i <= 16; ++i)
        channels.add ("Channel " + String (i));

    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "on", 1 }, "Shadow", d.on));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "plays", 1 }, "Plays", StringArray { "Shadow only", "Melody and shadow" }, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "channel", 1 }, "Shadow Channel", channels, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "follow", 1 }, "Follows", StringArray { "Every note", "Highest note", "Lowest note" }, (int) d.follow));
    addNote ("low", "From Note", d.low);
    addNote ("high", "To Note", d.high);
    addInt ("margin", "Margin", 0, 12, d.margin, "semitones");
    addInt ("fromVelocity", "From Velocity", 1, 127, d.fromVelocity, "");
    addInt ("skip", "Skip Fast Notes", 0, 1000, (int) d.skipMs, "ms");
    addInt ("shift", "Higher or Lower", -36, 36, d.shift, "semitones");
    addInt ("later", "Later", 0, 250, (int) d.laterMs, "ms");
    addInt ("velocity", "Velocity", 5, 120, roundToInt (d.velocity * 100.0), "%");
    addInt ("dynamics", "Dynamics", 0, 120, roundToInt (d.dynamics * 100.0), "%");
    return layout;
}

Settings SchaduwProcessor::readSettings() const
{
    const auto integer = [] (const std::atomic<float>* p) { return juce::roundToInt (p->load()); };
    Settings s;
    s.on = on->load() > 0.5f;
    s.melodyToo = plays->load() > 0.5f;
    s.channel = integer (channel) - 1;
    s.follow = (Follow) juce::jlimit (0, 2, integer (follow));
    s.low = integer (low);
    s.high = integer (high);
    s.margin = integer (margin);
    s.fromVelocity = integer (fromVelocity);
    s.skipMs = skip->load();
    s.shift = integer (shift);
    s.laterMs = later->load();
    s.velocity = velocity->load() * 0.01;
    s.dynamics = dynamics->load() * 0.01;
    return s;
}

void SchaduwProcessor::applyPreset (int index)
{
    const auto set = [this] (const char* id, int value)
    {
        auto* p = parameters.getParameter (id);
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) value));
        p->endChangeGesture();
    };
    const auto& p = presets[(size_t) index];
    set ("follow", (int) p.follow);
    set ("low", p.low);
    set ("high", p.high);
    set ("margin", p.margin);
    set ("fromVelocity", p.fromVelocity);
    set ("skip", p.skipMs);
    set ("shift", p.shift);
    set ("later", p.laterMs);
    set ("velocity", p.velocity);
    set ("dynamics", p.dynamics);
}

//==============================================================================
void SchaduwProcessor::prepareToPlay (double, int)
{
    engine.reset();
    result.ensureSize (32768);
}

bool SchaduwProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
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

void SchaduwProcessor::tell (Engine::News what, int note, Engine::Time time)
{
    const auto seconds = (double) time / getSampleRate();
    newsFifo.write (1).forEach ([&] (int i) { news[(size_t) i] = { what, note, seconds }; });   // full: the editor is closed
}

void SchaduwProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();   // only the VST3 has an audio output, and it is silent
    logicStart.align (*this, midi, audio.getNumSamples());

    result.clear();
    const auto out = [this] (int sample, const std::uint8_t* data, int size) { result.addEvent (data, size, sample); };
    const auto announce = [this] (Engine::News what, int note, Engine::Time time) { tell (what, note, time); };
    wasBypassed = false;

    engine.beginBlock (readSettings(), getSampleRate(), audio.getNumSamples(), out, announce);
    for (const auto event : midi)
        if (event.numBytes > 0)
            engine.input (event.data, event.numBytes, event.samplePosition, out, announce);
    engine.endBlock (out, announce);
    midi.swapWith (result);
    shownTime = (double) engine.now() / getSampleRate();
}

void SchaduwProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    logicStart.align (*this, midi, audio.getNumSamples());
    result.clear();
    if (! std::exchange (wasBypassed, true))
        engine.bypass ([this] (int sample, const std::uint8_t* data, int size) { result.addEvent (data, size, sample); },
                       [this] (Engine::News what, int note, Engine::Time time) { tell (what, note, time); });
    for (const auto event : midi)
        if (event.numBytes > 0)
            engine.bypassed (event.data, event.numBytes);
    engine.bypassedBlock (audio.getNumSamples());
    result.addEvents (midi, 0, -1, 0);
    midi.swapWith (result);
}

//==============================================================================
void SchaduwProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void SchaduwProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (parameters.state.getType()))
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* SchaduwProcessor::createEditor() { return new SchaduwEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SchaduwProcessor(); }
