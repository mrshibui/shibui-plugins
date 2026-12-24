// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "Stand.h"

// A point of the arc as it is drawn: both from 0 to 1.
struct ArcPoint
{
    float place, tension;
};
using ArcPoints = std::vector<ArcPoint>;

struct ArcPreset
{
    const char* name;
    ArcPoints points;
};
const std::array<ArcPreset, 4>& getArcPresets();

// Dirigent leaves the audio alone. It only tells other plug-ins how the tension of the song goes.
class DirigentProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    DirigentProcessor();
    ~DirigentProcessor() override;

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

    // Puts the arc on the music stand. Runs by itself, several times per second.
    void publish();

    ArcPoints getPoints() const;
    bool setPoints (const ArcPoints&);          // false, and no change, when they don't make an arc
    double getSongBeats() const;                // the length of the arc in quarter notes
    double getBeatsPerBar() const { return beatsPerBar->load(); }
    conductor::Arc getArc() const;              // in quarter notes

    enum class Status { live, taken, noConnection };
    std::atomic<Status> status { Status::noConnection };
    std::atomic<int> followers { 0 };

    // The song as the host reports it, for the display.
    std::atomic<double> songBeat { 0.0 }, hostBeatsPerBar { 0.0 };

    juce::AudioProcessorValueTreeState parameters;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override { publish(); }
    void readPosition();

    std::atomic<float>*length, *beatsPerBar, *group, *conducting;

    juce::CriticalSection pointsLock, publishing;
    ArcPoints points;

    const std::uint64_t id = (std::uint64_t) juce::Random::getSystemRandom().nextInt64() | 1u;
    conductor::Stand stand;
    int publishedGroup = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DirigentProcessor)
};
