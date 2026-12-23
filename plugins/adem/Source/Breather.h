// SPDX-License-Identifier: GPL-3.0-only
// Adem itself. Plain C++ without JUCE, so it can be tested on its own.
//
// Every MIDI channel is a player that breathes on its own. A swell starts with a note, rises to a peak and falls again.
// It moves two controllers between their own low and high value: CC 1 (dynamics) and CC 11 (expression).
// Nothing is delayed. All messages pass through unchanged.
#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdint>
#include "Arc.h"

class Breather
{
public:
    static constexpr int numControllers = 2;
    static constexpr std::array<std::uint8_t, numControllers> controllerNumbers { 1, 11 };

    struct Range
    {
        bool on = true;
        int low = 0, high = 127;
        bool operator== (const Range&) const = default;
    };

    struct Settings
    {
        double sampleRate = 48000.0;
        double length = 4.0;         // beats from the start of a swell to its end
        double peak = 0.5;           // where in the swell the top is, 0 to 1. At 1 it stays at the top
        double velocity = 0.5;       // how much lower the top is for a soft note, 0 to 1
        double fade = 1.0;           // beats to fall back after the last note
        bool everyNote = false;      // each note starts a swell, also halfway through one
        bool repeat = false;         // a note that is longer than the swell swells again
        int keyswitchesBelow = 0;    // notes under this number do not start anything
        std::array<Range, numControllers> ranges;
        conductor::Following following;   // the arc of Dirigent, if there is one
    };

    void reset() noexcept { channels.fill ({}); now = tempoTime = 0; beat = tempoBeat = 0.0; }

    // Times are samples on a clock that only runs forward. Call this once per block, before its events.
    void setTempo (double beatsPerMinute, double sampleRate) noexcept
    {
        const auto next = beatsPerMinute / (60.0 * sampleRate);
        if (next < beatsPerSample || next > beatsPerSample)
        {
            beatsPerSample = next;
            tempoTime = now;
            tempoBeat = beat;
        }
    }

    // out (const std::uint8_t* data, int size, std::int64_t time) is called in order of time.
    template <typename Out>
    void process (const std::uint8_t* data, int size, std::int64_t time, const Settings& s, Out&& out) noexcept
    {
        advance (time, s, out);

        const auto type = size > 0 ? data[0] & 0xf0 : 0;
        const auto index = (std::size_t) (size > 0 ? data[0] & 0x0f : 0);
        auto& channel = channels[index];

        if (size == 3 && (type == 0x80 || type == 0x90))
        {
            const auto note = (std::size_t) (data[1] & 0x7f);
            if (type == 0x90 && data[2] > 0)
            {
                if ((int) note >= s.keyswitchesBelow)
                    noteOn (index, note, data[2] & 0x7f, time, s, out);
                out (data, size, time);
                return;
            }
            out (data, size, time);
            if (channel.keys[note])
            {
                channel.keys[note] = false;
                channel.sustained = channel.sustained || channel.pedal;
                endPhraseIfSilent (channel, s);
            }
            return;
        }

        out (data, size, time);
        if (size != 3 || type != 0xb0)
            return;

        const auto number = data[1] & 0x7f, value = data[2] & 0x7f;
        for (std::size_t c = 0; c < controllerNumbers.size(); ++c)
            if (number == controllerNumbers[c])
                takeOver (channel, c, value, s);

        if (number == 64)
        {
            channel.pedal = value >= 64;
            if (! channel.pedal)
            {
                channel.sustained = false;
                endPhraseIfSilent (channel, s);
            }
        }
        else if (number == 121)                      // Reset All Controllers: the instrument forgets our values too
        {
            channel.pedal = channel.sustained = false;
            for (auto& line : channel.lines) line.sent = -1;
            endPhraseIfSilent (channel, s);
        }
        else if (number == 120 || number >= 123)     // All Sound Off, All Notes Off and the modes that imply it
        {
            channel.keys.reset();
            channel.sustained = false;
            endPhraseIfSilent (channel, s);
        }
    }

    // Moves on to this time and sends the controllers that changed on the way, at most once every 10 ms.
    template <typename Out>
    void advance (std::int64_t time, const Settings& s, Out&& out) noexcept
    {
        const auto interval = std::max<std::int64_t> (1, (std::int64_t) (s.sampleRate * 0.01));
        for (auto tick = (now / interval + 1) * interval; tick <= time; tick += interval)
        {
            moveTo (tick);
            for (std::size_t i = 0; i < channels.size(); ++i)
                if (channels[i].awake)
                {
                    followArc (channels[i], tick, s, maxArcStep);
                    send (i, tick, s, false, out);
                }
        }
        moveTo (time);
    }

    // 0 to 1 to 0 over one swell. Rises and falls without corners.
    static double shape (double position, const Settings& s) noexcept
    {
        const auto length = std::max (0.01, s.length);
        // A swell that repeats must end where it begins.
        const auto peak = s.repeat ? std::clamp (s.peak, 0.1, 0.9) : std::clamp (s.peak, 0.0, 1.0);
        auto x = std::max (0.0, position / length);
        if (s.repeat)
            x -= std::floor (x);
        if (x < peak)
            return ease (x / peak);
        return peak >= 1.0 ? 1.0 : 1.0 - ease ((x - peak) / (1.0 - peak));
    }

    // The arc never goes outside the range of a controller. In a calm place a swell stays low, and at a climax it
    // starts higher, so it does not fall back all the way.
    static double conduct (double level, double tension, double amount) noexcept
    {
        const auto top = 1.0 - amount * (1.0 - tension);
        const auto bottom = 0.5 * amount * tension;
        return bottom + (top - bottom) * level;
    }

    // For the display: what one channel is doing now.
    struct State { int channel = 0; bool sounding = false; double position = 0.0; std::array<int, numControllers> values { -1, -1 }; std::array<bool, numControllers> taken {}; };
    State getState (const Settings& s) const noexcept
    {
        const auto& c = channels[newest];
        State state;
        state.channel = (int) newest;
        state.sounding = c.sounding;
        const auto position = (beat - c.start) / std::max (0.01, s.length);
        state.position = s.repeat ? position - std::floor (position) : std::min (1.0, position);
        for (std::size_t i = 0; i < c.lines.size(); ++i)
        {
            state.values[i] = c.lines[i].sent;
            state.taken[i] = c.lines[i].taken;
        }
        return state;
    }

private:
    static constexpr double connectedBeats = 0.25;   // notes with a shorter rest between them are one phrase
    static constexpr double completeFrom = 0.85;     // from here on a new note may start the next swell
    static constexpr double chordSeconds = 0.05;     // notes this close together are one chord
    static constexpr double maxArcStep = 0.04;       // per 10 ms, so a jump in the song or the arc takes 1/4 second

    struct Line
    {
        int sent = -1;               // the last value the instrument got; -1 is unknown
        bool taken = false;          // the track moves this controller itself, until the next phrase
        double error = 0.0;          // what was left of the previous movement when this one began
    };

    struct Channel
    {
        std::bitset<128> keys;
        bool pedal = false, sustained = false;
        bool sounding = false, awake = false;
        int velocity = 0;
        double start = 0.0;          // beat on which the swell started
        double end = -1.0e9;         // beat on which the last phrase ended
        double blendStart = 0.0, blendLength = 1.0;
        std::int64_t phraseTime = 0, chordTime = 0;
        double tension = 1.0, arcAmount = 0.0;   // without an arc the amount is 0, and everything is as it was
        std::array<Line, numControllers> lines;
    };

    static double ease (double x) noexcept
    {
        return 0.5 - 0.5 * std::cos (std::clamp (x, 0.0, 1.0) * 3.14159265358979323846);
    }

    void moveTo (std::int64_t time) noexcept
    {
        // Counted from the last tempo change and not added up, so the block size makes no difference.
        now = std::max (now, time);
        beat = tempoBeat + (double) (now - tempoTime) * beatsPerSample;
    }

    // Where this controller is heading, without what is left of the previous movement.
    double target (const Channel& c, std::size_t line, const Settings& s) const noexcept
    {
        const auto& range = s.ranges[line];
        const auto top = 1.0 - s.velocity * (1.0 - c.velocity / 127.0);
        const auto level = c.sounding ? conduct (top * shape (beat - c.start, s), c.tension, c.arcAmount) : 0.0;
        return range.low + (range.high - range.low) * level;
    }

    static void followArc (Channel& c, std::int64_t time, const Settings& s, double maxStep) noexcept
    {
        const auto move = [maxStep] (double from, double to) { return from + std::clamp (to - from, -maxStep, maxStep); };
        c.arcAmount = move (c.arcAmount, s.following.isActive() ? s.following.amount : 0.0);
        if (s.following.isActive())
            c.tension = move (c.tension, s.following.tensionAt (time));
    }

    double value (const Channel& c, std::size_t line, const Settings& s) const noexcept
    {
        const auto left = 1.0 - ease ((beat - c.blendStart) / c.blendLength);
        return std::clamp (target (c, line, s) + c.lines[line].error * left, 0.0, 127.0);
    }

    // Changes the movement of a channel, and lets it start from where the controllers are now, so nothing jumps.
    template <typename Change>
    void change (Channel& c, double blendLength, const Settings& s, Change&& make) noexcept
    {
        std::array<double, numControllers> before {};
        for (std::size_t i = 0; i < before.size(); ++i)
            before[i] = c.lines[i].taken ? c.lines[i].sent : value (c, i, s);
        make();
        c.blendStart = beat;
        c.blendLength = std::max (1.0e-6, blendLength);
        for (std::size_t i = 0; i < before.size(); ++i)
            c.lines[i].error = c.lines[i].sent < 0 ? 0.0 : before[i] - target (c, i, s);
    }

    template <typename Out>
    void noteOn (std::size_t index, std::size_t note, int velocity, std::int64_t time, const Settings& s, Out&& out) noexcept
    {
        auto& c = channels[index];
        newest = index;
        const auto isChord = c.sounding && (double) (time - c.chordTime) <= chordSeconds * s.sampleRate;
        const auto isNewPhrase = ! c.sounding && beat - c.end > connectedBeats;
        const auto isComplete = ! s.repeat && beat - c.start >= completeFrom * s.length;
        const auto isNewSwell = ! isChord && (isNewPhrase || isComplete || s.everyNote);
        c.keys[note] = true;

        if (! isChord)
            c.chordTime = time;

        // Long enough to be smooth, and over well before the new top.
        const auto rise = s.length * std::clamp (s.peak, 0.0, 1.0);
        const auto blend = std::max (0.5 * rise, 0.1 * s.sampleRate * beatsPerSample);
        const auto loudest = isChord ? std::max (c.velocity, velocity) : velocity;

        if (isNewSwell || ! c.sounding || loudest != c.velocity)
            change (c, blend, s, [&]
            {
                c.sounding = c.awake = true;
                c.velocity = loudest;
                if (isNewSwell)
                    c.start = beat;
                if (isNewPhrase)
                {
                    c.phraseTime = time;
                    followArc (c, time, s, 1.0);
                    for (auto& line : c.lines) line.taken = false;
                }
            });

        // A swell that begins at its top begins at once: there is no sound yet that could jump.
        if (isNewPhrase && s.peak <= 0.0)
            for (auto& line : c.lines) line.error = 0.0;

        // The controllers are right before the note sounds. A new phrase always sends them, in case the instrument was
        // changed or reset in the meantime.
        send (index, time, s, isNewPhrase, out);
    }

    void endPhraseIfSilent (Channel& c, const Settings& s) noexcept
    {
        if (c.sounding && c.keys.none() && ! c.sustained)
            change (c, s.fade, s, [&] { c.sounding = false; c.end = beat; });
    }

    // The track sends this controller itself. During a phrase the player's hand wins; before a phrase it is only the
    // value to start from. A track often sends its first value together with the first note, so that counts as before.
    void takeOver (Channel& c, std::size_t index, int value, const Settings& s) noexcept
    {
        auto& line = c.lines[index];
        line.sent = value;
        const auto isStart = c.sounding && (double) (now - c.phraseTime) <= 0.02 * s.sampleRate;
        if (! isStart)
        {
            line.taken = true;
            return;
        }
        line.taken = false;
        const auto left = 1.0 - ease ((beat - c.blendStart) / c.blendLength);
        line.error = (value - target (c, index, s)) / std::max (0.05, left);
    }

    template <typename Out>
    void send (std::size_t index, std::int64_t time, const Settings& s, bool always, Out&& out) noexcept
    {
        auto& c = channels[index];
        for (std::size_t i = 0; i < c.lines.size(); ++i)
        {
            auto& line = c.lines[i];
            if (! s.ranges[i].on || line.taken)
                continue;
            const auto next = (int) std::lround (value (c, i, s));
            if (next == line.sent && ! always)
                continue;
            line.sent = next;
            const std::array<std::uint8_t, 3> data { (std::uint8_t) (0xb0 | index), controllerNumbers[i], (std::uint8_t) next };
            out (data.data(), 3, time);
        }
        if (! c.sounding && beat - c.blendStart >= c.blendLength)
            c.awake = false;         // back at the low value: silent until the next note
    }

    std::int64_t now = 0;
    std::int64_t tempoTime = 0;
    double tempoBeat = 0.0, beat = 0.0, beatsPerSample = 2.0 / 48000.0;
    std::size_t newest = 0;
    std::array<Channel, 16> channels;
};
