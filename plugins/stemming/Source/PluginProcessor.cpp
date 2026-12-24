// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace stemming;

static const juce::Identifier ownNameId ("ownName");

juce::AudioProcessor::BusesProperties StemmingProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

const std::array<juce::String, 12>& StemmingProcessor::ownIds()
{
    static const auto ids = []
    {
        std::array<juce::String, 12> result;
        for (size_t i = 0; i < 12; ++i)
            result[i] = "own" + juce::String (i);
        return result;
    }();
    return ids;
}

juce::AudioProcessorValueTreeState::ParameterLayout StemmingProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto addFloat = [&] (const juce::String& id, const juce::String& name, float low, float high, float value, const char* unit)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> (low, high, 0.1f), value,
            juce::AudioParameterFloatAttributes().withLabel (unit)
                .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1); })));
    };
    juce::StringArray tunings, keys;
    for (const auto& preset : presets())
        tunings.add (preset.name);
    tunings.add ("OWN");
    for (const auto* note : noteNames)
        keys.add (note);
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "tuning", 1 }, "Tuning", tunings, 2));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "key", 1 }, "Home note", keys, 0));
    addFloat ("pitch", "Pitch of the A", 410.0f, 470.0f, 440.0f, "Hz");
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "method", 1 }, "Method",
                                                             juce::StringArray { "One line", "Chords (MPE)", "Session (MTS-ESP)" }, 0));
    layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { "lineRange", 1 }, "Bend range, one line", 1, 24, 2));
    layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { "chordRange", 1 }, "Bend range, chords", 1, 96, 48));
    for (size_t i = 0; i < 12; ++i)
        addFloat (ownIds()[i], juce::String ("Own ") + noteNames[i], -100.0f, 100.0f, 0.0f, "cents");
    return layout;
}

StemmingProcessor::StemmingProcessor()
    : AudioProcessor (makeBuses()),
      parameters (*this, nullptr, "Stemming", createLayout())
{
    const auto get = [this] (const juce::String& id) { return parameters.getRawParameterValue (id); };
    values.tuning = get ("tuning");
    values.key = get ("key");
    values.pitch = get ("pitch");
    values.method = get ("method");
    values.lineRange = get ("lineRange");
    values.chordRange = get ("chordRange");
    for (size_t i = 0; i < 12; ++i)
        values.own[i] = get (ownIds()[i]);
    presets();                   // made here, and not on the audio thread
    startTimerHz (20);
}

//==============================================================================
Cents StemmingProcessor::getCents() const
{
    const auto tuning = getTuning();
    if (tuning < numPresets)
        return onKey (presets()[(size_t) tuning].cents, getKey());
    Cents own;
    for (size_t i = 0; i < 12; ++i)
        own[i] = values.own[i]->load();
    return own;
}

Settings StemmingProcessor::getSettings() const
{
    Settings s;
    s.method = (Method) juce::roundToInt (values.method->load());
    s.range = juce::roundToInt ((s.method == Method::chords ? values.chordRange : values.lineRange)->load());
    s.cents = getCents();
    const auto pitch = 1200.0 * std::log2 (getPitch() / 440.0);
    for (auto& cents : s.cents)
        cents += pitch;
    return s;
}

std::array<double, 128> StemmingProcessor::getFrequencies() const
{
    const auto cents = getCents();
    const auto pitch = getPitch();
    std::array<double, 128> frequencies;
    for (int key = 0; key < 128; ++key)
        frequencies[(size_t) key] = pitch * std::exp2 ((key - 69) / 12.0 + cents[(size_t) (key % 12)] / 1200.0);
    return frequencies;
}

juce::String StemmingProcessor::getTuningName() const
{
    if (const auto tuning = getTuning(); tuning < numPresets)
        return presets()[(size_t) tuning].name;
    const auto name = parameters.state.getProperty (ownNameId).toString();
    return name.isEmpty() ? juce::String ("OWN") : name;
}

static void change (juce::AudioProcessorValueTreeState& parameters, const juce::String& id, float value)
{
    auto* parameter = parameters.getParameter (id);
    const auto wanted = parameter->convertTo0to1 (value);
    if (juce::approximatelyEqual (parameter->getValue(), wanted))
        return;
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (wanted);
    parameter->endChangeGesture();
}

void StemmingProcessor::setOwnTuning (const juce::String& name, const Cents& cents)
{
    for (size_t i = 0; i < 12; ++i)
        change (parameters, ownIds()[i], (float) cents[i]);
    parameters.state.setProperty (ownNameId, name, nullptr);
    change (parameters, "tuning", (float) ownTuning);
}

void StemmingProcessor::setOwnNote (int note, double cents)
{
    auto all = getCents();       // a change to a preset starts from what that preset sounds like
    all[(size_t) note] = cents;
    setOwnTuning ({}, all);
}

void StemmingProcessor::timerCallback()
{
    if (getSettings().method == Method::session && ! bypassed)
        session.run (getFrequencies(), getTuningName().toRawUTF8());
    else
        session.stop();
}

//==============================================================================
void StemmingProcessor::prepareToPlay (double, int)
{
    retuner.reset();
    result.ensureSize (16384);
}

bool StemmingProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
   #if JucePlugin_IsMidiEffect
    juce::ignoreUnused (layout);
    return true;
   #else
    const auto out = layout.getMainOutputChannelSet();
    return layout.getMainInputChannelSet().isDisabled()
        && (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono());
   #endif
}

void StemmingProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();   // only the VST3 has an audio output, and it is silent
    logicStart.align (*this, midi, audio.getNumSamples());
    bypassed = false;

    result.clear();
    auto position = 0;
    const auto out = [this, &position] (const std::uint8_t* data, int size) { result.addEvent (data, size, position); };
    retuner.begin (getSettings(), out);
    for (const auto event : midi)
    {
        position = event.samplePosition;
        retuner.add (event.data, event.numBytes, out);
    }
    midi.swapWith (result);
    sounding = retuner.getSoundingNotes();
    chordInOneLine = retuner.isChordInOneLine();
}

void StemmingProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    logicStart.align (*this, midi, audio.getNumSamples());
    const auto wasBypassed = bypassed.exchange (true);
    result.clear();
    if (! wasBypassed)
        retuner.flush ([this] (const std::uint8_t* data, int size) { result.addEvent (data, size, 0); });
    for (const auto event : midi)
        retuner.watch (event.data, event.numBytes);
    if (wasBypassed)
        return;
    result.addEvents (midi, 0, -1, 0);
    midi.swapWith (result);
    sounding = 0;
    chordInOneLine = false;
}

//==============================================================================
void StemmingProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void StemmingProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (parameters.state.getType()))
        parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* StemmingProcessor::createEditor() { return new StemmingEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new StemmingProcessor(); }
