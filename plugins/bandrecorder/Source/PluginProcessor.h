// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "TapeMachine.h"
#include "Presets.h"

class BandrecorderProcessor final : public juce::AudioProcessor
{
public:
    BandrecorderProcessor();

    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    void releaseResources() override {}
    void reset() override { dropTail = true; }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return TapeMachine::tailSeconds (currentSettings()); }

    // The presets are in the plug-in window. Hosts that restore a program number would overwrite saved settings.
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    TapeMachine::Settings currentSettings() const;
    void applyPreset (int index);
    int findMatchingPreset() const;   // -1 when the settings match none

    juce::AudioProcessorValueTreeState parameters;

    // For the window.
    std::array<std::atomic<float>, 2> meterDb { -90.0f, -90.0f };
    std::atomic<bool> running { false };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void process (juce::AudioBuffer<float>&, bool bypassed);

    TapeMachine machine;
    std::atomic<bool> dropTail { false };

    std::atomic<float> *speed, *drive, *valve, *warmth, *wow, *flutter, *hiss, *mix, *output;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BandrecorderProcessor)
};
