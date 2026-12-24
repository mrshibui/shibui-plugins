// SPDX-License-Identifier: GPL-3.0-only
// What was played: notes, bars and tempo at their place in the song. No JUCE in here, so that it can be tested alone.
#pragma once

#include "Instruments.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace partituur
{

struct Part
{
    int instrument = 0;             // index in "instruments", 0 = off
    int channel = 1;                // 1 to 16
    bool operator== (const Part&) const = default;
};

struct Settings
{
    static constexpr int autoKey = -100;

    std::array<Part, numParts> parts;
    int key = autoKey;              // sharps, or flats when negative
    int shortest = 16;              // 8, 16 or 32: the shortest note
    bool triplets = true;
    bool fewRests = true;           // write short gaps between notes as longer notes
    bool dynamics = true;
    int ignoreBelow = 21;           // keyswitches; 0 = off
    bool operator== (const Settings&) const = default;
};

inline void applyTemplate (Settings& s, int index)
{
    for (int p = 0; p < numParts; ++p)
        s.parts[(size_t) p] = { templates[(size_t) index].parts[(size_t) p], p + 1 };
}

inline Settings makeDefaults()
{
    Settings s;
    applyTemplate (s, 0);
    return s;
}

// Where a note came from: 0 to 15 is a MIDI channel, from 16 on it is the part that the copy was set to.
inline int partOf (const Settings& s, int source)
{
    if (source >= 16)
        return source - 16;
    for (int p = 0; p < numParts; ++p)
        if (s.parts[(size_t) p].instrument != 0 && s.parts[(size_t) p].channel == source + 1)
            return p;
    return -1;
}

struct Note
{
    double start = 0, length = 0;   // in quarter notes
    std::uint8_t source = 0, pitch = 0, velocity = 0;
    std::uint32_t pass = 0;
};

struct Meter { double start = 0; int num = 4, den = 4; std::uint32_t pass = 0; };
struct Tempo { double start = 0, bpm = 120; std::uint32_t pass = 0; };

inline double barLength (int num, int den) { return 4.0 * num / den; }

struct Take
{
    std::vector<Note> notes;
    std::vector<Meter> meters;      // sorted, each on a barline
    std::vector<Tempo> tempos;      // sorted

    double tempoAt (double position) const
    {
        if (tempos.empty())
            return 120.0;
        const auto next = std::upper_bound (tempos.begin(), tempos.end(), position + 1.0e-6, [] (double p, const Tempo& t) { return p < t.start; });
        return next == tempos.begin() ? next->bpm : std::prev (next)->bpm;
    }
};

// Sent by the audio thread.
struct Event
{
    enum class Type : std::uint8_t { start, stop, position, meter, tempo, noteOn, noteOff, allOff };
    Type type = Type::position;
    std::uint8_t channel = 0, pitch = 0, velocity = 0;      // for a meter: num in "pitch", den in "velocity"
    std::int8_t part = -1;                                  // the part this copy writes, or -1 for all channels
    double position = 0, value = 0;                         // value: beats per minute
};

// Turns the events of one copy of the plug-in into notes of the take. Playing a passage again replaces it, from the
// first new note on. Until then nothing is thrown away, so you can listen back to what you just played.
class Recorder
{
public:
    void handle (const Event& e, Take& take)
    {
        switch (e.type)
        {
            case Event::Type::start:
                closeAll (last, take);
                pass = nextPass();
                passStart = last = marksCleared = notesCleared = e.position;
                hasNotes = false;
                running = true;
                return;
            case Event::Type::stop:
                if (running)
                    advance (e, take);
                closeAll (last, take);
                running = false;
                return;
            case Event::Type::meter: if (running) setMeter (e, take); return;
            case Event::Type::tempo: if (running) setTempo (e, take); return;
            case Event::Type::position: if (running) advance (e, take); return;
            case Event::Type::allOff: closeAll (e.position, take); return;
            case Event::Type::noteOn:
                if (! running)
                    return;
                hasNotes = true;
                close (e, take);
                replaceEarlier (e, take);
                advance (e, take);
                take.notes.push_back ({ e.position, 0.0, sourceOf (e), e.pitch, e.velocity, pass });
                held.push_back ({ sourceOf (e), e.pitch, e.position });
                return;
            case Event::Type::noteOff: close (e, take); return;
        }
    }

    size_t getNumHeld() const { return held.size(); }

private:
    struct Held { std::uint8_t source, pitch; double start; };

    static std::uint8_t sourceOf (const Event& e) { return (std::uint8_t) (e.part >= 0 ? 16 + e.part : e.channel); }

    // The notes that this copy may replace.
    static bool isMine (const Event& e, const Note& n) { return e.part >= 0 ? n.source == 16 + e.part : n.source < 16; }

    // Logic can place the first note of a song just before bar 1, a little earlier or later each time. A new note at
    // the start of the passage therefore also replaces old notes from just before it.
    void replaceEarlier (const Event& e, Take& take)
    {
        if (e.position < passStart + startMargin)
            std::erase_if (take.notes, [&] (const Note& n)
            {
                return n.pass != pass && isMine (e, n) && n.start < passStart && n.start > passStart - startMargin;
            });
    }

    void advance (const Event& e, Take& take)
    {
        last = std::max (last, e.position);
        if (hasNotes && last > notesCleared)
        {
            std::erase_if (take.notes, [&] (const Note& n)
            {
                return n.pass != pass && isMine (e, n) && n.start >= notesCleared && n.start < last;
            });
            for (auto& n : take.notes)
                if (n.pass != pass && isMine (e, n) && n.start < passStart && n.start + n.length > passStart)
                    n.length = passStart - n.start;
            notesCleared = last;
        }
        // Old changes of meter and tempo that did not come back.
        const auto isGone = [&] (const auto& mark)
        {
            return mark.pass != pass && mark.start > marksCleared + margin && mark.start < last - margin;
        };
        std::erase_if (take.meters, isGone);
        std::erase_if (take.tempos, isGone);
        marksCleared = std::max (marksCleared, last - 2.0 * margin);
    }

    void setMeter (const Event& e, Take& take)
    {
        const Meter mark { e.position, std::max<int> (1, e.pitch), std::max<int> (1, e.velocity), pass };
        std::erase_if (take.meters, [&] (const Meter& m) { return std::abs (m.start - mark.start) < margin; });
        const auto next = std::find_if (take.meters.begin(), take.meters.end(), [&] (const Meter& m) { return m.start > mark.start; });
        if (next != take.meters.begin())
        {
            const auto& before = *std::prev (next);
            const auto bars = (mark.start - before.start) / barLength (before.num, before.den);
            if (before.num == mark.num && before.den == mark.den && std::abs (bars - std::round (bars)) < 0.01)
                return;                 // nothing new
        }
        else if (next != take.meters.end() && next->num == mark.num && next->den == mark.den)
        {
            const auto bars = (next->start - mark.start) / barLength (mark.num, mark.den);
            if (std::abs (bars - std::round (bars)) < 0.01)
            {
                *next = mark;           // the same bars, but from an earlier point
                return;
            }
        }
        take.meters.insert (next, mark);
    }

    void setTempo (const Event& e, Take& take)
    {
        std::erase_if (take.tempos, [&] (const Tempo& t) { return std::abs (t.start - e.position) < margin; });
        const auto next = std::find_if (take.tempos.begin(), take.tempos.end(), [&] (const Tempo& t) { return t.start > e.position; });
        if (next != take.tempos.begin() && std::abs (std::prev (next)->bpm - e.value) < 0.01)
            return;
        take.tempos.insert (next, { e.position, e.value, pass });
    }

    void close (const Event& e, Take& take)
    {
        const auto source = sourceOf (e);
        std::erase_if (held, [&] (const Held& h)
        {
            if (h.source != source || h.pitch != e.pitch)
                return false;
            end (h, e.position, take);
            return true;
        });
    }

    void closeAll (double position, Take& take)
    {
        for (const auto& h : held)
            end (h, position, take);
        held.clear();
    }

    void end (const Held& h, double position, Take& take)
    {
        for (auto n = take.notes.rbegin(); n != take.notes.rend(); ++n)
            if (n->pass == pass && n->source == h.source && n->pitch == h.pitch && n->length <= 0.0 && ! (n->start < h.start) && ! (n->start > h.start))
            {
                n->length = std::max (0.001, position - n->start);
                return;
            }
    }

    // Never the same twice, also not for two copies that write one score. Notes from a saved project have pass 0.
    static std::uint32_t nextPass() { static std::atomic<std::uint32_t> last { 0 }; return ++last; }

    static constexpr double margin = 0.02, startMargin = 0.05;
    std::vector<Held> held;
    std::uint32_t pass = 0;
    double passStart = 0, last = 0, notesCleared = 0, marksCleared = 0;
    bool hasNotes = false, running = false;
};

} // namespace partituur
