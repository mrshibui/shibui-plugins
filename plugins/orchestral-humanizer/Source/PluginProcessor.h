// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "Humanizer.h"
#include "Follower.h"
#include "LogicStart.h"

// Starting points per section. They set the sliders and nothing else.
struct SectionPreset
{
    const char* name;
    float timing, drift, breath, velocity, swell, dynamics;
};

inline constexpr std::array<SectionPreset, 4> sectionPresets {{
    // All sections breathe in the same time. With other lengths they pull apart when the whole orchestra plays.
    //              timing  drift  breath  velocity  swell  CC 1
    { "STRINGS",     28.0f, 14.0f,   8.0f,     6.0f,  8.0f, 10.0f },   // many players: wide in time, but even in loudness
    { "WOODWINDS",   18.0f, 10.0f,   8.0f,    18.0f, 12.0f, 12.0f },   // soloists: tighter
    { "BRASS",       22.0f, 12.0f,   8.0f,    16.0f, 16.0f, 14.0f },   // large swells
    { "PERCUSSION",  10.0f,  4.0f,   8.0f,    20.0f,  8.0f,  0.0f },   // tight in time, uneven in force
}};

class HumanizerProcessor final : public juce::AudioProcessor
{
public:
    HumanizerProcessor();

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
    double getTailLengthSeconds() const override { return 0.2; }   // notes on their way out

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void applyPreset (const SectionPreset&);
    bool matchesPreset (const SectionPreset&) const;

    // The newest notes, for the display. Written by the audio thread only.
    struct Dot { float offsetMs; int velocityChange; };
    static constexpr juce::uint32 numDots = 24;
    juce::uint32 getNoteCount() const noexcept { return noteCount.load (std::memory_order_acquire); }
    Dot getDot (juce::uint32 index) const noexcept;

    juce::AudioProcessorValueTreeState parameters;
    conductor::Follower follower;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    Humanizer::Settings readSettings() const;
    using Position = juce::Optional<juce::AudioPlayHead::PositionInfo>;
    double findBeat (const Position&, int numSamples);
    void newInstanceSeed (juce::uint64);

    Humanizer humanizer;
    shibui::LogicStart logicStart;
    juce::MidiBuffer result;
    std::int64_t clock = 0;
    double freeBeat = 0.0, beatsPerSample = 0.0;
    std::uint64_t freeSeed = 0;
    bool wasBypassed = false, wasPlaying = false;

    std::atomic<float>*timing, *drift, *breath, *velocity, *swell, *dynamics, *together, *keyswitches, *take;
    std::atomic<juce::uint64> instanceSeed { 0 };

    std::array<std::atomic<juce::uint32>, numDots> dots {};
    std::atomic<juce::uint32> noteCount { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HumanizerProcessor)
};
