// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // JUCE calls a whole number continuous. Logic then draws a slope from one find to the next, which would play every
    // find in between.
    struct WholeNumber final : juce::AudioParameterInt
    {
        using juce::AudioParameterInt::AudioParameterInt;
        bool isDiscrete() const override { return true; }
    };
}

juce::AudioProcessor::BusesProperties RandomizerProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                            .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

RandomizerProcessor::RandomizerProcessor()
    : AudioProcessor (makeBuses()), engine ([this] { projectChanged = true; triggerAsyncUpdate(); })
{
    addParameter (newSound = new juce::AudioParameterBool ({ "new", 1 }, "New Sound", false));
    addParameter (vary = new juce::AudioParameterBool ({ "vary", 1 }, "Vary", false));
    addParameter (find = new WholeNumber ({ "find", 1 }, "Find", 0, RandomizerEngine::maxFinds, 0,
        juce::AudioParameterIntAttributes().withStringFromValueFunction ([] (int n, int) { return n == 0 ? juce::String ("None") : "Find " + juce::String (n); })
                                           .withValueFromStringFunction ([] (const juce::String& t) { return t.getTrailingIntValue(); })));
    for (auto* p : getParameters())
        p->addListener (this);

    if (juce::MessageManager::existsAndIsCurrentThread())
        recall::ports::initialise();
    else
        juce::MessageManager::callAsync ([] { recall::ports::initialise(); });
}

RandomizerProcessor::~RandomizerProcessor()
{
    for (auto* p : getParameters())
        p->removeListener (this);
    engine.shutdown();
    cancelPendingUpdate();
    stopTimer();
}

bool RandomizerProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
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

void RandomizerProcessor::processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&)
{
    bool playing = false;
    randomizer::BarClock::Lines lines;
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
            if (const auto beat = position->getPpqPosition())
            {
                playing = position->getIsPlaying() && ! isNonRealtime();
                const auto metre = position->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature {});
                const auto bar = position->getPpqPositionOfLastBarStart();
                lines = clock.advance (playing, *beat, bar.hasValue() ? std::optional (*bar) : std::nullopt, metre.numerator, metre.denominator);
            }
    engine.transport (playing, lines.beat, lines.bar);
}

// Can be called on the audio thread.
void RandomizerProcessor::parameterValueChanged (int index, float)
{
    if (showing.load() == std::this_thread::get_id())
        return;

    if (index == newSound->getParameterIndex() || index == vary->getParameterIndex())
    {
        const auto isVary = index == vary->getParameterIndex();
        if ((isVary ? vary : newSound)->get())
        {
            engine.trigger (isVary ? RandomizerEngine::Action::vary : RandomizerEngine::Action::newSound);
            triggerAsyncUpdate();   // the parameter goes back to off, like a button
        }
    }
    else if (find->get() != 0)
        engine.automateFind (find->get());
}

void RandomizerProcessor::handleAsyncUpdate()
{
    const auto changed = projectChanged.exchange (false);
    showing = std::this_thread::get_id();
    if (newSound->get()) *newSound = false;
    if (vary->get())     *vary = false;
    if (const auto number = engine.getFind(); find->get() != number)
    {
        // As a gesture of a moment, like a hand on a knob, so that the host can record the finds you choose. Not while a
        // project opens. Live records them; Logic 12 does not, not even from its own Controls view.
        if (changed && ! std::exchange (holdsFind, true))
            find->beginChangeGesture();
        *find = number;
        if (holdsFind)
            startTimer (200);
    }
    showing = std::thread::id();

    if (changed)
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void RandomizerProcessor::timerCallback()
{
    stopTimer();
    if (std::exchange (holdsFind, false))
        find->endChangeGesture();
}

void RandomizerProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = engine.getState().createXml())
        copyXmlToBinary (*xml, destination);
}

void RandomizerProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
    {
        engine.setState (juce::ValueTree::fromXml (*xml));
        triggerAsyncUpdate();
    }
}

juce::AudioProcessorEditor* RandomizerProcessor::createEditor() { return new RandomizerEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RandomizerProcessor(); }
