// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

ArchiveSoundProcessor::ArchiveSoundProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "ArchiveSound", createLayout())
{
    const auto raw = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    medium = raw ("medium");
    lowCut = raw ("lowCut");
    highCut = raw ("highCut");
    horn = raw ("horn");
    drive = raw ("drive");
    compression = raw ("compression");
    room = raw ("room");
    wear = raw ("wear");
    blend = raw ("blend");
    noise = raw ("noise");
    crackle = raw ("crackle");
    wow = raw ("wow");
    flutter = raw ("flutter");
    mono = raw ("mono");
    mix = raw ("mix");
    output = raw ("output");
}

juce::AudioProcessorValueTreeState::ParameterLayout ArchiveSoundProcessor::createLayout()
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
    const auto frequency = [] (float low, float high)
    {
        return juce::NormalisableRange<float> (low, high,
            [] (float a, float b, float t) { return a * std::pow (b / a, t); },
            [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); },
            [] (float a, float b, float v) { return juce::jlimit (a, b, std::round (v)); });
    };
    const auto& first = presets[0];
    const juce::NormalisableRange<float> percent { 0.0f, 100.0f, 1.0f };

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "medium", 1 }, "Medium", juce::StringArray { "78 rpm", "Radio", "Film" }, (int) first.medium));
    addFloat ("lowCut", "Low cut", frequency (20.0f, 1000.0f), first.lowCut, "Hz", 0);
    addFloat ("highCut", "High cut", frequency (1500.0f, 16000.0f), first.highCut, "Hz", 0);
    addFloat ("horn", "Horn", percent, first.horn, "%", 0);
    addFloat ("drive", "Drive", percent, first.drive, "%", 0);
    addFloat ("compression", "Compression", percent, first.compression, "%", 0);
    addFloat ("noise", "Noise", percent, first.noise, "%", 0);
    addFloat ("crackle", "Crackle", percent, first.crackle, "%", 0);
    addFloat ("wow", "Wow", { 0.0f, (float) ArchiveEngine::maxWowPercent, 0.01f }, first.wow, "%", 2);
    addFloat ("flutter", "Flutter", { 0.0f, (float) ArchiveEngine::maxFlutterPercent, 0.01f }, first.flutter, "%", 2);
    addFloat ("wear", "Wear", percent, first.wear, "%", 0);
    addFloat ("blend", "Blend", percent, first.blend, "%", 0);
    addFloat ("room", "Room", percent, first.room, "%", 0);
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "mono", 1 }, "Mono", true));
    addFloat ("mix", "Mix", percent, 100.0f, "%", 0);
    addFloat ("output", "Output", { -24.0f, 12.0f, 0.1f }, first.output, "dB", 1);
    return layout;
}

void ArchiveSoundProcessor::prepareToPlay (double sampleRate, int)
{
    // A seed of its own, so that two copies of the plug-in do not play the same crackle.
    engine.prepare (sampleRate, (std::uint32_t) juce::Random::getSystemRandom().nextInt());
    setLatencySamples (engine.latencySamples());
    samplesSinceSound = 0;
    heardSound = wasPlaying = false;
}

bool ArchiveSoundProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto in = layout.getMainInputChannelSet(), out = layout.getMainOutputChannelSet();
    const auto mono1 = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (in == mono1 && out == mono1) || (in == mono1 && out == stereo) || (in == stereo && out == stereo);
}

ArchiveEngine::Settings ArchiveSoundProcessor::currentSettings() const
{
    ArchiveEngine::Settings s;
    s.medium = (Medium) juce::roundToInt (medium->load());
    s.lowCutHz = lowCut->load();
    s.highCutHz = highCut->load();
    s.horn = horn->load() * 0.01;
    s.drive = drive->load() * 0.01;
    s.compression = compression->load() * 0.01;
    s.room = room->load() * 0.01;
    s.wear = wear->load() * 0.01;
    s.blend = blend->load() * 0.01;
    s.noise = noise->load() * 0.01;
    s.crackle = crackle->load() * 0.01;
    s.wowPercent = wow->load();
    s.flutterPercent = flutter->load();
    s.mono = mono->load() > 0.5f;
    s.mix = mix->load() * 0.01;
    s.outputDb = output->load();
    return s;
}

// Noise and crackle sound while the host plays, or while there is input. So a stopped project is silent.
// They also end some time after the last sound: Logic's Bounce in Place goes on until a track is silent,
// and without an end it rendered minutes of noise.
bool ArchiveSoundProcessor::shouldNoiseRun (const juce::AudioBuffer<float>& audio)
{
    const auto numSamples = audio.getNumSamples();
    auto sound = false;
    for (int c = 0; c < getTotalNumInputChannels(); ++c)
        sound = sound || audio.getMagnitude (c, 0, numSamples) > 1.0e-5f;

    auto playing = false;
    if (const auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
            playing = position->getIsPlaying();
    if (playing && ! wasPlaying)
        heardSound = false;   // noise may lead in for as long as the user likes
    wasPlaying = playing;

    heardSound = heardSound || sound;
    const auto longest = (int) (getSampleRate() * holdWhilePlaying);
    samplesSinceSound = sound ? 0 : juce::jmin (samplesSinceSound + numSamples, longest + 1);
    if (playing)
        return ! heardSound || samplesSinceSound <= longest;
    return heardSound && samplesSinceSound <= (int) (getSampleRate() * holdWhileStopped);
}

void ArchiveSoundProcessor::process (juce::AudioBuffer<float>& audio, bool bypassed)
{
    const juce::ScopedNoDenormals noDenormals;
    auto settings = currentSettings();
    settings.bypassed = bypassed;
    settings.noiseRunning = shouldNoiseRun (audio);

    const auto numOutputs = getTotalNumOutputChannels();
    for (int c = getTotalNumInputChannels(); c < numOutputs; ++c)
        audio.copyFrom (c, 0, audio, 0, 0, audio.getNumSamples());
    engine.process (audio.getArrayOfWritePointers(), numOutputs, audio.getNumSamples(), settings);
}

void ArchiveSoundProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&)         { process (audio, false); }
void ArchiveSoundProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) { process (audio, true); }

static std::vector<std::pair<const char*, float>> valuesOf (const Preset& p)
{
    return { { "medium", (float) p.medium }, { "lowCut", p.lowCut }, { "highCut", p.highCut }, { "horn", p.horn },
             { "drive", p.drive }, { "compression", p.compression }, { "room", p.room },
             { "wear", p.wear }, { "blend", p.blend }, { "noise", p.noise }, { "crackle", p.crackle }, { "wow", p.wow },
             { "flutter", p.flutter }, { "mono", 1.0f }, { "mix", 100.0f }, { "output", p.output } };
}

void ArchiveSoundProcessor::applyPreset (int index)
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

int ArchiveSoundProcessor::findMatchingPreset() const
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

void ArchiveSoundProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void ArchiveSoundProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (parameters.state.getType()))
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* ArchiveSoundProcessor::createEditor() { return new ArchiveSoundEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ArchiveSoundProcessor(); }
