// SPDX-License-Identifier: GPL-3.0-only
// The canon itself: every note comes back in up to three extra voices. Plain C++ without JUCE, so it can be tested on its own.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <tuple>
#include <vector>

namespace canon
{

constexpr int numVoices = 4;             // voice 0 is the melody as you play it

struct Scale
{
    const char* name;
    int size;
    std::array<int, 12> tones;
};

inline constexpr std::array<Scale, 11> scales {{
    { "Chromatic",        12, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
    { "Major",             7, { 0, 2, 4, 5, 7, 9, 11 } },
    { "Minor",             7, { 0, 2, 3, 5, 7, 8, 10 } },
    { "Harmonic minor",    7, { 0, 2, 3, 5, 7, 8, 11 } },
    { "Dorian",            7, { 0, 2, 3, 5, 7, 9, 10 } },
    { "Phrygian",          7, { 0, 1, 3, 5, 7, 8, 10 } },
    { "Lydian",            7, { 0, 2, 4, 6, 7, 9, 11 } },
    { "Mixolydian",        7, { 0, 2, 4, 5, 7, 9, 10 } },
    { "Locrian",           7, { 0, 1, 3, 5, 6, 8, 10 } },
    { "Major pentatonic",  5, { 0, 2, 4, 7, 9 } },
    { "Minor pentatonic",  5, { 0, 3, 5, 7, 10 } },
}};

struct Voice
{
    bool on = false;
    double delay = 0.0;                  // in quarter notes
    int shift = 0;                       // in steps of the scale
    bool mirror = false;
    double level = 1.0;                  // times the velocity you play
};

struct Settings
{
    std::array<Voice, numVoices> voices;
    int key = 0, scale = 1, axis = 60;   // notes are mirrored around the axis
    bool channelPerVoice = false;        // voice 1 on channel 1, voice 2 on channel 2, ...
    int only = -1;                       // the only voice this copy plays, or -1 for all

    bool plays (int voice) const { return voices[(size_t) voice].on && (only < 0 || only == voice); }
    // Controllers follow a voice that has an instrument of its own. In a shared instrument they would get in each other's way.
    bool controllersPerVoice() const { return channelPerVoice || only >= 0; }
};

// A note as a step of the scale plus what it lies above that step. Notes outside the scale keep their distance.
struct Degree { int step, above; };

inline int floorDiv (int a, int b) { return a >= 0 ? a / b : -((b - 1 - a) / b); }

inline Degree toDegree (int note, int key, const Scale& scale)
{
    const auto octave = floorDiv (note - key, 12);
    const auto inOctave = note - key - 12 * octave;
    auto step = scale.size - 1;
    while (scale.tones[(size_t) step] > inOctave)
        --step;
    return { octave * scale.size + step, inOctave - scale.tones[(size_t) step] };
}

inline int fromDegree (Degree d, int key, const Scale& scale)
{
    const auto octave = floorDiv (d.step, scale.size);
    return key + 12 * octave + scale.tones[(size_t) (d.step - octave * scale.size)] + d.above;
}

inline int mapNote (int note, const Voice& voice, const Settings& s)
{
    if (voice.shift == 0 && ! voice.mirror)
        return note;
    const auto& scale = scales[(size_t) s.scale];
    auto d = toDegree (note, s.key, scale);
    if (voice.mirror)
        d = { 2 * toDegree (s.axis, s.key, scale).step - d.step, -d.above };
    d.step += voice.shift;
    auto result = fromDegree (d, s.key, scale);
    while (result < 0)   result += 12;   // outside the MIDI range: the nearest octave that fits
    while (result > 127) result -= 12;
    return result;
}

struct Transport
{
    bool playing = false, looping = false, hasBeat = false;
    double bpm = 120.0, beat = 0.0;
};

class Engine
{
public:
    static constexpr size_t maxNotes = 4096, maxControllers = 16384;

    Engine()
    {
        notes.reserve (maxNotes);
        controllers.reserve (maxControllers);
        due.reserve (2 * maxNotes + maxControllers);
        reset();
    }

    void reset()
    {
        notes.clear();
        controllers.clear();
        due.clear();
        for (auto& channel : sounding) channel.fill ({});
        pedal.fill (0);
        bend.fill (0);
        wasPlaying = false;
        for (auto& p : wasOn) p = false;
        startedAnew = true;
    }

    // Everything the editor wants to know. Called on the audio thread.
    enum class News { begins, ends, cleared };       // cleared: all of this voice from this beat on
    // out  (sample, const uint8_t* data, int size)
    // news (News, int voice, int note, double beat)
    template <typename Out, typename Tell>
    void beginBlock (const Settings& newSettings, const Transport& t, double sampleRate, int blockSize, Out&& out, Tell&& tell)
    {
        const auto movesControllers = newSettings.channelPerVoice != settings.channelPerVoice
                                   || newSettings.controllersPerVoice() != settings.controllersPerVoice();
        settings = newSettings;
        numSamples = blockSize;
        samplesPerBeat = sampleRate * 60.0 / t.bpm;
        due.clear();

        auto jumped = t.playing != wasPlaying;
        if (t.playing && wasPlaying && t.hasBeat)
        {
            const auto difference = t.beat - expectedBeat;
            if (std::abs (difference) < 0.05)
                clock += difference;                 // the tempo changed inside the last block
            else
                jumped = ! (t.looping && difference < 0.0);   // in a loop the voices carry on over the edge
        }
        wasPlaying = t.playing;
        expectedBeat = t.beat + numSamples / samplesPerBeat;

        for (int v = 0; v < numVoices; ++v)
        {
            const auto on = settings.plays (v);
            if ((jumped && v > 0) || (wasOn[(size_t) v] && ! on) || startedAnew)
                clear (v, out, tell);
            if (movesControllers)
                releaseControllers (v, out);         // a pedal that is down would never come up on its old channel
            wasOn[(size_t) v] = on;
        }
        startedAnew = false;
    }

    template <typename Out, typename Tell>
    void input (const std::uint8_t* data, int size, int sample, Out&& out, Tell&& tell)
    {
        const auto now = clock + sample / samplesPerBeat;
        const auto kind = data[0] & 0xf0, channel = data[0] & 0x0f;

        if (size == 3 && kind == 0x90 && data[2] > 0)
        {
            release (channel, data[1], now, tell);   // the same note again: the earlier one ends here
            for (int v = 0; v < numVoices; ++v)
            {
                const auto& voice = settings.voices[(size_t) v];
                if (! settings.plays (v) || notes.size() >= maxNotes)
                    continue;
                Note n;
                n.voice = v;
                n.fromChannel = channel;
                n.fromNote = data[1];
                n.channel = channelOf (v, channel);
                n.note = v == 0 ? data[1] : mapNote (data[1], voice, settings);
                n.velocity = v == 0 ? data[2] : std::clamp ((int) std::lround (data[2] * voice.level), 1, 127);
                n.delay = v == 0 ? 0.0 : voice.delay;
                n.on = now + n.delay;
                notes.push_back (n);
                tell (News::begins, v, n.note, n.on);
            }
        }
        else if (size == 3 && (kind == 0x80 || kind == 0x90))
        {
            // A note from before this plug-in was switched on is unknown here, but its end must still get through.
            if (! release (channel, data[1], now, tell) && settings.plays (0) && sounding[(size_t) channel][data[1]].count == 0)
                addDue (sample, 0, data, size);
        }
        else if (kind == 0xb0 && size == 3 && (data[1] == 120 || data[1] == 123))
        {
            for (int v = 0; v < numVoices; ++v)
                clear (v, out, tell, sample);
            addDue (sample, 0, data, size);
        }
        else if ((kind == 0xb0 || kind == 0xd0 || kind == 0xe0) && settings.controllersPerVoice())
        {
            for (int v = 0; v < numVoices; ++v)
                if (settings.plays (v) && controllers.size() < maxControllers)
                {
                    Controller c { v, now + (v == 0 ? 0.0 : settings.voices[(size_t) v].delay), size, {} };
                    std::copy (data, data + size, c.data.begin());
                    c.data[0] = (std::uint8_t) (kind | channelOf (v, channel));
                    // After a shorter delay was chosen, an older pedal down may still be waiting behind this pedal up.
                    std::erase_if (controllers, [&c] (const Controller& other)
                    {
                        return other.voice == c.voice && other.beat > c.beat && other.data[0] == c.data[0]
                            && ((c.data[0] & 0xf0) != 0xb0 || other.data[1] == c.data[1]);
                    });
                    controllers.push_back (c);
                }
        }
        else if (settings.only <= 0)
            out (sample, data, size);                // everything else goes straight through, once
    }

    template <typename Out>
    void endBlock (Out&& out)
    {
        for (auto& n : notes)
        {
            auto startsAt = -1;
            if (! n.started)
                if (const auto s = sampleOf (n.on); s < numSamples)
                {
                    n.started = true;
                    startsAt = s;
                    addNote (s, 2, n, true);
                }
            if (n.started)
                if (const auto s = std::max (startsAt, sampleOf (n.off)); s < numSamples)
                {
                    addNote (s, s == startsAt ? 3 : 0, n, false);   // however short, a note starts before it ends
                    n.finished = true;
                }
        }
        std::erase_if (notes, [] (const Note& n) { return n.finished; });

        for (auto& c : controllers)
            if (const auto s = sampleOf (c.beat); s < numSamples)
            {
                addDue (s, 1, c.data.data(), c.size);
                remember (c);
                c.voice = -1;
            }
        std::erase_if (controllers, [] (const Controller& c) { return c.voice < 0; });

        // At the same moment: first the ends of notes, then controllers, then new notes.
        std::sort (due.begin(), due.end(), [] (const Due& a, const Due& b)
        {
            return std::tie (a.sample, a.order, a.index) < std::tie (b.sample, b.order, b.index);
        });
        for (const auto& d : due)
            send (d, out);
        due.clear();
        for (auto& channel : sounding)
            for (auto& key : channel)
                key.lastOn = -1;
        clock += numSamples / samplesPerBeat;
    }

    // Ends everything, for when the plug-in is bypassed.
    template <typename Out, typename Tell>
    void stop (Out&& out, Tell&& tell)
    {
        for (int v = 0; v < numVoices; ++v)
            clear (v, out, tell);
        wasPlaying = false;
    }

    double now() const { return clock; }

private:
    static constexpr double never = std::numeric_limits<double>::infinity();

    struct Note
    {
        int voice, fromChannel, fromNote, channel, note, velocity;
        double delay, on, off = never;
        bool started = false, finished = false;
    };
    struct Controller { int voice; double beat; int size; std::array<std::uint8_t, 3> data; };
    struct Due { int sample, order, index, size; std::array<std::uint8_t, 3> data; bool counted; };
    struct Key { int count = 0, lastOn = -1; };      // how many voices hold this key

    int channelOf (int voice, int played) const { return settings.channelPerVoice ? voice : played; }

    int sampleOf (double beat) const
    {
        const auto s = (beat - clock) * samplesPerBeat;
        return s >= numSamples ? numSamples : std::max (0, (int) std::lround (s));
    }

    template <typename Tell>
    bool release (int channel, int note, double now, Tell&& tell)
    {
        auto found = false;
        for (auto& n : notes)
            if (std::isinf (n.off) && n.fromChannel == channel && n.fromNote == note)
            {
                n.off = now + n.delay;
                tell (News::ends, n.voice, n.note, n.off);
                found = true;
            }
        return found;
    }

    void addDue (int sample, int order, const std::uint8_t* data, int size, bool counted = false)
    {
        Due d { sample, order, (int) due.size(), size, {}, counted };
        std::copy (data, data + size, d.data.begin());
        due.push_back (d);
    }

    void addNote (int sample, int order, const Note& n, bool on)
    {
        const std::uint8_t data[] { (std::uint8_t) ((on ? 0x90 : 0x80) | n.channel), (std::uint8_t) n.note, (std::uint8_t) (on ? n.velocity : 0) };
        addDue (sample, order, data, 3, true);
    }

    // Two voices can hold the same key of the same instrument. The key is struck again, and only the last one lets go.
    template <typename Out>
    void send (const Due& d, Out&& out)
    {
        if (d.counted)
        {
            auto& key = sounding[(size_t) (d.data[0] & 0x0f)][d.data[1]];
            if ((d.data[0] & 0xf0) == 0x90)
            {
                if (key.count++ > 0)
                {
                    if (key.lastOn == d.sample)
                        return;                      // both at the same moment: one stroke
                    const std::uint8_t off[] { (std::uint8_t) (0x80 | (d.data[0] & 0x0f)), d.data[1], 0 };
                    out (d.sample, off, 3);
                }
                key.lastOn = d.sample;
            }
            else if (key.count == 0 || --key.count > 0)
                return;
        }
        out (d.sample, d.data.data(), d.size);
    }

    void remember (const Controller& c)
    {
        const auto kind = c.data[0] & 0xf0;
        const auto bit = (std::uint16_t) (1 << (c.data[0] & 0x0f));
        const auto set = [bit] (std::uint16_t& bits, bool on) { bits = (std::uint16_t) (on ? bits | bit : bits & ~bit); };
        if (kind == 0xb0 && c.data[1] == 64)
            set (pedal[(size_t) c.voice], c.data[2] >= 64);
        if (kind == 0xe0)
            set (bend[(size_t) c.voice], c.data[1] != 0 || c.data[2] != 64);
    }

    template <typename Out, typename Tell>
    void clear (int voice, Out&& out, Tell&& tell, int sample = 0)
    {
        for (auto& n : notes)
            if (n.voice == voice)
            {
                n.finished = true;
                if (n.started)
                {
                    const std::uint8_t data[] { (std::uint8_t) (0x80 | n.channel), (std::uint8_t) n.note, 0 };
                    send ({ sample, 0, 0, 3, { data[0], data[1], data[2] }, true }, out);
                }
            }
        std::erase_if (notes, [] (const Note& n) { return n.finished; });
        releaseControllers (voice, out, sample);
        tell (News::cleared, voice, 0, clock + sample / samplesPerBeat);
    }

    template <typename Out>
    void releaseControllers (int voice, Out&& out, int sample = 0)
    {
        std::erase_if (controllers, [voice] (const Controller& c) { return c.voice == voice; });
        for (int channel = 0; channel < 16; ++channel)
        {
            if ((pedal[(size_t) voice] >> channel) & 1)
            {
                const std::uint8_t up[] { (std::uint8_t) (0xb0 | channel), 64, 0 };
                out (sample, up, 3);
            }
            if ((bend[(size_t) voice] >> channel) & 1)
            {
                const std::uint8_t centre[] { (std::uint8_t) (0xe0 | channel), 0, 64 };
                out (sample, centre, 3);
            }
        }
        pedal[(size_t) voice] = bend[(size_t) voice] = 0;
    }

    Settings settings;
    std::vector<Note> notes;
    std::vector<Controller> controllers;
    std::vector<Due> due;
    std::array<std::array<Key, 128>, 16> sounding;
    std::array<std::uint16_t, numVoices> pedal {}, bend {};
    std::array<bool, numVoices> wasOn {};
    bool wasPlaying = false, startedAnew = true;
    double clock = 0.0;                  // in quarter notes; only runs forward, also through a loop
    double expectedBeat = 0.0, samplesPerBeat = 24000.0;
    int numSamples = 0;
};

} // namespace canon
