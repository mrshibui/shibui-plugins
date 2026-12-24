// SPDX-License-Identifier: GPL-3.0-only
// An old room, with or without an old loudspeaker in it. Plain C++, no JUCE, so the tests can run it on its own.
//
//   input > drive, loudspeaker > (direct) ------------------------------------> + > mix > output
//                              > pre-delay > reflections off the six walls ---> +
//                                          > diffusion > 16 delays in a loop -> +
//
// The reflections come from the measurements of the room (image sources). The loop loses exactly as much per
// round as the decay time asks for. Once the room has died away below -100 dB it is switched off, so that the
// output is true silence and a bounce ends.
#pragma once

#include "Spaces.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

class RoomEngine
{
public:
    struct Settings
    {
        int room = 0, speaker = 0;        // numbers in rooms and speakers
        double distance = 0.35;           // 0 to 1: from right beside the sound to only the room
        double size = 1.0;                // 0.5 to 1.5 times the measurements of the room
        double decay = 1.0;               // 0.25 to 2 times the decay time of the room
        double damping = 0.0;             // 0 to 1: carpets and curtains
        double preDelayMs = 0.0;
        double character = 1.0;           // 0 to 1: resonances of the loudspeaker
        double drive = 0.0;               // 0 to 1
        double width = 1.0;               // 0 to 1: stereo width of the room
        double mix = 1.0;                 // 0 to 1
        double outputDb = 0.0;
        bool bypassed = false;            // true fades to the input
    };
    struct DecayTimes { double low, mid, high; };

    static constexpr double maxPreDelayMs = 150.0, maxSize = 1.5, minSize = 0.5;
    static constexpr double silentInput = 1.0e-6, silentRoom = 1.0e-5;   // -120 and -100 dB

    static DecayTimes decayTimes (const Settings& s)
    {
        const auto& r = rooms[roomIndex (s.room)];
        const auto decay = std::clamp (s.decay, 0.25, 2.0), damping = std::clamp (s.damping, 0.0, 1.0);
        return { r.low * decay * (1.0 - 0.1 * damping), r.mid * decay * (1.0 - 0.4 * damping), r.high * decay * (1.0 - 0.75 * damping) };
    }

    // The longest time until the output is silent after full level input.
    static double tailSeconds (const Settings& s)
    {
        const auto t = decayTimes (s);
        return std::max ({ t.low, t.mid, t.high }) * 110.0 / 60.0 + 1.0 + s.preDelayMs * 0.001;
    }

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        preLine.resize ((std::size_t) (sampleRate * (maxPreDelayMs * 0.001 + 0.001)) + 8);
        preOld = preNew = 0;
        preFade = 1.0;
        for (auto& space : spaces)
            space.allocate (sampleRate);
        current = 0;
        fade = 1.0;
        for (auto& channel : channels)
            channel = {};
        quietSamples = 0;
        quietLimit = (int) (sampleRate * 0.6);
        asleep = true;
        controlCounter = 0;

        const auto fast = 1.0 - std::exp (-1.0 / (0.02 * sampleRate));
        for (auto* s : perSample())
            s->coefficient = fast;
        controlCoefficient = 1.0 - std::exp (-controlInterval / (0.03 * sampleRate));
        snap = true;
    }

    // Drops the sound that is still in the room, for a host that starts somewhere else.
    void silence() noexcept
    {
        if (asleep)
            return;
        fallAsleep();
        for (auto& space : spaces)
            while (! space.isTidy())
                space.tidy();
    }

    // Processes one or two channels in place.
    void process (float* const* audio, int numChannels, int numSamples, const Settings& settings) noexcept
    {
        setTargets (settings);
        const auto stereo = numChannels > 1;

        for (int i = 0; i < numSamples; ++i)
        {
            if (controlCounter == 0)
                updateControls();
            controlCounter = (controlCounter + 1) % controlInterval;

            const auto clean = [] (float x) { return std::isfinite (x) ? (double) x : 0.0; };   // one bad sample must not stay in the room
            const Pair in { clean (audio[0][i]), clean (audio[stereo ? 1 : 0][i]) };
            const auto mixNow = mix.next(), gainNow = gain.next();
            const auto directNow = direct.next(), earlyNow = early.next(), lateNow = late.next(), widthNow = width.next();
            const auto speakerMixNow = speakerMix.next(), driveMixNow = driveMix.next(), driveGainNow = driveGain.next();
            const auto speakerGainNow = speakerGain.next();

            Pair wet {};
            const auto sound = std::max (std::abs (in[0]), std::abs (in[1])) > silentInput;
            asleep = asleep && ! sound;
            if (asleep)
                spaces[current].tidy();
            else
            {
                const auto driveTrim = driveMixNow > 1.0e-9 ? std::pow (driveGainNow, -0.6) : 1.0;
                const auto middle = 0.5 * (in[0] + in[1]);   // a loudspeaker is one source
                Pair source {};
                for (std::size_t c = 0; c < 2; ++c)
                {
                    auto& channel = channels[c];
                    auto x = in[c] + speakerMixNow * (middle - in[c]);
                    x += driveMixNow * (channel.saturate (x * driveGainNow) * driveTrim - x);
                    auto y = x;
                    for (auto& filter : channel.speaker)
                        y = filter.process (y);
                    source[c] = x + speakerMixNow * (speakerGainNow * y - x);
                }

                const auto room = processRoom (source, earlyNow, lateNow);
                const auto mid = 0.5 * (room[0] + room[1]), side = 0.5 * (room[0] - room[1]) * widthNow;
                wet = { directNow * source[0] + mid + side, directNow * source[1] + mid - side };

                const auto loud = std::max ({ std::abs (room[0]), std::abs (room[1]), std::abs (source[0]), std::abs (source[1]) }) > silentRoom;
                quietSamples = sound || loud ? 0 : quietSamples + 1;
                if (quietSamples > quietLimit)
                    fallAsleep();
            }

            Pair out {};
            for (std::size_t c = 0; c < 2; ++c)
                out[c] = gainNow * (in[c] + mixNow * (wet[c] - in[c]));
            if (stereo)
            {
                audio[0][i] = (float) out[0];
                audio[1][i] = (float) out[1];
            }
            else
                audio[0][i] = (float) (0.5 * (out[0] + out[1]));
        }
    }

    // Gain of the loudspeaker at one frequency, for the display.
    static double speakerDecibels (const Settings& settings, double frequency, double rate = 96000.0)
    {
        const auto index = speakerIndex (settings.speaker);
        if (index == 0)
            return 0.0;
        double magnitude = 1.0;
        for (const auto& c : makeSpeaker (speakerValues (index), std::clamp (settings.character, 0.0, 1.0), rate))
            magnitude *= c.magnitude (frequency, rate);
        return 20.0 * std::log10 (std::max (magnitude, 1.0e-9)) + speakers[index].gainDb;
    }

private:
    static constexpr double pi = 3.14159265358979323846, speedOfSound = 343.0;
    static constexpr int controlInterval = 16;
    static constexpr std::size_t numLines = 16;
    using Pair = std::array<double, 2>;

    static std::size_t roomIndex (int i)    { return (std::size_t) std::clamp (i, 0, (int) rooms.size() - 1); }
    static std::size_t speakerIndex (int i) { return (std::size_t) std::clamp (i, 0, (int) speakers.size() - 1); }

    struct Smoothed
    {
        double value = 0.0, target = 0.0, coefficient = 1.0;
        double next() noexcept { return value += coefficient * (target - value); }
    };

    // State variable filter (Andrew Simper's trapezoidal form), stable while its settings move.
    struct Coefficients
    {
        double g = 0.0, k = 1.0, low = 0.0, band = 0.0, direct = 1.0;

        static Coefficients make (double frequency, double q, double rate)
        {
            Coefficients c;
            c.g = std::tan (pi * std::min (frequency, rate * 0.45) / rate);
            c.k = 1.0 / q;
            return c;
        }
        static Coefficients lowPass (double f, double q, double rate)  { auto c = make (f, q, rate); c.direct = 0; c.low = 1; return c; }
        static Coefficients highPass (double f, double q, double rate) { auto c = make (f, q, rate); c.low = -1; c.band = -c.k; return c; }
        static Coefficients bell (double f, double q, double decibels, double rate)
        {
            const auto a = std::pow (10.0, decibels / 40.0);
            auto c = make (f, q * a, rate);
            c.band = c.k * (a * a - 1.0);
            return c;
        }
        double magnitude (double frequency, double rate) const
        {
            const auto w = std::tan (pi * std::min (frequency, rate * 0.499) / rate) / g;
            const auto re = 1.0 - w * w, im = k * w;
            const auto numeratorRe = direct * re + low, numeratorIm = direct * im + band * w;
            return std::sqrt ((numeratorRe * numeratorRe + numeratorIm * numeratorIm) / (re * re + im * im));
        }
    };

    struct Filter
    {
        Coefficients c;
        double s1 = 0.0, s2 = 0.0;
        double process (double x) noexcept
        {
            const auto a1 = 1.0 / (1.0 + c.g * (c.g + c.k));
            const auto a2 = c.g * a1, a3 = c.g * a2;
            const auto v3 = x - s2;
            const auto v1 = a1 * s1 + a2 * v3;
            const auto v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0 * v1 - s1;
            s2 = 2.0 * v2 - s2;
            return c.direct * x + c.band * v1 + c.low * v2;
        }
        void reset() noexcept { s1 = s2 = 0.0; }
    };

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
        void write (double x) noexcept { position = (position + 1) & mask; data[position] = (float) x; }
        double read (std::size_t delay) const noexcept { return data[(position - delay) & mask]; }   // 0 is the sample just written
        double read (double delay) const noexcept
        {
            const auto whole = (std::size_t) delay;
            const auto t = delay - (double) whole;
            const auto y0 = read (whole - 1), y1 = read (whole), y2 = read (whole + 1), y3 = read (whole + 2);
            const auto c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + y1;
        }
    };

    struct AllPass
    {
        Line line;
        std::size_t delay = 1;
        double process (double x) noexcept
        {
            const auto delayed = line.read (delay - 1);
            const auto y = x + 0.6 * delayed;
            line.write (y);
            return delayed - 0.6 * y;
        }
    };

    struct Tap { std::size_t delay = 0; bool later = false; double left = 0.0, right = 0.0; };

    //==================================================================================================
    // One room with its own memory. There are two, so that a new room can fade in while the old one fades out.
    struct Space
    {
        int room = -1;
        double size = 0.0, rate = 48000.0;

        std::array<Line, 2> sourceLines;
        std::array<std::array<Tap, 24>, 2> taps;
        std::array<std::size_t, 2> numTaps {};
        std::array<std::array<OnePole, 2>, 2> wallLoss;              // [ear][first or later reflections]

        std::array<std::array<AllPass, 3>, 2> diffusers;
        std::array<Line, numLines> lines;
        std::array<double, numLines> lengths {}, gain {}, lowRatio {}, highRatio {}, swing {}, swingStep {}, phase {};
        std::array<OnePole, numLines> lowPart, highPart;
        double level = 0.0;                                          // makes the loop equally loud for every decay time
        std::array<std::array<Filter, 3>, 2> tone;
        std::size_t dirty = 0;                                       // memory block that tidy() clears next
        std::size_t cleared = 0;

        std::array<Line*, 24> allLines() noexcept
        {
            std::array<Line*, 24> all {};
            std::size_t n = 0;
            for (auto& l : sourceLines) all[n++] = &l;
            for (auto& channel : diffusers)
                for (auto& a : channel) all[n++] = &a.line;
            for (auto& l : lines) all[n++] = &l;
            return all;
        }

        static double meanFreePath (const Room& r, double scale)
        {
            const auto l = r.length * scale, w = r.width * scale, h = r.height * scale;
            return 2.0 * l * w * h / (l * w + l * h + w * h);
        }
        // Length of a delay in seconds, spread around the mean free path. A small room that sounds long gets longer
        // delays: too few resonances for its decay time would ring like metal.
        static double lineSeconds (const Room& r, double scale, std::size_t i)
        {
            const auto path = meanFreePath (r, scale) / speedOfSound;
            const auto longest = std::clamp (0.022 * r.mid / path, 1.8, 5.0);
            return path * 0.6 * std::pow (longest / 0.6, (double) i / (double) (numLines - 1));
        }

        void allocate (double newRate)
        {
            rate = newRate;
            room = -1;
            double longest = 0.0;
            for (const auto& r : rooms)
                longest = std::max (longest, meanFreePath (r, maxSize) / speedOfSound);
            for (auto& l : sourceLines)
                l.resize ((std::size_t) (rate * maxReflection) + 8);
            for (auto& channel : diffusers)
                for (auto& a : channel)
                    a.line.resize ((std::size_t) (rate * longest * 0.4) + 8);
            for (std::size_t i = 0; i < numLines; ++i)
            {
                double seconds = 0.0;
                for (const auto& r : rooms)
                    seconds = std::max (seconds, lineSeconds (r, maxSize, i));
                lines[i].resize ((std::size_t) (rate * (seconds + 0.002)) + 64);
                highPart[i].set (3000.0, rate);
                lowPart[i].set (300.0, rate);
                phase[i] = (double) i / (double) numLines;
            }
            resetFilters();
            dirty = allLines().size();
            cleared = 0;
        }

        void resetFilters() noexcept
        {
            for (auto& ear : wallLoss) for (auto& f : ear) f.s = 0.0;
            for (auto& f : lowPart) f.s = 0.0;
            for (auto& f : highPart) f.s = 0.0;
            for (auto& ear : tone) for (auto& f : ear) f.reset();
        }

        bool isTidy() const noexcept { return dirty >= 24; }
        void markUsed() noexcept { dirty = 0; cleared = 0; }

        // Clears a little of the memory per sample: all at once would take too long for one audio block.
        void tidy() noexcept
        {
            if (isTidy())
                return;
            auto& data = allLines()[dirty]->data;
            const auto end = std::min (cleared + 64, data.size());
            std::fill (data.begin() + (std::ptrdiff_t) cleared, data.begin() + (std::ptrdiff_t) end, 0.0f);
            cleared = end;
            if (cleared == data.size())
            {
                ++dirty;
                cleared = 0;
            }
        }

        void setGeometry (int newRoom, double newSize) noexcept
        {
            room = newRoom;
            size = newSize;
            const auto& r = rooms[(std::size_t) room];
            const auto path = meanFreePath (r, size) / speedOfSound * rate;

            std::size_t previous = 0;
            for (std::size_t i = 0; i < numLines; ++i)
            {
                previous = nextPrime (std::max ((std::size_t) (lineSeconds (r, size, i) * rate), std::max (previous + 1, (std::size_t) (rate * 0.0012))));
                lengths[i] = (double) previous;
            }
            constexpr double parts[2][3] { { 0.31, 0.21, 0.13 }, { 0.29, 0.23, 0.11 } };
            for (std::size_t c = 0; c < 2; ++c)
                for (std::size_t i = 0; i < 3; ++i)
                    diffusers[c][i].delay = nextPrime (std::max ((std::size_t) (path * parts[c][i]), (std::size_t) 7));
            for (std::size_t c = 0; c < 2; ++c)
                findReflections (r, c);
            for (auto& ear : tone)
            {
                ear[0].c = Coefficients::highPass (55.0, 0.7, rate);
                ear[1].c = Coefficients::bell (r.colourHz / std::sqrt (size), 1.6, r.colourDb, rate);
                ear[2].c = Coefficients::lowPass (9500.0, 0.6, rate);
            }
        }

        // Mirrors the source in the walls, up to three times, and keeps the strongest reflections.
        void findReflections (const Room& r, std::size_t c) noexcept
        {
            const auto l = r.length * size, w = r.width * size, h = r.height * size;
            const auto listenerX = 0.64 * l, listenerY = 0.47 * w, listenerZ = std::min (1.6, 0.42 * h);
            const auto apart = std::min (0.14 * w, 1.6);
            const auto sourceX = listenerX - std::min (0.38 * l, 6.0), sourceY = 0.52 * w + (c == 0 ? -apart : apart), sourceZ = std::min (1.25, 0.36 * h);
            const auto direct = std::hypot (sourceX - listenerX, sourceY - listenerY, sourceZ - listenerZ);

            // What a wall gives back follows from the decay time (Sabine).
            const auto absorbed = std::clamp (0.161 * l * w * h / (2.0 * (l * w + l * h + w * h) * r.mid), 0.02, 0.75);
            const auto reflected = std::sqrt (1.0 - absorbed);

            std::size_t count = 0;
            auto& list = taps[c];
            const auto strength = [] (const Tap& t) { return t.left * t.left + t.right * t.right; };
            for (int nx = -2; nx <= 2; ++nx) for (int ny = -2; ny <= 2; ++ny) for (int nz = -2; nz <= 2; ++nz)
            for (int flip = 0; flip < 8; ++flip)
            {
                const int fx = flip & 1, fy = (flip >> 1) & 1, fz = flip >> 2;
                const auto order = std::abs (nx - fx) + std::abs (nx) + std::abs (ny - fy) + std::abs (ny) + std::abs (nz - fz) + std::abs (nz);
                if (order == 0 || order > 3)
                    continue;
                const auto dx = (fx ? -sourceX : sourceX) + 2.0 * nx * l - listenerX;
                const auto dy = (fy ? -sourceY : sourceY) + 2.0 * ny * w - listenerY;
                const auto dz = (fz ? -sourceZ : sourceZ) + 2.0 * nz * h - listenerZ;
                const auto distance = std::sqrt (dx * dx + dy * dy + dz * dz);
                const auto seconds = (distance - direct) / speedOfSound;
                if (seconds >= maxReflection - 0.001 || seconds <= 0.0)
                    continue;

                const auto loudness = direct / distance * std::pow (reflected, order);
                const auto angle = (1.0 + dy / distance) * 0.25 * pi;   // the listener looks at the source; left is the smaller y
                Tap tap { (std::size_t) (seconds * rate), order > 1, loudness * std::cos (angle), loudness * std::sin (angle) };
                if (count < list.size())
                    list[count++] = tap;
                else
                {
                    auto weakest = std::min_element (list.begin(), list.end(), [&] (const Tap& a, const Tap& b) { return strength (a) < strength (b); });
                    if (strength (*weakest) < strength (tap))
                        *weakest = tap;
                }
            }
            double energy = 0.0;
            for (std::size_t i = 0; i < count; ++i)
                energy += strength (list[i]);
            const auto normal = std::sqrt (1.0 / std::max (energy, 1.0e-9));
            for (std::size_t i = 0; i < count; ++i)
            {
                list[i].left *= normal;
                list[i].right *= normal;
            }
            numTaps[c] = count;
        }

        void setDecay (const DecayTimes& t) noexcept
        {
            double energy = 0.0;
            for (std::size_t i = 0; i < numLines; ++i)
            {
                const auto rounds = -3.0 * lengths[i] / rate;
                gain[i] = std::pow (10.0, rounds / t.mid);
                lowRatio[i] = std::pow (10.0, rounds * (1.0 / t.low - 1.0 / t.mid)) - 1.0;
                highRatio[i] = std::pow (10.0, rounds * (1.0 / t.high - 1.0 / t.mid));
                energy += gain[i] * gain[i] / (double) numLines;
            }
            level = std::sqrt (1.0 - energy);
            const auto bright = std::clamp (t.high / t.mid, 0.1, 1.0);
            for (auto& ear : wallLoss)
            {
                ear[0].set (11000.0 * bright, rate);
                ear[1].set (6500.0 * bright, rate);
            }
        }

        void updateSwing() noexcept
        {
            // A very small, slow movement of the delays (0.3 ms) keeps the loop from ringing like metal.
            for (std::size_t i = 0; i < numLines; ++i)
            {
                phase[i] += (0.31 + 0.043 * (double) i) * controlInterval / rate;
                phase[i] -= std::floor (phase[i]);
                swingStep[i] = (0.00015 * rate * (1.0 + std::sin (2.0 * pi * phase[i])) - swing[i]) / controlInterval;
            }
        }

        Pair process (const Pair& in, double early, double late) noexcept
        {
            std::array<Pair, 2> walls {};   // [first or later][ear]
            for (std::size_t c = 0; c < 2; ++c)
            {
                sourceLines[c].write (in[c]);
                for (std::size_t i = 0; i < numTaps[c]; ++i)
                {
                    const auto& tap = taps[c][i];
                    const auto x = sourceLines[c].read (tap.delay);
                    walls[tap.later][0] += x * tap.left;
                    walls[tap.later][1] += x * tap.right;
                }
            }

            Pair spread = in;
            for (std::size_t c = 0; c < 2; ++c)
                for (auto& a : diffusers[c])
                    spread[c] = a.process (spread[c]);

            std::array<double, numLines> x {};
            Pair loop {};
            for (std::size_t i = 0; i < numLines; ++i)
            {
                swing[i] += swingStep[i];
                auto y = lines[i].read (lengths[i] - 1.0 + swing[i]);
                y += lowRatio[i] * lowPart[i].process (y);
                const auto dull = highPart[i].process (y);
                y = gain[i] * (dull + highRatio[i] * (y - dull));
                x[i] = y;
                loop[0] += ((leftSigns >> i) & 1u) != 0 ? y : -y;
                loop[1] += ((rightSigns >> i) & 1u) != 0 ? y : -y;
            }
            for (std::size_t step = 1; step < numLines; step *= 2)   // Hadamard matrix: mixes without gain or loss
                for (std::size_t i = 0; i < numLines; i += 2 * step)
                    for (std::size_t j = i; j < i + step; ++j)
                        x[j] = std::exchange (x[j + step], x[j] - x[j + step]) + x[j];
            for (std::size_t i = 0; i < numLines; ++i)
                lines[i].write (0.25 * x[i] + spread[i & 1] * 0.35);

            Pair out {};
            for (std::size_t e = 0; e < 2; ++e)
            {
                auto y = early * (wallLoss[e][0].process (walls[0][e]) + wallLoss[e][1].process (walls[1][e])) + late * level * loop[e];
                for (auto& filter : tone[e])
                    y = filter.process (y);
                out[e] = y;
            }
            return out;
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

        static constexpr double maxReflection = 0.25;   // seconds
        static constexpr unsigned leftSigns = 0x9C5Au, rightSigns = 0x3E94u;
    };

    //==================================================================================================
    struct Channel
    {
        std::array<Filter, 7> speaker;
        double lastDrive = 0.0;

        static double logCosh (double x) noexcept
        {
            const auto a = std::abs (x);
            return a + std::log1p (std::exp (-2.0 * a)) - 0.6931471805599453;
        }
        // tanh with first-order antiderivative anti-aliasing
        double saturate (double x) noexcept
        {
            const auto difference = x - lastDrive;
            const auto y = std::abs (difference) < 1.0e-5 ? std::tanh (0.5 * (x + lastDrive))
                                                          : (logCosh (x) - logCosh (lastDrive)) / difference;
            lastDrive = x;
            return y;
        }
    };

    // Low cut, high cut and three bells, as numbers that can glide: frequencies and q as logarithms.
    using SpeakerValues = std::array<double, 11>;
    static SpeakerValues speakerValues (std::size_t index)
    {
        const auto& s = speakers[index];
        SpeakerValues v { std::log (s.lowCutHz), std::log (s.highCutHz) };
        for (std::size_t b = 0; b < 3; ++b)
        {
            v[2 + 3 * b] = std::log (s.bells[b].hz);
            v[3 + 3 * b] = std::log (s.bells[b].q);
            v[4 + 3 * b] = s.bells[b].db;
        }
        return v;
    }
    static std::array<Coefficients, 7> makeSpeaker (const SpeakerValues& v, double character, double rate)
    {
        const auto bell = [&] (std::size_t b)
        { return Coefficients::bell (std::exp (v[2 + 3 * b]), std::exp (v[3 + 3 * b]), v[4 + 3 * b] * character, rate); };
        const auto low = std::exp (v[0]), high = std::exp (v[1]);
        return { Coefficients::highPass (low, 0.5412, rate), Coefficients::highPass (low, 1.3066, rate), bell (0), bell (1), bell (2),
                 Coefficients::lowPass (high, 0.5412, rate), Coefficients::lowPass (high, 1.3066, rate) };
    }

    std::array<Smoothed*, 10> perSample() noexcept
    {
        return { &mix, &gain, &direct, &early, &late, &width, &speakerMix, &speakerGain, &driveMix, &driveGain };
    }

    void setTargets (const Settings& s) noexcept
    {
        const auto amount = [] (double v) { return std::clamp (v, 0.0, 1.0); };
        mix.target = s.bypassed ? 0.0 : amount (s.mix);
        gain.target = s.bypassed ? 1.0 : std::pow (10.0, s.outputDb / 20.0);
        width.target = amount (s.width);
        driveMix.target = std::min (1.0, amount (s.drive) * 5.0);
        driveGain.target = std::pow (10.0, amount (s.drive) * 24.0 / 20.0);

        wantedRoom = (int) roomIndex (s.room);
        wantedSize = std::clamp (s.size, minSize, maxSize);
        wantedPreDelay = (std::size_t) (std::clamp (s.preDelayMs, 0.0, maxPreDelayMs) * 0.001 * sampleRate);

        // Direct sound and room share the energy. Further away, fewer separate reflections stand out.
        const auto angle = amount (s.distance) * 0.5 * pi;
        const auto share = rooms[(std::size_t) wantedRoom].early * (1.15 - 0.5 * amount (s.distance));
        direct.target = amount (s.distance) >= 1.0 ? 0.0 : std::cos (angle);
        early.target = std::sin (angle) * std::sqrt (share);
        late.target = std::sin (angle) * std::sqrt (1.0 - share);

        wantedDecay = decayTimes (s);
        const auto speaker = speakerIndex (s.speaker);
        speakerMix.target = speaker == 0 ? 0.0 : 1.0;
        characterTarget = amount (s.character);
        if (speaker != 0)
        {
            speakerTarget = speakerValues (speaker);
            speakerGain.target = std::pow (10.0, speakers[speaker].gainDb / 20.0);
        }

        if (std::exchange (snap, false))
        {
            for (auto* p : perSample())
                p->value = p->target;
            speakerNow = speakerTarget;
            characterNow = characterTarget;
            decayNow = wantedDecay;
            preOld = preNew = wantedPreDelay;
            spaces[current].setGeometry (wantedRoom, wantedSize);
            spaces[current].setDecay (decayNow);
            speakerChanged = true;
        }
    }

    void updateControls() noexcept
    {
        // Loudspeaker: glides from one to the next, but does not glide in from an old one.
        if (speakerMix.value < 1.0e-4)
        {
            speakerChanged = speakerChanged || speakerNow != speakerTarget;
            speakerNow = speakerTarget;
        }
        speakerChanged = approach (characterNow, characterTarget) || speakerChanged;
        for (std::size_t i = 0; i < speakerNow.size(); ++i)
            speakerChanged = approach (speakerNow[i], speakerTarget[i]) || speakerChanged;
        if (std::exchange (speakerChanged, false))
        {
            const auto made = makeSpeaker (speakerNow, characterNow, sampleRate);
            for (auto& channel : channels)
                for (std::size_t i = 0; i < made.size(); ++i)
                    channel.speaker[i].c = made[i];
        }

        // Another room or size: the other space starts empty and fades in, the old one fades out.
        auto& now = spaces[current];
        if (now.room != wantedRoom || std::abs (now.size - wantedSize) > 1.0e-9)
        {
            auto& next = spaces[1 - current];
            if (asleep)
            {
                now.setGeometry (wantedRoom, wantedSize);
                decayNow = wantedDecay;
                now.setDecay (decayNow);
            }
            else if (fade >= 1.0 && next.isTidy())
            {
                next.resetFilters();
                next.setGeometry (wantedRoom, wantedSize);
                decayNow = wantedDecay;
                next.setDecay (decayNow);
                current = 1 - current;
                fade = 0.0;
            }
        }
        else
        {
            auto changed = approach (decayNow.low, wantedDecay.low);
            changed = approach (decayNow.mid, wantedDecay.mid) || changed;
            changed = approach (decayNow.high, wantedDecay.high) || changed;
            if (changed)
                now.setDecay (decayNow);
        }
        spaces[current].updateSwing();
        if (fade < 1.0)
            spaces[1 - current].updateSwing();

        if (preFade >= 1.0 && preNew != wantedPreDelay)
        {
            preOld = std::exchange (preNew, wantedPreDelay);
            preFade = 0.0;
        }
    }

    bool approach (double& value, double target) const noexcept
    {
        const auto difference = target - value;
        if (std::abs (difference) < 1.0e-12)
            return false;
        value = std::abs (difference) < 1.0e-5 ? target : value + controlCoefficient * difference;
        return true;
    }

    Pair processRoom (const Pair& source, double earlyNow, double lateNow) noexcept
    {
        preLine[0].write (source[0]);
        preLine[1].write (source[1]);
        Pair in { preLine[0].read (preNew), preLine[1].read (preNew) };
        if (preFade < 1.0)
        {
            preFade += 1.0 / (0.03 * sampleRate);
            const auto f = std::min (preFade, 1.0);
            for (std::size_t c = 0; c < 2; ++c)
                in[c] = preLine[c].read (preOld) + f * (in[c] - preLine[c].read (preOld));
        }

        spaces[current].markUsed();
        if (fade >= 1.0)
        {
            spaces[1 - current].tidy();
            return spaces[current].process (in, earlyNow, lateNow);
        }

        fade += 1.0 / (0.2 * sampleRate);
        const auto f = std::min (fade, 1.0);
        const auto entrance = std::min (1.0, f * 10.0);   // the new room gets the sound within 20 ms
        spaces[1 - current].markUsed();
        const auto fresh = spaces[current].process ({ in[0] * entrance, in[1] * entrance }, earlyNow, lateNow);
        const auto old = spaces[1 - current].process ({ in[0] * (1.0 - entrance), in[1] * (1.0 - entrance) }, earlyNow, lateNow);
        return { fresh[0] + (1.0 - f) * old[0], fresh[1] + (1.0 - f) * old[1] };
    }

    void fallAsleep() noexcept
    {
        asleep = true;
        quietSamples = 0;
        fade = 1.0;
        for (auto& space : spaces)
            space.resetFilters();
        for (auto& line : preLine)
            std::fill (line.data.begin(), line.data.end(), 0.0f);
        for (auto& channel : channels)
        {
            channel.lastDrive = 0.0;
            for (auto& filter : channel.speaker)
                filter.reset();
        }
    }

    struct PreLine : std::array<Line, 2>
    {
        void resize (std::size_t n) { for (auto& l : *this) l.resize (n); }
    };

    double sampleRate = 48000.0, controlCoefficient = 1.0;
    int controlCounter = 0, quietSamples = 0, quietLimit = 0;
    bool snap = true, asleep = true, speakerChanged = true;

    Smoothed mix, gain, direct, early, late, width, speakerMix, speakerGain, driveMix, driveGain;
    std::array<Channel, 2> channels;
    SpeakerValues speakerNow {}, speakerTarget {};
    double characterNow = 1.0, characterTarget = 1.0;

    PreLine preLine;
    std::size_t preOld = 0, preNew = 0, wantedPreDelay = 0;
    double preFade = 1.0;

    std::array<Space, 2> spaces;
    std::size_t current = 0;
    double fade = 1.0;                       // of the current space, while the other one dies out
    int wantedRoom = 0;
    double wantedSize = 1.0;
    DecayTimes wantedDecay { 1.0, 1.0, 1.0 }, decayNow { 1.0, 1.0, 1.0 };
};
