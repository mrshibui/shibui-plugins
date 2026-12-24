// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "CanonEngine.h"

class CanonProcessor final : public juce::AudioProcessor
{
public:
    CanonProcessor();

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

    // For the picture in the editor. Beats run on, also when the host loops.
    struct NoteNews { canon::Engine::News what; int voice, note; double beat; };
    template <typename Callback>
    void readNews (Callback&& callback)      // message thread
    {
        const auto scope = newsFifo.read (newsFifo.getNumReady());
        scope.forEach ([&] (int i) { callback (news[(size_t) i]); });
    }
    double getBeat() const noexcept { return shownBeat.load(); }

    static juce::String describeShift (int steps, int scaleSize);

    juce::AudioProcessorValueTreeState parameters;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    canon::Settings readSettings() const;
    canon::Transport readTransport() const;

    struct VoiceParameters { std::atomic<float> *on, *delay, *shift, *mirror, *level; };
    std::array<VoiceParameters, canon::numVoices> voiceParameters {};
    std::atomic<float> *key, *scale, *axis, *channels, *plays;

    void tell (canon::Engine::News, int voice, int note, double beat);

    canon::Engine engine;
    juce::MidiBuffer result;
    bool wasBypassed = false;

    juce::AbstractFifo newsFifo { 8192 };
    std::array<NoteNews, 8192> news {};
    std::atomic<double> shownBeat { 0.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CanonProcessor)
};
