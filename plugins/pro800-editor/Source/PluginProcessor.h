// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"

// One control of the sound, as the host sees it. The value itself is in the engine.
class Pro800Parameter final : public juce::AudioProcessorParameterWithID
{
public:
    Pro800Parameter (p8::Engine&, int index);

    float getValue() const override                         { return toNormal (engine.getValue (index)); }
    void setValue (float v) override                        { told = fromNormal (v); engine.setValue (index, told); }
    float getDefaultValue() const override                  { return toNormal (control.initial); }
    int getNumSteps() const override                        { return control.max() + 1; }
    bool isDiscrete() const override                        { return ! control.isKnob(); }
    bool isBoolean() const override                         { return control.isSwitch(); }
    juce::String getText (float, int maximumLength) const override;
    float getValueForText (const juce::String&) const override;

    static juce::String textFor (const p8::Control&, int value);
    float toNormal (int v) const noexcept                   { return (float) v / (float) control.max(); }

    const int index;
    const p8::Control& control;
    std::atomic<int> told;           // what the host knows

private:
    int fromNormal (float v) const noexcept                 { return juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * (float) control.max()); }
    p8::Engine& engine;
};

// Audio and MIDI pass through unchanged. The host's parameters are the sound; the engine keeps the synth equal to them.
class Pro800Processor final : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    explicit Pro800Processor (p8::Engine::Connect = &p8::Connection::toMidiPorts);
    ~Pro800Processor() override;

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return JucePlugin_IsMidiEffect; }
    bool producesMidi() const override { return JucePlugin_IsMidiEffect; }
    bool isMidiEffect() const override { return JucePlugin_IsMidiEffect; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // For the window, on the message thread.
    void rememberForUndo();          // call before a change
    void undo()                      { step (undoSteps, redoSteps); }
    void redo()                      { step (redoSteps, undoSteps); }
    bool canUndo() const             { return ! undoSteps.empty(); }
    bool canRedo() const             { return ! redoSteps.empty(); }

    std::vector<Pro800Parameter*> parameters;   // in the order of p8::controls

private:
    static BusesProperties makeBuses();
    static std::string namesFile();
    void handleAsyncUpdate() override;
    void step (std::vector<p8::Sound>& from, std::vector<p8::Sound>& to);

    std::vector<p8::Sound> undoSteps, redoSteps;
    std::atomic<bool> loaded { false };         // the host itself changed the sound

public:
    p8::Engine engine;               // last: its thread uses the above

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Pro800Processor)
};
