// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

TapeLoopProcessor::TapeLoopProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "TapeLoop", createLayout()),
      tapeSeed ((std::uint32_t) juce::Random::getSystemRandom().nextInt (0x7fffffff))
{
    const auto raw = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    sync = raw ("sync");
    length = raw ("length");
    seconds = raw ("seconds");
    repeats = raw ("repeats");
    endsAfter = raw ("endsAfter");
    dulling = raw ("dulling");
    dropouts = raw ("dropouts");
    wobble = raw ("wobble");
    hiss = raw ("hiss");
    drive = raw ("drive");
    record = raw ("record");
    mix = raw ("mix");
    output = raw ("output");
}

juce::AudioProcessorValueTreeState::ParameterLayout TapeLoopProcessor::createLayout()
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
    const auto logarithmic = [] (float low, float high, float step)
    {
        return juce::NormalisableRange<float> (low, high,
            [] (float a, float b, float t) { return a * std::pow (b / a, t); },
            [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); },
            [step] (float a, float b, float v) { return juce::jlimit (a, b, std::round (v / step) * step); });
    };
    const auto& first = presets[0];
    const juce::NormalisableRange<float> percent { 0.0f, 100.0f, 1.0f };
    juce::StringArray lengths;
    for (const auto& l : syncLengths)
        lengths.add (l.name);

    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "sync", 1 }, "Sync", first.sync));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "length", 1 }, "Loop length", lengths, first.length));
    addFloat ("seconds", "Loop seconds", logarithmic (0.2f, 60.0f, 0.1f), first.seconds, "s", 1);
    addFloat ("repeats", "Repeats", logarithmic (1.0f, 60.0f, 1.0f), first.repeats, "x", 0);
    addFloat ("endsAfter", "Ends after", logarithmic (5.0f, 300.0f, 1.0f), first.endsAfter, "s", 0);
    addFloat ("dulling", "Dulling", percent, first.dulling, "%", 0);
    addFloat ("dropouts", "Dropouts", percent, first.dropouts, "%", 0);
    addFloat ("wobble", "Wobble", percent, first.wobble, "%", 0);
    addFloat ("hiss", "Hiss", percent, first.hiss, "%", 0);
    addFloat ("drive", "Drive", percent, first.drive, "%", 0);
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "record", 1 }, "Record", true));
    addFloat ("mix", "Mix", percent, 50.0f, "%", 0);
    addFloat ("output", "Output", { -24.0f, 12.0f, 0.1f }, 0.0f, "dB", 1);
    return layout;
}

void TapeLoopProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate, tapeSeed.load());   // the same noise in every bounce
}

bool TapeLoopProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto in = layout.getMainInputChannelSet(), out = layout.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (in == mono && out == mono) || (in == mono && out == stereo) || (in == stereo && out == stereo);
}

double TapeLoopProcessor::loopSeconds() const
{
    if (sync->load() < 0.5f)
        return seconds->load();
    const auto& chosen = syncLengths[(size_t) juce::jlimit (0, (int) syncLengths.size() - 1, juce::roundToInt (length->load()))];
    auto result = (chosen.beats + chosen.bars * beatsPerBar.load()) * 60.0 / beatsPerMinute.load();
    while (result > TapeEngine::maxLoopSeconds)   // half as long still runs in time
        result *= 0.5;
    while (result < TapeEngine::minLoopSeconds)
        result *= 2.0;
    return result;
}

TapeEngine::Settings TapeLoopProcessor::currentSettings() const
{
    TapeEngine::Settings s;
    s.loopSeconds = loopSeconds();
    s.repeats = repeats->load();
    s.endsAfterSeconds = endsAfter->load();
    s.dulling = dulling->load() * 0.01;
    s.dropouts = dropouts->load() * 0.01;
    s.wobble = wobble->load() * 0.01;
    s.hiss = hiss->load() * 0.01;
    s.drive = drive->load() * 0.01;
    s.recording = record->load() > 0.5f;
    s.mix = mix->load() * 0.01;
    s.outputDb = output->load();
    s.seed = tapeSeed.load();
    return s;
}

double TapeLoopProcessor::getTailLengthSeconds() const { return TapeEngine::tailSeconds (currentSettings()); }

void TapeLoopProcessor::process (juce::AudioBuffer<float>& audio, bool bypassed)
{
    const juce::ScopedNoDenormals noDenormals;
    auto playing = false;
    if (const auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
        {
            playing = position->getIsPlaying();
            if (const auto bpm = position->getBpm(); bpm.hasValue() && *bpm > 1.0)
                beatsPerMinute = *bpm;
            if (const auto signature = position->getTimeSignature(); signature.hasValue() && signature->numerator > 0 && signature->denominator > 0)
                beatsPerBar = 4.0 * signature->numerator / signature->denominator;
        }

    auto settings = currentSettings();
    settings.playing = playing;
    settings.bypassed = bypassed;

    const auto numOutputs = getTotalNumOutputChannels();
    for (int c = getTotalNumInputChannels(); c < numOutputs; ++c)
        audio.copyFrom (c, 0, audio, 0, 0, audio.getNumSamples());
    engine.process (audio.getArrayOfWritePointers(), numOutputs, audio.getNumSamples(), settings);
}

void TapeLoopProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&)         { process (audio, false); }
void TapeLoopProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) { process (audio, true); }

static std::vector<std::pair<const char*, float>> valuesOf (const Preset& p)
{
    std::vector<std::pair<const char*, float>> values {
        { "sync", p.sync ? 1.0f : 0.0f }, { "repeats", p.repeats }, { "endsAfter", p.endsAfter }, { "dulling", p.dulling },
        { "dropouts", p.dropouts }, { "wobble", p.wobble }, { "hiss", p.hiss }, { "drive", p.drive } };
    values.push_back (p.sync ? std::pair { "length", (float) p.length } : std::pair { "seconds", p.seconds });
    return values;
}

void TapeLoopProcessor::applyPreset (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) presets.size()))
        return;

    for (const auto& [id, value] : valuesOf (presets[(size_t) index]))
    {
        auto* parameter = parameters.getParameter (id);
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        parameter->endChangeGesture();
    }
}

int TapeLoopProcessor::findMatchingPreset() const
{
    for (size_t i = 0; i < presets.size(); ++i)
    {
        const auto values = valuesOf (presets[i]);
        if (std::all_of (values.begin(), values.end(), [this] (const auto& v)
            {
                const auto* parameter = parameters.getParameter (v.first);
                return std::abs (parameter->getValue() - parameter->convertTo0to1 (v.second)) < 1.0e-3f;
            }))
            return (int) i;
    }
    return -1;
}

void TapeLoopProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
    {
        xml->setAttribute ("tapeSeed", (int) tapeSeed.load());
        copyXmlToBinary (*xml, destination);
    }
}

void TapeLoopProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (parameters.state.getType()))
        {
            tapeSeed = (std::uint32_t) xml->getIntAttribute ("tapeSeed", 1);
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
        }
}

juce::AudioProcessorEditor* TapeLoopProcessor::createEditor() { return new TapeLoopEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TapeLoopProcessor(); }
