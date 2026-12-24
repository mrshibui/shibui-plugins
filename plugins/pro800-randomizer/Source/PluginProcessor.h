// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "BarClock.h"
#include "RandomizerEngine.h"

// Audio and MIDI pass through unchanged. The engine makes the sounds and talks to the synth.
class RandomizerProcessor final : public juce::AudioProcessor,
                                  private juce::AudioProcessorParameter::Listener,
                                  private juce::AsyncUpdater,
                                  private juce::Timer
{
public:
    RandomizerProcessor();
    ~RandomizerProcessor() override;

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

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

private:
    static BusesProperties makeBuses();
    void parameterValueChanged (int index, float) override;
    void parameterGestureChanged (int, bool) override {}
    void handleAsyncUpdate() override;   // tells the host what changed
    void timerCallback() override;       // lets go of Find

    randomizer::BarClock clock;
    juce::AudioParameterBool* newSound = nullptr;
    juce::AudioParameterBool* vary = nullptr;
    juce::AudioParameterInt* find = nullptr;      // always shows which find is the current sound, or 0
    std::atomic<std::thread::id> showing;         // the thread that is setting a parameter to show it, not to use it
    std::atomic<bool> projectChanged { false };
    bool holdsFind = false;

public:
    RandomizerEngine engine;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RandomizerProcessor)
};
