// SPDX-License-Identifier: GPL-3.0-only
// Chooses the articulation of every note from the way it is played, and sends the keyswitch for it.
// No JUCE in here, so that it can be tested on its own.
//
// How long a note is only shows when it ends. So everything is delayed by the length of the longest short note, and
// the choice is made just before the note goes out. In live mode there is no such delay: the plug-in then expects a
// note to be as long as the one before it. Everything is decided from the MIDI events and their times, never from
// block sizes.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <utility>

namespace articulation
{

enum Way : int { legato, held, shortNote, veryShort, softShort, numWays };

struct Settings
{
    int firstKey = 0;                                      // MIDI note of the first keyswitch
    std::array<int, numWays> keys { 0, 1, 5, 4, 6 };       // counted from the first keyswitch; -1 = not used
    int shortMs = 150, veryShortMs = 80;                   // longest short note, longest very short note
    int softBelow = 50;                                    // velocity
    bool live = false;
    bool legatoStart = true;                               // a held note on its own gets legato, so that the next can join it
    bool operator== (const Settings&) const = default;
};

inline constexpr int numKeyswitches = 24;                  // keys from the first keyswitch that are not notes to play

class Engine
{
public:
    static constexpr int leadMs = 5, liveLeadMs = 2, chordMs = 40, pressMs = 20;

    static int delayMs (const Settings& s) { return s.live ? liveLeadMs : s.shortMs + leadMs; }

    void reset() { *this = {}; }

    // Call this first in every block.
    void begin (const Settings& newSettings, double sampleRate, std::int64_t time)
    {
        settings = newSettings;
        rate = sampleRate;
        now = std::max (now, time);
    }

    template <typename Out>
    void add (const std::uint8_t* data, int size, std::int64_t time, Out&& out)
    {
        render (time, out);             // first what is due before this event, whatever the block size is
        const auto kind = data[0] & 0xf0;
        if (kind == 0xf0 || size > 3)
        {
            out (data, size, time);
            return;
        }
        if (kind == 0xb0 && (data[1] == 120 || data[1] >= 123))    // all sound off, all notes off
        {
            flush (time, out);
            out (data, size, time);
            return;
        }

        Event e;
        e.size = (std::uint8_t) size;
        std::copy_n (data, size, e.data.begin());
        e.time = time;
        e.due = time + samples (delayMs (settings));

        const auto isNote = kind == 0x80 || kind == 0x90;
        if (isNote)
        {
            const auto key = data[1] & 127;
            e.type = kind == 0x90 && size > 2 && data[2] > 0 ? Type::on : Type::off;
            // A key released after the first keyswitch was moved must stay what it was when it was pressed.
            auto& byHand = channels[(size_t) (data[0] & 15)].byHand[(size_t) key];
            if (e.type == Type::on)
                byHand = key >= settings.firstKey && key < settings.firstKey + numKeyswitches;
            if (byHand)
                e.type = e.type == Type::on ? Type::switchOn : Type::switchOff;
            else
                follow (e, key);
        }
        insert (e, out);
    }

    // Plays everything that is due before "end". Call it after the events of the block.
    template <typename Out>
    void render (std::int64_t end, Out&& out)
    {
        for (;;)
        {
            auto release = -1;
            for (int c = 0; c < 16; ++c)
                if (channels[(size_t) c].pressed >= 0
                    && (release < 0 || channels[(size_t) c].releaseAt < channels[(size_t) release].releaseAt))
                    release = c;
            const auto releaseTime = release >= 0 ? channels[(size_t) release].releaseAt : never;
            const auto eventTime = count > 0 ? actionTime (at (0)) : never;
            if (std::min (releaseTime, eventTime) >= end)
                break;
            if (releaseTime <= eventTime)
                releaseKeyswitch (release, std::max (now, releaseTime), out);
            else
                act (out);
        }
        now = std::max (now, end);
    }

    // Ends everything at once. Notes that were not heard yet are left out. Controllers and the ends of notes that began
    // earlier, perhaps while the plug-in was bypassed, are not.
    template <typename Out>
    void flush (std::int64_t time, Out&& out)
    {
        now = std::max (now, time);
        std::array<std::array<std::uint16_t, 128>, 16> leftOut {};
        for (size_t i = 0; i < count; ++i)
        {
            const auto& e = at (i);
            auto& channel = channels[(size_t) e.channel()];
            const auto key = (size_t) (e.data[1] & 127);
            auto& skipped = leftOut[(size_t) e.channel()][key];
            if (e.type == Type::on || e.type == Type::switchOn)
                ++skipped;
            else if (e.type != Type::other && skipped > 0)
                --skipped;
            else
            {
                if (e.type == Type::off && channel.sounding[key] > 0)
                    --channel.sounding[key];
                if (e.type == Type::switchOff && channel.byHandSounding[key] > 0)
                    --channel.byHandSounding[key];
                out (e.data.data(), e.size, now);
            }
        }
        count = 0;
        for (int c = 0; c < 16; ++c)
        {
            releaseKeyswitch (c, now, out);
            for (int key = 0; key < 128; ++key)
                for (int n = channels[(size_t) c].byHandSounding[(size_t) key]; n > 0; --n)
                    send (0x80 | c, key, 64, now, out);
            for (int key = 0; key < 128; ++key)
                for (int n = channels[(size_t) c].sounding[(size_t) key]; n > 0; --n)
                    send (0x80 | c, key, 64, now, out);
            channels[(size_t) c] = {};
        }
    }

    // For the window.
    int getLastWay() const { return lastWay; }              // -1 = none yet, numWays = chosen by hand
    int getLastVelocity() const { return lastVelocity; }
    int getLastLengthMs() const { return lastLengthMs; }    // of the last note that ended
    std::uint32_t getNoteCount() const { return notes; }

private:
    static constexpr size_t maxQueue = 4096;
    static constexpr std::int64_t never = std::numeric_limits<std::int64_t>::max();
    static constexpr std::int64_t notHeld = std::numeric_limits<std::int64_t>::min();
    static constexpr int softMargin = 10;                   // a row of short notes changes less easily to or from soft

    enum class Type : std::uint8_t { other, on, off, switchOn, switchOff };

    struct Event
    {
        std::int64_t time = 0, due = 0;
        std::array<std::uint8_t, 3> data {};
        std::uint8_t size = 0;
        Type type = Type::other;
        std::int8_t way = -1;                               // chosen when 0 or more
        bool prepared = false;                              // its keyswitch went out
        std::uint8_t heldBefore = 0;                        // notes that were held already
        bool inChord = false;                               // together with a note just before it
        int channel() const { return data[0] & 15; }
    };

    struct HeldKeys
    {
        std::array<std::int64_t, 128> values;
        HeldKeys() { values.fill (notHeld); }
    };

    struct Channel
    {
        // As it comes in.
        HeldKeys since;
        std::array<bool, 128> byHand {};                    // pressed as a keyswitch
        std::int64_t lastLength = -1;                       // of the last note that ended

        // As it goes out.
        std::array<std::uint8_t, 128> sounding {};
        int numSounding = 0;
        std::array<std::uint8_t, 128> byHandSounding {};    // keyswitches that the player holds
        int byHandDown = 0;                                 // and how many there are
        int current = -1;                                   // keyswitch that was sent last
        int pressed = -1;                                   // and has to be released
        std::int64_t releaseAt = 0, lastNoteAt = 0;
        int lastWay = held;
        std::int64_t lastOnTime = notHeld;                  // incoming time of the last note that went out
        bool soft = false;
    };

    std::int64_t samples (double ms) const { return (std::int64_t) (ms * 0.001 * rate + 0.5); }
    std::int64_t lead() const { return samples (settings.live ? liveLeadMs : leadMs); }
    Event& at (size_t i) { return queue[(first + i) % maxQueue]; }
    const Event& at (size_t i) const { return queue[(first + i) % maxQueue]; }

    void follow (Event& e, int key)
    {
        auto& channel = channels[(size_t) e.channel()];
        auto& since = channel.since.values;
        if (e.type == Type::on)
        {
            for (int k = 0; k < 128; ++k)
                if (k != key && since[(size_t) k] != notHeld)
                {
                    if (e.time - since[(size_t) k] <= samples (chordMs))
                        e.inChord = true;
                    else
                        ++e.heldBefore;
                }
            since[(size_t) key] = e.time;
        }
        else if (since[(size_t) key] != notHeld)
        {
            channel.lastLength = e.time - since[(size_t) key];
            lastLengthMs = (int) std::min (99999.0, (double) channel.lastLength * 1000.0 / rate + 0.5);
            since[(size_t) key] = notHeld;
        }
    }

    template <typename Out>
    void insert (Event e, Out&& out)
    {
        while (count == maxQueue)
            act (out);
        // The delay can have become shorter, but nothing may overtake.
        if (count > 0)
            e.due = std::max (e.due, at (count - 1).due);
        auto place = count++;
        at (place) = e;

        // Keyswitches of the player that fall together with a note go first, in whatever order the host sends them.
        if (e.type == Type::switchOn || e.type == Type::switchOff)
        {
            const auto due = e.time + samples (delayMs (settings)) - lead();
            for (; place > 0 && at (place - 1).type != Type::switchOn && at (place - 1).type != Type::switchOff
                   && at (place - 1).due > due; --place)
                std::swap (at (place), at (place - 1));
            at (place).due = place > 0 ? std::max (due, at (place - 1).due) : due;
        }
    }

    std::int64_t actionTime (const Event& e) const
    {
        return std::max (now, e.type == Type::on && ! e.prepared ? e.due - lead() : e.due);
    }

    // Does the first thing in the queue. A note takes two steps: its keyswitch, and a moment later the note itself.
    // Nothing overtakes, so the keyswitch never goes out before an earlier note.
    template <typename Out>
    void act (Out&& out)
    {
        auto& e = at (0);
        auto& channel = channels[(size_t) e.channel()];
        now = actionTime (e);
        const auto key = e.data[1] & 127;

        if (e.type == Type::on)
        {
            if (e.way < 0)
                choose();
            if (channel.byHandDown == 0)
                sendKeyswitch (e.channel(), e.way, now, out);
            if (! std::exchange (e.prepared, true))
                return;
            ++notes;
            lastWay = channel.byHandDown > 0 ? (int) numWays : (int) e.way;
            lastVelocity = e.data[2];
            channel.lastNoteAt = now;
            if (channel.sounding[(size_t) key] < 255)
            {
                ++channel.sounding[(size_t) key];
                ++channel.numSounding;
            }
        }
        else if (e.type == Type::off)
        {
            if (channel.sounding[(size_t) key] > 0)
            {
                --channel.sounding[(size_t) key];
                --channel.numSounding;
            }
            channel.lastNoteAt = now;
        }
        else if (e.type == Type::switchOn)
        {
            releaseKeyswitch (e.channel(), now, out);
            ++channel.byHandDown;
            if (channel.byHandSounding[(size_t) key] < 255)
                ++channel.byHandSounding[(size_t) key];
            channel.current = -1;
        }
        else if (e.type == Type::switchOff)
        {
            channel.byHandDown = std::max (0, channel.byHandDown - 1);
            if (channel.byHandSounding[(size_t) key] > 0)
                --channel.byHandSounding[(size_t) key];
        }

        out (e.data.data(), e.size, now);
        first = (first + 1) % maxQueue;
        --count;
    }

    //==============================================================================
    void choose()
    {
        auto& e = at (0);
        auto& channel = channels[(size_t) e.channel()];

        // The rest of the chord, and the end of the note, as far as they are known.
        auto length = never;
        auto together = e.inChord;
        std::array<size_t, 128> mates;
        size_t numMates = 0;
        int velocity = e.data[2];
        for (size_t i = 1; i < count && length == never; ++i)
        {
            const auto& other = at (i);
            if (other.channel() != e.channel())
                continue;
            if (other.type == Type::off && other.data[1] == e.data[1])
                length = other.time - e.time;
            else if (other.type == Type::on && other.data[1] == e.data[1])
                break;                                      // struck again without being released
            else if (other.type == Type::on && other.time - e.time <= samples (chordMs))
            {
                together = true;
                velocity = std::max (velocity, (int) other.data[2]);
                if (numMates < mates.size())
                    mates[numMates++] = i;
            }
        }
        // Live, a note is expected to be like the one before it.
        if (settings.live && length == never && channel.lastLength >= 0)
            length = channel.lastLength;

        auto way = held;
        const auto wasShort = channel.lastWay >= shortNote;
        const auto sinceLast = channel.lastOnTime == notHeld ? never : e.time - channel.lastOnTime;
        const auto follows = sinceLast <= samples (1000.0);
        if (settings.live && e.inChord && sinceLast <= samples (chordMs) && wasShort)
            way = (Way) channel.lastWay;                    // the chord has started already
        else if (! together && e.heldBefore == 1)
            way = legato;
        else if (length <= samples (settings.shortMs))
        {
            const auto margin = follows && wasShort ? (channel.soft ? softMargin : -softMargin) : 0;
            channel.soft = settings.softBelow > 0 && velocity < settings.softBelow + margin;
            way = channel.soft && settings.keys[softShort] >= 0 ? softShort
                                                               : (length <= samples (settings.veryShortMs) ? veryShort : shortNote);
        }
        else
            way = together || e.heldBefore > 0 || ! settings.legatoStart ? held : legato;

        way = available (way);
        e.way = (std::int8_t) way;
        for (size_t i = 0; i < numMates; ++i)
            at (mates[i]).way = (std::int8_t) way;
        channel.lastWay = way;
        channel.lastOnTime = e.time;
    }

    // What is switched off is replaced by what comes closest.
    Way available (Way way) const
    {
        static constexpr Way order[numWays][4] {
            { legato, held, shortNote, veryShort }, { held, legato, shortNote, veryShort },
            { shortNote, veryShort, held, legato }, { veryShort, shortNote, held, legato },
            { softShort, veryShort, shortNote, held } };
        for (const auto other : order[way])
            if (settings.keys[(size_t) other] >= 0)
                return other;
        return way;
    }

    //==============================================================================
    template <typename Out>
    static void send (int status, int key, int value, std::int64_t time, Out&& out)
    {
        const std::uint8_t data[] { (std::uint8_t) status, (std::uint8_t) key, (std::uint8_t) value };
        out (data, 3, time);
    }

    template <typename Out>
    void sendKeyswitch (int c, int way, std::int64_t time, Out&& out)
    {
        auto& channel = channels[(size_t) c];
        const auto offset = settings.keys[(size_t) way];
        const auto key = settings.firstKey + offset;
        // After a rest it is sent again, as the instrument may have been changed by hand.
        if (offset < 0 || key > 127 || (key == channel.current && (channel.numSounding > 0 || time - channel.lastNoteAt < samples (2000.0))))
            return;
        releaseKeyswitch (c, time, out);
        send (0x90 | c, key, 100, time, out);
        channel.current = channel.pressed = key;
        channel.releaseAt = time + samples (pressMs);
        channel.lastNoteAt = time;
    }

    template <typename Out>
    void releaseKeyswitch (int c, std::int64_t time, Out&& out)
    {
        auto& channel = channels[(size_t) c];
        if (channel.pressed >= 0)
            send (0x80 | c, channel.pressed, 64, time, out);
        channel.pressed = -1;
    }

    Settings settings;
    double rate = 44100.0;
    std::int64_t now = std::numeric_limits<std::int64_t>::min();
    std::array<Channel, 16> channels {};
    std::array<Event, maxQueue> queue {};
    size_t first = 0, count = 0;
    int lastWay = -1, lastVelocity = 0, lastLengthMs = 0;
    std::uint32_t notes = 0;
};

} // namespace articulation
