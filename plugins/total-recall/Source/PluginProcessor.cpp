// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessor::BusesProperties TotalRecallProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                            .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

TotalRecallProcessor::TotalRecallProcessor()
    : AudioProcessor (makeBuses()), engine ([this] { triggerAsyncUpdate(); })
{
    if (juce::MessageManager::existsAndIsCurrentThread())
        recall::ports::initialise();
    else
        juce::MessageManager::callAsync ([] { recall::ports::initialise(); });
}

TotalRecallProcessor::~TotalRecallProcessor()
{
    engine.shutdown();
    cancelPendingUpdate();
}

bool TotalRecallProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
   #if JucePlugin_IsMidiEffect
    juce::ignoreUnused (layout);
    return true;
   #else
    const auto out = layout.getMainOutputChannelSet();
    return out == layout.getMainInputChannelSet()
        && (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono());
   #endif
}

void TotalRecallProcessor::changeSettings (const std::function<void (RecallEngine::Settings&)>& change)
{
    engine.changeSettings (change);
    triggerAsyncUpdate();
}

void TotalRecallProcessor::handleAsyncUpdate()
{
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void TotalRecallProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = engine.getState().createXml())
        copyXmlToBinary (*xml, destination);
}

void TotalRecallProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        engine.setState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* TotalRecallProcessor::createEditor() { return new TotalRecallEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TotalRecallProcessor(); }
