// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PatternFile.h"
#include "PluginEditor.h"

using namespace kringloop;

namespace ids
{
    static const juce::Identifier pattern { "pattern" }, edits { "edits" }, seed { "seed" }, link { "link" }, letter { "letter" };
}

juce::AudioProcessor::BusesProperties KringloopProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

KringloopProcessor::KringloopProcessor()
    : AudioProcessor (makeBuses()),
      parameters (*this, nullptr, "Kringloop", createLayout()),
      shared (std::make_shared<SharedPattern>()),
      sceneParameter (dynamic_cast<juce::AudioParameterChoice*> (parameters.getParameter ("scene"))),
      output (parameters.getRawParameterValue ("output"))
{
    shared->document.seed = (std::uint64_t) juce::Random::getSystemRandom().nextInt64();
    playingDocument = shared->document;
    sceneParameter->addListener (this);
}

KringloopProcessor::~KringloopProcessor()
{
    stopTimer();
    sceneParameter->removeListener (this);
}

juce::AudioProcessorValueTreeState::ParameterLayout KringloopProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "scene", 1 }, "Scene", juce::StringArray { "A", "B", "C", "D", "E", "F", "G", "H" }, 0));
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "output", 1 }, "Output", juce::StringArray { "All rings", "Ring 1", "Ring 2", "Ring 3", "Ring 4" }, 0));
    return layout;
}

//==============================================================================
SharedPatternPtr KringloopProcessor::getShared() const
{
    const juce::SpinLock::ScopedLockType sl (sharedLock);
    return shared;
}

void KringloopProcessor::setShared (SharedPatternPtr pattern)
{
    {
        const juce::SpinLock::ScopedLockType sl (sharedLock);
        std::swap (shared, pattern);
    }
    // The old pattern is released here, never on the audio thread.
    if (getShared()->linkId.isNotEmpty())
        startTimerHz (10);
    else
        stopTimer();
}

// The host or the editor chose a scene. This can be called on the audio thread.
void KringloopProcessor::parameterValueChanged (int, float)
{
    if (followingLink.load())
        return;
    const juce::SpinLock::ScopedLockType sl (sharedLock);
    shared->scene = sceneParameter->getIndex();
}

// Another linked copy chose a scene: show it here too, so that the host saves the same scene everywhere.
void KringloopProcessor::timerCallback()
{
    if (const auto scene = getShared()->scene.load(); scene != sceneParameter->getIndex())
        showSceneInHost (scene);
}

void KringloopProcessor::showSceneInHost (int scene)
{
    followingLink = true;
    *sceneParameter = scene;
    followingLink = false;
}

void KringloopProcessor::selectScene (int scene)
{
    sceneParameter->beginChangeGesture();
    *sceneParameter = scene;
    sceneParameter->endChangeGesture();
}

void KringloopProcessor::edit (const juce::String& key, const std::function<void (Document&)>& change)
{
    const auto pattern = getShared();
    const auto before = pattern->read();
    auto after = before;
    change (after);
    if (after == before)
        return;

    const auto now = juce::Time::getMillisecondCounter();
    if (key != pattern->lastKey || now - pattern->lastEdit > 1000 || pattern->past.empty())
    {
        pattern->past.push_back (before);
        if (pattern->past.size() > 100)
            pattern->past.erase (pattern->past.begin());
    }
    pattern->future.clear();
    pattern->lastKey = key;
    pattern->lastEdit = now;
    pattern->write (after);
    ++pattern->edits;
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void KringloopProcessor::stepHistory (std::vector<Document>& from, std::vector<Document>& to)
{
    if (from.empty())
        return;
    const auto pattern = getShared();
    to.push_back (pattern->read());
    pattern->write (from.back());
    from.pop_back();
    pattern->lastKey.clear();
    ++pattern->edits;
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void KringloopProcessor::setLinkLetter (int letter)
{
    const auto old = getShared();
    if (letter == old->letter)
        return;

    auto pattern = letter == 0 ? std::make_shared<SharedPattern>() : registry->findLetter (letter);
    if (pattern == nullptr)
        pattern = registry->findOrAdd (juce::Uuid().toString(), letter).first;
    else if (letter != 0)
    {
        // Join copies that are already linked: their pattern counts.
        setShared (pattern);
        showSceneInHost (pattern->scene.load());
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        return;
    }

    pattern->write (old->read());
    pattern->edits = old->edits.load();
    pattern->scene = old->scene.load();
    setShared (pattern);
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

//==============================================================================
void KringloopProcessor::prepareToPlay (double, int)
{
    sequencer.reset();
    result.ensureSize (16384);
}

bool KringloopProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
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

Sequencer::Transport KringloopProcessor::readTransport (int numSamples)
{
    Sequencer::Transport transport;
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            transport.playing = position->getIsPlaying();
            transport.bpm = juce::jlimit (10.0, 1000.0, position->getBpm().orFallback (120.0));
            transport.beat = position->getPpqPosition().orFallback (transport.playing ? freeBeat : 0.0);
            if (const auto loop = position->getLoopPoints(); loop.hasValue() && position->getIsLooping())
            {
                transport.looping = true;
                transport.loopStart = loop->ppqStart;
                transport.loopEnd = loop->ppqEnd;
            }
        }
    freeBeat = transport.beat + numSamples * transport.bpm / (60.0 * getSampleRate());
    return transport;
}

void KringloopProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();   // only the VST3 has an audio output, and it is silent

    // Take over a changed pattern. If somebody is just writing it, the next block will do.
    if (const juce::SpinLock::ScopedTryLockType pointer (sharedLock); pointer.isLocked())
    {
        wantedScene = shared->scene.load();
        const auto revision = shared->revision.load();
        if (shared.get() != seenShared || revision != seenRevision)
            if (const juce::SpinLock::ScopedTryLockType content (shared->lock); content.isLocked())
            {
                playingDocument = shared->document;
                seenShared = shared.get();
                seenRevision = revision;
            }
    }

    const auto numSamples = audio.getNumSamples();
    const auto transport = readTransport (numSamples);

    result.clear();
    sequencer.process (playingDocument, wantedScene, juce::roundToInt (output->load()) - 1, transport, getSampleRate(), numSamples,
                       [this] (int sample, bool on, int channel, int note, int velocity)
    {
        result.addEvent (on ? juce::MidiMessage::noteOn (channel, note, (juce::uint8) velocity)
                            : juce::MidiMessage::noteOff (channel, note), sample);
    });
    logicStart.align (*this, midi, numSamples);   // only for what passes through: the rings are already on time
    midi.addEvents (result, 0, -1, 0);            // what you play yourself passes through

    noteCall (transport.playing ? HostState::playing : HostState::stopped);
    shownBeat = transport.beat;
    shownBpm = transport.bpm;
    shownScene = sequencer.sceneInBar (playingDocument, (std::int64_t) std::floor (juce::jmax (0.0, transport.beat) / beatsPerBar));
}

void KringloopProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    logicStart.align (*this, midi, audio.getNumSamples());
    sequencer.process (playingDocument, wantedScene, -1, {}, getSampleRate(), audio.getNumSamples(),
                       [&midi] (int sample, bool, int channel, int note, int)
    {
        midi.addEvent (juce::MidiMessage::noteOff (channel, note), sample);
    });
    noteCall (HostState::bypassed);
}

void KringloopProcessor::noteCall (HostState state) noexcept
{
    lastCall = juce::Time::getMillisecondCounter();
    shownState = state;
}

KringloopProcessor::Display KringloopProcessor::getDisplay() const noexcept
{
    auto state = shownState.load();
    if (juce::Time::getMillisecondCounter() - lastCall.load() > 500)   // longer than any block
        state = HostState::notCalled;
    return { state == HostState::playing, shownBeat.load(), shownBpm.load(), shownScene.load(), state };
}

//==============================================================================
void KringloopProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    const auto pattern = getShared();
    const auto doc = pattern->read();
    auto state = parameters.copyState();
    state.setProperty (ids::pattern, toJson (doc, pattern->scene.load(), shownBpm.load()), nullptr);
    state.setProperty (ids::edits, (juce::int64) pattern->edits.load(), nullptr);
    state.setProperty (ids::seed, juce::String::toHexString ((juce::int64) doc.seed), nullptr);
    state.setProperty (ids::link, pattern->linkId, nullptr);
    state.setProperty (ids::letter, pattern->letter, nullptr);
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void KringloopProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;

    const auto state = juce::ValueTree::fromXml (*xml);
    auto doc = makeDefaultDocument();
    auto scene = 0;
    doc.seed = (std::uint64_t) state[ids::seed].toString().getHexValue64();
    if (! fromJson (state[ids::pattern].toString(), doc, scene))
        return;

    const auto edits = (std::uint64_t) (juce::int64) state[ids::edits];
    const auto linkId = state[ids::link].toString();
    auto [pattern, isNew] = linkId.isEmpty() ? std::pair { std::make_shared<SharedPattern>(), true }
                                             : registry->findOrAdd (linkId, juce::jlimit (1, 4, (int) state[ids::letter]));

    // Linked copies all save the pattern. A copy that was saved earlier than another may not overwrite it.
    if (isNew || edits > pattern->edits.load())
    {
        pattern->write (doc);
        pattern->edits = edits;
        pattern->scene = scene;
    }

    followingLink = true;
    parameters.replaceState (state);
    followingLink = false;
    setShared (pattern);
    showSceneInHost (pattern->scene.load());
}

juce::AudioProcessorEditor* KringloopProcessor::createEditor() { return new KringloopEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KringloopProcessor(); }
