// SPDX-License-Identifier: GPL-3.0-only
// One section of the orchestra on its place on the stage. Plain C++, no JUCE, so the tests can run it on its own.
//
//   input > players > place > air --------------------------------> + > output
//         > reflections off the six walls of the hall ------------> +
//         > pre-delay > diffusion > 16 delays in a loop ----------> +
//
// A dry sound gets everything. A sound that was recorded on its seat already has a place, a distance and a hall, so
// only the difference between that seat and the new place is applied. On its own seat it passes unchanged.
//
// Once the hall has died away below -100 dB it is switched off: the output is true silence and a bounce ends.
#pragma once

#include "Stage.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

class StageEngine
{
public:
    struct Place { double x = 0.0, depth = 4.0, width = 2.0; };   // metres
    struct Settings
    {
        bool recorded = false;         // the sound was recorded on its seat, in a hall
        Place place;
        Place seat;                    // where a recorded sound was recorded
        double players = 0.0;          // 0 to 1: makes one voice sound like several
        double air = 1.0;              // 0 to 2: how much distance dulls the sound
        int hall = 0;                  // number in halls
        double hallAmount = 0.5;       // 0 to 1
        double decay = 1.0;            // 0.5 to 1.5 times the decay time of the hall
        double outputDb = 0.0;
        bool bypassed = false;         // true fades to the input
    };

    using Pair = std::array<double, 2>;
    static constexpr double silentInput = 1.0e-6, silentHall = 1.0e-5;   // -120 and -100 dB

    // Distance to the microphones, which hang behind and above the conductor.
    static double distanceTo (const Place& p) { return std::hypot (p.x, p.depth + micBehind, micHeight - soundHeight); }

    // Level left and right of one spot on the stage. Always the same energy; never completely on one side.
    static Pair pan (double x, double depth)
    {
        const auto angle = std::atan2 (x, depth + micBehind);
        const auto p = std::clamp (angle / (65.0 * pi / 180.0), -1.0, 1.0) * 0.9;
        return { std::cos (0.25 * pi * (1.0 + p)), std::sin (0.25 * pi * (1.0 + p)) };
    }

    static bool isOnSeat (const Settings& s)
    {
        return std::abs (s.place.x - s.seat.x) < 0.01 && std::abs (s.place.depth - s.seat.depth) < 0.01
            && std::abs (s.place.width - s.seat.width) < 0.01;
    }

    // How much of the hall setting counts. A recorded sound brings its own hall and only gets more when it moves back.
    static double hallShare (const Settings& s)
    {
        if (! s.recorded)
            return 1.0;
        if (isOnSeat (s))
            return 0.0;
        return std::clamp ((distanceTo (s.place) - distanceTo (s.seat)) / 8.0, 0.0, 1.0);
    }

    // The longest time until the output is silent after full level input.
    static double tailSeconds (const Settings& s)
    {
        if (s.hallAmount <= 0.0 || hallShare (s) <= 0.0)
            return 0.05;
        const auto& h = halls[hallIndex (s.hall)];
        return std::max ({ h.low, h.mid, h.high }) * std::clamp (s.decay, 0.5, 1.5) * 110.0 / 60.0 + 1.0;
    }

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        double longest = 0.0;
        for (std::size_t i = 0; i < numLines; ++i)
        {
            double seconds = 0.0;
            for (const auto& h : halls)
                seconds = std::max (seconds, lineSeconds (h, i));
            lines[i].resize ((std::size_t) (sampleRate * (seconds + 0.002)) + 64);
            longest = std::max (longest, (double) lines[i].data.size() / sampleRate);
            lowPart[i].set (300.0, sampleRate);
            highPart[i].set (3000.0, sampleRate);
        }
        for (auto& line : source)
        {
            line.resize ((std::size_t) (sampleRate * maxReflection) + 8);
            longest = std::max (longest, (double) line.data.size() / sampleRate);
        }
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t i = 0; i < 3; ++i)
            {
                constexpr double ms[2][3] { { 19.3, 12.1, 7.3 }, { 17.9, 13.7, 6.1 } };
                diffusers[c][i].prepare (ms[c][i] * 0.001 * sampleRate);
            }
        for (std::size_t i = 0; i < desks.size(); ++i)
        {
            constexpr double ms[4] { 1.7, 3.1, 5.3, 8.9 };
            desks[i].prepare (ms[i] * 0.001 * sampleRate);
        }
        for (auto& ear : shelf)
            ear.set (4000.0, sampleRate);

        // Falling asleep takes longer than any delay lasts, so nothing audible stays behind in one.
        quietLimit = (int) (sampleRate * (longest + 0.1));
        fast = 1.0 - std::exp (-1.0 / (0.02 * sampleRate));
        fadeStep = 1.0 / (0.04 * sampleRate);
        silence();
        snap = true;
    }

    // Drops the sound that is still in the hall, for a host that starts somewhere else.
    void silence() noexcept
    {
        clearHall();
        entrance = 1.0;
        for (auto& d : desks)
            d.line.clear();
        for (auto& ear : shelf)
            ear.s = 0.0;
        asleep = true;
        quietSamples = 0;
    }

    // Processes two channels in place.
    void process (float* left, float* right, int numSamples, const Settings& settings) noexcept
    {
        setTargets (settings);
        for (int i = 0; i < numSamples; ++i)
        {
            const auto clean = [] (float x) { return std::isfinite (x) ? (double) x : 0.0; };   // one bad sample must not stay in the hall
            const Pair in { clean (left[i]), clean (right[i]) };
            for (auto& s : smoothed)
                s.next (fast);

            const auto sound = std::max (std::abs (in[0]), std::abs (in[1])) > silentInput;
            asleep = asleep && ! sound;

            // Several players: a changed copy of the middle, added on one side and taken away on the other, so that it
            // disappears again in mono.
            Pair voice = in;
            if (! asleep)
            {
                auto spread = 0.5 * (in[0] + in[1]);
                for (auto& d : desks)
                    spread = d.process (spread);
                voice[0] += smoothed[playersGain].value * spread;
                voice[1] -= smoothed[playersGain].value * spread;
            }

            Pair out {
                smoothed[leftToLeft].value * voice[0] + smoothed[rightToLeft].value * voice[1],
                smoothed[leftToRight].value * voice[0] + smoothed[rightToRight].value * voice[1] };
            for (std::size_t e = 0; e < 2; ++e)
                out[e] += smoothed[airGain].value * (out[e] - shelf[e].process (out[e]));

            if (! asleep)
            {
                const auto room = processHall (voice);
                out[0] += room[0];
                out[1] += room[1];
                const auto loud = std::max ({ std::abs (room[0]), std::abs (room[1]), std::abs (out[0]), std::abs (out[1]) }) > silentHall;
                quietSamples = sound || loud ? 0 : quietSamples + 1;
                if (quietSamples > quietLimit)
                {
                    asleep = true;
                    quietSamples = 0;
                    resetFilters();
                    for (auto& ear : shelf)
                        ear.s = 0.0;
                }
            }

            const auto wet = smoothed[active].value, volume = smoothed[output].value;
            left[i] = (float) (in[0] + wet * (volume * out[0] - in[0]));
            right[i] = (float) (in[1] + wet * (volume * out[1] - in[1]));
        }
    }

private:
    static constexpr double pi = 3.14159265358979323846, speedOfSound = 343.0;
    static constexpr double micBehind = 3.0, micHeight = 3.2, soundHeight = 1.1;
    static constexpr double referenceDistance = 8.0;   // here a dry sound keeps its own level
    static constexpr double maxReflection = 0.3;       // seconds
    static constexpr std::size_t numLines = 16;

    static std::size_t hallIndex (int i) { return (std::size_t) std::clamp (i, 0, (int) halls.size() - 1); }

    struct Smoothed
    {
        double value = 0.0, target = 0.0;
        void next (double coefficient) noexcept
        {
            const auto difference = target - value;
            value = std::abs (difference) < 1.0e-6 ? target : value + coefficient * difference;   // arrives exactly
        }
    };
    enum { leftToLeft, rightToLeft, leftToRight, rightToRight, playersGain, airGain, earlyGain, lateGain, duck, output, active, numSmoothed };

    struct OnePole
    {
        double a = 1.0, s = 0.0;
        void set (double hz, double rate) noexcept { a = 1.0 - std::exp (-2.0 * pi * hz / rate); }
        double process (double x) noexcept { return s += a * (x - s); }
    };

    struct Line
    {
        std::vector<float> data;
        std::size_t mask = 0, position = 0;

        void resize (std::size_t atLeast)
        {
            std::size_t size = 4;
            while (size < atLeast)
                size *= 2;
            data.assign (size, 0.0f);
            mask = size - 1;
            position = 0;
        }
        void clear() noexcept { std::fill (data.begin(), data.end(), 0.0f); }
        void write (double x) noexcept { position = (position + 1) & mask; data[position] = (float) x; }
        double read (std::size_t delay) const noexcept { return data[(position - delay) & mask]; }   // 0 is the sample just written
    };

    struct AllPass
    {
        Line line;
        std::size_t delay = 1;
        void prepare (double samples) { delay = std::max ((std::size_t) samples, (std::size_t) 1); line.resize (delay + 2); }
        double process (double x) noexcept
        {
            const auto delayed = line.read (delay - 1);
            const auto y = x + 0.55 * delayed;
            line.write (y);
            return delayed - 0.55 * y;
        }
    };

    //==================================================================================================
    // The matrix that puts left and right on their place.
    using Matrix = std::array<double, 4>;   // left to left, right to left, left to right, right to right

    static Matrix multiply (const Matrix& a, const Matrix& b)
    {
        return { a[0] * b[0] + a[1] * b[2], a[0] * b[1] + a[1] * b[3], a[2] * b[0] + a[3] * b[2], a[2] * b[1] + a[3] * b[3] };
    }

    // The left channel becomes the left edge of the section and the right channel the right edge. From further away the
    // same section is narrower, as in a real hall.
    static Matrix placeDry (const Place& p)
    {
        const auto l = pan (p.x - 0.5 * p.width, p.depth), r = pan (p.x + 0.5 * p.width, p.depth);
        const auto half = std::sqrt (0.5);
        return { l[0] * half, r[0] * half, l[1] * half, r[1] * half };
    }

    // Moves a sound that is already on its seat by turning the whole picture: what came from the seat now comes from the
    // new place, exactly. A pan control would pull the hall in the recording along to one side; turning leaves it on
    // both sides, because a hall sounds the same from everywhere.
    static Matrix placeRecorded (const Place& seat, const Place& place)
    {
        const auto from = pan (seat.x, seat.depth), to = pan (place.x, place.depth);
        const auto seen = [] (const Place& p) { return std::max (p.width, 0.2) / distanceTo (p); };
        const auto wider = std::clamp (seen (place) / seen (seat), 0.0, 1.6);   // for everything beside the direction of the seat
        const Matrix toMiddle { from[0], from[1], -wider * from[1], wider * from[0] };
        return multiply ({ to[0], -to[1], to[1], to[0] }, toMiddle);
    }

    void setTargets (const Settings& s) noexcept
    {
        const auto amount = [] (double v) { return std::clamp (v, 0.0, 1.0); };
        const auto distance = distanceTo (s.place);
        const auto reference = s.recorded ? distanceTo (s.seat) : referenceDistance;
        const auto still = s.recorded && isOnSeat (s);

        // Twice as far is 6 dB less direct sound against the hall: 3.6 dB softer and 2.4 dB more hall.
        const auto directLevel = still ? 1.0 : std::clamp (std::pow (reference / distance, 0.6), 0.25, 2.0);
        const auto matrix = still ? Matrix { 1.0, 0.0, 0.0, 1.0 } : s.recorded ? placeRecorded (s.seat, s.place) : placeDry (s.place);
        for (std::size_t i = 0; i < 4; ++i)
            smoothed[i].target = matrix[i] * directLevel;

        const auto players = s.recorded ? 0.0 : amount (s.players);
        smoothed[playersGain].target = players;

        const auto nearest = s.recorded ? distanceTo (s.seat) : 5.0;
        const auto decibels = still ? 0.0 : std::clamp (-0.3 * (distance - nearest) * std::clamp (s.air, 0.0, 2.0), -12.0, 5.0);
        smoothed[airGain].target = std::pow (10.0, decibels / 20.0) - 1.0;

        const auto hallNow = amount (s.hallAmount) * hallShare (s);
        smoothed[earlyGain].target = 1.2 * hallNow * directLevel;
        smoothed[lateGain].target = hallNow * std::sqrt (hallNow) * std::pow (distance / referenceDistance, 0.4);
        // A slider at 0 dB can be a millionth of a dB off: on Apple Silicon the rounding differs from Intel.
        smoothed[output].target = std::abs (s.outputDb) < 0.01 ? 1.0 : std::pow (10.0, std::clamp (s.outputDb, -60.0, 24.0) / 20.0);
        smoothed[active].target = s.bypassed ? 0.0 : 1.0;

        wantedHall = (int) hallIndex (s.hall);
        wantedDecay = std::clamp (s.decay, 0.5, 1.5);
        wantedPlace = s.place;
        smoothed[duck].target = wantedHall == hall || hall < 0 ? 1.0 : 0.0;

        if (std::exchange (snap, false))
        {
            for (auto& v : smoothed)
                v.value = v.target;
            useHall();
            smoothed[duck].value = smoothed[duck].target = 1.0;
            findReflections (taps[currentTaps]);
            tapFade = 1.0;
        }
    }

    //==================================================================================================
    static double meanFreePath (const Hall& h)
    {
        return 2.0 * h.length * h.width * h.height / (h.length * h.width + h.length * h.height + h.width * h.height);
    }
    static double lineSeconds (const Hall& h, std::size_t i)
    {
        return meanFreePath (h) / speedOfSound * 0.6 * std::pow (2.6 / 0.6, (double) i / (double) (numLines - 1));
    }

    void useHall() noexcept
    {
        hall = wantedHall;
        const auto& h = halls[(std::size_t) hall];
        std::size_t previous = 0;
        for (std::size_t i = 0; i < numLines; ++i)
            previous = lengths[i] = nextPrime (std::max ((std::size_t) (lineSeconds (h, i) * sampleRate), previous + 1));
        decayNow = 0.0;
        reflectedPlace.depth = -1.0;
        useDecay();
    }

    void useDecay() noexcept
    {
        decayNow = wantedDecay;
        const auto& h = halls[(std::size_t) hall];
        double energy = 0.0;
        for (std::size_t i = 0; i < numLines; ++i)
        {
            const auto rounds = -3.0 * (double) lengths[i] / sampleRate / decayNow;
            gain[i] = std::pow (10.0, rounds / h.mid);
            lowRatio[i] = std::pow (10.0, rounds * (1.0 / h.low - 1.0 / h.mid)) - 1.0;
            highRatio[i] = std::pow (10.0, rounds * (1.0 / h.high - 1.0 / h.mid));
            energy += gain[i] * gain[i] / (double) numLines;
        }
        loopLevel = std::sqrt (1.0 - energy);
        for (auto& ear : wallLoss)
        {
            ear[0].set (9000.0, sampleRate);
            ear[1].set (5000.0, sampleRate);
        }
        for (auto& ear : lateTone)
            ear.set (60.0, sampleRate);
    }

    struct Tap { std::size_t delay = 0; std::size_t order = 0; double left = 0.0, right = 0.0; };
    struct Taps
    {
        std::array<std::array<Tap, 26>, 2> list;   // one list for each edge of the section
        std::array<std::size_t, 2> count {};
    };

    // Mirrors both edges of the section in the walls, up to two times. A section near a wall gets early and strong
    // reflections from that side: that, more than the level, tells the ear where it is.
    void findReflections (Taps& result) noexcept
    {
        reflectedPlace = wantedPlace;
        const auto& h = halls[(std::size_t) hall];
        const auto absorbed = std::clamp (0.161 * h.length * h.width * h.height
                                              / (2.0 * (h.length * h.width + h.length * h.height + h.width * h.height) * h.mid), 0.02, 0.75);
        const auto reflected = std::sqrt (1.0 - absorbed);
        const auto half = std::sqrt (0.5);

        // The corner of the hall behind the orchestra on the left is zero.
        const auto micX = 0.5 * h.width + 0.2, micY = h.backWall + micBehind, micZ = micHeight;
        for (std::size_t c = 0; c < 2; ++c)
        {
            const auto edge = wantedPlace.x + (c == 0 ? -0.5 : 0.5) * wantedPlace.width;
            const auto x = std::clamp (0.5 * h.width + edge, 0.5, h.width - 0.5);
            const auto y = std::clamp (h.backWall - wantedPlace.depth, 0.5, h.length - 0.5);
            const auto direct = std::hypot (x - micX, y - micY, soundHeight - micZ);
            std::size_t count = 0;
            for (int nx = -1; nx <= 1; ++nx) for (int ny = -1; ny <= 1; ++ny) for (int nz = -1; nz <= 1; ++nz)
            for (int flip = 0; flip < 8; ++flip)
            {
                const int fx = flip & 1, fy = (flip >> 1) & 1, fz = flip >> 2;
                const auto order = std::abs (nx - fx) + std::abs (nx) + std::abs (ny - fy) + std::abs (ny) + std::abs (nz - fz) + std::abs (nz);
                if (order == 0 || order > 2)
                    continue;
                const auto dx = (fx ? -x : x) + 2.0 * nx * h.width - micX;
                const auto dy = (fy ? -y : y) + 2.0 * ny * h.length - micY;
                const auto dz = (fz ? -soundHeight : soundHeight) + 2.0 * nz * h.height - micZ;
                const auto distance = std::sqrt (dx * dx + dy * dy + dz * dz);
                const auto seconds = (distance - direct) / speedOfSound;
                // The floor answers within a few milliseconds: that colours the sound and says nothing about the place.
                if (seconds < 0.004 || seconds > maxReflection - 0.001 || count == result.list[c].size())
                    continue;
                const auto loudness = half * direct / distance * std::pow (reflected, order);
                const auto angle = (1.0 + 0.9 * dx / distance) * 0.25 * pi;
                result.list[c][count++] = { (std::size_t) (seconds * sampleRate), (std::size_t) order - 1,
                                            loudness * std::cos (angle), loudness * std::sin (angle) };
            }
            result.count[c] = count;
        }
    }

    void clearHall() noexcept
    {
        for (auto& l : lines) l.clear();
        for (auto& l : source) l.clear();
        for (auto& channel : diffusers) for (auto& a : channel) a.line.clear();
        resetFilters();
        hallEmpty = true;
        entrance = 0.0;
    }
    void resetFilters() noexcept
    {
        for (auto& f : lowPart) f.s = 0.0;
        for (auto& f : highPart) f.s = 0.0;
        for (auto& ear : wallLoss) for (auto& f : ear) f.s = 0.0;
        for (auto& ear : lateTone) ear.s = 0.0;
    }

    Pair processHall (const Pair& in) noexcept
    {
        const auto& early = smoothed[earlyGain];
        const auto& late = smoothed[lateGain];
        if (hall != wantedHall && smoothed[duck].value <= 0.0)
        {
            clearHall();
            useHall();
            findReflections (taps[currentTaps]);
            tapFade = 1.0;
            smoothed[duck].target = 1.0;
        }
        if (std::max ({ early.value, early.target, late.value, late.target }) <= 0.0)
        {
            if (! hallEmpty)
                clearHall();
            return {};
        }
        hallEmpty = false;
        entrance = std::min (1.0, entrance + fadeStep);
        if (std::abs (decayNow - wantedDecay) > 1.0e-9)
            useDecay();

        for (std::size_t c = 0; c < 2; ++c)
            source[c].write (entrance * in[c]);

        // A new place fades in over 40 ms.
        if (tapFade >= 1.0 && (std::abs (reflectedPlace.x - wantedPlace.x) > 0.01 || std::abs (reflectedPlace.depth - wantedPlace.depth) > 0.01
                               || std::abs (reflectedPlace.width - wantedPlace.width) > 0.01))
        {
            currentTaps = 1 - currentTaps;
            findReflections (taps[currentTaps]);
            tapFade = 0.0;
        }
        auto walls = readTaps (taps[currentTaps]);
        if (tapFade < 1.0)
        {
            const auto old = readTaps (taps[1 - currentTaps]);
            for (std::size_t o = 0; o < 2; ++o)
                for (std::size_t e = 0; e < 2; ++e)
                    walls[o][e] = old[o][e] + tapFade * (walls[o][e] - old[o][e]);
            tapFade += fadeStep;
        }

        const auto shift = (std::size_t) (0.012 * sampleRate);
        Pair spread { source[0].read (shift), source[1].read (shift) };
        for (std::size_t c = 0; c < 2; ++c)
            for (auto& a : diffusers[c])
                spread[c] = a.process (spread[c]);

        std::array<double, numLines> x {};
        Pair loop {};
        for (std::size_t i = 0; i < numLines; ++i)
        {
            auto y = lines[i].read (lengths[i] - 1);
            y += lowRatio[i] * lowPart[i].process (y);
            const auto dull = highPart[i].process (y);
            y = gain[i] * (dull + highRatio[i] * (y - dull));
            x[i] = y;
            loop[0] += ((0x9C5Au >> i) & 1u) != 0 ? y : -y;
            loop[1] += ((0x3E94u >> i) & 1u) != 0 ? y : -y;
        }
        for (std::size_t step = 1; step < numLines; step *= 2)   // Hadamard matrix: mixes without gain or loss
            for (std::size_t i = 0; i < numLines; i += 2 * step)
                for (std::size_t j = i; j < i + step; ++j)
                {
                    const auto a = x[j], b = x[j + step];
                    x[j] = a + b;
                    x[j + step] = a - b;
                }
        for (std::size_t i = 0; i < numLines; ++i)
            lines[i].write (0.25 * x[i] + spread[i & 1] * 0.25);

        Pair out {};
        for (std::size_t e = 0; e < 2; ++e)
        {
            const auto reflections = wallLoss[e][0].process (walls[0][e]) + wallLoss[e][1].process (walls[1][e]);
            const auto rumble = lateTone[e].process (loop[e]);
            out[e] = smoothed[duck].value * (early.value * reflections + late.value * loopLevel * (loop[e] - rumble));
        }
        return out;
    }

    std::array<Pair, 2> readTaps (const Taps& t) const noexcept   // [bounced once or twice][ear]
    {
        std::array<Pair, 2> walls {};
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t i = 0; i < t.count[c]; ++i)
            {
                const auto& tap = t.list[c][i];
                const auto x = source[c].read (tap.delay);
                walls[tap.order][0] += x * tap.left;
                walls[tap.order][1] += x * tap.right;
            }
        return walls;
    }

    static std::size_t nextPrime (std::size_t n) noexcept
    {
        for (n |= 1;; n += 2)
        {
            auto prime = n > 2;
            for (std::size_t d = 3; d * d <= n && prime; d += 2)
                prime = n % d != 0;
            if (prime)
                return n;
        }
    }

    double sampleRate = 48000.0, fast = 1.0, fadeStep = 1.0;
    int quietSamples = 0, quietLimit = 0;
    bool snap = true, asleep = true, hallEmpty = true;
    std::array<Smoothed, numSmoothed> smoothed;

    std::array<AllPass, 4> desks;
    std::array<OnePole, 2> shelf;

    std::array<Line, 2> source;
    std::array<Taps, 2> taps;
    std::size_t currentTaps = 0;
    double tapFade = 1.0;
    double entrance = 1.0;                 // the sound fades into a hall that was just emptied, or it would click
    Place wantedPlace, reflectedPlace;
    std::array<std::array<OnePole, 2>, 2> wallLoss;

    std::array<std::array<AllPass, 3>, 2> diffusers;
    std::array<Line, numLines> lines;
    std::array<std::size_t, numLines> lengths {};
    std::array<double, numLines> gain {}, lowRatio {}, highRatio {};
    std::array<OnePole, numLines> lowPart, highPart;
    std::array<OnePole, 2> lateTone;
    double loopLevel = 0.0, decayNow = 0.0, wantedDecay = 1.0;
    int hall = -1, wantedHall = 0;
};
