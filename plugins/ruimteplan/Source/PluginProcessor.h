// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "StageEngine.h"
#include "StageLink.h"

class RuimteplanProcessor final : public juce::AudioProcessor
{
public:
    RuimteplanProcessor();
    ~RuimteplanProcessor() override;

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
    double getTailLengthSeconds() const override { return StageEngine::tailSeconds (currentSettings()); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    void updateTrackProperties (const TrackProperties&) override;

    StageEngine::Settings currentSettings() const;
    int getSection() const;
    bool isLinked() const { return value ("link") > 0.5f; }
    juce::String getTrackName() const;
    float getLevel() const { return level.load(); }                    // 0 to 1, for the stage

    // For the window, on the message thread. "All" means this copy and, when it is linked, every other linked copy.
    float value (const char* id) const { return parameters.getRawParameterValue (id)->load(); }
    void set (const char* id, float newValue);
    void setForAll (const char* id, float newValue);
    void forAll (const std::function<void (RuimteplanProcessor&)>&);
    void chooseSection (int index);                                    // takes its seat in the seating of the others
    void takeSeat (int seating);
    int findSeating (bool includingThis = true);                       // -1 when somebody sits somewhere else

    juce::AudioProcessorValueTreeState parameters;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void process (juce::AudioBuffer<float>&, bool bypassed);

    StageEngine engine;
    std::atomic<bool> dropTail { false };
    std::atomic<float> level { 0.0f };
    juce::CriticalSection trackLock;
    juce::String trackName;
    juce::SharedResourcePointer<StageLink> stage;

    std::atomic<float> *source, *x, *depth, *width, *players, *air, *hall, *hallAmount, *decay, *output, *seatX, *seatDepth, *seatWidth;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RuimteplanProcessor)
};
