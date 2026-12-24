// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessor::BusesProperties MorphProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                            .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

MorphProcessor::MorphProcessor()
    : AudioProcessor (makeBuses()), engine ([this] { changed(); })
{
    addParameter (position = new juce::AudioParameterFloat ({ "position", 1 }, "Morph", { 0.0f, 100.0f }, 0.0f,
                                                            juce::AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (
                                                                [] (float v, int) { return juce::String (v, 1); })));
    addParameter (go = new juce::AudioParameterBool ({ "go", 1 }, "Go", false));
    for (auto* p : getParameters())
        p->addListener (this);

    if (juce::MessageManager::existsAndIsCurrentThread())
        recall::ports::initialise();
    else
        juce::MessageManager::callAsync ([] { recall::ports::initialise(); });
}

MorphProcessor::~MorphProcessor()
{
    for (auto* p : getParameters())
        p->removeListener (this);
    engine.shutdown();
    cancelPendingUpdate();
}

bool MorphProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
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

void MorphProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    logicStart.align (*this, midi, audio.getNumSamples());
    if (isNonRealtime())   // a synth cannot play faster than real time
        return;

    morph::MorphClock::Host host;
    if (auto* head = getPlayHead())
        if (const auto info = head->getPosition())
        {
            const auto metre = info->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature {});
            host.barLength = 4.0 * std::max (1, metre.numerator) / std::max (1, metre.denominator);
            host.bpm = info->getBpm().orFallback (120.0);
            if (const auto beat = info->getPpqPosition())
            {
                host.playing = info->getIsPlaying();
                host.beat = *beat;
                host.barStart = info->getPpqPositionOfLastBarStart().orFallback (std::floor (*beat / host.barLength + 1.0e-6) * host.barLength);
            }
        }
    engine.transport (host, audio.getNumSamples() / rate);

    // At the end of a movement the parameter gets its new value. Not on the way: an echo from the host would stop it.
    const auto moving = engine.clock.isMoving();
    if (wasMoving && ! moving)
        triggerAsyncUpdate();
    wasMoving = moving;
}

// Can be called on the audio thread.
void MorphProcessor::parameterValueChanged (int index, float)
{
    if (showing.load() == std::this_thread::get_id())
        return;

    if (index == go->getParameterIndex())
    {
        if (go->get())
        {
            engine.go();
            triggerAsyncUpdate();   // the parameter goes back to off, like a button
        }
    }
    else if (! engine.clock.followsSong)
        engine.setPosition (position->get() / 100.0);
}

void MorphProcessor::handleAsyncUpdate()
{
    showing = std::this_thread::get_id();
    if (go->get())
        *go = false;
    if (! engine.clock.isMoving() && ! engine.clock.followsSong)
        if (const auto now = (float) (100.0 * engine.clock.position()); std::abs (now - position->get()) > 0.01f)
            *position = now;
    showing = std::thread::id();

    if (projectChanged.exchange (false))
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void MorphProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = engine.getState().createXml())
        copyXmlToBinary (*xml, destination);
}

void MorphProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
    {
        engine.setState (juce::ValueTree::fromXml (*xml));
        triggerAsyncUpdate();
    }
}

juce::AudioProcessorEditor* MorphProcessor::createEditor() { return new MorphEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MorphProcessor(); }
