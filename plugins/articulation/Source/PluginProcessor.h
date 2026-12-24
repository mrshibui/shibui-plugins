// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "LogicStart.h"
#include "Presets.h"

class ArticulationProcessor final : public juce::AudioProcessor
{
public:
    ArticulationProcessor();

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
    double getTailLengthSeconds() const override { return 0.5; }   // notes on their way out

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    articulation::Settings getSettings() const;
    int getFamily() const { return (int) values.family->load(); }

    // For the window.
    struct LastNote { int way, velocity, lengthMs; juce::uint32 count; };
    LastNote getLastNote() const { return { shownWay, shownVelocity, shownLength, shownCount }; }

    static constexpr int minShortMs = 60, maxShortMs = 400, minVeryShortMs = 20, maxVeryShortMs = 200;
    static constexpr std::array<const char*, articulation::numWays> keyIds {
        "legatoKey", "longKey", "shortKey", "veryShortKey", "softShortKey" };
    juce::AudioProcessorValueTreeState parameters;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void showLastNote();

    struct
    {
        std::atomic<float> *family, *firstKey, *shortMs, *veryShortMs, *softBelow, *live, *legatoStart;
        std::array<std::atomic<float>*, articulation::numWays> keys;
    } values;

    // Audio thread only.
    articulation::Engine engine;
    juce::MidiBuffer result;
    std::int64_t clock = 0;
    bool wasBypassed = false;

    std::atomic<int> shownWay { -1 }, shownVelocity { 0 }, shownLength { 0 };
    std::atomic<juce::uint32> shownCount { 0 };
    shibui::LogicStart logicStart;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArticulationProcessor)
};
