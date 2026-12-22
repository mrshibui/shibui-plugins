// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "LoopGuard.h"

class LoopGuardProcessor final : public juce::AudioProcessor
{
public:
    LoopGuardProcessor();

    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return JucePlugin_IsMidiEffect; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // The most recent blocked message, for the display.
    struct Blocked
    {
        LoopGuard::Kind kind;
        int channel, number;
        float gapMs;
    };
    Blocked getLastBlocked() const noexcept;
    juce::uint32 getBlockedCount() const noexcept { return blockedCount.load (std::memory_order_acquire); }
    juce::uint32 getSeenCount() const noexcept    { return seenCount.load (std::memory_order_relaxed); }

    juce::AudioProcessorValueTreeState parameters;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    LoopGuard guard;
    juce::MidiBuffer filtered;
    std::int64_t clock = 0;
    bool wasBypassed = false;

    std::atomic<float>* windowMs;
    std::atomic<float>* guardNoteOff;
    std::atomic<float>* guardCC;

    std::atomic<juce::uint32> blockedCount { 0 }, seenCount { 0 };
    std::atomic<juce::uint64> lastBlocked { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoopGuardProcessor)
};
