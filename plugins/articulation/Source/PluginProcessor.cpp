// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace articulation;

juce::AudioProcessor::BusesProperties ArticulationProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

juce::AudioProcessorValueTreeState::ParameterLayout ArticulationProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto addInt = [&] (const char* id, const char* name, int low, int high, int value, const char* unit = "")
    {
        layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { id, 1 }, name, low, high, value,
                                                              juce::AudioParameterIntAttributes().withLabel (unit)));
    };
    const Settings defaults;
    juce::StringArray names;
    for (const auto& family : families)
        names.add (family.name);
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "family", 1 }, "Instruments", names, 0));
    addInt ("firstKey", "First keyswitch", 0, 127 - numKeyswitches, defaults.firstKey);
    static constexpr const char* keyNames[] { "Overlapping: keyswitch", "Held: keyswitch", "Short: keyswitch",
                                              "Very short: keyswitch", "Short and soft: keyswitch" };
    for (size_t i = 0; i < numWays; ++i)
        addInt (keyIds[i], keyNames[i], -1, numKeyswitches - 1, defaults.keys[i]);
    addInt ("shortMs", "Short up to", minShortMs, maxShortMs, defaults.shortMs, "ms");
    addInt ("veryShortMs", "Very short up to", minVeryShortMs, maxVeryShortMs, defaults.veryShortMs, "ms");
    addInt ("softBelow", "Soft below", 0, 127, defaults.softBelow);
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "live", 1 }, "Live", defaults.live));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "legatoStart", 1 }, "Lines start with legato", defaults.legatoStart));
    return layout;
}

ArticulationProcessor::ArticulationProcessor()
    : AudioProcessor (makeBuses()),
      parameters (*this, nullptr, "Articulation", createLayout())
{
    const auto get = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    values.family = get ("family");
    values.firstKey = get ("firstKey");
    values.shortMs = get ("shortMs");
    values.veryShortMs = get ("veryShortMs");
    values.softBelow = get ("softBelow");
    values.live = get ("live");
    values.legatoStart = get ("legatoStart");
    for (size_t i = 0; i < numWays; ++i)
        values.keys[i] = get (keyIds[i]);
}

Settings ArticulationProcessor::getSettings() const
{
    const auto read = [] (const std::atomic<float>* value) { return juce::roundToInt (value->load()); };
    Settings s;
    s.firstKey = read (values.firstKey);
    s.shortMs = read (values.shortMs);
    s.veryShortMs = read (values.veryShortMs);
    s.softBelow = read (values.softBelow);
    s.live = read (values.live) != 0;
    s.legatoStart = read (values.legatoStart) != 0;
    for (size_t i = 0; i < numWays; ++i)
        s.keys[i] = read (values.keys[i]);
    return s;
}

//==============================================================================
void ArticulationProcessor::prepareToPlay (double, int)
{
    engine.reset();
    clock = 0;
    result.ensureSize (16384);
}

bool ArticulationProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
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

void ArticulationProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();   // only the VST3 has an audio output, and it is silent
    logicStart.align (*this, midi, audio.getNumSamples());
    wasBypassed = false;

    const auto numSamples = audio.getNumSamples();
    const auto start = clock;
    result.clear();
    const auto out = [this, numSamples, start] (const std::uint8_t* data, int size, std::int64_t time)
    {
        result.addEvent (data, size, (int) juce::jlimit<std::int64_t> (0, juce::jmax (0, numSamples - 1), time - start));
    };

    engine.begin (getSettings(), getSampleRate(), start);
    for (const auto event : midi)
        engine.add (event.data, event.numBytes, start + event.samplePosition, out);
    clock += numSamples;
    engine.render (clock, out);
    midi.swapWith (result);
    showLastNote();
}

void ArticulationProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    logicStart.align (*this, midi, audio.getNumSamples());
    if (! std::exchange (wasBypassed, true))
    {
        result.clear();
        engine.flush (clock, [this] (const std::uint8_t* data, int size, std::int64_t) { result.addEvent (data, size, 0); });
        result.addEvents (midi, 0, -1, 0);
        midi.swapWith (result);
    }
    clock += audio.getNumSamples();
}

void ArticulationProcessor::showLastNote()
{
    shownWay = engine.getLastWay();
    shownVelocity = engine.getLastVelocity();
    shownLength = engine.getLastLengthMs();
    shownCount = engine.getNoteCount();
}

//==============================================================================
void ArticulationProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void ArticulationProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (parameters.state.getType()))
        parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* ArticulationProcessor::createEditor() { return new ArticulationEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ArticulationProcessor(); }
