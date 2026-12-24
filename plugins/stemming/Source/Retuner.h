// SPDX-License-Identifier: GPL-3.0-only
// Tunes notes with pitch bend. No JUCE in here, so that it can be tested on its own.
//
// A pitch bend works on a whole MIDI channel. So there are two ways:
//  - one line: the bend goes on the channel of the note itself. That works with any instrument that has pitch bend, but
//    of a chord only the last note can be in tune.
//  - chords: MPE. Every note gets a channel of its own, 2 to 16, and channel 1 has what counts for all notes.
// With MTS-ESP the instruments look up the tuning themselves, and the MIDI goes through unchanged.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

namespace stemming
{

enum class Method : int { oneLine, chords, session };

struct Settings
{
    Method method = Method::oneLine;
    int range = 2;                                         // bend range of the instrument, in semitones
    std::array<double, 12> cents {};                       // for C to B, with the pitch of the A included
    bool operator== (const Settings&) const = default;
};

class Retuner
{
public:
    void reset() { *this = {}; }

    // Call this first in every block. New settings also count for the notes that sound.
    template <typename Out>
    void begin (const Settings& wanted, Out&& out)
    {
        const auto changed = wanted != settings;
        if (wanted.method != settings.method || wanted.range != settings.range)
            flush (out);
        settings = wanted;
        if (std::exchange (through, false) && settings.method == Method::chords)
            gather (out);
        if (! changed)
            return;
        if (settings.method == Method::oneLine)
        {
            for (int c = 0; c < 16; ++c)
                if (channels[(size_t) c].count > 0)
                    bendLine (c, out);
        }
        else if (settings.method == Method::chords)
        {
            for (int v = 0; v < numVoices; ++v)
                if (voices[(size_t) v].active)
                    bendVoice (v, out);
        }
    }

    // Keeps the pedals and the wheel of the player. While bypassed, call only this.
    void watch (const std::uint8_t* data, int size)
    {
        if (size != 3)
            return;
        const auto kind = data[0] & 0xf0;
        auto& c = channels[(size_t) (data[0] & 15)];
        if (kind == 0xe0)
            c.wheel = (data[1] & 127) | ((data[2] & 127) << 7);
        else if (kind == 0xb0 && data[1] == 121)                   // reset all controllers
        {
            c.wheel = centre;
            c.pedals = {};
        }
        else if (const auto i = kind == 0xb0 ? pedalIndex (data[1]) : -1; i >= 0)
            c.pedals[(size_t) i] = data[2] & 127;
    }

    template <typename Out>
    void add (const std::uint8_t* data, int size, Out&& out)
    {
        watch (data, size);
        const auto kind = data[0] & 0xf0;
        const auto channel = data[0] & 15;
        if (kind == 0xf0 || size > 3 || size < 2 || settings.method == Method::session)
        {
            follow (data, size);
            out (data, size);
            return;
        }
        const auto key = data[1] & 127;
        const auto value = size > 2 ? data[2] & 127 : 0;
        if (kind == 0x90 && value > 0)
            noteOn (channel, key, value, out);
        else if (kind == 0x80 || kind == 0x90)
            noteOff (channel, key, value, data[0], out);
        else if (kind == 0xb0 && (key == 120 || key >= 123))      // all sound off, all notes off
        {
            endNotes (out);
            forward (data, size, out);
        }
        else if (kind == 0xe0)
        {
            if (settings.method == Method::oneLine)
                bendLine (channel, out);
            else
                forward (data, size, out);
        }
        else if (kind == 0xa0 && settings.method == Method::chords)
        {
            // MPE has no pressure per key: the note has a channel, so it is pressure of that channel.
            if (const auto v = find (channel, key); v >= 0)
                send (out, 0xd0 | (v + 1), value);
        }
        else
        {
            forward (data, size, out);
            if (kind == 0xb0 && key == 121)                        // reset all controllers: the bend is gone too
            {
                if (settings.method == Method::oneLine)
                    bendLine (channel, out);
                else
                    for (int v = 0; v < numVoices; ++v)
                        if (voices[(size_t) v].active)
                            bendVoice (v, out);
            }
        }
    }

    // Ends all notes and puts the bends back, for bypass or another method.
    template <typename Out>
    void flush (Out&& out)
    {
        endNotes (out);
        if (settings.method == Method::oneLine)
        {
            for (int c = 0; c < 16; ++c)
                if (channels[(size_t) c].bent)
                    sendBend (out, c, channels[(size_t) c].wheel);
        }
        else if (settings.method == Method::chords)
        {
            for (int v = 0; v < numVoices; ++v)
                if (voices[(size_t) v].bend != centre)
                    sendBend (out, v + 1, centre);
            if (ready)
                sendParameter (out, 0, 6, 0);                      // MPE off
            if (! through)
                spread (out);
        }
        through = true;
        for (auto& c : channels)
            c.bent = false;
        voices = {};
        ready = false;
    }

    // For the window: which of the twelve notes sound, whether a chord is played as one line, and whether the bend
    // range is too small.
    std::uint32_t getSoundingNotes() const
    {
        std::uint32_t result = 0;
        for (const auto& c : channels)
            for (int i = 0; i < c.count; ++i)
                result |= 1u << (c.keys[(size_t) i] % 12);
        for (const auto& v : voices)
            if (v.active)
                result |= 1u << (v.key % 12);
        return result;
    }
    bool isChordInOneLine() const
    {
        if (settings.method != Method::oneLine)
            return false;
        for (const auto& c : channels)
            for (int i = 1; i < c.count; ++i)
                if (std::abs (centsOf (c.keys[(size_t) i]) - centsOf (c.keys[0])) > 0.05)
                    return true;
        return false;
    }

    static constexpr int numVoices = 15, centre = 8192;

private:
    static constexpr std::array<int, 3> pedalNumbers { 64, 66, 67 };   // sustain, sostenuto and soft

    static int pedalIndex (int controller)
    {
        for (size_t i = 0; i < pedalNumbers.size(); ++i)
            if (pedalNumbers[i] == controller)
                return (int) i;
        return -1;
    }

    struct Channel
    {
        std::array<std::uint8_t, 128> keys {};                     // that sound, in the order they were played
        int count = 0;
        int wheel = centre;                                        // the player's own
        std::array<int, pedalNumbers.size()> pedals {};
        bool bent = false;                                         // got a bend from here
    };

    struct Voice                                                   // MIDI channel 2 and up
    {
        bool active = false;
        int channel = 0, key = 0;                                  // as they came in
        int bend = centre;
        std::uint32_t used = 0;                                    // when, for the order
    };

    template <typename Out>
    static void send (Out&& out, int a, int b, int c = -1)
    {
        const std::uint8_t data[] { (std::uint8_t) a, (std::uint8_t) b, (std::uint8_t) std::max (0, c) };
        out (data, c < 0 ? 2 : 3);
    }

    template <typename Out>
    static void sendBend (Out&& out, int channel, int bend) { send (out, 0xe0 | channel, bend & 127, bend >> 7); }

    template <typename Out>
    static void sendParameter (Out&& out, int channel, int number, int value)
    {
        send (out, 0xb0 | channel, 101, 0);
        send (out, 0xb0 | channel, 100, number);
        send (out, 0xb0 | channel, 6, value);
        send (out, 0xb0 | channel, 101, 127);
        send (out, 0xb0 | channel, 100, 127);
    }

    double centsOf (int key) const { return settings.cents[(size_t) (key % 12)]; }

    int bendFor (int key, int wheel) const
    {
        const auto bend = std::lround (centsOf (key) / (100.0 * settings.range) * 8192.0) + wheel;
        return (int) std::clamp (bend, 0l, 16383l);
    }

    // Everything that is not a note: in MPE channel 1 speaks for all notes.
    template <typename Out>
    void forward (const std::uint8_t* data, int size, Out&& out)
    {
        std::uint8_t copy[3] { data[0], data[1], (std::uint8_t) (size > 2 ? data[2] : 0) };
        if (settings.method == Method::chords)
        {
            copy[0] = (std::uint8_t) (data[0] & 0xf0);
            const auto& c = channels[(size_t) (data[0] & 15)];
            if (copy[0] == 0xe0)
                all.wheel = c.wheel;
            else if (copy[0] == 0xb0 && data[1] == 121)
                all = {};
            else if (const auto i = copy[0] == 0xb0 ? pedalIndex (data[1]) : -1; i >= 0)
                all.pedals[(size_t) i] = c.pedals[(size_t) i];
        }
        out (copy, size);
    }

    // With chords, the pedals and the wheel of all channels go to channel 1. These two move them there and back, so that
    // a pedal that goes down before the change and up after it does not stay down on its old channel.
    template <typename Out>
    void gather (Out&& out)
    {
        all = {};
        for (const auto& c : channels)
        {
            for (size_t i = 0; i < c.pedals.size(); ++i)
                all.pedals[i] = std::max (all.pedals[i], c.pedals[i]);
            if (all.wheel == centre)
                all.wheel = c.wheel;
        }
        for (int c = 0; c < 16; ++c)
            move (c, channels[(size_t) c], c == 0 ? all : Channel(), out);
    }

    template <typename Out>
    void spread (Out&& out)
    {
        for (int c = 0; c < 16; ++c)
            move (c, c == 0 ? all : Channel(), channels[(size_t) c], out);
    }

    template <typename Out>
    static void move (int channel, const Channel& from, const Channel& to, Out&& out)
    {
        for (size_t i = 0; i < pedalNumbers.size(); ++i)
            if (from.pedals[i] != to.pedals[i])
                send (out, 0xb0 | channel, pedalNumbers[i], to.pedals[i]);
        if (from.wheel != to.wheel)
            sendBend (out, channel, to.wheel);
    }

    // While the MIDI goes through unchanged, only the notes are watched, for the window.
    void follow (const std::uint8_t* data, int size)
    {
        if (size != 3)
            return;
        const auto kind = data[0] & 0xf0;
        const auto channel = data[0] & 15;
        if (kind == 0x80 || kind == 0x90)
        {
            remove (channel, data[1] & 127);
            if (kind == 0x90 && data[2] > 0)
                push (channel, data[1] & 127);
        }
        else if (kind == 0xb0 && (data[1] == 120 || data[1] >= 123))
            channels[(size_t) channel].count = 0;
    }

    void push (int channel, int key)
    {
        auto& c = channels[(size_t) channel];
        c.keys[(size_t) c.count++] = (std::uint8_t) key;           // every key is in it once, so this fits
    }

    bool remove (int channel, int key)
    {
        auto& c = channels[(size_t) channel];
        const auto end = c.keys.begin() + c.count;
        const auto place = std::find (c.keys.begin(), end, (std::uint8_t) key);
        if (place == end)
            return false;
        std::copy (place + 1, end, place);
        --c.count;
        return true;
    }

    template <typename Out>
    void bendLine (int channel, Out&& out)
    {
        auto& c = channels[(size_t) channel];
        c.bent = true;
        sendBend (out, channel, c.count > 0 ? bendFor (c.keys[(size_t) (c.count - 1)], c.wheel) : c.wheel);
    }

    template <typename Out>
    void bendVoice (int v, Out&& out)
    {
        auto& voice = voices[(size_t) v];
        voice.bend = bendFor (voice.key, centre);
        sendBend (out, v + 1, voice.bend);
    }

    int find (int channel, int key) const
    {
        for (int v = 0; v < numVoices; ++v)
            if (const auto& voice = voices[(size_t) v]; voice.active && voice.channel == channel && voice.key == key)
                return v;
        return -1;
    }

    template <typename Out>
    void noteOn (int channel, int key, int velocity, Out&& out)
    {
        noteOff (channel, key, 64, -1, out);                       // struck again without being released
        if (settings.method == Method::oneLine)
        {
            push (channel, key);
            bendLine (channel, out);                               // every time, in case the instrument was reset
            send (out, 0x90 | channel, key, velocity);
            return;
        }

        if (! std::exchange (ready, true))
        {
            sendParameter (out, 0, 6, numVoices);                  // MPE on, with fifteen channels for notes
            for (int v = 0; v < numVoices; ++v)
                sendParameter (out, v + 1, 0, settings.range);
        }
        const auto v = choose (bendFor (key, centre), out);
        auto& voice = voices[(size_t) v];
        voice.active = true;
        voice.channel = channel;
        voice.key = key;
        voice.used = ++counter;
        bendVoice (v, out);
        send (out, 0x90 | (v + 1), key, velocity);
    }

    // A channel for a new note. A note that is still fading must not be bent, so the best is a free channel with the
    // right bend, and then the one that has been free for the longest time.
    template <typename Out>
    int choose (int bend, Out&& out)
    {
        auto best = -1;
        const auto score = [&] (int v)
        {
            const auto& voice = voices[(size_t) v];
            return voice.active ? 0 : (voice.bend == bend || voice.used == 0 ? 2 : 1);
        };
        for (int v = 0; v < numVoices; ++v)
            if (best < 0 || score (v) > score (best)
                || (score (v) == score (best) && voices[(size_t) v].used < voices[(size_t) best].used))
                best = v;
        endVoice (best, 64, out);                                  // more than fifteen notes: the oldest makes room
        return best;
    }

    template <typename Out>
    void endVoice (int v, int velocity, Out&& out)
    {
        auto& voice = voices[(size_t) v];
        if (! voice.active)
            return;
        send (out, 0x80 | (v + 1), voice.key, velocity);
        voice.active = false;
        voice.used = ++counter;
    }

    // status: how the Note Off came in, or -1 when there was none.
    template <typename Out>
    void noteOff (int channel, int key, int velocity, int status, Out&& out)
    {
        if (settings.method == Method::chords)
        {
            if (const auto v = find (channel, key); v >= 0)
                endVoice (v, velocity, out);
            else if (status >= 0)
                send (out, status, key, velocity);                 // of a note from before: do no harm
            return;
        }
        auto& c = channels[(size_t) channel];
        const auto wasLast = c.count > 0 && c.keys[(size_t) (c.count - 1)] == key;
        const auto known = remove (channel, key);
        if (known || status >= 0)
            send (out, status >= 0 ? status : 0x80 | channel, key, velocity);
        if (known && wasLast && status >= 0 && c.count > 0)
            bendLine (channel, out);                               // the note that is left gets its own pitch back
    }

    template <typename Out>
    void endNotes (Out&& out)
    {
        for (int c = 0; c < 16; ++c)
        {
            auto& channel = channels[(size_t) c];
            for (int i = 0; i < channel.count; ++i)
                send (out, 0x80 | c, channel.keys[(size_t) i], 64);
            channel.count = 0;
        }
        for (int v = 0; v < numVoices; ++v)
            endVoice (v, 64, out);
    }

    Settings settings;
    std::array<Channel, 16> channels {};
    std::array<Voice, numVoices> voices {};
    std::uint32_t counter = 0;
    Channel all;                                                   // what channel 1 has while playing chords
    bool through = true;                                           // the player's channels go out as they are
    bool ready = false;                                            // the instrument was told about MPE
};

} // namespace stemming
