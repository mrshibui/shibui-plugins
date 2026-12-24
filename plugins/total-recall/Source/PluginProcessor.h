// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "RecallEngine.h"

// Audio and MIDI pass through unchanged. All the work happens in the engine.
class TotalRecallProcessor final : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    TotalRecallProcessor();
    ~TotalRecallProcessor() override;

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return JucePlugin_IsMidiEffect; }
    bool producesMidi() const override { return JucePlugin_IsMidiEffect; }
    bool isMidiEffect() const override { return JucePlugin_IsMidiEffect; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void changeSettings (const std::function<void (RecallEngine::Settings&)>&);

private:
    static BusesProperties makeBuses();
    void handleAsyncUpdate() override;   // tells the host that the project has changed

public:
    RecallEngine engine;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TotalRecallProcessor)
};
