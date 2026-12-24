// SPDX-License-Identifier: GPL-3.0-only
// A tape loop that wears out. Plain C++, no JUCE, so the tests can run it on its own.
//
//   input > drive > + > tape, one loop long > wobble > dulling > dropouts > drive > + hiss > output
//                   ^                                                                    |
//                   +----------------------------- repeats ------------------------------+
//
// The wear sits inside the circle, so every pass adds to what the passes before it did.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

class TapeEngine
{
public:
    struct Settings
    {
        double loopSeconds = 4.0;
        double repeats = 12.0;          // passes until the sound has dropped by 60 dB, without wear
        double endsAfterSeconds = 45.0; // silent this long after the last input
        double dulling = 0.0, dropouts = 0.0, wobble = 0.0, hiss = 0.0, drive = 0.0;   // 0 to 1, per pass
        double mix = 0.5;               // 0 only input, 0.5 both at full level, 1 only tape
        double outputDb = 0.0;
        bool recording = true;          // false leaves the input off the tape
        bool playing = false;           // the host's transport
        bool bypassed = false;
        std::uint32_t seed = 1;         // decides where the dropouts are
    };

    static constexpr double minLoopSeconds = 0.2, maxLoopSeconds = 60.0;
    static constexpr double soundThreshold = 1.0e-4;   // -80 dB, what counts as input
    static constexpr double stoppedThreshold = 1.0e-3; // -60 dB, the same while the host stands still
    static constexpr double quietSeconds = 1.0;        // after Stop, the input has to be quiet this long first
    static constexpr double stopFadeSeconds = 2.0;
    static constexpr int numCells = 180;               // the display divides the tape in this many parts

    void prepare (double newSampleRate, std::uint32_t noiseSeed = 1)
    {
        sampleRate = newSampleRate;
        size = (int) std::ceil (sampleRate * (maxLoopSeconds + 0.1));
        for (auto& channel : channels)
        {
            channel = {};
            channel.tape.assign ((std::size_t) size, 0.0f);
        }
        random.state = noiseSeed != 0 ? noiseSeed : 1;
        writePosition = 0;
        position = 0.0;
        wowPhase = flutterPhase = driftPhase = flutterNoise = 0.0;
        drift = {};
        crossfade = 1.0;
        fresh = 0;
        ringing = ringing || wasPlaying;   // a host may prepare again at Stop, while an instrument still sounds
        ringingQuiet = 0;
        cutting = stopping = wasPlaying = false;
        eraseTape (0);

        const auto over = [this] (double seconds) { return 1.0 - std::exp (-1.0 / (seconds * sampleRate)); };
        for (auto* s : all())
            s->coefficient = over (0.02);
        hissOn.coefficient = over (0.15);
        flutterCoefficient = 1.0 - std::exp (-2.0 * pi * 12.0 / sampleRate);
        hissLow = onePole (8000.0);
        hissHigh = onePole (300.0);
        snap = true;
    }

    // May be called from any thread; the tape is empty a few milliseconds later.
    void requestErase() noexcept { eraseRequested = true; }

    // Processes one or two channels in place.
    void process (float* const* audio, int numChannels, int numSamples, const Settings& settings) noexcept
    {
        const auto active = std::min (numChannels, 2);
        setTargets (settings);
        followTransport (settings.playing);
        if (eraseRequested.exchange (false))
            startCut();

        for (int i = 0; i < numSamples; ++i)
        {
            std::array<double, 2> in {};
            auto loudest = 0.0;
            for (int c = 0; c < active; ++c)
            {
                const auto x = audio[c][i];
                in[(std::size_t) c] = std::isfinite (x) ? (double) x : 0.0;   // one bad sample must not stay on the tape
                loudest = std::max (loudest, std::abs (in[(std::size_t) c]));
            }
            const auto alive = nextLife (isNewSound (loudest));

            const auto wobbling = nextWobble();
            const auto fade = nextCrossfade();
            const auto dullNow = dull.next(), dullMixNow = dullMix.next(), repeatNow = cutting ? 0.0 : feedback.next();
            const auto driveMixNow = driveMix.next(), driveGainNow = driveGain.next(), ceiling = 1.0 / driveGainNow;
            const auto makeup = std::sqrt (driveGainNow);
            const auto recordNow = recording.next() * (stopping ? alive : ringing ? 0.0 : 1.0);
            const auto dryNow = dry.next(), wetNow = wet.next() * alive * alive;
            const auto hissNow = hiss.next() * hissOn.next();

            position += 1.0;
            if (position >= loop)
                position -= loop;
            const auto cell = position / cellLength;
            const auto cellIndex = (int) cell;

            for (int c = 0; c < active; ++c)
            {
                auto& channel = channels[(std::size_t) c];
                auto x = read (channel, loop + wobbling);
                if (fade < 1.0)
                    x = fade * x + (1.0 - fade) * read (channel, previousLoop + wobbling);

                channel.lowPass += dullNow * (x - channel.lowPass);
                channel.rumble += rumbleCoefficient * (channel.lowPass - channel.rumble);
                x += dullMixNow * (channel.lowPass - channel.rumble - x);
                x *= dropoutGain (cell, cellIndex, c);
                x += driveMixNow * (channel.repeatDrive.process (x * driveGainNow * 0.7) * ceiling / 0.7 - x);
                x += hissNow * nextHiss (channel);

                const auto dirty = channel.inputDrive.process (in[(std::size_t) c] * driveGainNow) * ceiling * makeup;
                const auto recorded = recordNow * (in[(std::size_t) c] + driveMixNow * (dirty - in[(std::size_t) c]));
                const auto written = limit (recorded + repeatNow * x);
                channel.tape[(std::size_t) writePosition] = (float) written;
                cellPeak = std::max (cellPeak, std::abs (written));

                audio[c][i] = (float) (dryNow * in[(std::size_t) c] + wetNow * x);
            }

            if (++writePosition == size)
                writePosition = 0;
            valid = std::min (valid + 1, size);
            fresh = std::min (fresh + 1, size);
            updateDisplay();
        }
    }

    // For the display: the level of a part of the tape, and how far the loop has turned (0 to 1).
    float cellLevel (int index) const noexcept { return cells[(std::size_t) index].load (std::memory_order_relaxed); }
    float turn() const noexcept { return shownTurn.load (std::memory_order_relaxed); }

    static double feedbackFor (double repeats) noexcept { return std::pow (10.0, -3.0 / std::max (repeats, 1.0)); }

    // Seconds from the last input until the tape falls silent. The last part is a fade-out.
    static double fadeSeconds (const Settings& s) noexcept { return std::min (5.0, s.endsAfterSeconds * 0.5); }
    static double tailSeconds (const Settings& s) noexcept
    {
        const auto worn = (std::max (s.repeats, 1.0) + 1.0) * s.loopSeconds + fadeSeconds (s);
        const auto once = s.loopSeconds + fadeSeconds (s);   // a long loop comes round at least once
        return std::max (once, std::min (s.endsAfterSeconds, worn));
    }

private:
    static constexpr double pi = 3.14159265358979323846;

    struct Random
    {
        std::uint32_t state = 1;
        double bipolar() noexcept
        {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            return state * (2.0 / 4294967296.0) - 1.0;
        }
    };

    struct Smoothed
    {
        double value = 0.0, target = 0.0, coefficient = 1.0;
        double next() noexcept
        {
            value += coefficient * (target - value);
            if (std::abs (target - value) < 1.0e-9)
                value = target;   // arrives, so that settings at zero do exactly nothing
            return value;
        }
    };

    struct Saturator   // tanh with first-order antiderivative anti-aliasing
    {
        double last = 0.0;
        static double logCosh (double x) noexcept
        {
            const auto a = std::abs (x);
            return a + std::log1p (std::exp (-2.0 * a)) - 0.6931471805599453;
        }
        double process (double x) noexcept
        {
            const auto difference = x - last;
            const auto y = std::abs (difference) < 1.0e-5 ? std::tanh (0.5 * (x + last))
                                                          : (logCosh (x) - logCosh (last)) / difference;
            last = x;
            return y;
        }
    };

    struct Channel
    {
        std::vector<float> tape;
        double lowPass = 0.0, rumble = 0.0, hissA = 0.0, hissB = 0.0;
        Saturator inputDrive, repeatDrive;
    };

    std::array<Smoothed*, 11> all() noexcept
    {
        return { &dull, &dullMix, &feedback, &driveMix, &driveGain, &recording, &dry, &wet, &hiss, &wobble, &dropouts };
    }

    double onePole (double hz) const noexcept { return 1.0 - std::exp (-2.0 * pi * std::min (hz, sampleRate * 0.45) / sampleRate); }

    void setTargets (const Settings& s) noexcept
    {
        const auto amount = [] (double v) { return std::clamp (v, 0.0, 1.0); };
        const auto d = amount (s.dulling);
        dull.target = onePole (14000.0 * std::pow (900.0 / 14000.0, d));
        dullMix.target = std::min (1.0, d * 20.0);
        rumbleCoefficient = onePole (15.0 + 45.0 * d);
        feedback.target = feedbackFor (s.repeats);
        driveMix.target = std::min (1.0, amount (s.drive) * 10.0);
        driveGain.target = std::pow (10.0, amount (s.drive) * 18.0 / 20.0);
        recording.target = s.recording && ! s.bypassed ? 1.0 : 0.0;
        const auto m = amount (s.mix), gain = std::pow (10.0, s.outputDb / 20.0);
        dry.target = s.bypassed ? 1.0 : gain * std::min (1.0, 2.0 - 2.0 * m);
        wet.target = s.bypassed ? 0.0 : gain * std::min (1.0, 2.0 * m);
        hiss.target = 0.05 * amount (s.hiss) * amount (s.hiss) * std::sqrt (sampleRate / 48000.0);
        wobble.target = amount (s.wobble) * amount (s.wobble);
        dropouts.target = amount (s.dropouts);
        seed = s.seed;

        wantedLoop = std::round (std::clamp (s.loopSeconds, minLoopSeconds, maxLoopSeconds) * sampleRate);
        fadeStart = (std::int64_t) (std::max (0.0, tailSeconds (s) - fadeSeconds (s)) * sampleRate);
        fadeStep = 1.0 / (fadeSeconds (s) * sampleRate);

        if (std::exchange (snap, false))
        {
            for (auto* p : all())
                p->value = p->target;
            setLoop (wantedLoop);
        }
    }

    // ---- when the tape runs and ends

    void eraseTape (int keep) noexcept   // forgets everything but the newest samples
    {
        valid = keep;
        life = 0.0;
        running = keep > 0;
        quiet = 0;
        cutting = stopping = false;
        hissOn.target = 0.0;
        if (keep == 0)
        {
            hissOn.value = 0.0;
            for (auto& channel : channels)
                channel.lowPass = channel.rumble = channel.hissA = channel.hissB = 0.0;
        }
        for (auto& cell : cells)
            cell.store (0.0f, std::memory_order_relaxed);
        cellPeak = 0.0;
    }

    void startCut() noexcept
    {
        cutting = true;
        stopping = false;
        fresh = 0;
        freshSound = false;
    }

    // Stop fades the tape and wipes it, so that the next start does not begin with old sound.
    void followTransport (bool playing) noexcept
    {
        if (playing && ! wasPlaying && stopping)
            startCut();
        if (! playing && wasPlaying)
        {
            stopping = ringing = true;
            ringingQuiet = 0;
        }
        if (playing)
            ringing = false;
        wasPlaying = playing;
    }

    // Many hosts go on processing after Stop. What still rings out then is not new sound: it must not start the
    // tape and its hiss again. After a second of quiet, playing along without the transport works as usual.
    bool isNewSound (double level) noexcept
    {
        const auto sound = level > (wasPlaying ? soundThreshold : stoppedThreshold);
        if (! ringing)
            return sound;
        ringingQuiet = sound ? 0 : ringingQuiet + 1;
        if (ringingQuiet >= (std::int64_t) (quietSeconds * sampleRate))
            ringing = false;
        return false;
    }

    double nextLife (bool sound) noexcept
    {
        if (cutting || stopping)
        {
            freshSound = freshSound || (cutting && sound);
            life -= 1.0 / ((cutting ? 0.005 : stopFadeSeconds) * sampleRate);
            if (life <= 0.0)
                eraseTape (cutting && freshSound ? fresh : 0);
            return std::max (life, 0.0);
        }
        if (sound)
        {
            running = true;
            quiet = 0;
        }
        else if (running)
            ++quiet;

        if (! running)
            return 0.0;
        hissOn.target = 1.0;
        life = quiet > fadeStart ? life - fadeStep : std::min (1.0, life + 1.0 / (0.05 * sampleRate));
        if (life <= 0.0)
            eraseTape (0);
        return life;
    }

    // ---- the tape

    void setLoop (double samples) noexcept
    {
        previousLoop = loop > 0.0 ? loop : samples;
        loop = samples;
        position = std::fmod (position, loop);
        const auto parts = std::max (1.0, std::round (loop / (0.35 * sampleRate)));
        cellLength = loop / parts;
        holeCell = -1;
    }

    double nextCrossfade() noexcept   // from the old to the new loop length
    {
        if (crossfade >= 1.0)
        {
            if (wantedLoop == loop)
                return 1.0;
            setLoop (wantedLoop);
            crossfade = 0.0;
        }
        crossfade = std::min (1.0, crossfade + 1.0 / (0.06 * sampleRate));
        return crossfade;
    }

    double read (const Channel& channel, double delay) const noexcept
    {
        const auto whole = (int) delay;
        const auto t = delay - (double) whole;
        const auto at = [&] (int d)
        {
            if (d > valid)
                return 0.0;
            const auto index = writePosition - d;
            return (double) channel.tape[(std::size_t) (index < 0 ? index + size : index)];
        };
        const auto y1 = at (whole);
        if (t <= 0.0)
            return y1;
        const auto y0 = at (whole - 1), y2 = at (whole + 1), y3 = at (whole + 2);
        const auto c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }

    // Straight up to 0.8, then a bend that never passes 1.6. Keeps a pile of loud layers within bounds.
    static double limit (double x) noexcept
    {
        const auto a = std::abs (x);
        return a <= 0.8 ? x : std::copysign (0.8 + 0.8 * std::tanh ((a - 0.8) / 0.8), x);
    }

    // ---- wear

    // In samples. A pitch deviation of d at frequency f needs a delay that swings d / (2 pi f) seconds.
    double nextWobble() noexcept
    {
        constexpr double wowRate = 0.61, flutterRate = 6.7, maxWow = 0.008, maxFlutter = 0.0018;
        const auto advance = [this] (double& phase, double rate)
        {
            phase += rate / sampleRate;
            if (phase < 1.0)
                return false;
            phase -= 1.0;
            return true;
        };
        advance (wowPhase, wowRate);
        advance (flutterPhase, flutterRate);
        if (advance (driftPhase, 1.0))   // slow drift: a new random target every second
            drift = { drift[1], random.bipolar() };
        const auto curve = driftPhase * driftPhase * (3.0 - 2.0 * driftPhase);
        flutterNoise += flutterCoefficient * (random.bipolar() - flutterNoise);

        const auto amount = wobble.next();
        if (amount == 0.0)
            return 0.0;
        const auto wow = 0.65 * std::sin (2.0 * pi * wowPhase) / (2.0 * pi * wowRate) + 0.35 * (drift[0] + curve * (drift[1] - drift[0])) / 3.0;
        const auto flutter = 0.8 * std::sin (2.0 * pi * flutterPhase) / (2.0 * pi * flutterRate)
                           + 0.004 * std::sqrt (sampleRate / 48000.0) * flutterNoise;
        return amount * sampleRate * (maxWow * wow + maxFlutter * flutter);
    }

    static double hash (std::uint32_t a, std::uint32_t b) noexcept   // 0 to 1, always the same for the same input
    {
        auto h = a * 0x9e3779b1u ^ (b + 0x7f4a7c15u) * 0x85ebca6bu;
        h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12; h *= 0x297a2d39u; h ^= h >> 15;
        return h * (1.0 / 4294967296.0);
    }

    // Spots where the tape has lost its coating. They have a fixed place on the loop, so they get deeper with every pass.
    double dropoutGain (double cell, int index, int channel) noexcept
    {
        const auto amount = channel == 0 ? dropouts.next() : dropouts.value;
        if (amount == 0.0)
            return 1.0;
        if (index != holeCell || seed != holeSeed)
        {
            holeCell = index;
            holeSeed = seed;
            const auto of = [this, index] (std::uint32_t what) { return hash (seed, (std::uint32_t) index * 8u + what); };
            const auto cellSeconds = cellLength / sampleRate;
            holeOrder = of (0);
            holeWidth = std::min (0.45, (0.02 + 0.11 * of (1) * of (1)) / cellSeconds);   // half of it, in cells
            holeCentre = holeWidth + (1.0 - 2.0 * holeWidth) * of (2);
            holeDepth = { 0.3 + 0.7 * of (3), 0.3 + 0.7 * of (4) };
        }
        const auto distance = std::abs (cell - (double) index - holeCentre) / holeWidth;
        const auto present = std::clamp ((0.15 + 0.7 * amount - holeOrder) * 10.0, 0.0, 1.0);   // more holes as the amount goes up
        if (distance >= 1.0 || present == 0.0)
            return 1.0;
        const auto shape = 0.5 + 0.5 * std::cos (pi * distance);
        return 1.0 - 0.7 * amount * present * holeDepth[(std::size_t) channel] * shape;
    }

    double nextHiss (Channel& channel) noexcept
    {
        channel.hissA += hissLow * (random.bipolar() - channel.hissA);
        channel.hissB += hissHigh * (channel.hissA - channel.hissB);
        return channel.hissA - channel.hissB;
    }

    void updateDisplay() noexcept
    {
        const auto cell = std::min (numCells - 1, (int) (position / loop * numCells));
        if (cell == shownCell)
            return;
        cells[(std::size_t) shownCell].store ((float) cellPeak, std::memory_order_relaxed);
        cellPeak = 0.0;
        shownCell = cell;
        shownTurn.store ((float) (position / loop), std::memory_order_relaxed);
    }

    double sampleRate = 48000.0;
    int size = 0, writePosition = 0, valid = 0, fresh = 0;
    double loop = 0.0, previousLoop = 0.0, wantedLoop = 1.0, crossfade = 1.0, position = 0.0, cellLength = 1.0;
    std::array<Channel, 2> channels;

    bool snap = true, running = false, cutting = false, stopping = false, wasPlaying = false, freshSound = false;
    std::atomic<bool> eraseRequested { false };
    double life = 0.0, fadeStep = 0.0;
    bool ringing = false;   // since Stop, the input has not been quiet yet
    std::int64_t quiet = 0, fadeStart = 0, ringingQuiet = 0;

    Smoothed dull, dullMix, feedback, driveMix, driveGain, recording, dry, wet, hiss, wobble, dropouts, hissOn;
    double rumbleCoefficient = 0.0, hissLow = 0.0, hissHigh = 0.0, flutterCoefficient = 0.0;

    Random random;
    double wowPhase = 0.0, flutterPhase = 0.0, driftPhase = 0.0, flutterNoise = 0.0;
    std::array<double, 2> drift {};

    std::uint32_t seed = 1, holeSeed = 0;
    int holeCell = -1;
    double holeOrder = 0.0, holeWidth = 0.1, holeCentre = 0.5;
    std::array<double, 2> holeDepth {};

    std::array<std::atomic<float>, numCells> cells {};
    std::atomic<float> shownTurn { 0.0f };
    double cellPeak = 0.0;
    int shownCell = 0;
};
