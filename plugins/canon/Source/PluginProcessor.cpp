// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"

using namespace canon;

static juce::String voiceId (int voice, const char* name) { return "voice" + juce::String (voice + 1) + name; }

juce::AudioProcessor::BusesProperties CanonProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

CanonProcessor::CanonProcessor()
    : AudioProcessor (makeBuses()),
      parameters (*this, nullptr, "Canon", createLayout()),
      key (parameters.getRawParameterValue ("key")),
      scale (parameters.getRawParameterValue ("scale")),
      axis (parameters.getRawParameterValue ("axis")),
      channels (parameters.getRawParameterValue ("channels")),
      plays (parameters.getRawParameterValue ("plays"))
{
    voiceParameters[0].on = parameters.getRawParameterValue ("voice1On");
    for (int v = 1; v < numVoices; ++v)
        voiceParameters[(size_t) v] = { parameters.getRawParameterValue (voiceId (v, "On")),
                                        parameters.getRawParameterValue (voiceId (v, "Delay")),
                                        parameters.getRawParameterValue (voiceId (v, "Shift")),
                                        parameters.getRawParameterValue (voiceId (v, "Mirror")),
                                        parameters.getRawParameterValue (voiceId (v, "Velocity")) };
}

juce::String CanonProcessor::describeShift (int steps, int scaleSize)
{
    if (steps == 0)
        return "same";
    const auto number = (steps > 0 ? "+" : "-") + juce::String (std::abs (steps));
    const auto octaves = std::abs (steps) / scaleSize, rest = std::abs (steps) % scaleSize;
    if (rest == 0)
        return number + " (" + juce::String (octaves) + " oct)";
    if (scaleSize != 7)
        return number;
    const char* names[] = { "", "2nd", "3rd", "4th", "5th", "6th", "7th" };
    return number + " (" + (octaves > 0 ? juce::String (octaves) + " oct + " : juce::String()) + names[rest] + ")";
}

juce::AudioProcessorValueTreeState::ParameterLayout CanonProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    StringArray scaleNames;
    for (const auto& s : scales)
        scaleNames.add (s.name);
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key",
        StringArray { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "scale", 1 }, "Scale", scaleNames, 1));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { "axis", 1 }, "Mirror Around", 24, 96, 60,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return MidiMessage::getMidiNoteName (v, true, true, 3); })));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "channels", 1 }, "Channels", StringArray { "As played", "One per voice" }, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "plays", 1 }, "Plays",
        StringArray { "All voices", "Voice 1", "Voice 2", "Voice 3", "Voice 4" }, 0));

    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "voice1On", 1 }, "Voice 1", true));
    const std::array<Voice, 3> defaults {{ { true, 4.0, 7, false, 0.9 }, { false, 8.0, -7, false, 0.9 }, { false, 12.0, 0, true, 0.9 } }};
    for (int v = 1; v < numVoices; ++v)
    {
        const auto name = "Voice " + String (v + 1);
        const auto& d = defaults[(size_t) v - 1];
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { voiceId (v, "On"), 1 }, name, d.on));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { voiceId (v, "Delay"), 1 }, name + " Delay",
            NormalisableRange<float> (0.0f, 32.0f, 0.25f), (float) d.delay,
            AudioParameterFloatAttributes().withLabel ("beats").withStringFromValueFunction ([] (float x, int) { return String (x, 2); })));
        layout.add (std::make_unique<AudioParameterInt> (ParameterID { voiceId (v, "Shift"), 1 }, name + " Shift", -24, 24, d.shift,
            AudioParameterIntAttributes().withLabel ("steps")));
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { voiceId (v, "Mirror"), 1 }, name + " Mirror", d.mirror));
        layout.add (std::make_unique<AudioParameterInt> (ParameterID { voiceId (v, "Velocity"), 1 }, name + " Velocity", 10, 150,
            roundToInt (d.level * 100.0), AudioParameterIntAttributes().withLabel ("%")));
    }
    return layout;
}

Settings CanonProcessor::readSettings() const
{
    Settings s;
    s.voices[0].on = voiceParameters[0].on->load() > 0.5f;
    for (int v = 1; v < numVoices; ++v)
    {
        const auto& p = voiceParameters[(size_t) v];
        s.voices[(size_t) v] = { p.on->load() > 0.5f, (double) p.delay->load(), juce::roundToInt (p.shift->load()),
                                 p.mirror->load() > 0.5f, (double) p.level->load() * 0.01 };
    }
    s.key = juce::roundToInt (key->load());
    s.scale = juce::jlimit (0, (int) scales.size() - 1, juce::roundToInt (scale->load()));
    s.axis = juce::roundToInt (axis->load());
    s.channelPerVoice = channels->load() > 0.5f;
    s.only = juce::roundToInt (plays->load()) - 1;
    return s;
}

Transport CanonProcessor::readTransport() const
{
    Transport t;
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            t.playing = position->getIsPlaying();
            t.looping = position->getIsLooping();
            t.bpm = juce::jlimit (10.0, 1000.0, position->getBpm().orFallback (120.0));
            if (const auto beat = position->getPpqPosition())
            {
                t.hasBeat = true;
                t.beat = *beat;
            }
        }
    return t;
}

void CanonProcessor::applyPreset (int index)
{
    const auto set = [this] (const juce::String& id, float value)
    {
        auto* p = parameters.getParameter (id);
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    };
    // The octave of a preset is seven steps. Other scales have a different number of steps in an octave.
    const auto size = scales[(size_t) juce::roundToInt (scale->load())].size;
    set ("voice1On", 1.0f);
    for (int v = 1; v < numVoices; ++v)
    {
        const auto& voice = presets[(size_t) index].voices[(size_t) v - 1];
        auto shift = voice.shift;
        if (size != 7)
        {
            const auto semitones = fromDegree ({ shift, 0 }, 0, scales[1]);
            shift = toDegree (semitones, 0, scales[(size_t) juce::roundToInt (scale->load())]).step;
        }
        set (voiceId (v, "Delay"), (float) voice.delay);
        set (voiceId (v, "Shift"), (float) shift);
        set (voiceId (v, "Mirror"), voice.mirror ? 1.0f : 0.0f);
        set (voiceId (v, "Velocity"), (float) (voice.level * 100.0));
        set (voiceId (v, "On"), voice.on ? 1.0f : 0.0f);
    }
}

//==============================================================================
void CanonProcessor::prepareToPlay (double, int)
{
    engine.reset();
    result.ensureSize (32768);
}

bool CanonProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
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

void CanonProcessor::tell (Engine::News what, int voice, int note, double beat)
{
    newsFifo.write (1).forEach ([&] (int i) { news[(size_t) i] = { what, voice, note, beat }; });   // full: the editor is closed
}

void CanonProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();   // only the VST3 has an audio output, and it is silent

    result.clear();
    const auto out = [this] (int sample, const std::uint8_t* data, int size) { result.addEvent (data, size, sample); };
    const auto announce = [this] (Engine::News what, int voice, int note, double beat) { tell (what, voice, note, beat); };
    wasBypassed = false;

    engine.beginBlock (readSettings(), readTransport(), getSampleRate(), audio.getNumSamples(), out, announce);
    for (const auto event : midi)
        if (event.numBytes > 0)
            engine.input (event.data, event.numBytes, event.samplePosition, out, announce);
    engine.endBlock (out);
    midi.swapWith (result);
    shownBeat = engine.now();
}

void CanonProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    result.clear();
    if (! std::exchange (wasBypassed, true))
        engine.stop ([this] (int sample, const std::uint8_t* data, int size) { result.addEvent (data, size, sample); },
                     [this] (Engine::News what, int voice, int note, double beat) { tell (what, voice, note, beat); });
    result.addEvents (midi, 0, -1, 0);
    midi.swapWith (result);
}

//==============================================================================
void CanonProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void CanonProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (parameters.state.getType()))
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* CanonProcessor::createEditor() { return new CanonEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CanonProcessor(); }
