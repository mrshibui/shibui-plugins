// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "Harmonie.h"
#include "LogicStart.h"

// Starting points. They set the sort of chords, and leave the key and the other controls alone.
struct StylePreset
{
    const char* name;
    harmonie::Colour colour;
    harmonie::Spacing spacing;
    int voices, motion, change;
};

inline constexpr std::array<StylePreset, 4> stylePresets {{
    { "CHORALE",   harmonie::Colour::triads,   harmonie::Spacing::open,  4, 60, 0 },
    { "CINEMATIC", harmonie::Colour::ninths,   harmonie::Spacing::wide,  5, 50, 3 },
    { "JAZZ",      harmonie::Colour::sevenths, harmonie::Spacing::close, 5, 70, 0 },
    { "ORGANUM",   harmonie::Colour::fifths,   harmonie::Spacing::close, 3, 60, 0 },
}};

class HarmonieProcessor final : public juce::AudioProcessor
{
public:
    HarmonieProcessor();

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
    double getTailLengthSeconds() const override { return 8.0; }   // a chord can go on until its bar is over

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void applyPreset (const StylePreset&);
    bool matchesPreset (const StylePreset&) const;
    harmonie::Settings readSettings() const;

    static constexpr int historyLength = 6;
    struct Shown
    {
        std::array<harmonie::Choice, historyLength> history;      // the newest first
        int numChords = 0, melody = -1;
        bool sounding = false;
    };
    Shown getShown() const
    {
        const juce::SpinLock::ScopedLockType lock (shownLock);
        return shown;
    }

    juce::AudioProcessorValueTreeState parameters;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    bool updatePosition (int numSamples);
    void updateShown();

    harmonie::Engine engine;
    harmonie::Position position;
    double nextBeat = 0.0;
    juce::MidiBuffer result;
    std::int64_t clock = 0;
    bool wasBypassed = false;

    mutable juce::SpinLock shownLock;
    Shown shown;
    std::uint32_t countShown = 0;

    std::array<std::atomic<float>*, harmonie::numDegrees> chordFor;
    std::atomic<float>*key, *scale, *colour, *spacing, *voices, *motion, *borrow, *lowest, *change, *velocity, *overlap, *hold, *singleLine, *melody, *keyswitches;
    shibui::LogicStart logicStart;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HarmonieProcessor)
};
