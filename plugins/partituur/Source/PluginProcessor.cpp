// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace partituur;

namespace ids
{
    static const juce::Identifier settings { "settings" }, partTree { "part" }, edits { "edits" }, link { "link" }, letter { "letter" },
        instrument { "instrument" }, channel { "channel" }, key { "key" }, shortest { "shortest" }, triplets { "triplets" },
        fewRests { "fewRests" }, dynamics { "dynamics" }, ignoreBelow { "ignoreBelow" }, take { "take" };
}

static juce::ValueTree toTree (const Settings& s)
{
    juce::ValueTree tree (ids::settings);
    tree.setProperty (ids::key, s.key, nullptr);
    tree.setProperty (ids::shortest, s.shortest, nullptr);
    tree.setProperty (ids::triplets, s.triplets, nullptr);
    tree.setProperty (ids::fewRests, s.fewRests, nullptr);
    tree.setProperty (ids::dynamics, s.dynamics, nullptr);
    tree.setProperty (ids::ignoreBelow, s.ignoreBelow, nullptr);
    for (const auto& p : s.parts)
    {
        juce::ValueTree child (ids::partTree);
        child.setProperty (ids::instrument, p.instrument, nullptr);
        child.setProperty (ids::channel, p.channel, nullptr);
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
    if (const auto key = (int) tree.getProperty (ids::key, Settings::autoKey); key != Settings::autoKey)
        s.key = juce::jlimit (-7, 7, key);
    if (const auto shortest = (int) tree.getProperty (ids::shortest, 16); shortest == 8 || shortest == 16 || shortest == 32)
        s.shortest = shortest;
    s.triplets = read (tree, ids::triplets, 0, 1, s.triplets) != 0;
    s.fewRests = read (tree, ids::fewRests, 0, 1, s.fewRests) != 0;
    s.dynamics = read (tree, ids::dynamics, 0, 1, s.dynamics) != 0;
    s.ignoreBelow = read (tree, ids::ignoreBelow, 0, 60, s.ignoreBelow);
    for (int i = 0; i < juce::jmin (numParts, tree.getNumChildren()); ++i)
    {
        const auto child = tree.getChild (i);
        s.parts[(size_t) i] = { read (child, ids::instrument, 0, numInstruments - 1, 0), read (child, ids::channel, 1, 16, i + 1) };
    }
    return s;
}

// The notes, compressed: about six bytes for each note.
static juce::String toText (const Take& take)
{
    juce::MemoryOutputStream result;
    {
        juce::GZIPCompressorOutputStream zip (result);
        zip.writeByte (1);              // version of this format
        zip.writeInt ((int) take.notes.size());
        for (const auto& n : take.notes)
        {
            zip.writeFloat ((float) n.start);
            zip.writeFloat ((float) n.length);
            zip.writeByte ((char) n.source);
            zip.writeByte ((char) n.pitch);
            zip.writeByte ((char) n.velocity);
        }
        zip.writeInt ((int) take.meters.size());
        for (const auto& m : take.meters)
        {
            zip.writeDouble (m.start);
            zip.writeByte ((char) m.num);
            zip.writeByte ((char) m.den);
        }
        zip.writeInt ((int) take.tempos.size());
        for (const auto& t : take.tempos)
        {
            zip.writeDouble (t.start);
            zip.writeDouble (t.bpm);
        }
    }
    return result.getMemoryBlock().toBase64Encoding();
}

static Take fromText (const juce::String& text)
{
    Take take;
    juce::MemoryBlock data;
    if (! data.fromBase64Encoding (text) || data.isEmpty())
        return take;
    juce::MemoryInputStream input (data, false);
    juce::GZIPDecompressorInputStream zip (input);
    const auto isPlace = [] (double x) { return std::isfinite (x) && std::abs (x) < 1.0e6; };
    if (zip.readByte() != 1)
        return take;
    // A damaged file can claim any number of notes, so stop where the data ends.
    for (auto count = zip.readInt(); count > 0 && ! zip.isExhausted(); --count)
    {
        Note n;
        n.start = (double) zip.readFloat();
        n.length = (double) zip.readFloat();
        n.source = (std::uint8_t) (zip.readByte() & 31);
        n.pitch = (std::uint8_t) (zip.readByte() & 127);
        n.velocity = (std::uint8_t) (zip.readByte() & 127);
        if (isPlace (n.start) && isPlace (n.length))
            take.notes.push_back (n);
    }
    for (auto count = zip.readInt(); count > 0 && ! zip.isExhausted(); --count)
    {
        Meter m;
        m.start = zip.readDouble();
        m.num = juce::jlimit (1, 99, (int) (juce::uint8) zip.readByte());
        m.den = juce::jlimit (1, 64, (int) (juce::uint8) zip.readByte());
        if (isPlace (m.start) && juce::isPowerOfTwo (m.den) && (take.meters.empty() || m.start > take.meters.back().start))
            take.meters.push_back (m);
    }
    for (auto count = zip.readInt(); count > 0 && ! zip.isExhausted(); --count)
    {
        Tempo t;
        t.start = zip.readDouble();
        t.bpm = zip.readDouble();
        if (isPlace (t.start) && t.bpm >= 1.0 && t.bpm < 2000.0 && (take.tempos.empty() || t.start > take.tempos.back().start))
            take.tempos.push_back (t);
    }
    return take;
}

//==============================================================================
juce::AudioProcessor::BusesProperties PartituurProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

juce::AudioProcessorValueTreeState::ParameterLayout PartituurProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    juce::StringArray choices { "All channels" };
    for (int p = 1; p <= numParts; ++p)
        choices.add ("Part " + juce::String (p));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "writes", 1 }, "Writes", choices, 0));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "listen", 1 }, "Listen", true));
    return layout;
}

PartituurProcessor::PartituurProcessor()
    : AudioProcessor (makeBuses()),
      parameters (*this, nullptr, "Partituur", createLayout()),
      shared (std::make_shared<SharedScore>()),
      writes (parameters.getRawParameterValue ("writes")),
      listens (parameters.getRawParameterValue ("listen"))
{
    startTimerHz (10);
}

PartituurProcessor::~PartituurProcessor() { stopTimer(); }

SharedScorePtr PartituurProcessor::getShared() const
{
    const juce::ScopedLock sl (sharedLock);
    return shared;
}

void PartituurProcessor::setShared (SharedScorePtr next)
{
    const juce::ScopedLock sl (sharedLock);
    std::swap (shared, next);
}

Settings PartituurProcessor::getSettings() const
{
    const auto source = getShared();
    const juce::ScopedLock sl (source->lock);
    return source->settings;
}

Take PartituurProcessor::getTake() const
{
    const auto source = getShared();
    const juce::ScopedLock sl (source->lock);
    return source->take;
}

Score PartituurProcessor::getScore() const { return Notator::write (getTake(), getSettings()); }

void PartituurProcessor::edit (const std::function<void (Settings&)>& change)
{
    const auto target = getShared();
    {
        const juce::ScopedLock sl (target->lock);
        const auto before = target->settings;
        change (target->settings);
        if (target->settings == before)
            return;
        target->changed();
    }
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void PartituurProcessor::clear()
{
    collect();
    const auto target = getShared();
    {
        const juce::ScopedLock sl (target->lock);
        target->take.notes.clear();             // the bars stay: they are those of the song
        target->changed();
    }
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

bool PartituurProcessor::save (const juce::File& file) const
{
    const auto score = getScore();
    if (score.bars.empty())
        return false;
    const auto text = MusicXmlWriter::write (score, file.getFileNameWithoutExtension().toStdString());
    return file.replaceWithData (text.data(), text.size());
}

void PartituurProcessor::setLinkLetter (int letter)
{
    const auto old = getShared();
    if (letter == old->letter)
        return;
    collect();

    // Join copies that are already linked: their score counts.
    auto next = letter == 0 ? std::make_shared<SharedScore>() : registry->findLetter (letter);
    if (next == nullptr || letter == 0)
    {
        if (next == nullptr)
            next = registry->findOrAdd (juce::Uuid().toString(), letter).first;
        const juce::ScopedLock sl (old->lock), sl2 (next->lock);
        next->settings = old->settings;
        next->take = old->take;
        next->edits = old->edits.load();
        ++next->revision;
    }
    setShared (next);
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

//==============================================================================
void PartituurProcessor::prepareToPlay (double, int) {}

bool PartituurProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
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

void PartituurProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();   // only the VST3 has an audio output, and it is silent; the MIDI goes through as it is
    logicStart.align (*this, midi, audio.getNumSamples());
    follow (midi, audio.getNumSamples(), listens->load() > 0.5f);

    // A bounce can be much faster than the timer. Waiting is allowed there.
    if (isNonRealtime() && queue.getNumReady() > queueSize / 4)
        collect();
}

void PartituurProcessor::processBlockBypassed (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    logicStart.align (*this, midi, audio.getNumSamples());
    follow (midi, audio.getNumSamples(), false);
}

void PartituurProcessor::push (Event e)
{
    e.part = (std::int8_t) part;
    const auto scope = queue.write (1);
    if (scope.blockSize1 > 0)
        events[(size_t) scope.startIndex1] = e;
}

void PartituurProcessor::follow (juce::MidiBuffer& midi, int numSamples, bool listen)
{
    const auto* head = getPlayHead();
    const auto position = head != nullptr ? head->getPosition() : juce::nullopt;
    const auto ppq = position.hasValue() && position->getIsPlaying() ? position->getPpqPosition() : juce::nullopt;
    const auto wanted = juce::roundToInt (writes->load()) - 1;

    if (running && (! listen || ! ppq.hasValue() || wanted != part))
    {
        push ({ Event::Type::stop, 0, 0, 0, 0, expected, 0 });
        running = false;
    }
    writing = listen && ppq.hasValue();
    if (! listen || ! ppq.hasValue())
        return;

    const auto now = *ppq;
    if (! running || std::abs (now - expected) > 0.05)      // started, or jumped: a loop for example
    {
        part = wanted;
        push ({ Event::Type::start, 0, 0, 0, 0, now, 0 });
        bpm = 0;
        num = 0;
        lastPushed = now;
        running = true;
    }

    const auto tempo = position->getBpm().orFallback (120.0);
    if (std::abs (tempo - bpm) > 0.2)
    {
        push ({ Event::Type::tempo, 0, 0, 0, 0, now, tempo });
        bpm = tempo;
    }
    const auto signature = position->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature { 4, 4 });
    if (signature.numerator > 0 && signature.denominator > 0)
    {
        const auto length = barLength (signature.numerator, signature.denominator);
        const auto start = position->getPpqPositionOfLastBarStart().orFallback (std::floor (now / length + 1.0e-6) * length);
        const auto bars = (start - barStart) / length;
        if (signature.numerator != num || signature.denominator != den || std::abs (bars - std::round (bars)) > 0.01)
        {
            num = signature.numerator;
            den = signature.denominator;
            barStart = start;
            push ({ Event::Type::meter, 0, (std::uint8_t) juce::jmin (num, 99), (std::uint8_t) juce::jmin (den, 64), 0, start, 0 });
        }
    }

    const auto perSample = tempo / (60.0 * getSampleRate());
    for (const auto event : midi)
    {
        const auto* data = event.data;
        if (event.numBytes < 3 || data[0] >= 0xf0)
            continue;
        const auto kind = data[0] & 0xf0;
        const auto channel = (std::uint8_t) (data[0] & 15);
        const auto at = now + event.samplePosition * perSample;
        if (kind == 0x90 && data[2] > 0)
        {
            push ({ Event::Type::noteOn, channel, data[1], data[2], 0, at, 0 });
            ++notesPlayed;
        }
        else if (kind == 0x80 || kind == 0x90)
            push ({ Event::Type::noteOff, channel, data[1], 0, 0, at, 0 });
        else if (kind == 0xb0 && (data[1] == 120 || data[1] == 123))
            push ({ Event::Type::allOff, channel, 0, 0, 0, at, 0 });
    }
    expected = now + numSamples * perSample;
    if (expected - lastPushed > 0.5)
    {
        push ({ Event::Type::position, 0, 0, 0, 0, expected, 0 });
        lastPushed = expected;
    }
}

void PartituurProcessor::collect()
{
    const juce::ScopedLock sl (collectLock);
    const auto count = queue.getNumReady();
    if (count == 0)
        return;
    const auto target = getShared();
    const juce::ScopedLock sl2 (target->lock);
    auto changed = false;
    const auto scope = queue.read (count);
    scope.forEach ([&] (int i)
    {
        const auto& e = events[(size_t) i];
        recorder.handle (e, target->take);
        changed = changed || e.type != Event::Type::position;
    });
    if (changed)
        target->changed();
}

//==============================================================================
void PartituurProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    collect();
    const auto source = getShared();
    auto state = parameters.copyState();
    const juce::ScopedLock sl (source->lock);
    state.setProperty (ids::edits, (juce::int64) source->edits.load(), nullptr);
    state.setProperty (ids::link, source->linkId, nullptr);
    state.setProperty (ids::letter, source->letter, nullptr);
    state.setProperty (ids::take, toText (source->take), nullptr);
    state.removeChild (state.getChildWithName (ids::settings), nullptr);
    state.appendChild (toTree (source->settings), nullptr);
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void PartituurProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;

    auto state = juce::ValueTree::fromXml (*xml);
    const auto saved = state.getChildWithName (ids::settings);
    const auto edits = (std::uint64_t) (juce::int64) state[ids::edits];
    const auto linkId = state[ids::link].toString();
    auto [target, isNew] = linkId.isEmpty() ? std::pair { std::make_shared<SharedScore>(), true }
                                            : registry->findOrAdd (linkId, juce::jlimit (1, 4, (int) state[ids::letter]));

    // Linked copies all save the score. A copy that was saved earlier than another may not overwrite it.
    if (isNew || edits > target->edits.load())
    {
        const juce::ScopedLock sl (target->lock);
        target->settings = fromTree (saved);
        target->take = fromText (state[ids::take].toString());
        target->edits = edits;
        ++target->revision;
    }
    state.removeChild (saved, nullptr);
    state.removeProperty (ids::take, nullptr);
    parameters.replaceState (state);
    setShared (target);
}

juce::AudioProcessorEditor* PartituurProcessor::createEditor() { return new PartituurEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PartituurProcessor(); }
