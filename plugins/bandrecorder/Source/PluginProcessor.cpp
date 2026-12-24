// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

BandrecorderProcessor::BandrecorderProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "Bandrecorder", createLayout())
{
    const auto raw = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    speed = raw ("speed");
    drive = raw ("drive");
    valve = raw ("valve");
    warmth = raw ("warmth");
    wow = raw ("wow");
    flutter = raw ("flutter");
    hiss = raw ("hiss");
    mix = raw ("mix");
    output = raw ("output");
}

juce::AudioProcessorValueTreeState::ParameterLayout BandrecorderProcessor::createLayout()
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
    const auto& first = presets[0];
    const juce::NormalisableRange<float> percent { 0.0f, 100.0f, 1.0f };

    juce::StringArray speedNames;
    for (const auto& s : TapeMachine::speeds)
        speedNames.add (s.name);
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "speed", 1 }, "Tape speed", speedNames, first.speed));
    addFloat ("drive", "Drive", percent, first.drive, "%", 0);
    addFloat ("valve", "Valve", percent, first.valve, "%", 0);
    addFloat ("warmth", "Warmth", { 0.0f, 200.0f, 1.0f }, first.warmth, "%", 0);
    addFloat ("wow", "Wow", { 0.0f, (float) TapeMachine::maxWowPercent, 0.01f }, first.wow, "%", 2);
    addFloat ("flutter", "Flutter", { 0.0f, (float) TapeMachine::maxFlutterPercent, 0.01f }, first.flutter, "%", 2);
    addFloat ("hiss", "Hiss", percent, first.hiss, "%", 0);
    addFloat ("mix", "Mix", percent, 100.0f, "%", 0);
    addFloat ("output", "Output", { -24.0f, 12.0f, 0.1f }, first.output, "dB", 1);
    return layout;
}

void BandrecorderProcessor::prepareToPlay (double sampleRate, int)
{
    // Every copy gets hiss of its own. The same hiss on many tracks would add up twice as fast.
    machine.prepare (sampleRate, (juce::uint32) juce::Random::getSystemRandom().nextInt() | 1u);
    setLatencySamples (machine.latencySamples());
    dropTail = false;
}

bool BandrecorderProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto in = layout.getMainInputChannelSet(), out = layout.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (in == mono && out == mono) || (in == mono && out == stereo) || (in == stereo && out == stereo);
}

TapeMachine::Settings BandrecorderProcessor::currentSettings() const
{
    TapeMachine::Settings s;
    s.speed = juce::roundToInt (speed->load());
    s.drive = drive->load() * 0.01;
    s.valve = valve->load() * 0.01;
    s.warmth = warmth->load() * 0.01;
    s.wowPercent = wow->load();
    s.flutterPercent = flutter->load();
    s.hiss = hiss->load() * 0.01;
    s.mix = mix->load() * 0.01;
    s.outputDb = output->load();
    return s;
}

void BandrecorderProcessor::process (juce::AudioBuffer<float>& audio, bool bypassed)
{
    const juce::ScopedNoDenormals noDenormals;
    if (dropTail.exchange (false))
        machine.silence();
    auto settings = currentSettings();
    settings.bypassed = bypassed;

    // While the project stands still the machine runs on by itself.
    if (auto* transport = getPlayHead())
        if (const auto position = transport->getPosition(); position.hasValue() && position->getIsPlaying())
            if (const auto samples = position->getTimeInSamples())
                machine.moveTo ((double) *samples);

    const auto numOutputs = getTotalNumOutputChannels();
    for (int c = getTotalNumInputChannels(); c < numOutputs; ++c)
        audio.copyFrom (c, 0, audio, 0, 0, audio.getNumSamples());
    machine.process (audio.getArrayOfWritePointers(), numOutputs, audio.getNumSamples(), settings);

    for (int c = 0; c < 2; ++c)
        meterDb[(size_t) c] = (float) machine.meterDb (juce::jmin (c, numOutputs - 1));
    running = ! machine.isIdle();
}

void BandrecorderProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&)         { process (audio, false); }
void BandrecorderProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) { process (audio, true); }

static std::vector<std::pair<const char*, float>> valuesOf (const Preset& p)
{
    return { { "speed", (float) p.speed }, { "drive", p.drive }, { "valve", p.valve }, { "warmth", p.warmth }, { "wow", p.wow },
             { "flutter", p.flutter }, { "hiss", p.hiss }, { "mix", 100.0f }, { "output", p.output } };
}

void BandrecorderProcessor::applyPreset (int index)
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

int BandrecorderProcessor::findMatchingPreset() const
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

void BandrecorderProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void BandrecorderProcessor::setStateInformation (const void* data, int numBytes)
{
    if (const auto xml = getXmlFromBinary (data, numBytes))
        if (xml->hasTagName (parameters.state.getType()))
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* BandrecorderProcessor::createEditor() { return new BandrecorderEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BandrecorderProcessor(); }
