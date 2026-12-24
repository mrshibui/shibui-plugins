// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessor::BusesProperties AdemProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

AdemProcessor::AdemProcessor()
    : AudioProcessor (makeBuses()),
      parameters (*this, nullptr, "Adem", createLayout()),
      follower (parameters),
      length (parameters.getRawParameterValue ("length")),
      peak (parameters.getRawParameterValue ("peak")),
      velocity (parameters.getRawParameterValue ("velocity")),
      fade (parameters.getRawParameterValue ("fade")),
      everyNote (parameters.getRawParameterValue ("everyNote")),
      repeat (parameters.getRawParameterValue ("repeat")),
      keyswitches (parameters.getRawParameterValue ("keyswitches")),
      ranges {{ { parameters.getRawParameterValue ("cc1"), parameters.getRawParameterValue ("cc1Low"), parameters.getRawParameterValue ("cc1High") },
                { parameters.getRawParameterValue ("cc11"), parameters.getRawParameterValue ("cc11Low"), parameters.getRawParameterValue ("cc11High") } }}
{
    breather.reset();
}

juce::AudioProcessorValueTreeState::ParameterLayout AdemProcessor::createLayout()
{
    const auto& start = shapePresets[0];
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    const auto add = [&layout] (const char* id, const char* name, float low, float high, float step, float value, const char* unit)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> (low, high, step), value,
            juce::AudioParameterFloatAttributes().withLabel (unit).withStringFromValueFunction (
                [step] (float v, int) { return juce::String (v, step < 0.5f ? 2 : step < 1.0f ? 1 : 0); })));
    };
    const auto addSwitch = [&layout] (const char* id, const char* name, bool value)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, value));
    };
    add ("length",   "Length",   0.5f, 16.0f,  0.5f,  start.length, "beats");
    add ("peak",     "Peak",     0.0f, 100.0f, 1.0f,  start.peak,   "%");
    add ("velocity", "Velocity", 0.0f, 100.0f, 1.0f,  40.0f,        "%");
    add ("fade",     "Fade",     0.0f, 8.0f,   0.25f, start.fade,   "beats");
    add ("cc1Low",   "CC 1 low",   0.0f, 127.0f, 1.0f, 35.0f,  "");
    add ("cc1High",  "CC 1 high",  0.0f, 127.0f, 1.0f, 95.0f,  "");
    add ("cc11Low",  "CC 11 low",  0.0f, 127.0f, 1.0f, 80.0f,  "");
    add ("cc11High", "CC 11 high", 0.0f, 127.0f, 1.0f, 115.0f, "");
    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "keyswitches", 1 }, "Keyswitches below", 0, 60, 21,
        juce::AudioParameterIntAttributes().withStringFromValueFunction (
            [] (int v, int) { return v == 0 ? juce::String ("off") : juce::MidiMessage::getMidiNoteName (v, true, true, 3); })));
    addSwitch ("cc1",       "CC 1",       true);
    addSwitch ("cc11",      "CC 11",      true);
    addSwitch ("everyNote", "Every note", start.everyNote);
    addSwitch ("repeat",    "Repeat",     start.repeat);
    conductor::Follower::addParameters (layout);
    return layout;
}

void AdemProcessor::prepareToPlay (double, int)
{
    breather.reset();
    clock = 0;
    result.ensureSize (16384);
    follower.update();
}

bool AdemProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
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

Breather::Settings AdemProcessor::readSettings() const
{
    Breather::Settings s;
    s.sampleRate = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    s.length = length->load();
    s.peak = peak->load() * 0.01;
    s.velocity = velocity->load() * 0.01;
    s.fade = fade->load();
    s.everyNote = everyNote->load() >= 0.5f;
    s.repeat = repeat->load() >= 0.5f;
    s.keyswitchesBelow = juce::roundToInt (keyswitches->load());
    for (std::size_t i = 0; i < ranges.size(); ++i)
        s.ranges[i] = { ranges[i].on->load() >= 0.5f, juce::roundToInt (ranges[i].low->load()), juce::roundToInt (ranges[i].high->load()) };
    return s;
}

void AdemProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();   // only the VST3 has an audio output, and it is silent
    logicStart.align (*this, midi, audio.getNumSamples());

    if (std::exchange (wasBypassed, false))
    {
        breather.reset();
        clock = 0;
    }

    auto settings = readSettings();
    const auto* head = getPlayHead();
    const auto position = head != nullptr ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>();
    const auto tempo = position.hasValue() ? juce::jlimit (10.0, 1000.0, position->getBpm().orFallback (120.0)) : 120.0;
    breather.setTempo (tempo, settings.sampleRate);
    settings.following = follower.getFollowing (position, tempo / (60.0 * settings.sampleRate), clock);

    result.clear();
    const auto out = [this] (const std::uint8_t* data, int size, std::int64_t time)
    {
        result.addEvent (data, size, (int) (time - clock));
    };
    for (const auto event : midi)
        breather.process (event.data, event.numBytes, clock + event.samplePosition, settings, out);

    const auto end = clock + audio.getNumSamples();
    if (end > clock)
        breather.advance (end - 1, settings, out);
    midi.swapWith (result);
    clock = end;

    const auto state = breather.getState (settings);
    shown.channel = state.channel;
    shown.sounding = state.sounding;
    shown.position = (float) state.position;
    for (std::size_t i = 0; i < state.values.size(); ++i)
    {
        shown.values[i] = state.values[i];
        shown.taken[i] = state.taken[i];
    }
}

void AdemProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    logicStart.align (*this, midi, audio.getNumSamples());
    wasBypassed = true;      // the MIDI passes as it is
    shown.sounding = false;
}

void AdemProcessor::applyPreset (const ShapePreset& preset)
{
    const auto set = [this] (const char* id, float value)
    {
        auto* parameter = parameters.getParameter (id);
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        parameter->endChangeGesture();
    };
    set ("length", preset.length);
    set ("peak", preset.peak);
    set ("fade", preset.fade);
    set ("everyNote", preset.everyNote ? 1.0f : 0.0f);
    set ("repeat", preset.repeat ? 1.0f : 0.0f);
}

bool AdemProcessor::matchesPreset (const ShapePreset& preset) const
{
    const auto isNear = [] (const std::atomic<float>* value, float wanted) { return std::abs (value->load() - wanted) < 0.01f; };
    return isNear (length, preset.length) && isNear (peak, preset.peak) && isNear (fade, preset.fade)
        && isNear (everyNote, preset.everyNote ? 1.0f : 0.0f) && isNear (repeat, preset.repeat ? 1.0f : 0.0f);
}

void AdemProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    const auto state = parameters.copyState();
    follower.save (state);
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void AdemProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (parameters.state.getType()))
        {
            const auto state = juce::ValueTree::fromXml (*xml);
            parameters.replaceState (state.createCopy());
            follower.load (state);
        }
}

juce::AudioProcessorEditor* AdemProcessor::createEditor() { return new AdemEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AdemProcessor(); }
