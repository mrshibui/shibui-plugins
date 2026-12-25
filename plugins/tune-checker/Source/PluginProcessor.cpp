// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    const auto decimals = juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1); });
    return { std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "limit", 1 }, "Limit",
                 juce::NormalisableRange<float> (1.0f, 25.0f, 0.5f), 5.0f, decimals.withLabel ("cents")),
             std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "reference", 1 }, "Pitch of the A",
                 juce::NormalisableRange<float> (410.0f, 470.0f, 0.5f), 440.0f, decimals.withLabel ("Hz")) };
}

TuneCheckerProcessor::TuneCheckerProcessor (tune::OpenPort openPort)
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "TuneChecker", createLayout()),
      engine (std::move (openPort)),
      limit (parameters.getRawParameterValue ("limit")),
      reference (parameters.getRawParameterValue ("reference"))
{
    if (juce::MessageManager::existsAndIsCurrentThread())
        recall::ports::initialise();
    else
        juce::MessageManager::callAsync ([] { recall::ports::initialise(); });
}

TuneCheckerProcessor::~TuneCheckerProcessor() { cancelPendingUpdate(); }

bool TuneCheckerProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto in = layout.getMainInputChannelSet(), out = layout.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (in == mono && (out == mono || out == stereo)) || (in == stereo && out == stereo);
}

void TuneCheckerProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    const auto inputs = getTotalNumInputChannels();
    for (int c = inputs; c < getTotalNumOutputChannels(); ++c)
        audio.copyFrom (c, 0, audio, 0, 0, audio.getNumSamples());
    engine.setTuning (reference->load(), limit->load());
    engine.push (audio.getArrayOfReadPointers(), inputs, audio.getNumSamples());
}

void TuneCheckerProcessor::changeSettings (const std::function<void (tune::Engine::Settings&)>& change)
{
    engine.changeSettings (change);
    triggerAsyncUpdate();
}

void TuneCheckerProcessor::handleAsyncUpdate()
{
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void TuneCheckerProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    auto state = parameters.copyState();
    const auto settings = engine.getView().settings;
    state.setProperty ("output", juce::String::fromUTF8 (settings.output.name.c_str()), nullptr);
    state.setProperty ("outputId", (int) settings.output.id, nullptr);
    state.setProperty ("channel", settings.channel, nullptr);
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void TuneCheckerProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;
    const auto state = juce::ValueTree::fromXml (*xml);
    parameters.replaceState (state);
    engine.changeSettings ([&] (auto& s)
    {
        s.output = { (int) state.getProperty ("outputId", 0), state.getProperty ("output").toString().toStdString() };
        s.channel = state.getProperty ("channel", 1);
    });
}

juce::AudioProcessorEditor* TuneCheckerProcessor::createEditor() { return new TuneCheckerEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TuneCheckerProcessor(); }
