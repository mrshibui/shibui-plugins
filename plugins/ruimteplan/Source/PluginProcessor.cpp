// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

RuimteplanProcessor::RuimteplanProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "Ruimteplan", createLayout())
{
    const auto raw = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    source = raw ("source");
    x = raw ("x");
    depth = raw ("depth");
    width = raw ("width");
    players = raw ("players");
    air = raw ("air");
    hall = raw ("hall");
    hallAmount = raw ("hallAmount");
    decay = raw ("decay");
    output = raw ("output");
    seatX = raw ("seatX");
    seatDepth = raw ("seatDepth");
    seatWidth = raw ("seatWidth");

    // A new copy joins the others in the same hall. A saved project overwrites this.
    stage->forEach ([this, first = true] (RuimteplanProcessor& other) mutable
    {
        if (other.isLinked() && std::exchange (first, false))
            for (const auto* id : { "hall", "hallAmount", "decay" })
                set (id, other.value (id));
    });
    stage->add (this);
}

RuimteplanProcessor::~RuimteplanProcessor() { stage->remove (this); }

juce::AudioProcessorValueTreeState::ParameterLayout RuimteplanProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto addFloat = [&layout] (const char* id, const char* name, juce::NormalisableRange<float> range,
                                     float initial, const char* unit, int decimals)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, range, initial,
            juce::AudioParameterFloatAttributes()
                .withLabel (unit)
                .withStringFromValueFunction ([decimals] (float v, int)
                    { return decimals == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals); })));
    };
    const auto addChoice = [&layout] (const char* id, const char* name, const juce::StringArray& names, int initial)
    { layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, names, initial)); };
    const auto names = [] (const auto& list)
    {
        juce::StringArray result;
        for (const auto& item : list)
            result.add (item.name);
        return result;
    };
    const auto& first = sections[somethingElse];
    const juce::NormalisableRange<float> percent { 0.0f, 100.0f, 1.0f }, across { -10.0f, 10.0f, 0.1f }, back { 0.5f, 17.0f, 0.1f }, wide { 0.0f, 14.0f, 0.1f };

    addChoice ("section", "Section", names (sections), (int) somethingElse);
    addChoice ("source", "Sound", { "Dry", "Recorded on its seat" }, 0);
    addFloat ("x", "Position", across, first.modern.x, "m", 1);
    addFloat ("depth", "Depth", back, first.modern.depth, "m", 1);
    addFloat ("width", "Width", wide, first.width, "m", 1);
    addFloat ("players", "Players", percent, first.players, "%", 0);
    addFloat ("air", "Air", { 0.0f, 200.0f, 1.0f }, 100.0f, "%", 0);
    addChoice ("hall", "Hall", names (halls), 0);
    addFloat ("hallAmount", "Hall amount", percent, 50.0f, "%", 0);
    addFloat ("decay", "Decay", { 50.0f, 150.0f, 1.0f }, 100.0f, "%", 0);
    addFloat ("output", "Output", { -24.0f, 12.0f, 0.1f }, 0.0f, "dB", 1);
    addFloat ("seatX", "Recorded position", across, first.modern.x, "m", 1);
    addFloat ("seatDepth", "Recorded depth", back, first.modern.depth, "m", 1);
    addFloat ("seatWidth", "Recorded width", wide, first.width, "m", 1);
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "link", 1 }, "Link", true));
    return layout;
}

void RuimteplanProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
    dropTail = false;
}

// A place on a stage needs two channels; a mono track in Logic uses mono in, stereo out.
bool RuimteplanProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto in = layout.getMainInputChannelSet();
    return layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

StageEngine::Settings RuimteplanProcessor::currentSettings() const
{
    StageEngine::Settings s;
    s.recorded = source->load() > 0.5f;
    s.place = { x->load(), depth->load(), width->load() };
    s.seat = { seatX->load(), seatDepth->load(), seatWidth->load() };
    s.players = players->load() * 0.01;
    s.air = air->load() * 0.01;
    s.hall = juce::roundToInt (hall->load());
    s.hallAmount = hallAmount->load() * 0.01;
    s.decay = decay->load() * 0.01;
    s.outputDb = output->load();
    return s;
}

void RuimteplanProcessor::process (juce::AudioBuffer<float>& audio, bool bypassed)
{
    const juce::ScopedNoDenormals noDenormals;
    if (audio.getNumChannels() < 2)
        return;
    if (dropTail.exchange (false))
        engine.silence();
    auto settings = currentSettings();
    settings.bypassed = bypassed;

    if (getTotalNumInputChannels() < 2)
        audio.copyFrom (1, 0, audio, 0, 0, audio.getNumSamples());
    level = juce::jmin (1.0f, juce::jmax (audio.getMagnitude (0, audio.getNumSamples()),
                                          level.load() * std::exp (-(float) audio.getNumSamples() / (0.3f * (float) juce::jmax (8000.0, getSampleRate())))));
    engine.process (audio.getWritePointer (0), audio.getWritePointer (1), audio.getNumSamples(), settings);
}

void RuimteplanProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&)         { process (audio, false); }
void RuimteplanProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) { process (audio, true); }

//======================================================================================================
int RuimteplanProcessor::getSection() const { return juce::jlimit (0, (int) somethingElse, juce::roundToInt (value ("section"))); }

void RuimteplanProcessor::updateTrackProperties (const TrackProperties& properties)
{
    const juce::ScopedLock sl (trackLock);
    trackName = properties.name.value_or (juce::String());
}

juce::String RuimteplanProcessor::getTrackName() const
{
    const juce::ScopedLock sl (trackLock);
    return trackName;
}

void RuimteplanProcessor::set (const char* id, float newValue)
{
    auto* parameter = parameters.getParameter (id);
    const auto normalised = parameter->convertTo0to1 (newValue);
    if (std::abs (parameter->getValue() - normalised) < 1.0e-6f)
        return;
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (normalised);
    parameter->endChangeGesture();
}

void RuimteplanProcessor::forAll (const std::function<void (RuimteplanProcessor&)>& function)
{
    function (*this);
    if (isLinked())
        stage->forEach ([this, &function] (RuimteplanProcessor& other)
        {
            if (&other != this && other.isLinked())
                function (other);
        });
}

void RuimteplanProcessor::setForAll (const char* id, float newValue)
{
    forAll ([=] (RuimteplanProcessor& p) { p.set (id, newValue); });
}

void RuimteplanProcessor::chooseSection (int index)
{
    index = juce::jlimit (0, (int) somethingElse, index);
    const auto& section = sections[(size_t) index];
    const auto seating = juce::jmax (0, findSeating (false));
    set ("section", (float) index);
    set ("players", section.players);
    set ("seatX", section.modern.x);          // recordings are made in the modern seating
    set ("seatDepth", section.modern.depth);
    set ("seatWidth", section.width);
    set ("width", section.width);
    takeSeat (seating);
}

void RuimteplanProcessor::takeSeat (int seating)
{
    const auto seat = sections[(size_t) getSection()].*seatings[(size_t) seating].seat;
    set ("x", seat.x);
    set ("depth", seat.depth);
}

int RuimteplanProcessor::findSeating (bool includingThis)
{
    for (size_t i = 0; i < seatings.size(); ++i)
    {
        auto everybody = true;
        forAll ([&] (RuimteplanProcessor& p)
        {
            const auto section = (size_t) p.getSection();
            if (section == somethingElse || (&p == this && ! includingThis))
                return;
            const auto seat = sections[section].*seatings[i].seat;
            everybody = everybody && std::abs (p.value ("x") - seat.x) < 0.05f && std::abs (p.value ("depth") - seat.depth) < 0.05f;
        });
        if (everybody)
            return (int) i;
    }
    return -1;
}

//======================================================================================================
void RuimteplanProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void RuimteplanProcessor::setStateInformation (const void* data, int numBytes)
{
    if (const auto xml = getXmlFromBinary (data, numBytes))
        if (xml->hasTagName (parameters.state.getType()))
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* RuimteplanProcessor::createEditor() { return new RuimteplanEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RuimteplanProcessor(); }
