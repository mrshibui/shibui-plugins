// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

static const juce::Identifier instanceProperty { "instance" };

juce::AudioProcessor::BusesProperties HumanizerProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

HumanizerProcessor::HumanizerProcessor()
    : AudioProcessor (makeBuses()),
      parameters (*this, nullptr, "OrchestralHumanizer", createLayout()),
      follower (parameters),
      timing (parameters.getRawParameterValue ("timing")),
      drift (parameters.getRawParameterValue ("drift")),
      breath (parameters.getRawParameterValue ("breath")),
      velocity (parameters.getRawParameterValue ("velocity")),
      swell (parameters.getRawParameterValue ("swell")),
      dynamics (parameters.getRawParameterValue ("dynamics")),
      together (parameters.getRawParameterValue ("together")),
      keyswitches (parameters.getRawParameterValue ("keyswitches")),
      take (parameters.getRawParameterValue ("take"))
{
    humanizer.reset();
    freeSeed = (std::uint64_t) juce::Random::getSystemRandom().nextInt64();
    newInstanceSeed ((juce::uint64) juce::Random::getSystemRandom().nextInt64());
}

// Every copy of the plug-in is another group of players. The number is saved with the project, so it stays the same.
void HumanizerProcessor::newInstanceSeed (juce::uint64 seed)
{
    instanceSeed = seed;
    parameters.state.setProperty (instanceProperty, juce::String::toHexString ((juce::int64) seed), nullptr);
}

juce::AudioProcessorValueTreeState::ParameterLayout HumanizerProcessor::createLayout()
{
    const auto& start = sectionPresets[0];
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    const auto add = [&layout] (const char* id, const char* name, float low, float high, float step, float value, const char* unit)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> (low, high, step), value,
            juce::AudioParameterFloatAttributes().withLabel (unit).withStringFromValueFunction (
                [step] (float v, int) { return juce::String (v, step < 1.0f ? 1 : 0); })));
    };
    add ("timing",   "Timing",        0.0f, (float) Humanizer::maxTimingMs, 0.5f, start.timing, "ms");
    add ("drift",    "Drift",         0.0f, (float) Humanizer::maxDriftMs,  0.5f, start.drift,  "ms");
    add ("breath",   "Breath length", 1.0f, 32.0f, 1.0f, start.breath,   "beats");
    add ("velocity", "Velocity",      0.0f, 40.0f, 1.0f, start.velocity, "");
    add ("swell",    "Swell",         0.0f, 40.0f, 1.0f, start.swell,    "");
    add ("dynamics", "CC 1 swell",    0.0f, 40.0f, 1.0f, start.dynamics, "");
    add ("together", "Together",      0.0f, 100.0f, 1.0f, 60.0f, "%");

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "keyswitches", 1 }, "Keyswitches below", 0, 60, 21,
        juce::AudioParameterIntAttributes().withStringFromValueFunction (
            [] (int v, int) { return v == 0 ? juce::String ("off") : juce::MidiMessage::getMidiNoteName (v, true, true, 3); })));
    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "take", 1 }, "Take", 0, 32, 1,
        juce::AudioParameterIntAttributes().withStringFromValueFunction (
            [] (int v, int) { return v == 0 ? juce::String ("free") : juce::String (v); })));
    conductor::Follower::addParameters (layout);
    return layout;
}

void HumanizerProcessor::prepareToPlay (double, int)
{
    humanizer.reset();
    clock = 0;
    result.ensureSize (16384);
    follower.update();
}

bool HumanizerProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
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

Humanizer::Settings HumanizerProcessor::readSettings() const
{
    Humanizer::Settings s;
    s.sampleRate = getSampleRate();
    s.timingMs = timing->load();
    s.driftMs = drift->load();
    s.breathBeats = breath->load();
    s.velocity = velocity->load();
    s.swell = swell->load();
    s.dynamics = dynamics->load();
    s.together = together->load() * 0.01;
    s.keyswitchesBelow = juce::roundToInt (keyswitches->load());

    // Copies with the same take breathe together. Beyond "Together", each has players of its own.
    const auto takeNumber = juce::roundToInt (take->load());
    s.sectionSeed = takeNumber == 0 ? freeSeed : Humanizer::mix ((std::uint64_t) takeNumber);
    s.playerSeed = Humanizer::mix (s.sectionSeed ^ (std::uint64_t) instanceSeed.load());
    return s;
}

// The place in the song at the start of this block. While the host is stopped, time simply goes on.
double HumanizerProcessor::findBeat (const Position& position, int numSamples)
{
    auto bpm = 120.0;
    auto beat = freeBeat;
    auto playing = false;

    if (position.hasValue())
    {
        bpm = juce::jlimit (10.0, 1000.0, position->getBpm().orFallback (120.0));
        playing = position->getIsPlaying();
        if (const auto ppq = position->getPpqPosition(); playing && ppq.hasValue())
            beat = *ppq;
    }

    if (playing && ! std::exchange (wasPlaying, playing))
        freeSeed = Humanizer::mix (freeSeed);      // take "free": different every time
    wasPlaying = playing;

    beatsPerSample = bpm / (60.0 * getSampleRate());
    freeBeat = beat + numSamples * beatsPerSample;
    return beat;
}

void HumanizerProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();   // only the VST3 has an audio output, and it is silent
    logicStart.align (*this, midi, audio.getNumSamples());

    const auto numSamples = audio.getNumSamples();
    const auto* head = getPlayHead();
    const auto position = head != nullptr ? head->getPosition() : Position();
    const auto beat = findBeat (position, numSamples);
    auto settings = readSettings();
    settings.following = follower.getFollowing (position, beatsPerSample, clock);
    const auto end = clock + numSamples;
    if (std::exchange (wasBypassed, false))
        humanizer.reset();

    result.clear();
    const auto out = [this, numSamples] (const Humanizer::Event& e)
    {
        const auto sample = (int) juce::jlimit<std::int64_t> (0, juce::jmax (0, numSamples - 1), e.time - clock);
        result.addEvent (e.data.data(), e.size, sample);
    };

    const auto interval = juce::jmax<std::int64_t> (1, (std::int64_t) (getSampleRate() * 0.01));
    auto nextTick = (clock + interval - 1) / interval * interval;
    const auto tickUntil = [&] (std::int64_t time)
    {
        for (; nextTick < time; nextTick += interval)
            humanizer.tick (nextTick, beat + (double) (nextTick - clock) * beatsPerSample, settings, out);
    };

    for (const auto event : midi)
    {
        const auto time = clock + event.samplePosition;
        tickUntil (time);
        if (event.numBytes > 3)      // SysEx
        {
            result.addEvent (event.data, event.numBytes, event.samplePosition);
            continue;
        }

        const auto before = humanizer.getNoteCount();
        humanizer.process (event.data, event.numBytes, time, beat + event.samplePosition * beatsPerSample, settings, out);
        if (humanizer.getNoteCount() != before)
        {
            const auto moved = humanizer.getLastMoved();
            const auto index = noteCount.load (std::memory_order_relaxed);
            dots[index % numDots].store (((juce::uint32) juce::roundToInt ((moved.offsetMs + 100.0) * 100.0) << 16)
                                             | (juce::uint32) (moved.velocityChange + 128),
                                         std::memory_order_relaxed);
            noteCount.store (index + 1, std::memory_order_release);
        }
    }
    tickUntil (end);
    humanizer.render (end, out);
    midi.swapWith (result);
    clock = end;
}

void HumanizerProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    logicStart.align (*this, midi, audio.getNumSamples());
    if (! std::exchange (wasBypassed, true))
    {
        result.clear();
        humanizer.flush (clock, [this] (const Humanizer::Event& e) { result.addEvent (e.data.data(), e.size, 0); });
        result.addEvents (midi, 0, -1, 0);
        midi.swapWith (result);
    }
    clock += audio.getNumSamples();
}

HumanizerProcessor::Dot HumanizerProcessor::getDot (juce::uint32 index) const noexcept
{
    const auto packed = dots[index % numDots].load (std::memory_order_relaxed);
    return { (float) (packed >> 16) * 0.01f - 100.0f, (int) (packed & 0xffff) - 128 };
}

template <typename Function>
static void forEachPresetValue (const SectionPreset& p, Function&& function)
{
    function ("timing", p.timing);     function ("drift", p.drift);  function ("breath", p.breath);
    function ("velocity", p.velocity); function ("swell", p.swell);  function ("dynamics", p.dynamics);
}

void HumanizerProcessor::applyPreset (const SectionPreset& preset)
{
    forEachPresetValue (preset, [this] (const char* id, float value)
    {
        auto* parameter = parameters.getParameter (id);
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        parameter->endChangeGesture();
    });
}

bool HumanizerProcessor::matchesPreset (const SectionPreset& preset) const
{
    auto same = true;
    forEachPresetValue (preset, [&] (const char* id, float value)
    {
        same = same && std::abs (parameters.getRawParameterValue (id)->load() - value) < 0.01f;
    });
    return same;
}

void HumanizerProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    const auto state = parameters.copyState();
    follower.save (state);
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void HumanizerProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (parameters.state.getType()))
        {
            const auto current = instanceSeed.load();
            const auto state = juce::ValueTree::fromXml (*xml);
            parameters.replaceState (state.createCopy());
            follower.load (state);
            const auto saved = parameters.state.getProperty (instanceProperty).toString();
            newInstanceSeed (saved.isEmpty() ? current : (juce::uint64) saved.getHexValue64());
        }
}

juce::AudioProcessorEditor* HumanizerProcessor::createEditor() { return new HumanizerEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new HumanizerProcessor(); }
