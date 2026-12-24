// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

KamerProcessor::KamerProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "Kamer", createLayout())
{
    const auto raw = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    room = raw ("room");
    speaker = raw ("speaker");
    distance = raw ("distance");
    size = raw ("size");
    decay = raw ("decay");
    damping = raw ("damping");
    preDelay = raw ("preDelay");
    character = raw ("character");
    drive = raw ("drive");
    width = raw ("width");
    mix = raw ("mix");
    output = raw ("output");
}

juce::AudioProcessorValueTreeState::ParameterLayout KamerProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto addFloat = [&layout] (const char* id, const char* name, juce::NormalisableRange<float> range,
                                     float initial, const char* unit, int decimals)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, range, initial,
            juce::AudioParameterFloatAttributes()
                .withLabel (unit)
                .withStringFromValueFunction ([decimals] (float v, int)
                    { return decimals == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals); })));
    };
    const auto addChoice = [&layout] (const char* id, const char* name, const auto& list, int initial)
    {
        juce::StringArray names;
        for (const auto& item : list)
            names.add (item.name);
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, names, initial));
    };
    const auto& first = presets[0];
    const juce::NormalisableRange<float> percent { 0.0f, 100.0f, 1.0f };

    addChoice ("room", "Room", rooms, first.room);
    addChoice ("speaker", "Loudspeaker", speakers, first.speaker);
    addFloat ("distance", "Distance", percent, first.distance, "%", 0);
    addFloat ("size", "Size", { 50.0f, 150.0f, 1.0f }, first.size, "%", 0);
    addFloat ("decay", "Decay", { 25.0f, 200.0f, 1.0f }, first.decay, "%", 0);
    addFloat ("damping", "Damping", percent, first.damping, "%", 0);
    addFloat ("preDelay", "Pre-delay", { 0.0f, (float) RoomEngine::maxPreDelayMs, 1.0f }, first.preDelay, "ms", 0);
    addFloat ("character", "Character", percent, first.character, "%", 0);
    addFloat ("drive", "Drive", percent, first.drive, "%", 0);
    addFloat ("width", "Width", percent, first.width, "%", 0);
    addFloat ("mix", "Mix", percent, 100.0f, "%", 0);
    addFloat ("output", "Output", { -24.0f, 12.0f, 0.1f }, first.output, "dB", 1);
    return layout;
}

void KamerProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
    dropTail = false;
}

bool KamerProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto in = layout.getMainInputChannelSet(), out = layout.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (in == mono && out == mono) || (in == mono && out == stereo) || (in == stereo && out == stereo);
}

RoomEngine::Settings KamerProcessor::currentSettings() const
{
    RoomEngine::Settings s;
    s.room = juce::roundToInt (room->load());
    s.speaker = juce::roundToInt (speaker->load());
    s.distance = distance->load() * 0.01;
    s.size = size->load() * 0.01;
    s.decay = decay->load() * 0.01;
    s.damping = damping->load() * 0.01;
    s.preDelayMs = preDelay->load();
    s.character = character->load() * 0.01;
    s.drive = drive->load() * 0.01;
    s.width = width->load() * 0.01;
    s.mix = mix->load() * 0.01;
    s.outputDb = output->load();
    return s;
}

void KamerProcessor::process (juce::AudioBuffer<float>& audio, bool bypassed)
{
    const juce::ScopedNoDenormals noDenormals;
    if (dropTail.exchange (false))
        engine.silence();
    auto settings = currentSettings();
    settings.bypassed = bypassed;

    const auto numOutputs = getTotalNumOutputChannels();
    for (int c = getTotalNumInputChannels(); c < numOutputs; ++c)
        audio.copyFrom (c, 0, audio, 0, 0, audio.getNumSamples());
    engine.process (audio.getArrayOfWritePointers(), numOutputs, audio.getNumSamples(), settings);
}

void KamerProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&)         { process (audio, false); }
void KamerProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) { process (audio, true); }

static std::vector<std::pair<const char*, float>> valuesOf (const Preset& p)
{
    return { { "room", (float) p.room }, { "speaker", (float) p.speaker }, { "distance", p.distance }, { "size", p.size },
             { "decay", p.decay }, { "damping", p.damping }, { "preDelay", p.preDelay }, { "character", p.character },
             { "drive", p.drive }, { "width", p.width }, { "mix", 100.0f }, { "output", p.output } };
}

void KamerProcessor::applyPreset (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) presets.size()))
        return;

    for (const auto& [id, value] : valuesOf (presets[(size_t) index]))
    {
        auto* parameter = parameters.getParameter (id);
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        parameter->endChangeGesture();
    }
}

int KamerProcessor::findMatchingPreset() const
{
    for (size_t i = 0; i < presets.size(); ++i)
    {
        const auto values = valuesOf (presets[i]);
        if (std::all_of (values.begin(), values.end(), [this] (const auto& v)
            {
                const auto* parameter = parameters.getParameter (v.first);
                return std::abs (parameter->getValue() - parameter->convertTo0to1 (v.second)) < 1.0e-3f;
            }))
            return (int) i;
    }
    return -1;
}

void KamerProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void KamerProcessor::setStateInformation (const void* data, int numBytes)
{
    if (const auto xml = getXmlFromBinary (data, numBytes))
        if (xml->hasTagName (parameters.state.getType()))
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* KamerProcessor::createEditor() { return new KamerEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KamerProcessor(); }
