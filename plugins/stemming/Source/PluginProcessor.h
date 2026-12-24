// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "LogicStart.h"
#include "Retuner.h"
#include "Session.h"
#include "Tuning.h"

class StemmingProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    StemmingProcessor();
    ~StemmingProcessor() override { stopTimer(); }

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

    int getTuning() const { return juce::roundToInt (values.tuning->load()); }
    int getKey() const { return juce::roundToInt (values.key->load()); }
    double getPitch() const { return values.pitch->load(); }          // of the A, in Hz
    stemming::Cents getCents() const;                                 // from equal temperament, without the pitch of the A
    stemming::Settings getSettings() const;                           // for the bends, with the pitch of the A
    std::array<double, 128> getFrequencies() const;                   // for MTS-ESP

    // Message thread.
    juce::String getTuningName() const;
    void setOwnTuning (const juce::String& name, const stemming::Cents&);
    void setOwnNote (int note, double cents);
    stemming::Session& getSession() { return session; }

    std::uint32_t getSoundingNotes() const { return sounding; }
    bool isChordInOneLine() const { return chordInOneLine; }

    static const std::array<juce::String, 12>& ownIds();
    juce::AudioProcessorValueTreeState parameters;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override;

    struct
    {
        std::atomic<float> *tuning, *key, *pitch, *method, *lineRange, *chordRange;
        std::array<std::atomic<float>*, 12> own;
    } values;

    // Audio thread only.
    stemming::Retuner retuner;
    juce::MidiBuffer result;

    stemming::Session session;                                        // message thread only
    std::atomic<bool> bypassed { false }, chordInOneLine { false };
    std::atomic<std::uint32_t> sounding { 0 };
    shibui::LogicStart logicStart;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StemmingProcessor)
};
