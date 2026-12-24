// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "Breather.h"
#include "Follower.h"
#include "LogicStart.h"

// Starting points. They set the shape of the swell and leave the ranges of the controllers alone.
struct ShapePreset
{
    const char* name;
    float length, peak, fade;
    bool everyNote, repeat;
};

inline constexpr std::array<ShapePreset, 4> shapePresets {{
    //               length   peak  fade
    { "SWELL",        4.0f,  50.0f, 1.0f, false, false },
    { "CRESCENDO",    4.0f, 100.0f, 0.5f, false, false },
    { "DIMINUENDO",   4.0f,   0.0f, 1.0f, true,  false },
    { "WAVES",        4.0f,  50.0f, 2.0f, false, true  },
}};

class AdemProcessor final : public juce::AudioProcessor
{
public:
    AdemProcessor();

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
    double getTailLengthSeconds() const override { return 8.0; }   // the fade after the last note

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void applyPreset (const ShapePreset&);
    bool matchesPreset (const ShapePreset&) const;
    Breather::Settings readSettings() const;

    // The channel that played the newest note, for the display. Written by the audio thread only.
    struct Shown
    {
        std::atomic<int> channel { 0 };
        std::atomic<bool> sounding { false };
        std::atomic<float> position { 0.0f };
        std::array<std::atomic<int>, Breather::numControllers> values { -1, -1 };
        std::array<std::atomic<bool>, Breather::numControllers> taken { false, false };
    } shown;

    juce::AudioProcessorValueTreeState parameters;
    conductor::Follower follower;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    Breather breather;
    juce::MidiBuffer result;
    std::int64_t clock = 0;
    bool wasBypassed = false;

    std::atomic<float>*length, *peak, *velocity, *fade, *everyNote, *repeat, *keyswitches;
    struct RangeParameters { std::atomic<float>*on, *low, *high; };
    std::array<RangeParameters, Breather::numControllers> ranges;
    shibui::LogicStart logicStart;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AdemProcessor)
};
