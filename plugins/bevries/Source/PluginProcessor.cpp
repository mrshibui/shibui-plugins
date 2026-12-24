// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

BevriesProcessor::BevriesProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "Bevries", createLayout())
{
    const auto raw = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    freeze = raw ("freeze");
    follow = raw ("follow");
    replace = raw ("replace");
    moment = raw ("moment");
    fadeIn = raw ("fadeIn");
    fadeOut = raw ("fadeOut");
    endsAfter = raw ("endsAfter");
    movement = raw ("movement");
    width = raw ("width");
    octave = raw ("octave");
    lowCut = raw ("lowCut");
    highCut = raw ("highCut");
    mix = raw ("mix");
    output = raw ("output");
}

juce::AudioProcessorValueTreeState::ParameterLayout BevriesProcessor::createLayout()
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
    const auto addSwitch = [&layout] (const char* id, const char* name, bool initial)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, initial));
    };
    const auto logarithmic = [] (float low, float high, float step)
    {
        return juce::NormalisableRange<float> (low, high,
            [] (float a, float b, float t) { return a * std::pow (b / a, t); },
            [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); },
            [step] (float a, float b, float v) { return juce::jlimit (a, b, std::round (v / step) * step); });
    };
    const auto& first = presets[0];
    const juce::NormalisableRange<float> percent { 0.0f, 100.0f, 1.0f };

    addSwitch ("freeze", "Freeze", false);
    addSwitch ("follow", "Follow attacks", first.follow);
    addSwitch ("replace", "Mute input", first.replace);
    addFloat ("moment", "Moment", { 0.0f, 2.0f, 0.05f }, first.moment, "s", 2);
    addFloat ("movement", "Movement", percent, first.movement, "%", 0);
    addFloat ("width", "Width", percent, first.width, "%", 0);
    addFloat ("octave", "Octave up", percent, first.octave, "%", 0);
    addFloat ("lowCut", "Low cut", logarithmic (20.0f, 1000.0f, 1.0f), first.lowCut, "Hz", 0);
    addFloat ("highCut", "High cut", logarithmic (500.0f, 20000.0f, 10.0f), first.highCut, "Hz", 0);
    addFloat ("fadeIn", "Fade in", logarithmic (0.05f, 20.0f, 0.05f), first.fadeIn, "s", 2);
    addFloat ("fadeOut", "Fade out", logarithmic (0.05f, 30.0f, 0.05f), first.fadeOut, "s", 2);
    addFloat ("endsAfter", "Ends after", logarithmic (5.0f, 600.0f, 1.0f), 60.0f, "s", 0);
    addFloat ("mix", "Mix", percent, 50.0f, "%", 0);
    addFloat ("output", "Output", { -24.0f, 12.0f, 0.1f }, 0.0f, "dB", 1);
    return layout;
}

void BevriesProcessor::prepareToPlay (double sampleRate, int) { engine.prepare (sampleRate); }

bool BevriesProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto in = layout.getMainInputChannelSet(), out = layout.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (in == mono && out == mono) || (in == mono && out == stereo) || (in == stereo && out == stereo);
}

FreezeEngine::Settings BevriesProcessor::currentSettings() const
{
    FreezeEngine::Settings s;
    s.freeze = freeze->load() > 0.5f;
    s.follow = follow->load() > 0.5f;
    s.replace = replace->load() > 0.5f;
    s.momentSeconds = moment->load();
    s.fadeInSeconds = fadeIn->load();
    s.fadeOutSeconds = fadeOut->load();
    s.endsAfterSeconds = endsAfter->load();
    s.movement = movement->load() * 0.01;
    s.width = width->load() * 0.01;
    s.octave = octave->load() * 0.01;
    s.lowCut = lowCut->load();
    s.highCut = highCut->load();
    s.mix = mix->load() * 0.01;
    s.outputDb = output->load();
    return s;
}

double BevriesProcessor::getTailLengthSeconds() const { return endsAfter->load(); }

void BevriesProcessor::process (juce::AudioBuffer<float>& audio, bool bypassed)
{
    const juce::ScopedNoDenormals noDenormals;
    auto settings = currentSettings();
    settings.bypassed = bypassed;
    if (const auto* transport = getPlayHead())
        if (const auto position = transport->getPosition())
            settings.playing = position->getIsPlaying();

    const auto numOutputs = getTotalNumOutputChannels();
    for (int c = getTotalNumInputChannels(); c < numOutputs; ++c)
        audio.copyFrom (c, 0, audio, 0, 0, audio.getNumSamples());
    engine.process (audio.getArrayOfWritePointers(), numOutputs, audio.getNumSamples(), settings);
}

void BevriesProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&)         { process (audio, false); }
void BevriesProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) { process (audio, true); }

static std::array<std::pair<const char*, float>, 10> valuesOf (const Preset& p)
{
    return { { { "follow", p.follow ? 1.0f : 0.0f }, { "replace", p.replace ? 1.0f : 0.0f }, { "moment", p.moment },
               { "fadeIn", p.fadeIn }, { "fadeOut", p.fadeOut }, { "movement", p.movement }, { "width", p.width },
               { "octave", p.octave }, { "lowCut", p.lowCut }, { "highCut", p.highCut } } };
}

void BevriesProcessor::applyPreset (int index)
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

int BevriesProcessor::findMatchingPreset() const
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

void BevriesProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void BevriesProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (parameters.state.getType()))
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* BevriesProcessor::createEditor() { return new BevriesEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BevriesProcessor(); }
