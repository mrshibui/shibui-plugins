// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "LogicStart.h"
#include "ShadowEngine.h"

class SchaduwProcessor final : public juce::AudioProcessor
{
public:
    SchaduwProcessor();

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
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void applyPreset (int index);            // message thread
    schaduw::Settings readSettings() const;

    // For the picture in the editor. Times are in seconds and only run forward.
    struct NoteNews { schaduw::Engine::News what; int note; double time; };
    template <typename Callback>
    void readNews (Callback&& callback)      // message thread
    {
        const auto scope = newsFifo.read (newsFifo.getNumReady());
        scope.forEach ([&] (int i) { callback (news[(size_t) i]); });
    }
    double getTime() const noexcept { return shownTime.load(); }

    static juce::String describeShift (int semitones);

    juce::AudioProcessorValueTreeState parameters;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void tell (schaduw::Engine::News, int note, schaduw::Engine::Time);

    std::atomic<float> *on, *plays, *channel, *follow, *low, *high, *margin, *fromVelocity, *skip,
                       *shift, *later, *velocity, *dynamics;

    schaduw::Engine engine;
    juce::MidiBuffer result;
    bool wasBypassed = false;

    juce::AbstractFifo newsFifo { 8192 };
    std::array<NoteNews, 8192> news {};
    std::atomic<double> shownTime { 0.0 };
    shibui::LogicStart logicStart;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SchaduwProcessor)
};
