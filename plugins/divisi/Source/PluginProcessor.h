// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "SharedSettings.h"

class DivisiProcessor final : public juce::AudioProcessor
{
public:
    DivisiProcessor();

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
    double getTailLengthSeconds() const override { return 0.1; }   // notes on their way out

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // For the editor, on the message thread.
    divisi::Settings getSettings() const { return getShared()->read(); }
    void edit (const std::function<void (divisi::Settings&)>&);
    int getLinkLetter() const { return getShared()->letter; }
    void setLinkLetter (int letter);         // 0 = not linked, 1 to 4 = A to D

    bool isShown (int section, int pitch) const noexcept
    {
        return ((shown[(size_t) section][(size_t) pitch / 64].load (std::memory_order_relaxed) >> (pitch % 64)) & 1) != 0;
    }
    juce::uint32 getChordCount() const noexcept { return shownChords.load(); }
    int getLeftOut() const noexcept { return shownLeftOut.load(); }

    static constexpr int maxWindowMs = 100, maxKeyswitch = 60;
    juce::AudioProcessorValueTreeState parameters;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    divisi::SharedSettingsPtr getShared() const;
    void setShared (divisi::SharedSettingsPtr);
    void showNotes();

    juce::SharedResourcePointer<divisi::LinkRegistry> registry;
    mutable juce::SpinLock sharedLock;       // guards the pointer; only held while it is copied
    divisi::SharedSettingsPtr shared;
    std::atomic<float>* plays;

    // Audio thread only.
    divisi::Settings playingSettings = divisi::makeDefaults();
    const divisi::SharedSettings* seenShared = nullptr;
    std::uint32_t seenRevision = 0;
    divisi::Engine engine;
    juce::MidiBuffer result;
    std::int64_t clock = 0;
    bool wasBypassed = false;

    std::array<std::array<std::atomic<juce::uint64>, 2>, divisi::numSections> shown {};
    std::atomic<juce::uint32> shownChords { 0 };
    std::atomic<int> shownLeftOut { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DivisiProcessor)
};
