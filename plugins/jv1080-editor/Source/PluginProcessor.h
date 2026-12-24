// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "SyncEngine.h"

// One control of the patch, as the host sees it.
class JvParameter final : public juce::AudioProcessorParameterWithID
{
public:
    JvParameter (const jv::schema::Spec&, int blockStart, int tone, int initial, std::function<void()> onMoved);

    int getInt() const noexcept { return value.load (std::memory_order_relaxed); }
    void setSilently (int v) noexcept { value = juce::jlimit (spec.min, spec.max, v); }
    void tellHost() { sendValueChangedMessageToListeners (getValue()); }

    float getValue() const override { return toNormal (getInt()); }
    void setValue (float) override;
    float getDefaultValue() const override { return toNormal (initial); }
    int getNumSteps() const override { return spec.max - spec.min + 1; }
    bool isDiscrete() const override { return spec.isList; }
    bool isBoolean() const override { return spec.isList && spec.max == 1; }
    juce::String getText (float, int maximumLength) const override;
    float getValueForText (const juce::String&) const override;

    const jv::schema::Spec& spec;
    const int blockStart;                          // where its block starts in the sound image
    const int initial;                             // in a new patch, where only tone 1 is on
    const std::atomic<int>* efxType = nullptr;     // for the 12 EFX values, whose meaning depends on the type
    std::atomic<int> value;

private:
    float toNormal (int v) const noexcept { return (float) (v - spec.min) / (float) (spec.max - spec.min); }
    int fromNormal (float v) const noexcept { return spec.min + juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * (float) (spec.max - spec.min)); }
    const std::function<void()> onMoved;
};

// Audio and MIDI pass through unchanged. The host's parameters are the patch; the engine keeps the synth equal to them.
class Jv1080Processor final : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    Jv1080Processor();
    ~Jv1080Processor() override;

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

    // The sound with only values that the JV-1080 knows. Any thread, except the audio thread.
    jv::Image getImage() const;

    struct Change { int offset; std::uint8_t value; };
    // From the window. gesture: someone is moving a control, so hosts may record it. onSynth: it was read from the JV.
    void edit (const std::vector<Change>&, bool gesture, bool onSynth);
    void endGestures();
    void changeSettings (const std::function<void (jv::Settings&)>&);

    // For the window; not part of the project, except the size.
    juce::String session;
    juce::Point<int> windowSize { 1200, 800 };
    std::atomic<int> loads { 0 };   // how often the host loaded a state

private:
    static BusesProperties makeBuses();
    void addParameters();
    void setImage (const jv::Image&);
    void handleAsyncUpdate() override;

    std::vector<JvParameter*> parameters;
    std::array<JvParameter*, jv::patchSize> parameterAt {};
    std::set<JvParameter*> gestures;

    mutable std::mutex bytesMutex;
    jv::Image otherBytes = jv::initialImage();   // names and performance; the bytes of parameters are not used here

public:
    jv::SyncEngine engine;   // last: its thread uses all of the above

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Jv1080Processor)
};
