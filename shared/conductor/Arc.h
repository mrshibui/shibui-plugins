// SPDX-License-Identifier: GPL-3.0-only
// The arc of tension that Dirigent draws and other plug-ins follow. Plain C++ without JUCE.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace conductor
{

struct Point
{
    float beat = 0.0f, tension = 0.0f;   // quarter notes from the start of the song, and 0 (calm) to 1 (full)
    bool operator== (const Point& other) const noexcept { return ! (*this < other) && ! (other < *this); }
    bool operator< (const Point& other) const noexcept
    {
        return beat < other.beat || (! (other.beat < beat) && tension < other.tension);
    }
};

// A smooth line through its points. It never goes above or below the points around it.
class Arc
{
public:
    static constexpr int maxPoints = 32;

    // False when the points can't be a line. The arc is then empty.
    bool set (const Point* source, int count) noexcept
    {
        size = 0;
        if (count < 1 || count > maxPoints)
            return false;
        for (int i = 0; i < count; ++i)
        {
            const auto p = source[i];
            if (! std::isfinite (p.beat) || ! (p.tension >= 0.0f && p.tension <= 1.0f) || (i > 0 && ! (source[i - 1].beat < p.beat)))
                return false;
            points[(std::size_t) i] = p;
        }
        size = count;
        findSlopes();
        return true;
    }

    void clear() noexcept { size = 0; }
    bool isEmpty() const noexcept { return size == 0; }
    int getNumPoints() const noexcept { return size; }
    const Point& operator[] (int index) const noexcept { return points[(std::size_t) index]; }

    // Before the first point and after the last one the tension stays the same.
    double at (double beat) const noexcept
    {
        if (size == 0)
            return 1.0;
        const auto end = points.begin() + size;
        const auto next = std::upper_bound (points.begin(), end, beat, [] (double b, const Point& p) { return b < p.beat; });
        if (next == points.begin()) return next->tension;
        if (next == end)            return (end - 1)->tension;

        const auto i = (std::size_t) (next - points.begin()) - 1;
        const auto length = (double) points[i + 1].beat - points[i].beat;
        const auto x = (beat - points[i].beat) / length;
        const auto from = (double) points[i].tension, to = (double) points[i + 1].tension;
        const auto y = from + (to - from) * x * x * (3.0 - 2.0 * x)
                     + length * x * (1.0 - x) * (slopes[i] * (1.0 - x) - slopes[i + 1] * x);
        return std::clamp (y, 0.0, 1.0);
    }

    bool operator== (const Arc& other) const noexcept
    {
        return size == other.size && std::equal (points.begin(), points.begin() + size, other.points.begin());
    }

private:
    // Fritsch and Carlson: flat at every top and bottom, and in between the harmonic mean of both sides.
    void findSlopes() noexcept
    {
        slopes.fill (0.0);
        const auto slope = [this] (std::size_t i)
        {
            return ((double) points[i + 1].tension - points[i].tension) / ((double) points[i + 1].beat - points[i].beat);
        };
        if (size < 2)
            return;
        const auto last = (std::size_t) size - 1;
        slopes[0] = slope (0);
        slopes[last] = slope (last - 1);
        for (std::size_t i = 1; i < last; ++i)
            if (const auto a = slope (i - 1), b = slope (i); a * b > 0.0)
                slopes[i] = 2.0 * a * b / (a + b);
    }

    std::array<Point, maxPoints> points {};
    std::array<double, maxPoints> slopes {};
    int size = 0;
};

// What an engine needs to follow the arc during one block. Without an arc nothing changes.
struct Following
{
    const Arc* arc = nullptr;
    double amount = 0.0;            // how much of the arc is followed, 0 to 1
    double beat = 0.0;              // the place in the song at blockTime
    std::int64_t blockTime = 0;     // in samples, on the clock of the engine
    double beatsPerSample = 0.0;    // 0 while the song stands still

    bool isActive() const noexcept { return arc != nullptr && ! arc->isEmpty(); }
    double tensionAt (std::int64_t time) const noexcept
    {
        return isActive() ? arc->at (beat + (double) (time - blockTime) * beatsPerSample) : 1.0;
    }
};

} // namespace conductor
