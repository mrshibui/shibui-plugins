// SPDX-License-Identifier: GPL-3.0-only
// The shadow itself: chooses notes of a melody and plays them softly. Plain C++ without JUCE, so it can be tested on its own.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace schaduw
{

enum class Follow { every, highest, lowest };

struct Settings
{
    bool on = true;
    bool melodyToo = false;              // false: only the shadow comes out, for the track of the second instrument
    int channel = -1;                    // 0 to 15, or -1 for the channel you play on
    Follow follow = Follow::highest;
    int low = 72, high = 96;             // the notes that get a shadow
    int margin = 2;                      // a melody that goes this far outside the range keeps its shadow
    int fromVelocity = 1;
    double skipMs = 0.0;                 // no new shadow this soon after the last one
    int shift = 0;                       // semitones
    double laterMs = 20.0;
    double velocity = 0.6, dynamics = 0.7;
};

class Engine
{
public:
    using Time = std::int64_t;

    static constexpr double chordMs = 30.0;     // notes this close together are a chord
    static constexpr double legatoMs = 150.0;   // how long a lower note waits for the higher one before it to end
    static constexpr double overlapMs = 30.0;   // a shadow of one voice holds its old note this long into the new one
    static constexpr size_t maxNotes = 1024, maxControllers = 8192;

    Engine()
    {
        played.reserve (maxNotes);
        controllers.reserve (maxControllers);
    }

    void reset()
    {
        played.clear();
        controllers.clear();
        for (auto& channel : passed) channel.fill (0);
        through = shadow = {};
        clock = 0;
        lastController = 0;
        lastShadowed = never;
        inPhrase = false;
    }

    enum class News { begins, shadowBegins, ends, shadowEnds };
    // out  (int sample, const uint8_t* data, int size)
    // news (News, int note, Time time)
    template <typename Out, typename Tell>
    void beginBlock (const Settings& s, double sampleRate, int blockSize, Out&& out, Tell&& tell)
    {
        const auto rerouted = s.melodyToo != settings.melodyToo || s.channel != settings.channel;
        const auto off = settings.on && ! s.on;
        settings = s;
        rate = sampleRate;
        numSamples = blockSize;
        if (off)
            silence (0, [] (int) { return false; }, out, tell);
        if (off || rerouted)
            releaseControllers (shadow, 0, out);    // a pedal that is down would never come up on its old channel
        if (! settings.melodyToo)
            releaseControllers (through, 0, out);
    }

    template <typename Out, typename Tell>
    void input (const std::uint8_t* data, int size, int sample, Out&& out, Tell&& tell)
    {
        advance (clock + sample, out, tell);
        const auto now = clock + sample;
        const auto kind = data[0] & 0xf0, channel = data[0] & 0x0f;

        if (size == 3 && (kind == 0x90 || kind == 0x80))
        {
            const auto note = (int) data[1];
            const auto known = release (channel, note, now, tell);    // the same note again: the earlier one ends here
            if (kind == 0x90 && data[2] > 0)
            {
                if (settings.melodyToo)
                {
                    takeKey (channel, note, sample, out, tell);
                    pass (data, size, sample, out);
                }
                if (played.size() < maxNotes)
                {
                    played.push_back ({ channel, note, data[2], now });
                    played.back().delay = samples (settings.laterMs);
                    played.back().due = now + played.back().delay;
                    tell (News::begins, note, now);
                }
            }
            else if ((settings.melodyToo && ! known) || passed[(size_t) channel][(size_t) note] > 0)
                pass (data, size, sample, out);
        }
        else if (size == 3 && kind == 0xb0 && (data[1] == 120 || data[1] == 123))
        {
            silence (sample, [channel] (int c) { return c == channel; }, out, tell);
            releaseControllers (shadow, sample, out);
            pass (data, size, sample, out);
            if (const auto to = channelFor (channel); to != channel)
            {
                const std::uint8_t copy[] { (std::uint8_t) (0xb0 | to), data[1], data[2] };
                out (sample, copy, 3);
            }
        }
        else
        {
            if (settings.melodyToo)
                pass (data, size, sample, out);
            if (settings.on && followsControllers (channel) && copies (data, size) && controllers.size() < maxControllers)
            {
                Controller c { std::max (lastController, now + samples (settings.laterMs)), size, {} };
                std::copy (data, data + size, c.data.begin());
                c.data[0] = (std::uint8_t) (kind | channelFor (channel));
                if (kind == 0xb0 && isDynamics (data[1]))
                    c.data[2] = (std::uint8_t) std::clamp ((int) std::lround (data[2] * settings.dynamics), 0, 127);
                lastController = c.time;                // never overtakes an earlier one, also when the delay gets shorter
                controllers.push_back (c);
            }
        }
    }

    template <typename Out, typename Tell>
    void endBlock (Out&& out, Tell&& tell)
    {
        advance (clock + numSamples, out, tell);
        clock += numSamples;
        const auto old = clock - samples (1000.0);
        std::erase_if (played, [old] (const Played& p) { return p.off < old && (p.state == State::done || p.state == State::skipped); });
    }

    // The host lets everything through. Remember what, so that it also ends when the plug-in is switched on again.
    template <typename Out, typename Tell>
    void bypass (Out&& out, Tell&& tell)
    {
        silence (0, [] (int) { return true; }, out, tell);
        releaseControllers (shadow, 0, out);
        played.clear();
    }
    void bypassed (const std::uint8_t* data, int size) { remember (data, size); }
    void bypassedBlock (int blockSize) { clock += blockSize; }

    Time now() const { return clock; }

    // Does a shadow at this pitch and channel fall together with the melody itself?
    static bool hidden (const Settings& s) { return s.melodyToo && s.channel < 0 && s.shift == 0; }

private:
    static constexpr Time never = std::numeric_limits<Time>::min() / 4, always = std::numeric_limits<Time>::max() / 4;

    enum class State { waiting, sounding, done, skipped };
    struct Played
    {
        int channel, note, velocity;
        Time on, off = always;                      // when you played it
        Time delay = 0, due = 0, end = always;                 // when its shadow comes and goes
        State state = State::waiting;
        bool blocked = false;                       // waits for a note before it to end
        int outChannel = 0, outNote = 0;

        bool down() const { return off == always; }
    };
    struct Controller { Time time; int size; std::array<std::uint8_t, 3> data; };
    struct Held { std::uint16_t pedal = 0, bend = 0; };

    Time samples (double ms) const { return (Time) std::llround (ms * 0.001 * rate); }
    int channelFor (int channelPlayed) const { return settings.channel < 0 ? channelPlayed : settings.channel; }

    // In an instrument that also plays the melody, two sets of controllers would get in each other's way.
    bool followsControllers (int channelPlayed) const { return ! settings.melodyToo || channelFor (channelPlayed) != channelPlayed; }
    static bool isDynamics (int controller) { return controller == 1 || controller == 2 || controller == 11; }
    // Not the volume, the pan and the choice of sound: those belong to the second instrument itself.
    static bool copies (const std::uint8_t* data, int size)
    {
        const auto kind = data[0] & 0xf0;
        if (kind == 0xb0)
            return size == 3 && data[1] != 0 && data[1] != 32 && data[1] != 7 && data[1] != 39 && data[1] != 10 && data[1] != 42;
        return (kind == 0xd0 && size == 2) || (kind == 0xe0 && size == 3);
    }

    // Everything the shadow does before this moment, in the right order whatever the size of the blocks.
    template <typename Out, typename Tell>
    void advance (Time until, Out&& out, Tell&& tell)
    {
        for (;;)
        {
            auto time = until;
            auto order = 3;
            size_t index = 0;
            const auto consider = [&] (Time t, int o, size_t i)
            {
                if (t < time || (t == time && t < until && o < order)) { time = t; order = o; index = i; }
            };
            for (size_t i = 0; i < played.size(); ++i)
            {
                if (played[i].state == State::sounding)
                    consider (played[i].end, 0, i);
                else if (played[i].state == State::waiting)
                    consider (played[i].due, 2, i);
            }
            if (! controllers.empty())
                consider (controllers.front().time, 1, 0);
            if (time >= until)
                return;

            const auto sample = std::max (0, (int) (time - clock));
            if (order == 0)
                end (played[index], sample, out, tell);
            else if (order == 1)
            {
                const auto c = controllers.front();
                controllers.erase (controllers.begin());
                out (sample, c.data.data(), c.size);
                note (shadow, c.data.data(), c.size);
            }
            else
                decide (played[index], time, sample, out, tell);
        }
    }

    template <typename Out, typename Tell>
    void decide (Played& p, Time time, int sample, Out&& out, Tell&& tell)
    {
        const auto chord = samples (chordMs);
        if (! settings.on || (p.blocked && ! p.down()))     // while it waited, you let go of it
        {
            p.state = State::skipped;
            return;
        }
        if (settings.follow != Follow::every)
        {
            auto inChord = false, held = false;
            for (const auto& other : played)
            {
                if (&other == &p || ! (settings.follow == Follow::highest ? other.note > p.note : other.note < p.note))
                    continue;
                // Played together, also when both are up again by now.
                if (std::abs (other.on - p.on) <= chord && other.off > p.on && p.off > other.on)
                    inChord = true;
                else if (other.down())
                    held = true;
            }
            if (inChord || (held && ! p.down()))
            {
                p.state = State::skipped;
                return;
            }
            if (held)
            {
                // In a legato melody the previous note lasts a little into this one. Give it time to end.
                const auto last = p.on + samples (legatoMs);
                if (time < last)
                {
                    p.blocked = true;
                    p.due = last;
                }
                else
                    p.state = State::skipped;
                return;
            }
        }

        const auto low = std::min (settings.low, settings.high), high = std::max (settings.low, settings.high);
        const auto margin = inPhrase ? settings.margin : 0;
        const auto wanted = p.note >= low - margin && p.note <= high + margin;
        inPhrase = wanted;
        const auto since = p.on - lastShadowed;
        const auto tooFast = since > chord && since < samples (settings.skipMs);
        const auto outNote = p.note + settings.shift, outChannel = channelFor (p.channel);
        if (! wanted || tooFast || p.velocity < settings.fromVelocity || outNote < 0 || outNote > 127
            || passed[(size_t) outChannel][(size_t) outNote] > 0)     // the melody already holds this key
        {
            p.state = State::skipped;
            return;
        }

        if (settings.follow != Follow::every)
            for (auto& other : played)                                // one voice: the new note takes over, legato
                if (other.state == State::sounding)
                    other.end = std::min (other.end, time + samples (overlapMs));
        takeKey (outChannel, outNote, sample, out, tell);
        lastShadowed = p.on;
        p.state = State::sounding;
        p.outChannel = outChannel;
        p.outNote = outNote;
        const std::uint8_t data[] { (std::uint8_t) (0x90 | outChannel), (std::uint8_t) outNote,
                                    (std::uint8_t) std::clamp ((int) std::lround (p.velocity * settings.velocity), 1, 127) };
        out (sample, data, 3);
        tell (News::shadowBegins, outNote, time);
    }

    template <typename Out, typename Tell>
    void end (Played& p, int sample, Out&& out, Tell&& tell)
    {
        const std::uint8_t data[] { (std::uint8_t) (0x80 | p.outChannel), (std::uint8_t) p.outNote, 0 };
        out (sample, data, 3);
        p.state = State::done;
        tell (News::shadowEnds, p.outNote, clock + sample);
    }

    // A key can only be struck again after it is let go.
    template <typename Out, typename Tell>
    void takeKey (int channel, int key, int sample, Out&& out, Tell&& tell)
    {
        for (auto& p : played)
            if (p.state == State::sounding && p.outChannel == channel && p.outNote == key)
                end (p, sample, out, tell);
    }

    template <typename Tell>
    bool release (int channel, int note, Time now, Tell&& tell)
    {
        auto found = false;
        for (auto& p : played)
            if (p.down() && p.channel == channel && p.note == note)
            {
                p.off = now;
                p.end = std::min (p.end, now + p.delay);
                found = true;
                tell (News::ends, note, now);
            }
        for (auto& p : played)                      // whoever waited for this note can try again
            if (p.blocked && p.state == State::waiting)
                p.due = std::min (p.due, now);
        return found;
    }

    // lifted: are your own keys on this channel up as well?
    template <typename Lifted, typename Out, typename Tell>
    void silence (int sample, Lifted&& lifted, Out&& out, Tell&& tell)
    {
        for (auto& p : played)
        {
            if (p.state == State::sounding)
                end (p, sample, out, tell);
            else if (p.state == State::waiting)
                p.state = State::skipped;
            if (p.down() && lifted (p.channel))
            {
                p.off = clock + sample;
                tell (News::ends, p.note, p.off);
            }
        }
        inPhrase = false;
    }

    template <typename Out>
    void pass (const std::uint8_t* data, int size, int sample, Out&& out)
    {
        remember (data, size);
        out (sample, data, size);
    }

    void remember (const std::uint8_t* data, int size)
    {
        const auto kind = data[0] & 0xf0;
        const auto channel = (size_t) (data[0] & 0x0f);
        if (size == 3 && (kind == 0x90 || kind == 0x80))
            passed[channel][data[1]] = kind == 0x90 && data[2] > 0;
        else if (size == 3 && kind == 0xb0 && (data[1] == 120 || data[1] == 123))
            passed[channel].fill (0);
        note (through, data, size);
    }

    static void note (Held& held, const std::uint8_t* data, int size)
    {
        const auto bit = (std::uint16_t) (1 << (data[0] & 0x0f));
        const auto set = [bit] (std::uint16_t& bits, bool on) { bits = (std::uint16_t) (on ? bits | bit : bits & ~bit); };
        if (size == 3 && (data[0] & 0xf0) == 0xb0 && data[1] == 64)
            set (held.pedal, data[2] > 0);
        if (size == 3 && (data[0] & 0xf0) == 0xe0)
            set (held.bend, data[1] != 0 || data[2] != 64);
    }

    template <typename Out>
    void releaseControllers (Held& held, int sample, Out&& out)
    {
        if (&held == &shadow)
            controllers.clear();
        for (int channel = 0; channel < 16; ++channel)
        {
            if ((held.pedal >> channel) & 1)
            {
                const std::uint8_t up[] { (std::uint8_t) (0xb0 | channel), 64, 0 };
                out (sample, up, 3);
            }
            if ((held.bend >> channel) & 1)
            {
                const std::uint8_t centre[] { (std::uint8_t) (0xe0 | channel), 0, 64 };
                out (sample, centre, 3);
            }
        }
        held = {};
    }

    Settings settings;
    std::vector<Played> played;
    std::vector<Controller> controllers;
    std::array<std::array<std::uint8_t, 128>, 16> passed {};    // keys that went straight through and are still down
    Held through, shadow;
    Time clock = 0, lastController = 0, lastShadowed = never;
    double rate = 48000.0;
    int numSamples = 0;
    bool inPhrase = false;
};

} // namespace schaduw
