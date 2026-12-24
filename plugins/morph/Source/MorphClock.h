// SPDX-License-Identifier: GPL-3.0-only
// Where the morph is: 0 is A, 1 is B. By hand, on its way in a number of bars, or tied to the place in the song.
// The audio thread moves it on. The other threads only hold the lock for a moment, and the audio thread never waits.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <utility>

namespace morph
{

class MorphClock
{
public:
    struct Host
    {
        bool playing = false;
        double beat = 0.0, barStart = 0.0;   // in quarter notes
        double barLength = 4.0, bpm = 120.0;
    };

    // What the person chose. Safe to change on any thread.
    std::atomic<bool> followsSong { false };
    std::atomic<int> bars { 8 };

    bool isSmooth() const { return smooth; }
    void setSmooth (bool s)
    {
        const Lock lock (busy);
        smooth = s;
        travelled = straight (current);
    }

    double position() const { return current; }
    bool isMoving() const   { return moving; }
    bool isWaiting() const  { return waiting; }   // for the next bar
    bool goesToB() const    { return towardsB; }

    // By hand. Ends a movement.
    void hold (double newPosition)
    {
        const Lock lock (busy);
        moving = waiting = false;
        travelled = straight (std::clamp (newPosition, 0.0, 1.0));
        current = std::clamp (newPosition, 0.0, 1.0);
    }

    // To the other side. On its way, or waiting: back.
    void go()
    {
        const Lock lock (busy);
        if (followsSong)
            return;
        towardsB = moving ? ! towardsB : current < 0.5;
        if (! moving)
        {
            travelled = straight (current);
            waiting = true;
        }
        moving = true;
    }

    // Moves on by one audio block. Returns true when the position changed.
    bool advance (const Host& host, double seconds)
    {
        const auto beats = std::max (0.0, seconds) * std::clamp (host.bpm, 5.0, 1000.0) / 60.0 + std::exchange (missed, 0.0);
        if (busy.test_and_set (std::memory_order_acquire))
        {
            missed = beats;   // next time
            return false;
        }
        const auto before = current.load();
        const auto length = std::max (1, bars.load()) * std::max (0.25, host.barLength);

        if (followsSong)
        {
            moving = waiting = false;
            if (host.playing)
            {
                const auto trip = std::max (0.0, host.beat) / length;
                travelled = 1.0 - std::abs (1.0 - std::fmod (trip, 2.0));
                current = curved (travelled);
            }
        }
        else if (moving)
        {
            // While the song plays, the start is the first block with a bar line in it.
            if (waiting && (! host.playing || host.beat - host.barStart < beats + 1.0e-6))
                waiting = false;
            if (! waiting)
            {
                travelled = std::clamp (travelled + (towardsB ? beats : -beats) / length, 0.0, 1.0);
                if (towardsB ? travelled >= 1.0 : travelled <= 0.0)
                    moving = false;
                current = curved (travelled);
            }
        }
        busy.clear (std::memory_order_release);
        return before < current || before > current;
    }

private:
    struct Lock
    {
        explicit Lock (std::atomic_flag& f) : flag (f) { while (flag.test_and_set (std::memory_order_acquire)) {} }
        ~Lock() { flag.clear (std::memory_order_release); }
        std::atomic_flag& flag;
    };

    double curved (double t) const   { return smooth ? t * t * (3.0 - 2.0 * t) : t; }
    double straight (double p) const { return smooth ? 0.5 - std::sin (std::asin (1.0 - 2.0 * p) / 3.0) : p; }

    std::atomic_flag busy = ATOMIC_FLAG_INIT;
    std::atomic<double> current { 0.0 };
    std::atomic<bool> smooth { true }, moving { false }, waiting { false }, towardsB { true };
    double travelled = 0.0, missed = 0.0;
};

} // namespace morph
