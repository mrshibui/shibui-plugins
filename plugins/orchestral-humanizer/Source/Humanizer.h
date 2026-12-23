// SPDX-License-Identifier: GPL-3.0-only
// The humanizer itself. Plain C++ without JUCE, so it can be tested on its own.
//
// Every note is delayed by meanDelayMs plus or minus a few milliseconds, so notes can come early as well as late.
// Controllers, pitch bend, keyswitches and the like are not delayed: an articulation is set before its note sounds.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "Arc.h"

class Humanizer
{
public:
    static constexpr double maxTimingMs = 40.0, maxDriftMs = 20.0;
    static constexpr double meanDelayMs = maxTimingMs + maxDriftMs;   // a note can never have to play in the past

    struct Settings
    {
        double sampleRate = 48000.0;
        double timingMs = 0.0;       // largest random offset per note
        double driftMs = 0.0;        // largest offset of the section as a whole, which moves slowly
        double velocity = 0.0;       // largest random velocity change per note
        double swell = 0.0;          // largest slow velocity change
        double dynamics = 0.0;       // largest slow change of CC 1
        double breathBeats = 8.0;    // length of one breath: in and out
        double together = 0.0;       // 0 to 1: the part of the random changes that all copies share
        int keyswitchesBelow = 0;    // notes under this number pass untouched
        std::uint64_t sectionSeed = 0, playerSeed = 0;
        conductor::Following following;   // the arc of Dirigent, if there is one
        double loudness = 1.0;            // set by conducted()
    };

    // The settings for one place in the song. In a calm place notes are softer and everything moves less, down to
    // half. At full tension the settings are as they are, so a note is never pushed harder than it was played.
    static Settings conducted (Settings s, std::int64_t time) noexcept
    {
        if (! s.following.isActive())
            return s;
        const auto calm = s.following.amount * (1.0 - s.following.tensionAt (time));
        const auto movement = 1.0 - 0.5 * calm;
        for (auto* setting : { &s.timingMs, &s.driftMs, &s.velocity, &s.swell, &s.dynamics })
            *setting *= movement;
        s.loudness = 1.0 - 0.6 * calm;
        return s;
    }

    struct Event
    {
        std::int64_t time = 0;
        std::uint32_t order = 0;
        std::uint8_t rank = 0;       // at the same moment: Note Offs, then controllers, then Note Ons
        std::uint8_t size = 0;
        std::array<std::uint8_t, 3> data {};
    };

    // What happened to the newest note, for the display.
    struct Moved { double offsetMs = 0.0; int velocityChange = 0; };
    Moved getLastMoved() const noexcept { return moved; }
    std::uint32_t getNoteCount() const noexcept { return noteCount; }

    static std::uint64_t mix (std::uint64_t x) noexcept   // splitmix64
    {
        x += 0x9e3779b97f4a7c15ull;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
        return x ^ (x >> 31);
    }

    void reset() noexcept
    {
        pending = 0;
        for (auto& channel : keys) channel.fill ({});
        channels.fill ({});
    }

    // Times are samples on a clock that only runs forward. beat is the place in the song, and decides the variation.
    // out (const Event&) is called for messages that can't wait for the next render().
    template <typename Out>
    void process (const std::uint8_t* data, int size, std::int64_t time, double beat, const Settings& settings, Out&& out) noexcept
    {
        if (size < 1 || size > 3)
            return;
        const auto s = conducted (settings, time);

        const auto type = data[0] & 0xf0;
        const auto channel = (std::size_t) (data[0] & 0x0f);
        const auto isNote = size == 3 && (type == 0x80 || type == 0x90);

        const auto isOn = isNote && type == 0x90 && data[2] > 0;

        // A Note Off follows its Note On, also when the keyswitch limit was moved in between.
        if (isNote && ((data[1] & 0x7f) >= s.keyswitchesBelow || (! isOn && keys[channel][data[1] & 0x7f].held)))
        {
            if (isOn)
                noteOn (channel, data[1] & 0x7f, data[2] & 0x7f, time, beat, s, out);
            else
                noteOff (channel, data, time, beat, s, out);
            return;
        }

        if (size == 3 && type == 0xb0)
        {
            if (data[1] == 120 || data[1] >= 123)     // All Sound Off, All Notes Off and the modes that imply it
                flushChannel (channel, time, out);

            if (data[1] == dynamicsCC)
            {
                auto& c = channels[channel];
                c.dynamics = data[2] & 0x7f;
                c.sent = breathe (c.dynamics, beat, s);
                push (time, 1, { data[0], data[1], (std::uint8_t) c.sent }, 3, out);
                return;
            }
        }

        std::array<std::uint8_t, 3> copy {};
        std::copy_n (data, size, copy.begin());
        push (time, 1, copy, size, out);
    }

    // Keeps CC 1 breathing during long notes. Call it every 10 ms or so.
    template <typename Out>
    void tick (std::int64_t time, double beat, const Settings& settings, Out&& out) noexcept
    {
        const auto s = conducted (settings, time);
        for (std::size_t channel = 0; channel < channels.size(); ++channel)
        {
            auto& c = channels[channel];
            if (c.held <= 0 || c.dynamics < 0)        // without a CC 1 from the track there is nothing to vary
                continue;
            if (const auto value = breathe (c.dynamics, beat, s); value != c.sent)
            {
                c.sent = value;
                push (time, 1, { (std::uint8_t) (0xb0 | channel), dynamicsCC, (std::uint8_t) value }, 3, out);
            }
        }
    }

    // Hands over everything due before end, in order.
    template <typename Out>
    void render (std::int64_t end, Out&& out) noexcept
    {
        const auto due = std::partition (queue.begin(), queue.begin() + pending, [end] (const Event& e) { return e.time >= end; });
        const auto last = queue.begin() + pending;
        std::sort (due, last, isBefore);
        for (auto e = due; e != last; ++e)
            out (*e);
        pending = (int) (due - queue.begin());
    }

    // For bypass: sounding notes get their Note Off, notes that have not started are dropped.
    template <typename Out>
    void flush (std::int64_t time, Out&& out) noexcept
    {
        for (std::size_t channel = 0; channel < channels.size(); ++channel)
            flushChannel (channel, time, out);
        render (time + 1, out);
    }

    int getNumPending() const noexcept { return pending; }

    // -1 to 1. One breath is one rise and one fall, and no two are equally deep.
    static double breath (double beat, double lengthInBeats, std::uint64_t seed) noexcept
    {
        const auto position = beat / (std::max (0.25, lengthInBeats) * 0.5) + unit (mix (seed)) * 2.0;
        const auto index = std::floor (position);
        const auto peak = [seed] (std::int64_t i)
        {
            const auto depth = 0.4 + 0.6 * unit (mix (seed ^ mix ((std::uint64_t) i + 0x51ed27)));
            return (i & 1) != 0 ? -depth : depth;
        };
        const auto from = peak ((std::int64_t) index), to = peak ((std::int64_t) index + 1);
        return from + (to - from) * (0.5 - 0.5 * std::cos ((position - index) * 3.14159265358979323846));
    }

private:
    static constexpr std::uint8_t dynamicsCC = 1;
    static constexpr std::int64_t never = -(std::int64_t { 1 } << 60);

    struct Key
    {
        std::int64_t in = never;         // when the note came in, and when it goes out
        std::int64_t out = never;
        std::int64_t previousOut = never;   // when the note before it on this key went out
        std::int64_t last = never;       // the last message for this key, so that its messages never swap places
        std::int64_t earliestOff = never;
        std::int64_t length = 0;         // as it came in, once the note has ended
        bool held = false;
    };

    struct Channel
    {
        int dynamics = -1, sent = -1;    // CC 1 as it came in, and as it went out
        int held = 0;
    };

    static double unit (std::uint64_t x) noexcept { return (double) (x >> 11) * 0x1.0p-53; }

    // -1 to 1, with small values more likely than large ones. The same place in the song gives the same value, so
    // a bounce sounds like the playback. Places are compared in steps of 1/32 beat, as hosts differ by a sample or so.
    static double random (double beat, std::size_t channel, int note, std::uint64_t seed, std::uint64_t purpose) noexcept
    {
        const auto place = (std::uint64_t) std::llround (beat * 32.0);
        const auto hash = mix (seed ^ mix (place ^ mix (((std::uint64_t) channel << 16) | ((std::uint64_t) note << 8) | purpose)));
        return unit (hash) + unit (mix (hash)) - 1.0;
    }

    // What one note gets. The shared part only depends on the place in the song, so parts that strike together stay together.
    static double vary (double beat, std::size_t channel, int note, const Settings& s, std::uint64_t purpose) noexcept
    {
        const auto together = std::clamp (s.together, 0.0, 1.0);
        return (1.0 - together) * random (beat, channel, note, s.playerSeed, purpose)
             + together * random (beat, 0, 0, s.sectionSeed, purpose + 16);
    }

    static int breathe (int value, double beat, const Settings& s) noexcept
    {
        // Less movement near both ends: silence stays silent and full stays full.
        const auto room = std::min ({ 1.0, value / 32.0, (127 - value) / 16.0 });
        const auto moved = value + s.dynamics * room * breath (beat, s.breathBeats, s.sectionSeed ^ 2);
        return value == 0 ? 0 : std::clamp ((int) std::lround (moved), 1, 127);
    }

    static bool isBefore (const Event& a, const Event& b) noexcept
    {
        if (a.time != b.time) return a.time < b.time;
        if (a.rank != b.rank) return a.rank < b.rank;
        return a.order < b.order;
    }

    template <typename Out>
    void noteOn (std::size_t channel, int note, int velocity, std::int64_t time, double beat, const Settings& s, Out&& out) noexcept
    {
        auto& key = keys[channel][(std::size_t) note];
        const auto perMs = s.sampleRate * 0.001;
        const auto offsetMs = s.timingMs * vary (beat, channel, note, s, 1)
                            + s.driftMs * breath (beat, s.breathBeats, s.sectionSeed ^ 1);
        auto start = time + (std::int64_t) std::llround ((meanDelayMs + offsetMs) * perMs);
        // Notes one after the other stay in that order, and a short note is not swallowed by the next one.
        // Notes that come in at the same moment are a chord, and those may go out in any order.
        for (const auto& other : keys[channel])
            if (other.out != never && other.in < time)
                start = std::max (start, other.held ? other.out : other.out + other.length / 2);
        if (key.out != never)
            start = std::max (start, key.out + 2);   // room for the Note Off in between

        // Lines that overlap keep overlapping and lines that don't still don't. Otherwise a few milliseconds
        // would switch legato transitions on or off.
        for (int i = 0; i < pending; ++i)
        {
            auto& e = queue[(std::size_t) i];
            if (e.rank == 0 && (std::size_t) (e.data[0] & 0x0f) == channel && e.time > start)
            {
                auto& other = keys[channel][e.data[1]];
                if (e.time > other.out)
                {
                    e.time = std::max (start, other.out + 1);
                    other.last = std::min (other.last, e.time);
                }
                else   // this key is struck again in the same chord, and the Note Off is that of the note before
                    e.time = std::max (start, other.previousOut + 1);
            }
        }
        for (auto& other : keys[channel])
            if (other.held && &other != &key)
                other.earliestOff = std::max (other.earliestOff, start + (std::int64_t) std::llround (perMs));

        start = std::max (start, key.last);
        if (! key.held)
            ++channels[channel].held;
        key = { time, start, key.out, start, never, 0, true };

        const auto change = s.velocity * vary (beat, channel, note, s, 2)
                          + s.swell * breath (beat, s.breathBeats, s.sectionSeed ^ 2);
        const auto played = std::clamp ((int) std::lround (velocity * s.loudness + change), 1, 127);
        moved = { (double) (start - time) / perMs - meanDelayMs, played - velocity };
        ++noteCount;
        push (start, 2, { (std::uint8_t) (0x90 | channel), (std::uint8_t) note, (std::uint8_t) played }, 3, out);
    }

    template <typename Out>
    void noteOff (std::size_t channel, const std::uint8_t* data, std::int64_t time, double beat, const Settings& s, Out&& out) noexcept
    {
        const auto note = data[1] & 0x7f;
        auto& key = keys[channel][(std::size_t) note];
        auto end = time;
        if (key.out != never)
        {
            // The note keeps its own offset. Its length varies a little as well, but never by more than an eighth.
            const auto length = std::max<std::int64_t> (0, time - key.in);
            const auto range = std::min (s.timingMs * 0.5 * s.sampleRate * 0.001, (double) length * 0.125);
            end = key.out + length + (std::int64_t) std::llround (range * random (beat, channel, note, s.playerSeed, 3));
            end = std::max ({ end, time, key.out + 1, key.last, key.earliestOff });
        }
        key.last = end;
        if (key.held)
        {
            key.held = false;
            key.length = time - key.in;
            --channels[channel].held;
        }
        push (end, 0, { data[0], (std::uint8_t) note, data[2] }, 3, out);
    }

    template <typename Out>
    void flushChannel (std::size_t channel, std::int64_t time, Out&& out) noexcept
    {
        const auto isOn = [channel] (const Event& e) { return e.rank == 2 && (std::size_t) (e.data[0] & 0x0f) == channel; };
        pending = (int) (std::remove_if (queue.begin(), queue.begin() + pending, isOn) - queue.begin());
        for (int i = 0; i < pending; ++i)
            if (auto& e = queue[(std::size_t) i]; (std::size_t) (e.data[0] & 0x0f) == channel)
                e.time = std::min (e.time, time);

        // A key that is still down gets its Note Off now, if it had started to sound. When it was struck twice
        // without a Note Off, the first of the two may be the one that sounds.
        for (std::size_t note = 0; note < keys[channel].size(); ++note)
            if (const auto& key = keys[channel][note]; key.held && (key.out <= time || (key.previousOut != never && key.previousOut <= time)))
                push (time, 0, { (std::uint8_t) (0x80 | channel), (std::uint8_t) note, 0 }, 3, out);

        keys[channel].fill ({});
        channels[channel].held = 0;
    }

    template <typename Out>
    void push (std::int64_t time, int rank, std::array<std::uint8_t, 3> data, int size, Out&& out) noexcept
    {
        if (pending == (int) queue.size())   // far more notes than anyone plays: the first in line goes early
        {
            const auto first = std::min_element (queue.begin(), queue.end(), isBefore);
            out (*first);
            *first = queue[(std::size_t) --pending];
        }
        queue[(std::size_t) pending++] = { time, order++, (std::uint8_t) rank, (std::uint8_t) size, data };
    }

    std::array<Event, 2048> queue;
    int pending = 0;
    std::uint32_t order = 0, noteCount = 0;
    Moved moved;
    std::array<std::array<Key, 128>, 16> keys;
    std::array<Channel, 16> channels;
};
