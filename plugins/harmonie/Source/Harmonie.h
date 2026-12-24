// SPDX-License-Identifier: GPL-3.0-only
// Puts chords under a melody, note by note and without delay. No JUCE in here, so that it can be tested on its own.
//
// Everything follows from the MIDI events, their times and the position in the song, never from block sizes or chance.
// Copies of the plug-in on several tracks therefore play the same chords.
#pragma once

#include "Theory.h"
#include <cmath>
#include <utility>

namespace harmonie
{

// Where the song is at the first sample of a block.
struct Position
{
    std::int64_t time = 0;
    double beat = 0.0, beatsPerSample = 120.0 / 60.0 / 48000.0;
    double barStart = 0.0, barLength = 4.0;
    bool playing = false;            // false: the beats start at the first note
};

class Engine
{
public:
    void reset() { *this = {}; }

    // Forgets the last chord. Call it when the song starts or jumps. Ends a chord that was only waiting for its beat.
    template <typename Out>
    void jump (std::int64_t time, Out&& out)
    {
        settle (time, out);
        if (ringing)
            releaseChord (time, out);
        last = {};
        slotEnd = never;
    }

    // Call this first in every block, also when nothing changed.
    template <typename Out>
    void begin (const Settings& newSettings, double sampleRate, const Position& newPosition, Out&& out)
    {
        render (newPosition.time, out);
        settings = newSettings;
        position = newPosition;
        overlap = (std::int64_t) (settings.overlapMs * 0.001 * sampleRate + 0.5);
        together = (std::int64_t) (0.03 * sampleRate);
    }

    template <typename Out>
    void add (const std::uint8_t* data, int size, std::int64_t time, Out&& out)
    {
        render (time, out);
        const auto kind = data[0] & 0xf0;
        const auto isOn = kind == 0x90 && size > 2 && data[2] > 0;
        if (data[0] < 0xf0 && size > 1 && (isOn || kind == 0x80 || kind == 0x90))
        {
            auto& key = keys[data[1] & 127];
            if (isOn && data[1] >= settings.keyswitchesBelow)
            {
                startNote (data[1] & 127, data[2], data[0] & 15, time, out);
                return;
            }
            // The same note may also have begun on another channel, for example during bypass. That end just passes.
            if (! isOn && key.held && key.heldChannel == (data[0] & 15))
            {
                stopNote (data[1] & 127, time, out);
                return;
            }
        }
        else if (kind == 0xb0 && size > 1 && (data[1] == 120 || data[1] >= 123))     // all sound off, all notes off
            silence (time, out);
        out (data, size, time);
    }

    // Plays everything that is due before "end". Call it after the events of the block.
    template <typename Out>
    void render (std::int64_t end, Out&& out)
    {
        if (waiting && workTime < end)
            settle (workTime, out);
        while (numEnding > 0 || ringing)
        {
            auto due = ringing ? slotEndTime() : never64;
            for (const auto& key : keys)
                due = std::min (due, key.end);
            if (due >= end)
                break;
            due = std::max (due, workTime);
            endNotes (due, out);
            if (ringing && slotEndTime() <= due)
                releaseChord (due, out);
        }
        workTime = std::max (workTime, end);
    }

    // Ends the notes that this plug-in added.
    template <typename Out>
    void silence (std::int64_t time, Out&& out)
    {
        waiting = releasing = ringing = false;
        for (int pitch = 0; pitch < 128; ++pitch)
            if (keys[(size_t) pitch].owner == Owner::chord)
                finish (pitch, time, out);
        chordSounds = false;
        melody = -1;
    }

    // For the display.
    bool isSounding() const { return chordSounds; }
    const Choice& getChoice() const { return last; }
    std::uint32_t getCount() const { return changes; }
    int getMelody() const { return melody; }

private:
    static constexpr std::int64_t never64 = std::numeric_limits<std::int64_t>::max();
    static constexpr double never = std::numeric_limits<double>::lowest();

    enum class Owner : std::uint8_t { none, melody, chord };

    struct State
    {
        bool held = false;                   // the player holds this key
        bool sent = false;
        Owner owner = Owner::none;           // who made it sound
        std::uint8_t channel = 0, heldChannel = 0;
        std::int64_t end = never64;
    };

    double beatAt (std::int64_t time) const { return position.beat + (double) (time - position.time) * position.beatsPerSample; }
    std::int64_t slotEndTime() const
    {
        const auto samples = (slotEnd - position.beat) / position.beatsPerSample;
        return position.time + (std::int64_t) std::ceil (std::clamp (samples, -1.0e12, 1.0e12) - 1.0e-3);
    }

    //==============================================================================
    template <typename Out>
    void startNote (int pitch, int velocity, int channel, std::int64_t time, Out&& out)
    {
        finish (pitch, time, out);           // a chord note here gives way to the melody
        auto& key = keys[(size_t) pitch];
        key.held = true;
        key.owner = Owner::melody;
        key.channel = key.heldChannel = (std::uint8_t) channel;
        key.sent = settings.playMelody;
        if (key.sent)
            send (0x90, channel, pitch, velocity, time, out);

        // Notes struck together: the highest is the melody and the others just pass.
        const auto chord = melody >= 0 && keys[(size_t) melody].held && melody != pitch && time - melodyTime <= together;
        if (chord && pitch < melody)
            return;
        if (! chord)
        {
            before = melody;
            melodyTime = time;
        }
        melody = pitch;
        melodyVelocity = velocity;
        waiting = true;
        releasing = false;
        workTime = time;
    }

    template <typename Out>
    void stopNote (int pitch, std::int64_t time, Out&& out)
    {
        auto& key = keys[(size_t) pitch];
        key.held = false;
        if (key.owner == Owner::melody)
            finish (pitch, time, out);
        if (pitch == melody)
        {
            releasing = true;
            waiting = true;
            workTime = time;
        }
    }

    // Runs when all events of one moment are in, so that a note that ends and one that starts there meet.
    template <typename Out>
    void settle (std::int64_t time, Out&& out)
    {
        if (! std::exchange (waiting, false))
            return;
        if (melody >= 0 && ! releasing)
            harmonise (time, out);
        else if (std::exchange (releasing, false))
        {
            if (melodyTime == time && ! chordSounds)
                return;                                          // a note without length
            ringing = settings.change > 0 && chordSounds && slotEndTime() > time;
            if (! ringing)
                releaseChord (time, out);
        }
    }

    template <typename Out>
    void harmonise (std::int64_t time, Out&& out)
    {
        ringing = false;
        const auto legato = before >= 0 && before != melody && keys[(size_t) before].held && keys[(size_t) before].owner == Owner::melody;
        const auto oldEnd = legato ? time + overlap : time;
        if (legato && settings.singleLine)
            endAt (before, oldEnd);

        const auto top = chordSounds && last.voicing.count > 0 ? last.voicing.pitches[0] : -1;
        const Key key (settings.key, settings.scale);
        const auto outside = ! settings.borrow && ! key.contains (melody);
        const auto newSlot = settings.change == 0 || isNewSlot (time) || (! outside && clashes (key));
        if (chordSounds && ! (newSlot && ! outside) && melody > top)
            return;                                              // the chord goes on below the new note
        if (outside && ! last.chord.exists())
            return;

        const auto keep = last.chord.exists() && (outside || ! newSlot);
        const auto kept = last.chord;
        const auto next = harmoniser.choose (settings, melody, last, keep ? &kept : nullptr);
        play (next, time, oldEnd, out);
        if (next.chord.exists())
            last = next;
        else
            last.voicing = { melody, 0, {} };
        ++changes;
    }

    // A note from outside the scale does not wait for the next bar, such as G sharp over G major in A minor.
    bool clashes (const Key& key) const
    {
        const auto strange = key.degreeOf (melody) < 0 && ! last.chord.contains (melody);
        const auto low = key.raised() >= 0 && wrap (melody) == key.note (6) && last.chord.contains (key.raised());
        return strange || low;
    }

    // Beats and bars. A note just before the beat belongs to the beat.
    bool isNewSlot (std::int64_t time)
    {
        const auto now = beatAt (time) + 0.1;
        if (chordSounds && now < slotEnd && now >= slotStart - 0.2)
            return false;
        const auto length = settings.change == 3 ? std::max (0.25, position.barLength) : (double) settings.change;
        const auto start = position.playing ? position.barStart : beatAt (time);
        slotStart = start + std::floor ((now - start) / length) * length;
        slotEnd = slotStart + length;
        return true;
    }

    template <typename Out>
    void play (const Choice& next, std::int64_t time, std::int64_t oldEnd, Out&& out)
    {
        const auto& old = last.voicing;
        const auto channel = keys[(size_t) melody].channel;
        const auto repeated = old.melody == melody;
        std::array<bool, maxVoices - 1> stays {};
        for (int i = 0; i < next.voicing.count; ++i)
        {
            const auto pitch = next.voicing.pitches[(size_t) i];
            const auto& key = keys[(size_t) pitch];
            stays[(size_t) i] = settings.hold && ! repeated && chordSounds && old.count == next.voicing.count
                             && old.pitches[(size_t) i] == pitch && key.owner == Owner::chord && key.end == never64 && key.channel == channel;
        }
        for (int pitch = 0; pitch < 128; ++pitch)
        {
            if (keys[(size_t) pitch].owner != Owner::chord)
                continue;
            auto stay = false, again = false;
            for (int i = 0; i < next.voicing.count; ++i)
                if (next.voicing.pitches[(size_t) i] == pitch)
                    (stays[(size_t) i] ? stay : again) = true;
            if (again)
                finish (pitch, time, out);
            else if (! stay)
                endAt (pitch, oldEnd);
        }
        endNotes (time, out);

        for (int i = next.voicing.count - 1; i >= 0; --i)
        {
            const auto pitch = next.voicing.pitches[(size_t) i];
            if (stays[(size_t) i])
                continue;
            finish (pitch, time, out);                           // the old melody note may still sound here
            auto& key = keys[(size_t) pitch];
            key.owner = Owner::chord;
            key.channel = channel;
            key.sent = true;
            send (0x90, channel, pitch, std::clamp ((int) (melodyVelocity * settings.velocity + 0.5), 1, 127), time, out);
        }
        chordSounds = next.voicing.count > 0;
    }

    template <typename Out>
    void releaseChord (std::int64_t time, Out&& out)
    {
        ringing = false;
        chordSounds = false;
        for (int pitch = 0; pitch < 128; ++pitch)
            if (keys[(size_t) pitch].owner == Owner::chord)
                finish (pitch, time, out);
    }

    //==============================================================================
    void endAt (int pitch, std::int64_t time)
    {
        auto& key = keys[(size_t) pitch];
        numEnding += key.end == never64;
        key.end = std::min (key.end, time);
    }

    template <typename Out>
    void endNotes (std::int64_t time, Out&& out)
    {
        for (int pitch = 0; numEnding > 0 && pitch < 128; ++pitch)
            if (keys[(size_t) pitch].end <= time)
                finish (pitch, time, out);
    }

    template <typename Out>
    void finish (int pitch, std::int64_t time, Out&& out)
    {
        auto& key = keys[(size_t) pitch];
        numEnding -= key.end != never64;
        key.end = never64;
        if (std::exchange (key.owner, Owner::none) != Owner::none && std::exchange (key.sent, false))
            send (0x80, key.channel, pitch, 64, time, out);
    }

    template <typename Out>
    static void send (int kind, int channel, int pitch, int velocity, std::int64_t time, Out&& out)
    {
        const std::uint8_t data[] { (std::uint8_t) (kind | channel), (std::uint8_t) pitch, (std::uint8_t) velocity };
        out (data, 3, time);
    }

    Settings settings;
    Position position;
    Harmoniser harmoniser;
    Choice last;
    std::array<State, 128> keys {};
    std::int64_t overlap = 0, together = 0, workTime = std::numeric_limits<std::int64_t>::min(), melodyTime = 0;
    int melody = -1, before = -1, melodyVelocity = 0, numEnding = 0;
    bool waiting = false;              // something happened at workTime that is not worked out yet
    bool releasing = false;            // the melody note ended there
    bool chordSounds = false;
    bool ringing = false;              // the chord goes on without a melody note, until its beat or bar is over
    double slotStart = never, slotEnd = never;
    std::uint32_t changes = 0;
};

} // namespace harmonie
