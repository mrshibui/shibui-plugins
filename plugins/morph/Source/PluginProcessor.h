// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "LogicStart.h"
#include "MorphEngine.h"

// Audio and MIDI pass through unchanged. The engine keeps the sounds and talks to the synth.
class MorphProcessor final : public juce::AudioProcessor,
                             private juce::AudioProcessorParameter::Listener,
                             private juce::AsyncUpdater
{
public:
    MorphProcessor();
    ~MorphProcessor() override;

    void prepareToPlay (double newRate, int) override { rate = newRate; }
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlockBypassed;
    void processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override { logicStart.align (*this, midi, audio.getNumSamples()); }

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

    void changed() { projectChanged = true; triggerAsyncUpdate(); }   // something that the project has to save

private:
    static BusesProperties makeBuses();
    void parameterValueChanged (int index, float) override;
    void parameterGestureChanged (int, bool) override {}
    void handleAsyncUpdate() override;

    juce::AudioParameterBool* go = nullptr;
    std::atomic<std::thread::id> showing;   // the thread that is setting a parameter to show it, not to use it
    std::atomic<bool> projectChanged { false };
    bool wasMoving = false;
    double rate = 48000.0;
    shibui::LogicStart logicStart;

public:
    juce::AudioParameterFloat* position = nullptr;
    MorphEngine engine;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MorphProcessor)
};
