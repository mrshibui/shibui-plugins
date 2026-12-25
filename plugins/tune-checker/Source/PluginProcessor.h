// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"

// The sound passes through unchanged. All the work happens in the engine.
class TuneCheckerProcessor final : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    explicit TuneCheckerProcessor (tune::OpenPort = tune::openMidiPort);
    ~TuneCheckerProcessor() override;

    void prepareToPlay (double sampleRate, int) override { engine.prepare (sampleRate); }
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void changeSettings (const std::function<void (tune::Engine::Settings&)>&);
    double getLimit() const { return limit->load(); }

    juce::AudioProcessorValueTreeState parameters;
    tune::Engine engine;

private:
    void handleAsyncUpdate() override;   // tells the host that the project has changed

    std::atomic<float>*const limit;
    std::atomic<float>*const reference;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TuneCheckerProcessor)
};
