// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "Sequencer.h"
#include "SharedPattern.h"
#include "LogicStart.h"

class KringloopProcessor final : public juce::AudioProcessor,
                                 private juce::AudioProcessorParameter::Listener,
                                 private juce::Timer
{
public:
    KringloopProcessor();
    ~KringloopProcessor() override;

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
    kringloop::Document getDocument() const { return getShared()->read(); }
    std::uint32_t getRevision() const       { return getShared()->revision.load(); }
    int getScene() const                    { return getShared()->scene.load(); }
    void selectScene (int);
    // Changes with the same key shortly after each other are one undo step.
    void edit (const juce::String& key, const std::function<void (kringloop::Document&)>&);
    bool canUndo() const { return ! getShared()->past.empty(); }
    bool canRedo() const { return ! getShared()->future.empty(); }
    void undo() { stepHistory (getShared()->past, getShared()->future); }
    void redo() { stepHistory (getShared()->future, getShared()->past); }

    int getLinkLetter() const { return getShared()->letter; }
    void setLinkLetter (int letter);         // 0 = not linked, 1 to 4 = A to D

    // What the host does with this plug-in. notCalled: the host has not asked for a block for a while. Logic does that
    // on a track without an instrument and when the plug-in is switched off; the plug-in cannot see if the host plays.
    enum class HostState { notCalled, bypassed, stopped, playing };
    struct Display { bool playing; double beat, bpm; int scene; HostState state; };
    Display getDisplay() const noexcept;

    juce::AudioProcessorValueTreeState parameters;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    void parameterValueChanged (int, float) override;
    void parameterGestureChanged (int, bool) override {}
    void timerCallback() override;

    kringloop::SharedPatternPtr getShared() const;
    void setShared (kringloop::SharedPatternPtr);
    void stepHistory (std::vector<kringloop::Document>& from, std::vector<kringloop::Document>& to);
    void showSceneInHost (int);
    kringloop::Sequencer::Transport readTransport (int numSamples);

    juce::SharedResourcePointer<kringloop::LinkRegistry> registry;
    mutable juce::SpinLock sharedLock;       // guards the pointer; only held while it is copied
    kringloop::SharedPatternPtr shared;

    juce::AudioParameterChoice* sceneParameter;
    std::atomic<float>* output;
    std::atomic<bool> followingLink { false };

    // Audio thread only.
    kringloop::Document playingDocument;
    const kringloop::SharedPattern* seenShared = nullptr;
    std::uint32_t seenRevision = 0;
    int wantedScene = 0;
    kringloop::Sequencer sequencer;
    shibui::LogicStart logicStart;
    juce::MidiBuffer result;
    double freeBeat = 0.0;

    void noteCall (HostState) noexcept;
    std::atomic<HostState> shownState { HostState::notCalled };
    std::atomic<std::uint32_t> lastCall { 0 };   // milliseconds
    std::atomic<double> shownBeat { 0.0 }, shownBpm { 120.0 };
    std::atomic<int> shownScene { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KringloopProcessor)
};
