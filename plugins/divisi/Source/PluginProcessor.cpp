// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace divisi;

namespace ids
{
    static const juce::Identifier settings { "settings" }, section { "section" }, edits { "edits" }, link { "link" }, letter { "letter" },
        family { "family" }, doubling { "doubling" }, maxNotes { "maxNotes" }, window { "window" }, keyswitches { "keyswitches" },
        role { "role" }, channel { "channel" }, low { "low" }, high { "high" };
}

static juce::ValueTree toTree (const Settings& s)
{
    juce::ValueTree tree (ids::settings);
    tree.setProperty (ids::family, s.family, nullptr);
    tree.setProperty (ids::doubling, s.doubleNotes, nullptr);
    tree.setProperty (ids::maxNotes, s.maxNotes, nullptr);
    tree.setProperty (ids::window, s.windowMs, nullptr);
    tree.setProperty (ids::keyswitches, s.keyswitchesBelow, nullptr);
    for (const auto& section : s.sections)
    {
        juce::ValueTree child (ids::section);
        child.setProperty (ids::role, (int) section.role, nullptr);
        child.setProperty (ids::channel, section.channel, nullptr);
        child.setProperty (ids::low, section.low, nullptr);
        child.setProperty (ids::high, section.high, nullptr);
        tree.appendChild (child, nullptr);
    }
    return tree;
}

static Settings fromTree (const juce::ValueTree& tree)
{
    auto s = makeDefaults();
    const auto read = [] (const juce::ValueTree& t, const juce::Identifier& id, int low, int high, int fallback)
    {
        return juce::jlimit (low, high, (int) t.getProperty (id, fallback));
    };
    s.family = read (tree, ids::family, 0, (int) families.size() - 1, s.family);
    s.doubleNotes = read (tree, ids::doubling, 0, 1, s.doubleNotes) != 0;
    s.maxNotes = read (tree, ids::maxNotes, 1, 4, s.maxNotes);
    s.windowMs = read (tree, ids::window, 0, DivisiProcessor::maxWindowMs, s.windowMs);
    s.keyswitchesBelow = read (tree, ids::keyswitches, 0, DivisiProcessor::maxKeyswitch, s.keyswitchesBelow);
    for (int i = 0; i < juce::jmin (numSections, tree.getNumChildren()); ++i)
    {
        auto& section = s.sections[(size_t) i];
        const auto child = tree.getChild (i);
        section.role = (Role) read (child, ids::role, 0, 2, (int) section.role);
        section.channel = read (child, ids::channel, 1, 16, section.channel);
        section.low = read (child, ids::low, 0, 127, section.low);
        section.high = read (child, ids::high, section.low, 127, juce::jmax (section.low, section.high));
    }
    return s;
}

//==============================================================================
juce::AudioProcessor::BusesProperties DivisiProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

juce::AudioProcessorValueTreeState::ParameterLayout DivisiProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "plays", 1 }, "Plays",
        juce::StringArray { "All sections", "Section 1", "Section 2", "Section 3", "Section 4", "Section 5" }, 0));
    return layout;
}

DivisiProcessor::DivisiProcessor()
    : AudioProcessor (makeBuses()),
      parameters (*this, nullptr, "Divisi", createLayout()),
      shared (std::make_shared<SharedSettings>()),
      plays (parameters.getRawParameterValue ("plays"))
{
}

SharedSettingsPtr DivisiProcessor::getShared() const
{
    const juce::SpinLock::ScopedLockType sl (sharedLock);
    return shared;
}

void DivisiProcessor::setShared (SharedSettingsPtr next)
{
    const juce::SpinLock::ScopedLockType sl (sharedLock);
    std::swap (shared, next);
}   // the old settings are released by the caller's thread, never on the audio thread

void DivisiProcessor::edit (const std::function<void (Settings&)>& change)
{
    const auto target = getShared();
    const auto before = target->read();
    auto after = before;
    change (after);
    if (after == before)
        return;
    target->write (after);
    ++target->edits;
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void DivisiProcessor::setLinkLetter (int letter)
{
    const auto old = getShared();
    if (letter == old->letter)
        return;

    // Join copies that are already linked: their settings count.
    auto next = letter == 0 ? std::make_shared<SharedSettings>() : registry->findLetter (letter);
    if (next == nullptr || letter == 0)
    {
        if (next == nullptr)
            next = registry->findOrAdd (juce::Uuid().toString(), letter).first;
        next->write (old->read());
        next->edits = old->edits.load();
    }
    setShared (next);
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

//==============================================================================
void DivisiProcessor::prepareToPlay (double, int)
{
    engine.reset();
    passed.reset();
    clock = 0;
    result.ensureSize (16384);
    showNotes();
}

bool DivisiProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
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

void DivisiProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();   // only the VST3 has an audio output, and it is silent

    // Take over changed settings. If somebody is just writing them, the next block will do.
    if (const juce::SpinLock::ScopedTryLockType pointer (sharedLock); pointer.isLocked())
    {
        const auto revision = shared->revision.load();
        if (revision != seenRevision)
            if (const juce::SpinLock::ScopedTryLockType content (shared->lock); content.isLocked())
            {
                playingSettings = shared->settings;
                seenRevision = revision;
            }
    }

    const auto numSamples = audio.getNumSamples();
    result.clear();
    const auto out = [this, numSamples] (const std::uint8_t* data, int size, std::int64_t time)
    {
        result.addEvent (data, size, (int) juce::jlimit<std::int64_t> (0, juce::jmax (0, numSamples - 1), time - clock));
    };

    engine.begin (playingSettings, juce::roundToInt (plays->load()) - 1, getSampleRate(), clock, out);
    if (std::exchange (wasBypassed, false))
        passed.bypassEnds (clock, out);
    for (const auto event : midi)
        if (! passed.finish (event.data, event.numBytes, clock + event.samplePosition, out))
            engine.add (event.data, event.numBytes, clock + event.samplePosition, out);
    clock += numSamples;
    engine.render (clock, [this, numSamples] (const std::uint8_t* data, int size, std::int64_t time)
    {
        result.addEvent (data, size, (int) juce::jlimit<std::int64_t> (0, juce::jmax (0, numSamples - 1), time - (clock - numSamples)));
    });
    midi.swapWith (result);
    showNotes();
}

void DivisiProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    for (const auto event : midi)
        passed.add (event.data, event.numBytes);
    if (! std::exchange (wasBypassed, true))
    {
        result.clear();
        engine.leave (clock, [this] (const std::uint8_t* data, int size, std::int64_t) { result.addEvent (data, size, 0); });
        result.addEvents (midi, 0, -1, 0);
        midi.swapWith (result);
        showNotes();
    }
    clock += audio.getNumSamples();
}

void DivisiProcessor::showNotes()
{
    for (int s = 0; s < numSections; ++s)
    {
        std::array<juce::uint64, 2> bits {};
        for (int key = 0; key < 128; ++key)
            if (engine.isSounding (s, key))
            {
                const auto pitch = engine.getSoundingPitch (s, key);
                bits[(size_t) pitch / 64] |= (juce::uint64) 1 << (pitch % 64);
            }
        for (size_t i = 0; i < 2; ++i)
            shown[(size_t) s][i].store (bits[i], std::memory_order_relaxed);
    }
    shownLeftOut = engine.getLeftOut();
    shownChords = engine.getChordCount();
}

//==============================================================================
void DivisiProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    const auto source = getShared();
    auto state = parameters.copyState();
    state.setProperty (ids::edits, (juce::int64) source->edits.load(), nullptr);
    state.setProperty (ids::link, source->linkId, nullptr);
    state.setProperty (ids::letter, source->letter, nullptr);
    state.removeChild (state.getChildWithName (ids::settings), nullptr);
    state.appendChild (toTree (source->read()), nullptr);
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void DivisiProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;

    auto state = juce::ValueTree::fromXml (*xml);
    const auto saved = state.getChildWithName (ids::settings);
    const auto edits = (std::uint64_t) (juce::int64) state[ids::edits];
    const auto linkId = state[ids::link].toString();
    auto [target, isNew] = linkId.isEmpty() ? std::pair { std::make_shared<SharedSettings>(), true }
                                            : registry->findOrAdd (linkId, juce::jlimit (1, 4, (int) state[ids::letter]));

    // Linked copies all save the settings. A copy that was saved earlier than another may not overwrite them.
    if (isNew || edits > target->edits.load())
    {
        target->write (fromTree (saved));
        target->edits = edits;
    }
    state.removeChild (saved, nullptr);
    parameters.replaceState (state);
    setShared (target);
}

juce::AudioProcessorEditor* DivisiProcessor::createEditor() { return new DivisiEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DivisiProcessor(); }
