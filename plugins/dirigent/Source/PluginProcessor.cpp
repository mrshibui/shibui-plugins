// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

static const juce::Identifier pointsProperty { "points" };

const std::array<ArcPreset, 4>& getArcPresets()
{
    static const std::array<ArcPreset, 4> presets {{
        { "ARCH",      { { 0.0f, 0.25f }, { 0.3f, 0.5f }, { 0.65f, 1.0f }, { 0.82f, 0.55f }, { 1.0f, 0.15f } } },
        { "BUILD",     { { 0.0f, 0.1f }, { 0.5f, 0.4f }, { 0.9f, 1.0f }, { 1.0f, 1.0f } } },
        { "TWO PEAKS", { { 0.0f, 0.25f }, { 0.3f, 0.75f }, { 0.48f, 0.3f }, { 0.78f, 1.0f }, { 1.0f, 0.2f } } },
        { "FAREWELL",  { { 0.0f, 0.9f }, { 0.2f, 1.0f }, { 0.6f, 0.45f }, { 1.0f, 0.05f } } },
    }};
    return presets;
}

DirigentProcessor::DirigentProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "Dirigent", createLayout()),
      length (parameters.getRawParameterValue ("length")),
      beatsPerBar (parameters.getRawParameterValue ("beats")),
      group (parameters.getRawParameterValue ("group")),
      conducting (parameters.getRawParameterValue ("conduct")),
      points (getArcPresets()[0].points)
{
    startTimer (100);
}

DirigentProcessor::~DirigentProcessor()
{
    stopTimer();
    if (publishedGroup >= 0)
        stand.stopConducting (publishedGroup, id);
}

juce::AudioProcessorValueTreeState::ParameterLayout DirigentProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    // Automation would arrive too late to be useful, so none of these can be automated.
    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "length", 1 }, "Length", 4, 400, 64,
        juce::AudioParameterIntAttributes().withLabel ("bars").withAutomatable (false)));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "beats", 1 }, "Beats per bar", juce::NormalisableRange<float> (2.0f, 7.0f, 0.5f), 4.0f,
        juce::AudioParameterFloatAttributes().withAutomatable (false).withStringFromValueFunction (
            [] (float v, int) { return juce::String (v, juce::approximatelyEqual (v, std::round (v)) ? 0 : 1); })));
    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "group", 1 }, "Group", 1, conductor::numGroups, 1,
        juce::AudioParameterIntAttributes().withAutomatable (false).withStringFromValueFunction (
            [] (int v, int) { return juce::String::charToString ((juce::juce_wchar) ('A' + v - 1)); })));
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "conduct", 1 }, "Conduct", true, juce::AudioParameterBoolAttributes().withAutomatable (false)));
    return layout;
}

void DirigentProcessor::prepareToPlay (double, int) { publish(); }

bool DirigentProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    return ! layout.getMainOutputChannelSet().isDisabled()
        && layout.getMainInputChannelSet() == layout.getMainOutputChannelSet();
}

void DirigentProcessor::readPosition()
{
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            songBeat = position->getPpqPosition().orFallback (songBeat.load());
            if (const auto signature = position->getTimeSignature(); signature && signature->denominator > 0)
                hostBeatsPerBar = 4.0 * signature->numerator / signature->denominator;
        }
}

// The audio passes unchanged: the buffer already holds it.
void DirigentProcessor::processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) { readPosition(); }
void DirigentProcessor::processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) { readPosition(); }

ArcPoints DirigentProcessor::getPoints() const
{
    const juce::ScopedLock lock (pointsLock);
    return points;
}

bool DirigentProcessor::setPoints (const ArcPoints& wanted)
{
    // Two points on exactly the same place are not a line, and the first and last are at the ends.
    const auto isInside = [] (float v) { return v >= 0.0f && v <= 1.0f; };
    if (wanted.size() < 2 || wanted.size() > (std::size_t) conductor::Arc::maxPoints
        || wanted.front().place > 0.0f || wanted.back().place < 1.0f)
        return false;
    for (std::size_t i = 0; i < wanted.size(); ++i)
        if (! isInside (wanted[i].place) || ! isInside (wanted[i].tension) || (i > 0 && wanted[i].place - wanted[i - 1].place < 1.0e-4f))
            return false;
    const juce::ScopedLock lock (pointsLock);
    points = wanted;
    return true;
}

double DirigentProcessor::getSongBeats() const { return length->load() * beatsPerBar->load(); }

conductor::Arc DirigentProcessor::getArc() const
{
    std::vector<conductor::Point> line;
    const auto beats = (float) getSongBeats();
    for (const auto& p : getPoints())
        line.push_back ({ p.place * beats, p.tension });
    conductor::Arc arc;
    arc.set (line.data(), (int) line.size());
    return arc;
}

void DirigentProcessor::publish()
{
    const juce::ScopedLock lock (publishing);
    const auto wanted = juce::roundToInt (group->load()) - 1;
    if (! stand.open())
    {
        status = Status::noConnection;
        followers = 0;
        return;
    }
    if (publishedGroup >= 0 && publishedGroup != wanted)
        stand.stopConducting (publishedGroup, id);

    const auto now = conductor::Stand::currentTime();
    const auto isMine = stand.conduct (wanted, id, { conducting->load() >= 0.5f, getArc() }, now);
    publishedGroup = isMine ? wanted : -1;
    status = isMine ? Status::live : Status::taken;
    followers = stand.countFollowers (wanted, now);
}

void DirigentProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    auto state = parameters.copyState();
    juce::StringArray numbers;
    for (const auto& p : getPoints())
    {
        numbers.add (juce::String (p.place));
        numbers.add (juce::String (p.tension));
    }
    state.setProperty (pointsProperty, numbers.joinIntoString (" "), nullptr);
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void DirigentProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (parameters.state.getType()))
        {
            const auto state = juce::ValueTree::fromXml (*xml);
            parameters.replaceState (state);
            const auto numbers = juce::StringArray::fromTokens (state.getProperty (pointsProperty).toString(), " ", {});
            ArcPoints saved;
            for (int i = 0; i + 1 < numbers.size(); i += 2)
                saved.push_back ({ numbers[i].getFloatValue(), numbers[i + 1].getFloatValue() });
            setPoints (saved);
            publish();
        }
}

juce::AudioProcessorEditor* DirigentProcessor::createEditor() { return new DirigentEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DirigentProcessor(); }
