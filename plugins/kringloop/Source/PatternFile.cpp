// SPDX-License-Identifier: GPL-3.0-only
#include "PatternFile.h"
#include "Sequencer.h"

namespace kringloop
{

using juce::var;

static int readInt (const var& object, const char* key, int fallback, int low, int high)
{
    const auto& value = object[key];
    const auto number = value.isInt() || value.isInt64() || value.isDouble() || value.isBool() ? (double) value : (double) fallback;
    return juce::roundToInt (juce::jlimit ((double) low, (double) high, std::isfinite (number) ? number : (double) fallback));
}

static int readPercent (const var& value, int fallback)
{
    return value.isVoid() ? fallback : juce::jlimit (0, 100, juce::roundToInt ((double) value * 100.0));
}

template <size_t size>
static int findKey (const char* const (&keys)[size], const juce::String& key, int fallback)
{
    for (size_t i = 0; i < size; ++i)
        if (key == keys[i])
            return (int) i;
    return fallback;
}

static int findCondition (const juce::String& name)
{
    for (int i = 0; i < numConditions; ++i)
        if (name == conditions[i].name)
            return i;
    return 0;
}

static var ringToVar (const Ring& ring)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("mode", ring.polyrhythm ? "polyrhythm" : "polymeter");
    o->setProperty ("length", ring.length);
    o->setProperty ("pulses", ring.pulses);
    o->setProperty ("rotation", ring.rotation);
    o->setProperty ("swing", ring.swing * 0.01);
    o->setProperty ("nudgeMs", ring.nudgeMs);
    o->setProperty ("channel", ring.channel);
    o->setProperty ("note", ring.note);
    o->setProperty ("sound", soundKeys[ring.sound]);
    o->setProperty ("mute", ring.mute);
    o->setProperty ("solo", ring.solo);
    o->setProperty ("edited", ring.edited);
    o->setProperty ("scale", scales[ring.scale].key);

    juce::Array<var> steps;
    for (int i = 0; i < ring.length; ++i)
    {
        const auto& s = ring.steps[(size_t) i];
        steps.add (juce::Array<var> { (int) s.on, (int) s.velocity, (int) s.chance, (int) s.ratchet, (int) s.condition, (int) s.degree });
    }
    o->setProperty ("steps", steps);
    return o;
}

static Step readStep (const var& v)
{
    Step step;
    const auto small = [] (int value, int low, int high) { return (std::uint8_t) juce::jlimit (low, high, value); };
    if (const auto* a = v.getArray())      // the short form
    {
        const auto at = [a] (int i, int fallback) { return i < a->size() ? (int) a->getReference (i) : fallback; };
        step = { small (at (0, 0), 0, 1), small (at (1, 80), 0, 100), small (at (2, 100), 0, 100),
                 small (at (3, 1), 1, 4), small (at (4, 0), 0, numConditions - 1), small (at (5, 0), 0, maxDegree) };
    }
    else if (v.isObject())
    {
        step.on = (bool) v["on"];
        step.velocity = small (readPercent (v["velocity"], 80), 0, 100);
        step.chance = small (readPercent (v["probability"], 100), 0, 100);
        step.ratchet = small (readInt (v, "ratchet", 1, 1, 4), 1, 4);
        step.condition = (std::uint8_t) findCondition (v["cond"].toString());
        step.degree = small (readInt (v, "degree", 0, 0, maxDegree), 0, maxDegree);
    }
    return step;
}

static Ring readRing (const var& v, const Ring& fallback)
{
    if (! v.isObject())
        return fallback;

    Ring ring;
    ring.polyrhythm = v["mode"].toString() == "polyrhythm";
    ring.length = (std::uint8_t) readInt (v, "length", fallback.length, 1, maxSteps);
    ring.pulses = (std::uint8_t) readInt (v, "pulses", 0, 0, ring.length);
    ring.rotation = (std::uint8_t) readInt (v, "rotation", 0, 0, ring.length - 1);
    ring.swing = (std::uint8_t) juce::jlimit (50, 75, readPercent (v["swing"], 50));
    ring.nudgeMs = (std::int8_t) readInt (v, "nudgeMs", 0, -30, 30);
    ring.channel = (std::uint8_t) readInt (v, "channel", fallback.channel, 1, 16);
    ring.note = (std::uint8_t) readInt (v, "note", fallback.note, 0, 127);
    ring.sound = (std::uint8_t) findKey (soundKeys, v["sound"].toString(), fallback.sound);
    ring.scale = (std::uint8_t) std::max (0, findScale (v["scale"].toString().toStdString()));
    ring.mute = (bool) v["mute"];
    ring.solo = (bool) v["solo"];
    ring.regenerate();

    if (const auto* steps = v["steps"].getArray(); steps != nullptr && steps->size() == ring.length)
    {
        for (int i = 0; i < ring.length; ++i)
            ring.steps[(size_t) i] = readStep (steps->getReference (i));
        ring.edited = (bool) v["edited"];
    }
    return ring;
}

static bool readRings (const var& v, Scene& scene)
{
    const auto* rings = v["rings"].getArray();
    if (rings == nullptr)
        return false;
    const auto fallback = makeDefaultDocument().scenes[1];
    for (int i = 0; i < numRings; ++i)
        scene.rings[(size_t) i] = readRing (i < rings->size() ? rings->getReference (i) : var(), fallback.rings[(size_t) i]);
    return true;
}

static var sceneToRings (const Scene& scene)
{
    juce::Array<var> rings;
    for (const auto& ring : scene.rings)
        rings.add (ringToVar (ring));
    return rings;
}

juce::String toJson (const Document& doc, int activeScene, double bpm)
{
    auto* o = new juce::DynamicObject();
    const var root (o);
    o->setProperty ("format", "kringloop");
    o->setProperty ("version", 3);
    o->setProperty ("bpm", bpm);
    o->setProperty ("rings", sceneToRings (doc.scenes[(size_t) activeScene]));
    o->setProperty ("activeScene", activeScene);

    const auto empty = makeDefaultDocument().scenes[1];
    juce::Array<var> scenes;
    for (int i = 0; i < numScenes; ++i)
    {
        const auto& scene = doc.scenes[(size_t) i];
        if (scene == empty && i != activeScene)
        {
            scenes.add (var());
            continue;
        }
        auto* s = new juce::DynamicObject();
        s->setProperty ("rings", sceneToRings (scene));
        scenes.add (var (s));
    }
    o->setProperty ("scenes", scenes);

    juce::Array<var> entries;
    for (int i = 0; i < doc.songLength; ++i)
    {
        auto* e = new juce::DynamicObject();
        e->setProperty ("scene", doc.song[(size_t) i].scene);
        e->setProperty ("bars", doc.song[(size_t) i].bars);
        entries.add (var (e));
    }
    auto* song = new juce::DynamicObject();
    song->setProperty ("on", doc.songOn);
    song->setProperty ("entries", entries);
    o->setProperty ("song", var (song));
    return juce::JSON::toString (root, true);
}

bool fromJson (const juce::String& text, Document& target, int& activeScene)
{
    const auto root = juce::JSON::parse (text);
    Scene live;
    if (! readRings (root, live))
        return false;

    auto doc = makeDefaultDocument();
    doc.scenes[0] = doc.scenes[1];
    doc.seed = target.seed;

    std::array<bool, numScenes> used {};
    if (const auto* scenes = root["scenes"].getArray())
        for (int i = 0; i < juce::jmin (numScenes, scenes->size()); ++i)
            used[(size_t) i] = readRings (scenes->getReference (i), doc.scenes[(size_t) i]);

    // The web version plays a working copy next to its scenes. If that copy is in no scene, it gets a free one.
    const auto saved = root["activeScene"];
    auto active = saved.isInt() ? juce::jlimit (0, numScenes - 1, (int) saved) : -1;
    if (active < 0 || ! used[(size_t) active] || ! (doc.scenes[(size_t) active] == live))
    {
        const auto same = [&]
        {
            for (int i = 0; i < numScenes; ++i)
                if (used[(size_t) i] && doc.scenes[(size_t) i] == live)
                    return i;
            return -1;
        }();
        const auto freePlace = (int) std::distance (used.begin(), std::find (used.begin(), used.end(), false));
        if (same >= 0)
            active = same;
        else
        {
            active = freePlace < numScenes ? freePlace : juce::jmax (0, active);
            doc.scenes[(size_t) active] = live;
        }
    }

    if (const auto* entries = root["song"]["entries"].getArray())
        for (const auto& e : *entries)
        {
            const auto scene = readInt (e, "scene", -1, -1, numScenes);
            if (doc.songLength < maxSongEntries && scene >= 0 && scene < numScenes)
                doc.song[(size_t) doc.songLength++] = { (std::uint8_t) scene, (std::uint8_t) readInt (e, "bars", 4, 1, maxSongBars) };
        }
    doc.songOn = (bool) root["song"]["on"];
    target = doc;
    activeScene = active;
    return true;
}

juce::String songToText (const Document& doc)
{
    juce::StringArray parts;
    auto numbers = false;
    for (int i = 0; i < doc.songLength; ++i)
    {
        const auto& e = doc.song[(size_t) i];
        numbers = numbers || e.bars != 4;
        parts.add (juce::String::charToString ((juce::juce_wchar) ('A' + e.scene)) + (e.bars == 4 ? juce::String() : juce::String (e.bars)));
    }
    return parts.joinIntoString (numbers ? " " : "");
}

bool songFromText (const juce::String& text, Document& doc)
{
    std::array<SongEntry, maxSongEntries> song {};
    int length = 0;
    const auto clean = text.toUpperCase().removeCharacters (" ,;|/-");
    for (int i = 0; i < clean.length();)
    {
        const auto scene = (int) clean[i++] - 'A';
        juce::String digits;
        while (i < clean.length() && juce::CharacterFunctions::isDigit (clean[i]))
            digits += juce::String::charToString (clean[i++]);
        const auto bars = digits.isEmpty() ? 4 : digits.length() > 2 ? 0 : digits.getIntValue();
        if (scene < 0 || scene >= numScenes || bars < 1 || bars > maxSongBars || length == maxSongEntries)
            return false;
        song[(size_t) length++] = { (std::uint8_t) scene, (std::uint8_t) bars };
    }
    doc.song = song;
    doc.songLength = length;
    return true;
}

juce::MidiFile toMidiFile (const Scene& scene, double bpm, std::uint64_t seed)
{
    constexpr int ticks = 480;
    const auto bars = juce::jmax (1, (juce::jmin (64 * 16, scene.cycleInSixteenths() * 4) + 15) / 16);
    juce::MidiFile file;
    file.setTicksPerQuarterNote (ticks);

    juce::MidiMessageSequence tempo;
    tempo.addEvent (juce::MidiMessage::textMetaEvent (3, "Kringloop"));
    tempo.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60.0e6 / bpm)));
    tempo.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4));
    file.addTrack (tempo);

    for (int r = 0; r < numRings; ++r)
    {
        if (scene.isSilent (r))
            continue;
        const auto& ring = scene.rings[(size_t) r];
        const auto shift = ring.nudgeMs * 0.001 * bpm / 60.0;
        juce::MidiMessageSequence track;
        track.addEvent (juce::MidiMessage::textMetaEvent (3, "Ring " + juce::String (r + 1) + " " + soundNames[ring.sound]));
        for (int bar = 0; bar < bars; ++bar)
            findHitsInBar (scene, r, bar, 0.0, 1.0e9, bpm, seed, 0, [&] (const Hit& hit)
            {
                const auto start = juce::jmax (0.0, std::round ((hit.beat + shift) * ticks));
                track.addEvent (juce::MidiMessage::noteOn (hit.channel, hit.note, (juce::uint8) hit.velocity), start);
                track.addEvent (juce::MidiMessage::noteOff (hit.channel, hit.note),
                                start + juce::jmax (10.0, std::round (hit.gateSeconds * bpm / 60.0 * ticks)));
            });
        track.sort();
        track.updateMatchedPairs();
        track.addEvent (juce::MidiMessage::endOfTrack(), juce::jmax (track.getEndTime(), (double) bars * beatsPerBar * ticks));
        file.addTrack (track);
    }
    return file;
}

} // namespace kringloop
