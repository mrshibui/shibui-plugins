// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessor::BusesProperties LoopGuardProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

LoopGuardProcessor::LoopGuardProcessor()
    : AudioProcessor (makeBuses()),
      parameters (*this, nullptr, "MidiLoopGuard", createLayout()),
      windowMs (parameters.getRawParameterValue ("window")),
      guardNoteOff (parameters.getRawParameterValue ("noteOff")),
      guardCC (parameters.getRawParameterValue ("cc"))
{
}

juce::AudioProcessorValueTreeState::ParameterLayout LoopGuardProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "window", 1 }, "Window",
        juce::NormalisableRange<float> (1.0f, 50.0f, 0.5f), 10.0f,
        juce::AudioParameterFloatAttributes()
            .withLabel ("ms")
            .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1); })));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "noteOff", 1 }, "Guard Note Off", true));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "cc", 1 }, "Guard CC", false));
    return layout;
}

void LoopGuardProcessor::prepareToPlay (double, int)
{
    guard.reset();
    clock = 0;
    filtered.ensureSize (4096);
}

bool LoopGuardProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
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

// Is the Note Off at this position directly replaced by a new Note On for the same note, at the same sample?
static bool isRetriggered (juce::MidiBufferIterator position, juce::MidiBufferIterator end)
{
    const auto off = *position;
    if (off.numBytes != 3 || ! off.getMessage().isNoteOff())
        return false;

    while (++position != end && (*position).samplePosition == off.samplePosition)
    {
        const auto next = *position;
        if (next.numBytes == 3 && next.data[0] == (0x90 | (off.data[0] & 0x0f)) && next.data[1] == off.data[1] && next.data[2] > 0)
            return true;
    }
    return false;
}

void LoopGuardProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();   // only the VST3 has an audio output, and it is silent

    if (std::exchange (wasBypassed, false))
        guard.reset();

    const auto samplesPerMs = getSampleRate() * 0.001;
    const LoopGuard::Settings settings {
        (std::int64_t) std::llround ((double) windowMs->load() * samplesPerMs),
        guardNoteOff->load() > 0.5f,
        guardCC->load() > 0.5f
    };

    filtered.clear();
    for (auto position = midi.begin(); position != midi.end(); ++position)
    {
        const auto event = *position;
        seenCount.fetch_add (1, std::memory_order_relaxed);
        const auto result = guard.process (event.data, event.numBytes, clock + event.samplePosition, settings,
                                           isRetriggered (position, midi.end()));

        if (result.passes())
        {
            filtered.addEvent (event.data, event.numBytes, event.samplePosition);
            continue;
        }

        const auto gapTenths = (juce::uint64) juce::jlimit (0.0, 65535.0, (double) result.gapSamples / samplesPerMs * 10.0);
        lastBlocked.store (((juce::uint64) result.blocked << 32) | ((juce::uint64) (event.data[0] & 0x0f) << 24)
                               | ((juce::uint64) event.data[1] << 16) | gapTenths,
                           std::memory_order_relaxed);
        blockedCount.fetch_add (1, std::memory_order_release);
    }
    midi.swapWith (filtered);
    clock += audio.getNumSamples();
}

void LoopGuardProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    audio.clear();
    wasBypassed = true;
}

LoopGuardProcessor::Blocked LoopGuardProcessor::getLastBlocked() const noexcept
{
    const auto packed = lastBlocked.load (std::memory_order_relaxed);
    return { (LoopGuard::Kind) ((packed >> 32) & 0xff), (int) ((packed >> 24) & 0xff) + 1,
             (int) ((packed >> 16) & 0xff), (float) (packed & 0xffff) * 0.1f };
}

void LoopGuardProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void LoopGuardProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (parameters.state.getType()))
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* LoopGuardProcessor::createEditor() { return new LoopGuardEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LoopGuardProcessor(); }
