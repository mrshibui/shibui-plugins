// SPDX-License-Identifier: GPL-3.0-only
// Turns the pattern and the host's song position into notes. No JUCE, no allocation, no locks.
#pragma once

#include "Pattern.h"
#include <cmath>

namespace kringloop
{

struct Hit
{
    double beat;          // when it sounds, with swing but without the ring's timing shift
    int ring, step, repeat;
    int channel, note, velocity;
    double gateSeconds;
};

inline std::uint64_t mixBits (std::uint64_t x) noexcept
{
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

// The dice for a chance step. The same place in the song gives the same answer, so a bounce sounds like playback.
// Each pass through a loop of the host is a new throw.
inline bool chancePasses (int percent, std::uint64_t seed, int pass, int ring, std::int64_t k) noexcept
{
    if (percent >= 100)
        return true;
    const auto x = mixBits (mixBits (mixBits (seed ^ (std::uint64_t) pass) ^ (std::uint64_t) ring) ^ (std::uint64_t) k);
    return (double) (x >> 11) * 0x1.0p-53 * 100.0 < percent;
}

// Calls add (Hit) for every hit of one ring that starts in this bar and sounds in [from, to).
template <typename Add>
void findHitsInBar (const Scene& scene, int ringIndex, std::int64_t bar, double from, double to,
                    double bpm, std::uint64_t seed, int pass, Add&& add)
{
    if (bar < 0 || scene.isSilent (ringIndex))
        return;

    const auto& ring = scene.rings[(size_t) ringIndex];
    const auto stepBeats = ring.stepBeats();
    const auto first = bar * ring.stepsPerBar();

    for (auto k = first; k < first + ring.stepsPerBar(); ++k)
    {
        const auto index = (int) (k % ring.length);
        const auto& step = ring.steps[(size_t) index];
        if (! step.on)
            continue;

        const auto odd = (ring.polyrhythm ? index : k) % 2 == 1;
        const auto start = (double) k * stepBeats + (odd ? (ring.swing - 50) * 0.02 * stepBeats : 0.0);
        const auto gap = stepBeats / step.ratchet;
        if (start >= to || start + gap * step.ratchet < from)
            continue;

        const auto& condition = conditions[step.condition];
        if ((k / ring.length) % condition.of != condition.cycle - 1
            || ! chancePasses (step.chance, seed, pass, ringIndex, k))
            continue;

        for (int j = 0; j < step.ratchet; ++j)
        {
            const auto beat = start + j * gap;
            if (beat >= from && beat < to)
                add (Hit { beat, ringIndex, index, j, ring.channel, ring.noteFor (step),
                           std::clamp ((int) std::lround (step.velocity * 0.01 * (1.0 - 0.14 * j) * 127.0), 1, 127),
                           std::clamp (gap * 30.0 / bpm, 0.015, 0.3) });
        }
    }
}

class Sequencer
{
public:
    struct Transport
    {
        bool playing = false;
        double beat = 0.0, bpm = 120.0;
        bool looping = false;
        double loopStart = 0.0, loopEnd = 0.0;
    };

    void reset() noexcept { *this = {}; }

    // output (sample, isNoteOn, channel, note, velocity) is called in order of time.
    template <typename Output>
    void process (const Document& doc, int wantedScene, int onlyRing, const Transport& transport,
                  double sampleRate, int numSamples, Output&& output)
    {
        numHits = 0;
        if (! transport.playing)
        {
            if (std::exchange (playing, false))
                allNotesOff (output);
            current = next = wantedScene;
        }
        else if (numSamples > 0)
        {
            const auto beatsPerSample = transport.bpm / (60.0 * sampleRate);
            auto beat = transport.beat;
            if (! std::exchange (playing, true))
            {
                pass = 0;
                jumpTo (beat, wantedScene);
            }
            else if (std::abs (beat - expectedBeat) > std::max (0.01, 4.0 * beatsPerSample))
            {
                pass = beat < expectedBeat ? pass + 1 : pass;
                jumpTo (beat, wantedScene);
                // A host may report a place just after the start of its loop. The first beat still counts.
                if (transport.looping && beat > transport.loopStart && beat - transport.loopStart < numSamples * beatsPerSample)
                    windowStart.fill (transport.loopStart - tiny);
            }

            int done = 0;
            const auto loops = transport.looping && transport.loopEnd - transport.loopStart > 0.01 && beat < transport.loopEnd;
            while (done < numSamples)
            {
                auto count = numSamples - done;
                auto wraps = false;
                if (loops)
                {
                    // The host's loop may end inside this block.
                    const auto left = std::max (1, (int) std::ceil ((transport.loopEnd - beat) / beatsPerSample - 1.0e-6));
                    wraps = left < count;
                    count = std::min (count, left);
                }
                run (doc, wantedScene, onlyRing, beat, count, done, beatsPerSample, transport.bpm, sampleRate,
                     loops ? transport.loopEnd : 1.0e12);
                beat += count * beatsPerSample;
                done += count;
                if (wraps)
                {
                    beat = transport.loopStart + std::max (0.0, beat - transport.loopEnd);
                    ++pass;
                    jumpTo (beat, wantedScene);
                    windowStart.fill (transport.loopStart - tiny);
                }
            }
            expectedBeat = beat;
        }
        play (numSamples, output);
        clock += numSamples;
    }

    template <typename Output>
    void allNotesOff (Output&& output)
    {
        for (int i = 0; i < numSounding; ++i)
            output (0, false, sounding[(size_t) i].channel, sounding[(size_t) i].note, 0);
        numSounding = 0;
    }

    int sceneInBar (const Document& doc, std::int64_t bar) const noexcept
    {
        return doc.songPlays() ? doc.song[(size_t) doc.songEntryAt (bar)].scene : (bar >= switchBar ? next : current);
    }

private:
    static constexpr double tiny = 1.0e-7;
    static constexpr double maxTailBeats = 1.25 * beatsPerBar;   // swing and ratchets after the start of a step

    struct Sounding { std::int64_t end; int channel, note; };
    struct TimedHit { int sample; Hit hit; };

    void jumpTo (double beat, int scene) noexcept
    {
        windowStart.fill (beat - tiny);
        current = next = scene;
        switchBar = 0;
    }

    void run (const Document& doc, int wantedScene, int onlyRing, double beat, int count, int offset,
              double beatsPerSample, double bpm, double sampleRate, double limit)
    {
        // Another scene starts on the next bar line.
        const auto switched = beat - (double) switchBar * beatsPerBar;
        if (switched >= maxTailBeats || (switched >= -tiny && wantedScene != next))
            current = next;
        if (wantedScene != next)
        {
            next = wantedScene;
            switchBar = (std::int64_t) std::ceil (beat / beatsPerBar - tiny);
        }
        if (next == current)
            switchBar = 0;

        const auto end = beat + count * beatsPerSample;
        for (int r = 0; r < numRings; ++r)
        {
            const auto bar = (std::int64_t) std::floor (std::max (0.0, beat) / beatsPerBar);
            const auto shift = doc.scenes[(size_t) sceneInBar (doc, bar)].rings[(size_t) r].nudgeMs * 0.001 * bpm / 60.0;

            // Each window starts where the last one stopped, so no hit is lost or doubled when the tempo or the shift changes.
            const auto from = windowStart[(size_t) r];
            const auto to = std::min (end - shift, limit) - tiny;
            if (to <= from)
                continue;
            windowStart[(size_t) r] = to;
            if (onlyRing >= 0 && onlyRing != r)
                continue;

            const auto lastBar = (std::int64_t) std::floor (to / beatsPerBar);
            for (auto b = std::max<std::int64_t> (0, (std::int64_t) std::floor ((from - maxTailBeats) / beatsPerBar)); b <= lastBar; ++b)
                findHitsInBar (doc.scenes[(size_t) sceneInBar (doc, b)], r, b, from, to, bpm, doc.seed, pass,
                               [&] (const Hit& hit)
                {
                    if (numHits == (int) hits.size())
                        return;
                    const auto sample = (int) std::lround ((hit.beat + shift - beat) / beatsPerSample);
                    hits[(size_t) numHits++] = { offset + std::clamp (sample, 0, count - 1), hit };
                });
        }
        rate = sampleRate;
    }

    template <typename Output>
    void play (int numSamples, Output&& output)
    {
        std::sort (hits.begin(), hits.begin() + numHits, [] (const TimedHit& a, const TimedHit& b)
        {
            return a.sample != b.sample ? a.sample < b.sample : a.hit.ring < b.hit.ring;
        });

        for (int i = 0; i < numHits; ++i)
        {
            const auto& [sample, hit] = hits[(size_t) i];
            endNotes (clock + sample, output);

            // A note that still sounds is ended before it is played again.
            for (int s = 0; s < numSounding; ++s)
                if (sounding[(size_t) s].channel == hit.channel && sounding[(size_t) s].note == hit.note)
                {
                    output (sample, false, hit.channel, hit.note, 0);
                    sounding[(size_t) s] = sounding[(size_t) --numSounding];
                    break;
                }

            if (numSounding == (int) sounding.size())
                continue;
            output (sample, true, hit.channel, hit.note, hit.velocity);
            sounding[(size_t) numSounding++] = { clock + sample + std::max<std::int64_t> (1, std::llround (hit.gateSeconds * rate)),
                                                 hit.channel, hit.note };
        }
        endNotes (clock + numSamples - 1, output);
    }

    // Ends the notes that are due up to and including this moment, the earliest first.
    template <typename Output>
    void endNotes (std::int64_t until, Output&& output)
    {
        for (;;)
        {
            const auto first = std::min_element (sounding.begin(), sounding.begin() + numSounding,
                                                 [] (const Sounding& a, const Sounding& b) { return a.end < b.end; });
            if (numSounding == 0 || first->end > until)
                return;
            output ((int) std::max<std::int64_t> (0, first->end - clock), false, first->channel, first->note, 0);
            *first = sounding[(size_t) --numSounding];
        }
    }

    std::array<TimedHit, 1024> hits {};
    std::array<Sounding, 128> sounding {};
    std::array<double, numRings> windowStart {};
    int numHits = 0, numSounding = 0, pass = 0;
    int current = 0, next = 0;
    std::int64_t switchBar = 0, clock = 0;
    double expectedBeat = 0.0, rate = 48000.0;
    bool playing = false;
};

} // namespace kringloop
