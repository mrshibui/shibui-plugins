// SPDX-License-Identifier: GPL-3.0-only
// The filter itself. Plain C++ without JUCE, so it can be tested on its own.
#pragma once

#include <array>
#include <cstdint>

class LoopGuard
{
public:
    struct Settings
    {
        std::int64_t windowSamples = 0;
        bool guardNoteOff = true;
        bool guardCC = false;
    };

    enum class Kind : std::uint8_t { none, noteOn, noteOff, controller };

    struct Result
    {
        Kind blocked = Kind::none;      // none: the message goes through
        std::int64_t gapSamples = 0;    // distance to the message it doubles
        bool passes() const noexcept { return blocked == Kind::none; }
    };

    LoopGuard() noexcept { reset(); }

    void reset() noexcept
    {
        for (auto& channel : notes)       channel.fill ({});
        for (auto& channel : controllers) channel.fill ({});
    }

    // Times are samples on a clock that only runs forward. Windows are measured from the last
    // message that went through, so a stream of repeats can never be blocked for longer than one window.
    //
    // retriggered: only matters for a Note Off. True when a Note On for the same note follows at the same
    // moment. Ableton Live turns a doubled Note On into such a pair; see noteOff().
    Result process (const std::uint8_t* data, int size, std::int64_t time, const Settings& settings,
                    bool retriggered = false) noexcept
    {
        if (size != 3 || data[0] < 0x80 || data[0] >= 0xf0)
            return {};

        const auto channel = (std::size_t) (data[0] & 0x0f);
        const auto number  = (std::size_t) (data[1] & 0x7f);
        const auto value   = (std::uint8_t) (data[2] & 0x7f);

        switch (data[0] & 0xf0)
        {
            case 0x90: return value > 0 ? noteOn (notes[channel][number], time, settings)
                                        : noteOff (notes[channel][number], time, settings, retriggered);
            case 0x80: return noteOff (notes[channel][number], time, settings, retriggered);
            case 0xb0: return controller (channel, number, value, time, settings);
            default:   return {};
        }
    }

private:
    static constexpr std::int64_t never = -(std::int64_t { 1 } << 60);

    struct Note
    {
        std::int64_t lastOn = never, lastOff = never;
        int sounding = 0;   // Note Ons that went through and have had no Note Off yet
    };

    struct Controller
    {
        std::int64_t last = never;
        std::uint8_t value = 0;
    };

    static Result noteOn (Note& note, std::int64_t time, const Settings& s) noexcept
    {
        const auto gap = time - note.lastOn;
        if (gap <= s.windowSamples)
            return { Kind::noteOn, gap };

        note.lastOn = time;
        ++note.sounding;
        return {};
    }

    static Result noteOff (Note& note, std::int64_t time, const Settings& s, bool retriggered) noexcept
    {
        // The host ends the note only to start its double, and that double is about to be blocked.
        // Letting this Note Off through would cut the real note short.
        if (const auto sinceOn = time - note.lastOn; retriggered && note.sounding > 0 && sinceOn <= s.windowSamples)
            return { Kind::noteOff, sinceOn };

        // Otherwise never block a Note Off while the note still sounds: that would leave it hanging.
        const auto gap = time - note.lastOff;
        if (s.guardNoteOff && note.sounding == 0 && gap <= s.windowSamples)
            return { Kind::noteOff, gap };

        note.lastOff = time;
        if (note.sounding > 0)
            --note.sounding;
        return {};
    }

    Result controller (std::size_t channel, std::size_t number, std::uint8_t value,
                       std::int64_t time, const Settings& s) noexcept
    {
        if (number >= 120)  // channel mode: All Sound Off, All Notes Off, ...
        {
            for (auto& note : notes[channel])
                note.sounding = 0;
            return {};
        }

        // Data entry and (N)RPN: repeating the same value is meaningful there.
        if (number == 6 || number == 38 || (number >= 96 && number <= 101))
            return {};

        auto& cc = controllers[channel][number];
        const auto gap = time - cc.last;
        // Only the value that went through last counts as a double, so the final position is always right.
        if (s.guardCC && value == cc.value && gap <= s.windowSamples)
            return { Kind::controller, gap };

        cc = { time, value };
        return {};
    }

    std::array<std::array<Note, 128>, 16> notes;
    std::array<std::array<Controller, 128>, 16> controllers;
};
