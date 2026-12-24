// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "LogicStart.h"
#include "MusicXml.h"
#include "SharedScore.h"

class PartituurProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    PartituurProcessor();
    ~PartituurProcessor() override;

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

    // For the editor, on the message thread.
    partituur::Settings getSettings() const;
    void edit (const std::function<void (partituur::Settings&)>&);
    int getLinkLetter() const { return getShared()->letter; }
    void setLinkLetter (int letter);            // 0 = not linked, 1 to 4 = A to D
    std::uint64_t getRevision() const { return getShared()->revision.load(); }
    partituur::Take getTake() const;
    partituur::Score getScore() const;
    void clear();
    bool save (const juce::File&) const;        // the title of the score is the name of the file

    void collect();                             // moves what was played to the score; the timer does this as well
    juce::uint32 getNoteCount() const noexcept { return notesPlayed.load(); }
    bool isWriting() const noexcept { return writing.load(); }

    juce::AudioProcessorValueTreeState parameters;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    partituur::SharedScorePtr getShared() const;
    void setShared (partituur::SharedScorePtr);
    void timerCallback() override { collect(); }
    void follow (juce::MidiBuffer&, int numSamples, bool listen);
    void push (partituur::Event);

    juce::SharedResourcePointer<partituur::LinkRegistry> registry;
    mutable juce::CriticalSection sharedLock;   // guards the pointer
    partituur::SharedScorePtr shared;
    juce::CriticalSection collectLock;          // guards the recorder and the reading side of the queue
    partituur::Recorder recorder;

    std::atomic<float>* writes;
    std::atomic<float>* listens;

    // From the audio thread to the timer.
    static constexpr int queueSize = 32768;
    juce::AbstractFifo queue { queueSize };
    std::vector<partituur::Event> events { (size_t) queueSize };
    std::atomic<juce::uint32> notesPlayed { 0 };
    std::atomic<bool> writing { false };

    // Audio thread only.
    bool running = false;
    int part = -1, num = 4, den = 4;
    double expected = 0, bpm = 0, barStart = 0, lastPushed = 0;
    shibui::LogicStart logicStart;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PartituurProcessor)
};
