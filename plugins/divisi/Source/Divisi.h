// SPDX-License-Identifier: GPL-3.0-only
// Divides chords over the sections of an orchestra. No JUCE in here, so that it can be tested on its own.
//
// Everything is decided from the MIDI events and their times, never from block sizes or chance. Copies of the plug-in
// that get the same notes and have the same settings therefore make the same choices, and each can play one section.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <utility>

namespace divisi
{

inline constexpr int numSections = 5;

enum class Role : int
{
    off,
    part,     // takes its own notes from the chord
    below     // doubles the lowest note an octave down
};

struct Section
{
    Role role = Role::part;
    int channel = 1;               // 1 to 16
    int low = 0, high = 127;
    bool operator== (const Section&) const = default;
};

struct Settings
{
    std::array<Section, numSections> sections;   // from high to low, in score order
    int family = 0;                              // which names the sections have
    bool doubleNotes = true;                     // fewer notes than sections: play together, or rest
    int maxNotes = 4;                            // most notes for one section at a time
    int windowMs = 30;                           // notes this close together are one chord
    int keyswitchesBelow = 21;                   // 0 = off
    bool operator== (const Settings&) const = default;
};

// Which sustain pedal and pitch bend a channel got, so that they can be let go when it gets nothing more.
class Controllers
{
public:
    void sent (const std::uint8_t* data, int size)
    {
        if (size < 3)
            return;
        const auto bit = (std::uint16_t) (1u << (data[0] & 15));
        const auto set = [bit] (std::uint16_t& bits, bool on) { bits = (std::uint16_t) (on ? bits | bit : bits & ~bit); };
        if ((data[0] & 0xf0) == 0xb0 && data[1] == 64)
            set (pedal, data[2] >= 64);
        else if ((data[0] & 0xf0) == 0xb0 && data[1] == 121)     // reset all controllers
        {
            set (pedal, false);
            set (bend, false);
        }
        else if ((data[0] & 0xf0) == 0xe0)
            set (bend, data[1] != 0 || data[2] != 64);
    }

    template <typename Out>
    void letGo (std::uint16_t channels, std::int64_t time, Out&& out)
    {
        for (int c = 0; c < 16; ++c)
        {
            if (((channels & pedal) >> c & 1) != 0)
                send ((std::uint8_t) (0xb0 | c), 64, 0, time, out);
            if (((channels & bend) >> c & 1) != 0)
                send ((std::uint8_t) (0xe0 | c), 0, 64, time, out);
        }
        pedal &= (std::uint16_t) ~channels;
        bend &= (std::uint16_t) ~channels;
    }

private:
    template <typename Out>
    static void send (std::uint8_t a, std::uint8_t b, std::uint8_t c, std::int64_t time, Out&& out)
    {
        const std::uint8_t data[] { a, b, c };
        out (data, 3, time);
    }
    std::uint16_t pedal = 0, bend = 0;           // one bit per channel
};

// Notes that went through while the plug-in was bypassed. They end the same way, also when the bypass is off by then.
class Passed
{
public:
    void reset() { *this = {}; }

    // An event during bypass.
    void add (const std::uint8_t* data, int size)
    {
        if (size < 3 || data[0] >= 0xf0)
            return;
        const auto kind = data[0] & 0xf0;
        if (kind == 0x80 || kind == 0x90)
            held[data[0] & 15][data[1] & 127] = kind == 0x90 && data[2] > 0;
        controllers.sent (data, size);
    }

    template <typename Out>
    void bypassEnds (std::int64_t time, Out&& out) { controllers.letGo (0xffff, time, out); }

    // An event after bypass. Returns true if it was the end of a note from before, and has been dealt with.
    template <typename Out>
    bool finish (const std::uint8_t* data, int size, std::int64_t time, Out&& out)
    {
        if (size < 3 || data[0] >= 0xf0)
            return false;
        const auto kind = data[0] & 0xf0, channel = data[0] & 15;
        if (kind == 0x80 || kind == 0x90)
            return end (channel, data[1] & 127, time, out) && (kind == 0x80 || data[2] == 0);
        if (kind == 0xb0 && (data[1] == 120 || data[1] >= 123))
            for (int key = 0; key < 128; ++key)
                end (channel, key, time, out);
        return false;
    }

private:
    template <typename Out>
    bool end (int channel, int key, std::int64_t time, Out&& out)
    {
        if (! std::exchange (held[(size_t) channel][(size_t) key], false))
            return false;
        const std::uint8_t data[] { (std::uint8_t) (0x80 | channel), (std::uint8_t) key, 64 };
        out (data, 3, time);
        return true;
    }

    std::array<std::array<bool, 128>, 16> held {};
    Controllers controllers;
};

class Engine
{
public:
    using Mask = std::uint8_t;                   // one bit per section

    void reset() { *this = {}; }

    // Call this first in every block. "only" is the section to send, or -1 for all.
    template <typename Out>
    void begin (const Settings& newSettings, int only, double sampleRate, std::int64_t time, Out&& out)
    {
        settings = newSettings;
        window = (std::int64_t) (settings.windowMs * 0.001 * sampleRate + 0.5);
        now = std::max (now, time);
        if (only != onlySection)
        {
            onlySection = only;
            for (int s = 0; s < numSections; ++s)
                if (! isSent (s))
                    for (int key = 0; key < 128; ++key)
                        silence (voices[(size_t) s][(size_t) key], out);
        }

        std::uint16_t used = 0;
        for (int s = 0; s < numSections; ++s)
            if (settings.sections[(size_t) s].role != Role::off && isSent (s))
                used |= (std::uint16_t) (1u << (settings.sections[(size_t) s].channel - 1));
        controllers.letGo ((std::uint16_t) ~used, now, out);
    }

    template <typename Out>
    void add (const std::uint8_t* data, int size, std::int64_t time, Out&& out)
    {
        render (time, out);             // first what is due before this event, whatever the block size is
        const auto kind = data[0] & 0xf0;
        if (data[0] >= 0xf0 || size < 2)
        {
            out (data, size, time);
            return;
        }

        const auto isOn = kind == 0x90 && size > 2 && data[2] > 0;
        if (isOn || kind == 0x80 || kind == 0x90)
        {
            addNote (data[1] & 127, isOn, isOn ? data[2] : (kind == 0x80 && size > 2 ? data[2] : 64),
                     (std::uint16_t) (1u << (data[0] & 15)), time, out);
            return;
        }
        if (kind == 0xb0 && (data[1] == 120 || data[1] >= 123))    // all sound off, all notes off
            flush (time, out);
        sendToAll (data, size, time, out);
    }

    // Plays everything that is due before "end". Call it after the events of the block.
    template <typename Out>
    void render (std::int64_t end, Out&& out)
    {
        while (queued > 0 && queue[first].time + window < end)
            playNext (queue[first].time + window, out);
        now = std::max (now, end);
    }

    template <typename Out>
    void flush (std::int64_t time, Out&& out)
    {
        for (int key = 0; key < 128; ++key)
        {
            stopKey (key, time, out);
            if (keys[(size_t) key].keyswitch != 0)
                stopKeyswitch (key, 64, time, out);
        }
        keys = {};
        queued = 0;
    }

    // Bypass: from now on the events go around the engine.
    template <typename Out>
    void leave (std::int64_t time, Out&& out)
    {
        flush (time, out);
        controllers.letGo (0xffff, time, out);
    }

    bool isSounding (int section, int key) const { return voices[(size_t) section][(size_t) key].sounding; }
    int getSoundingPitch (int section, int key) const { return voices[(size_t) section][(size_t) key].pitch; }
    std::uint32_t getChordCount() const { return chords; }
    int getLeftOut() const { return leftOut; }       // notes of the last chord that no section can play

private:
    static constexpr int maxChord = 32, maxQueue = 1024;

    struct Event { std::int64_t time; std::uint8_t key, velocity; bool on, decided; };

    struct Key
    {
        std::uint16_t channels = 0;     // input channels that hold it
        std::uint16_t keyswitch = 0;    // the same, for a key that was sent on as a keyswitch
        std::uint16_t switched = 0;     // output channels that got the keyswitch
        bool down = false;              // as heard, so after the delay of the chord window
        int pending = 0;                // decided, but not heard yet
        Mask wanted = 0;                // sections that should hold it
        Mask planned = 0;               // sections that will start it
    };

    struct Voice { bool sounding = false, sent = false; std::uint8_t channel = 0, pitch = 0, plannedPitch = 0; };

    struct Note { int key; bool held; Mask mask; };

    bool isSent (int section) const { return onlySection < 0 || onlySection == section; }

    //==============================================================================
    template <typename Out>
    void addNote (int number, bool on, int velocity, std::uint16_t channel, std::int64_t time, Out&& out)
    {
        auto& key = keys[(size_t) number];
        if (on)
        {
            if (number < settings.keyswitchesBelow)
            {
                if (key.keyswitch == 0)
                    startKeyswitch (number, velocity, time, out);
                key.keyswitch |= channel;
                return;
            }
            const auto other = key.channels != 0 && (key.channels & channel) == 0;
            key.channels |= channel;
            if (other)
                return;                 // already held on another channel
        }
        else
        {
            if ((key.keyswitch & channel) != 0)
            {
                key.keyswitch &= (std::uint16_t) ~channel;
                if (key.keyswitch == 0)
                    stopKeyswitch (number, velocity, time, out);
                return;
            }
            if ((key.channels & channel) == 0)
                return;
            key.channels &= (std::uint16_t) ~channel;
            if (key.channels != 0)
                return;
        }

        if (queued == maxQueue)
            playNext (time, out);
        queue[(first + queued++) % maxQueue] = { time, (std::uint8_t) number, (std::uint8_t) velocity, on, false };
    }

    template <typename Out>
    void playNext (std::int64_t due, Out&& out)
    {
        if (queue[first].on && ! queue[first].decided)
            decide (queue[first].time + window);

        const auto event = queue[first];
        first = (first + 1) % maxQueue;
        --queued;
        now = std::max (now, due);

        stopKey (event.key, now, out);
        auto& key = keys[event.key];
        key.down = event.on;
        key.wanted = 0;
        if (! event.on)
            return;

        --key.pending;
        key.wanted = key.planned;
        for (int s = 0; s < numSections; ++s)
            if (has (key.wanted, s))
            {
                start (s, event.key, event.velocity, now, out);
                for (int other = 0; other < 128; ++other)      // notes the section leaves for this one
                    if (other != event.key && ! has (keys[(size_t) other].wanted, s))
                        stop (s, other, now, out);
            }
    }

    //==============================================================================
    // Divides all new notes up to a time over the sections. Notes that sound stay where they are, with one exception:
    // of the sections that play a note together, some may leave it for a new note.
    void decide (std::int64_t limit)
    {
        std::array<bool, 128> isNew {}, released {};
        for (size_t i = 0; i < queued; ++i)
        {
            auto& event = queue[(first + i) % maxQueue];
            if (event.time > limit)
                break;
            released[event.key] = ! event.on;
            if (event.on && ! event.decided)
            {
                event.decided = true;
                isNew[event.key] = true;
                ++keys[event.key].pending;
            }
        }

        std::array<Note, maxChord> notes;
        int count = 0;
        leftOut = 0;
        for (int k = 127; k >= 0; --k)
        {
            auto& key = keys[(size_t) k];
            const auto coming = key.pending > 0;
            const auto mask = coming ? key.planned : key.wanted;
            if (isNew[(size_t) k])
            {
                key.planned = 0;
                if (count < maxChord)
                    notes[(size_t) count++] = { k, false, 0 };
                else
                    ++leftOut;
            }
            else if ((coming || key.down) && ! released[(size_t) k] && mask != 0 && count < maxChord)
                notes[(size_t) count++] = { k, true, mask };
        }

        divide (notes, count);
        addLowOctaves (notes, count);

        for (int i = 0; i < count; ++i)
        {
            const auto& note = notes[(size_t) i];
            auto& key = keys[(size_t) note.key];
            (key.pending > 0 ? key.planned : key.wanted) = note.mask;
            leftOut += note.mask == 0;
        }
        ++chords;
    }

    // Finds the cheapest way to deal the notes, from high to low, to the sections in score order. Voices never cross.
    void divide (std::array<Note, maxChord>& notes, int count)
    {
        // Costs. Leaving out a note is worst, then a section without notes, then several notes for one section.
        constexpr float dropHeld = 1.0e6f, dropNew = 1.0e4f, dropOutside = 100.0f, rest = 60.0f, split = 30.0f, together = 8.0f;
        constexpr float never = std::numeric_limits<float>::max();

        std::array<int, numSections> parts {};
        int numParts = 0;
        for (int s = 0; s < numSections; ++s)
            if (settings.sections[(size_t) s].role == Role::part)
                parts[(size_t) numParts++] = s;

        // State: sections done, notes done, sections on the last note (0 if it was left out).
        struct Cell { float cost = never; std::int8_t part = 0, note = 0, sharing = 0, taken = 0; bool shared = false, skipped = false; };
        std::array<std::array<std::array<Cell, numSections + 1>, maxChord + 1>, numSections + 1> cells;
        cells[0][0][0].cost = 0.0f;

        for (int i = 0; i <= numParts; ++i)
            for (int j = 0; j <= count; ++j)
                for (int c = 0; c <= numSections; ++c)
                {
                    const auto base = cells[(size_t) i][(size_t) j][(size_t) c].cost;
                    if (base >= never)
                        continue;
                    const auto go = [&] (int i2, int j2, int c2, float cost, int taken, bool shared, bool skipped)
                    {
                        auto& cell = cells[(size_t) i2][(size_t) j2][(size_t) c2];
                        if (base + cost < cell.cost)
                            cell = { base + cost, (std::int8_t) i, (std::int8_t) j, (std::int8_t) c, (std::int8_t) taken, shared, skipped };
                    };

                    if (j < count)
                    {
                        const auto outside = j == 0 || j == count - 1;
                        go (i, j + 1, 0, notes[(size_t) j].held ? dropHeld : dropNew + (outside ? dropOutside : 0.0f), 0, false, true);
                    }
                    if (i == numParts)
                        continue;

                    const auto s = parts[(size_t) i];
                    const auto& section = settings.sections[(size_t) s];
                    go (i + 1, j, c, rest, 0, false, false);

                    for (const auto shared : { false, true })
                    {
                        auto cost = 0.0f;
                        auto size = 0;
                        if (shared)
                        {
                            if (c == 0)
                                continue;
                            const auto& note = notes[(size_t) j - 1];
                            if (note.held ? ! has (note.mask, s) : ! (settings.doubleNotes && inRange (section, note.key)))
                                continue;
                            if (! note.held)
                                cost += together * (float) c + distance (section, note.key);
                            size = 1;
                            go (i + 1, j, c + 1, cost, 0, true, false);
                            if (! note.held)
                                continue;
                        }
                        for (int taken = 1; j + taken <= count; ++taken)
                        {
                            const auto& note = notes[(size_t) (j + taken - 1)];
                            ++size;
                            if (note.held)
                            {
                                if (! has (note.mask, s))
                                    break;
                            }
                            else
                            {
                                if (! inRange (section, note.key) || size > settings.maxNotes)
                                    break;
                                cost += distance (section, note.key);
                            }
                            if (size > 1)
                                cost += split * (float) (size - 1);
                            go (i + 1, j + taken, 1, cost, taken, shared, false);
                        }
                    }
                }

        auto best = 0;
        for (int c = 1; c <= numSections; ++c)
            if (cells[(size_t) numParts][(size_t) count][(size_t) c].cost < cells[(size_t) numParts][(size_t) count][(size_t) best].cost)
                best = c;

        std::array<Mask, maxChord> masks {};
        std::array<bool, maxChord> dropped {};
        for (int i = numParts, j = count, c = best; i > 0 || j > 0;)
        {
            const auto cell = cells[(size_t) i][(size_t) j][(size_t) c];
            if (cell.skipped)
                dropped[(size_t) j - 1] = true;
            else
            {
                const auto bit = (Mask) (1 << parts[(size_t) cell.part]);
                for (int n = cell.note; n < cell.note + cell.taken; ++n)
                    masks[(size_t) n] |= bit;
                if (cell.shared)
                    masks[(size_t) cell.note - 1] |= bit;
            }
            i = cell.part;
            j = cell.note;
            c = cell.sharing;
        }

        Mask partBits = 0;
        for (int i = 0; i < numParts; ++i)
            partBits |= (Mask) (1 << parts[(size_t) i]);
        for (int n = 0; n < count; ++n)
            if (! (notes[(size_t) n].held && dropped[(size_t) n]))
                notes[(size_t) n].mask = (Mask) ((notes[(size_t) n].mask & ~partBits) | masks[(size_t) n]);
    }

    void addLowOctaves (std::array<Note, maxChord>& notes, int count)
    {
        if (count == 0)
            return;
        for (int s = 0; s < numSections; ++s)
        {
            const auto& section = settings.sections[(size_t) s];
            if (section.role != Role::below)
                continue;
            const auto bit = (Mask) (1 << s);
            auto size = 0;

            auto& lowest = notes[(size_t) count - 1];
            const auto octaveDown = lowest.key - 12;       // must not land on a keyswitch of the instrument
            const auto pitch = inRange (section, octaveDown) && octaveDown >= settings.keyswitchesBelow ? octaveDown : lowest.key;
            if (! lowest.held && inRange (section, pitch))
            {
                for (int n = 0; n < count; ++n)
                    notes[(size_t) n].mask &= (Mask) ~bit;
                lowest.mask |= bit;
                voices[(size_t) s][(size_t) lowest.key].plannedPitch = (std::uint8_t) pitch;
            }
            for (int n = 0; n < count; ++n)
                size += has (notes[(size_t) n].mask, s);

            // Notes that are too low for the others.
            for (int n = count - 1; n >= 0; --n)
            {
                auto& note = notes[(size_t) n];
                if (! note.held && note.mask == 0 && inRange (section, note.key) && size < settings.maxNotes)
                {
                    note.mask |= bit;
                    voices[(size_t) s][(size_t) note.key].plannedPitch = (std::uint8_t) note.key;
                    ++size;
                }
            }
        }
    }

    static bool has (Mask mask, int section) { return ((mask >> section) & 1) != 0; }
    static bool inRange (const Section& s, int pitch) { return pitch >= s.low && pitch <= s.high; }

    // A section sounds best in the middle of its range.
    static float distance (const Section& s, int pitch)
    {
        const auto d = (float) pitch - 0.5f * (float) (s.low + s.high);
        return d * d / 16.0f;
    }

    //==============================================================================
    template <typename Out>
    void start (int s, int key, int velocity, std::int64_t time, Out&& out)
    {
        const auto& section = settings.sections[(size_t) s];
        auto& voice = voices[(size_t) s][(size_t) key];
        voice.sounding = true;
        voice.sent = isSent (s);
        voice.channel = (std::uint8_t) (section.channel - 1);
        voice.pitch = section.role == Role::below ? voice.plannedPitch : (std::uint8_t) key;
        if (voice.sent && sentNotes[voice.channel][voice.pitch]++ == 0)
        {
            const std::uint8_t data[] { (std::uint8_t) (0x90 | voice.channel), voice.pitch, (std::uint8_t) velocity };
            out (data, 3, time);
        }
    }

    template <typename Out>
    void stop (int s, int key, std::int64_t time, Out&& out)
    {
        now = std::max (now, time);
        auto& voice = voices[(size_t) s][(size_t) key];
        silence (voice, out);
        voice.sounding = false;
    }

    // Two sections on one channel can share a note, so it only ends when the last one stops.
    template <typename Out>
    void silence (Voice& voice, Out&& out)
    {
        if (voice.sounding && voice.sent && --sentNotes[voice.channel][voice.pitch] == 0)
        {
            const std::uint8_t data[] { (std::uint8_t) (0x80 | voice.channel), voice.pitch, 64 };
            out (data, 3, now);
        }
        voice.sent = false;
    }

    template <typename Out>
    void stopKey (int key, std::int64_t time, Out&& out)
    {
        for (int s = 0; s < numSections; ++s)
            stop (s, key, time, out);
    }

    template <typename Out>
    void startKeyswitch (int key, int velocity, std::int64_t time, Out&& out)
    {
        auto& switched = keys[(size_t) key].switched;
        for (int s = 0; s < numSections; ++s)
        {
            const auto channel = settings.sections[(size_t) s].channel - 1;
            if (settings.sections[(size_t) s].role == Role::off || ! isSent (s) || ((switched >> channel) & 1) != 0)
                continue;
            switched |= (std::uint16_t) (1u << channel);
            if (sentNotes[(size_t) channel][(size_t) key]++ == 0)
            {
                const std::uint8_t data[] { (std::uint8_t) (0x90 | channel), (std::uint8_t) key, (std::uint8_t) velocity };
                out (data, 3, time);
            }
        }
    }

    // Ends it where it started, also when the channels were changed in between.
    template <typename Out>
    void stopKeyswitch (int key, int velocity, std::int64_t time, Out&& out)
    {
        const auto switched = std::exchange (keys[(size_t) key].switched, (std::uint16_t) 0);
        for (int channel = 0; channel < 16; ++channel)
            if (((switched >> channel) & 1) != 0 && --sentNotes[(size_t) channel][(size_t) key] == 0)
            {
                const std::uint8_t data[] { (std::uint8_t) (0x80 | channel), (std::uint8_t) key, (std::uint8_t) velocity };
                out (data, 3, time);
            }
    }

    // Controllers and so on go to every section at once, without delay.
    template <typename Out>
    void sendToAll (const std::uint8_t* data, int size, std::int64_t time, Out&& out)
    {
        std::array<std::uint8_t, 3> copy {};
        std::copy_n (data, std::min (size, 3), copy.begin());
        std::uint32_t done = 0;
        for (int s = 0; s < numSections; ++s)
        {
            const auto channel = settings.sections[(size_t) s].channel - 1;
            if (settings.sections[(size_t) s].role == Role::off || ! isSent (s) || ((done >> channel) & 1) != 0)
                continue;
            done |= 1u << channel;
            copy[0] = (std::uint8_t) ((data[0] & 0xf0) | channel);
            controllers.sent (copy.data(), size);
            out (copy.data(), std::min (size, 3), time);
        }
    }

    Settings settings;
    Controllers controllers;
    int onlySection = -1;
    std::int64_t window = 0, now = std::numeric_limits<std::int64_t>::min();
    std::array<Key, 128> keys {};
    std::array<std::array<Voice, 128>, numSections> voices {};
    std::array<std::array<std::uint8_t, 128>, 16> sentNotes {};
    std::array<Event, maxQueue> queue {};
    size_t first = 0, queued = 0;
    std::uint32_t chords = 0;
    int leftOut = 0;
};

} // namespace divisi
