// SPDX-License-Identifier: GPL-3.0-only
// A tape recorder for a whole track. Plain C++, no JUCE, so the tests can run it on its own.
//
//   input > 4x oversampling > emphasis > saturation > de-emphasis > heads > wow and flutter > back to 1x > + hiss > mix > output
//
// The pitch movement follows the position in the project instead of a clock of its own. Tracks with the same settings
// therefore move together, as on one multitrack machine, and every bounce of a project sounds the same.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

class TapeMachine
{
public:
    // Estimates for a well-kept studio machine at each tape speed; none is a copy of a real one.
    struct Speed
    {
        const char* name;
        double lowHz, bumpHz, bumpDb, highHz;   // low cut, bass bump and treble loss of the heads
        double emphasis;                        // how much sooner treble saturates than bass
        double wowHz, flutterHz;
        double hissDb;                          // relative to 15 ips
    };
    static constexpr std::array<Speed, 3> speeds { {
        { "7.5 ips (19 cm/s)", 20.0,  45.0, 2.4, 14000.0, 3.0, 0.50,  6.3,  3.0 },
        { "15 ips (38 cm/s)",  22.0,  65.0, 2.0, 22000.0, 2.0, 0.75,  9.5,  0.0 },
        { "30 ips (76 cm/s)",  32.0, 115.0, 1.3, 40000.0, 1.5, 1.10, 14.0, -2.0 },
    } };

    struct Settings
    {
        int speed = 1;
        double drive = 0.35, valve = 0.25, hiss = 0.0;   // 0 to 1
        double warmth = 1.0;                             // 0 to 2
        double wowPercent = 0.0, flutterPercent = 0.0;   // largest pitch deviation
        double mix = 1.0;                                // 0 to 1
        double outputDb = 0.0;
        bool bypassed = false;                           // true fades to the delayed input
    };

    static constexpr double maxWowPercent = 0.5, maxFlutterPercent = 0.3;
    static constexpr double zeroVu = 0.35;   // peak level on tape with 1 % third harmonic

    // Hiss sounds for this long after the last sound, then fades. After that the output is exactly zero.
    static constexpr double hissHoldSeconds = 2.0;
    static double tailSeconds (const Settings& s) { return s.hiss > 0.0 ? hissHoldSeconds + 2.0 : 1.0; }

    void prepare (double newSampleRate, std::uint32_t seed = 1)
    {
        sampleRate = newSampleRate;
        factor = sampleRate < 50000.0 ? 4 : sampleRate < 100000.0 ? 2 : 1;
        fastRate = sampleRate * factor;
        filterDelay = factor > 1 ? tapsPerPhase : 0;
        transportDelay = (int) std::ceil (sampleRate * 0.003);

        makeFilter();
        lineMask = powerOfTwo ((std::size_t) (2 * transportDelay * factor + 8)) - 1;
        dryMask = powerOfTwo ((std::size_t) latencySamples() + 1) - 1;
        for (auto& channel : channels)
        {
            channel.line.assign (lineMask + 1, 0.0);
            channel.dry.assign (dryMask + 1, 0.0f);
            channel.up.assign ((std::size_t) tapsPerPhase * 2 + 2, 0.0f);
            channel.down.assign (kernel.size() * 2, 0.0f);
        }
        random = seed != 0 ? seed : 1;
        const auto smoothing = [this] (double seconds) { return 1.0 - std::exp (-1.0 / (seconds * sampleRate)); };
        for (auto* s : { &mix, &gain, &driveGain, &makeUp, &bias, &hiss })
            s->coefficient = smoothing (0.02);
        gateOpen = smoothing (0.03);
        gateClose = smoothing (0.2);
        controlCoefficient = 1.0 - std::exp (-controlInterval / (0.03 * sampleRate));
        correctionDecay = std::exp (-controlInterval / (0.5 * sampleRate));
        meterCoefficient = smoothing (0.12);
        clock = 0.0;
        silence();
    }

    int latencySamples() const noexcept { return filterDelay + transportDelay; }

    // Drops everything that still sounds, for a host that stops or jumps.
    void silence() noexcept
    {
        clear();
        idle = true;
        quietSamples = 1.0e12;
    }

    void moveTo (double positionInSamples) noexcept
    {
        if (std::abs (positionInSamples - clock) > 1.5)
            jumped = true;
        clock = positionInSamples;
    }

    // Processes one or two channels in place.
    void process (float* const* audio, int numChannels, int numSamples, const Settings& settings) noexcept
    {
        setTargets (settings);
        const auto active = (std::size_t) std::min (numChannels, 2);
        const auto holdSamples = hissHoldSeconds * sampleRate;
        // The last sound still has to travel through the plug-in before it can stop.
        const auto idleAfter = tailSeconds (settings) * sampleRate - 1.0;

        for (int i = 0; i < numSamples; ++i, clock += 1.0)
        {
            std::array<double, 2> in {};
            auto loudest = 0.0;
            for (std::size_t c = 0; c < active; ++c)
            {
                const auto x = (double) audio[c][i];
                in[c] = std::isfinite (x) ? std::clamp (x, -100.0, 100.0) : 0.0;   // one bad sample must not stay in the filters
                loudest = std::max (loudest, std::abs (in[c]));
            }
            quietSamples = loudest > 1.0e-6 ? 0.0 : quietSamples + 1.0;
            if (quietSamples > idleAfter)
            {
                if (! std::exchange (idle, true))
                    clear();
                for (std::size_t c = 0; c < active; ++c)
                    audio[c][i] = 0.0f;
                continue;
            }
            idle = false;

            if (controlCounter == 0)
                updateControls();
            controlCounter = (controlCounter + 1) % controlInterval;

            const auto driveNow = driveGain.next(), makeUpNow = makeUp.next(), biasNow = bias.next();
            const auto shift = std::tanh (biasNow), level = makeUpNow / (1.0 - shift * shift);
            const auto mixNow = mix.next(), gainNow = gain.next();
            const auto open = quietSamples < holdSamples;
            gate += (open ? gateOpen : gateClose) * ((open ? 1.0 : 0.0) - gate);
            const auto hissNow = hiss.next() * gate;
            const auto delayStart = delay;
            delay += delayStep;

            for (std::size_t c = 0; c < active; ++c)
            {
                auto& channel = channels[c];
                channel.pushInput ((float) in[c]);
                auto wet = 0.0;
                for (int k = 0; k < factor; ++k)
                {
                    auto x = factor > 1 ? (double) channel.upsample (phases[(std::size_t) k]) : in[c];
                    x = channel.emphasis.process (x, emphasis);
                    x = (std::tanh (x * driveNow + biasNow) - shift) * level;
                    x = channel.deEmphasis.process (x, deEmphasis);
                    x -= channel.direct.lowPass (x, directCoefficient);          // tape cannot hold a constant voltage
                    x -= lossAmount * channel.low.lowPass (x, lowCoefficient);
                    x = channel.bump.process (x, bump);
                    x += lossAmount * (channel.high.process (x, treble) - x);

                    const auto at = (linePosition + (std::size_t) k) & lineMask;
                    channel.line[at] = x;
                    const auto played = read (channel.line, at, (delayStart + delayStep * k / factor) * factor);
                    if (factor > 1)
                    {
                        channel.pushFast ((float) played, kernel.size());
                        if (k == 0)
                            wet = channel.downsample (kernel);
                    }
                    else
                        wet = played;
                }

                wet += hissNow * channel.nextHiss (random, hissLow, hissHigh);
                channel.dry[dryPosition & dryMask] = (float) in[c];
                const auto dry = (double) channel.dry[(dryPosition - (std::size_t) latencySamples()) & dryMask];
                audio[c][i] = (float) (gainNow * (dry + mixNow * (wet - dry)));

                const auto onTape = in[c] * driveNow;
                channel.power += meterCoefficient * (onTape * onTape - channel.power);
            }
            linePosition += (std::size_t) factor;
            ++dryPosition;
        }
    }

    // Level on tape, for the meter. A sine wave with 1 % third harmonic reads 0 VU.
    double meterDb (int channel) const noexcept
    {
        return 10.0 * std::log10 (std::max (channels[(std::size_t) channel].power * 2.0 / (zeroVu * zeroVu), 1.0e-9));
    }
    bool isIdle() const noexcept { return idle; }

    // Pitch deviation is the slope of this, so a deviation d at frequency f needs a swing of d / (2 pi f) seconds.
    static double transportSeconds (double seconds, const Speed& s, double wow, double flutter) noexcept
    {
        const auto swing = [seconds] (double hz, double share, double start)
            { return share * std::sin (2.0 * pi * (hz * seconds + start)) / (2.0 * pi * hz); };
        return wow * (swing (s.wowHz, 0.60, 0.10) + swing (s.wowHz * 0.381966, 0.25, 0.43) + swing (s.wowHz * 1.618034, 0.15, 0.71))
             + flutter * (swing (s.flutterHz, 0.50, 0.27) + swing (s.flutterHz * 1.732051, 0.30, 0.64) + swing (s.flutterHz * 2.645751, 0.20, 0.05));
    }

private:
    static constexpr double pi = 3.14159265358979323846;
    static constexpr int controlInterval = 16;
    static constexpr int tapsPerPhase = 48;

    static std::size_t powerOfTwo (std::size_t atLeast)
    {
        std::size_t size = 1;
        while (size < atLeast)
            size *= 2;
        return size;
    }

    struct Smoothed
    {
        double value = 0.0, target = 0.0, coefficient = 1.0;
        double next() noexcept { return value += coefficient * (target - value); }
    };

    // First-order low-pass and shelf (trapezoidal). The state is the bass itself, so moving settings do not click.
    struct Shelf { double feed = 0.0, treble = 1.0; };   // bass keeps its level, treble is multiplied

    double warped (double hz) const noexcept { return std::tan (pi * std::min (hz, fastRate * 0.45) / fastRate); }
    static double feedOf (double g) noexcept { return g / (1.0 + g); }

    struct FirstOrderFilter
    {
        double state = 0.0;
        double process (double x, const Shelf& c) noexcept
        {
            const auto step = (x - state) * c.feed, bass = state + step;
            state = bass + step;
            return bass + c.treble * (x - bass);
        }
        double lowPass (double x, double coefficient) noexcept { return state += coefficient * (x - state); }
    };

    // Bell filter (Andrew Simper's trapezoidal form), stable while its settings move.
    struct Bell { double a1 = 1.0, a2 = 0.0, a3 = 0.0, band = 0.0; };
    static Bell bell (double hz, double q, double decibels, double rate)
    {
        const auto a = std::pow (10.0, decibels / 40.0);
        const auto g = std::tan (pi * hz / rate), k = 1.0 / (q * a);
        const auto a1 = 1.0 / (1.0 + g * (g + k));
        return { a1, g * a1, g * g * a1, k * (a * a - 1.0) };
    }
    struct BellFilter
    {
        double s1 = 0.0, s2 = 0.0;
        double process (double x, const Bell& c) noexcept
        {
            const auto v3 = x - s2;
            const auto v1 = c.a1 * s1 + c.a2 * v3, v2 = s2 + c.a2 * s1 + c.a3 * v3;
            s1 = 2.0 * v1 - s1;
            s2 = 2.0 * v2 - s2;
            return x + c.band * v1;
        }
    };

    // Eight sums side by side, which the compiler can turn into vector instructions.
    static float dot (const float* a, const float* b, std::size_t length) noexcept
    {
        std::array<float, 8> sums {};
        std::size_t i = 0;
        for (; i + 8 <= length; i += 8)
            for (std::size_t j = 0; j < 8; ++j)
                sums[j] += a[i + j] * b[i + j];
        auto total = 0.0f;
        for (; i < length; ++i)
            total += a[i] * b[i];
        for (const auto s : sums)
            total += s;
        return total;
    }

    struct Channel
    {
        FirstOrderFilter emphasis, deEmphasis, direct, low, high, hissHighPass, hissLowPass;
        BellFilter bump;
        std::vector<double> line;
        std::vector<float> dry;
        std::vector<float> up, down;   // written twice, so that the newest samples always lie in one piece, newest first
        std::size_t upStart = 0, downStart = 0;
        double power = 0.0;

        void pushInput (float x) noexcept
        {
            const auto size = up.size() / 2;
            upStart = upStart == 0 ? size - 1 : upStart - 1;
            up[upStart] = up[upStart + size] = x;
        }
        float upsample (const std::vector<float>& phase) const noexcept { return dot (up.data() + upStart, phase.data(), phase.size()); }
        void pushFast (float x, std::size_t size) noexcept
        {
            downStart = downStart == 0 ? size - 1 : downStart - 1;
            down[downStart] = down[downStart + size] = x;
        }
        float downsample (const std::vector<float>& taps) const noexcept { return dot (down.data() + downStart, taps.data(), taps.size()); }

        double nextHiss (std::uint32_t& state, double lowCoefficient, double highCoefficient) noexcept
        {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            auto x = state * (2.0 / 4294967296.0) - 1.0;
            x -= hissHighPass.lowPass (x, lowCoefficient);
            return hissLowPass.lowPass (x, highCoefficient);
        }
        void clear() noexcept
        {
            for (auto* f : { &emphasis, &deEmphasis, &direct, &low, &high, &hissHighPass, &hissLowPass })
                f->state = 0.0;
            bump = {};
            std::fill (line.begin(), line.end(), 0.0);
            for (auto* v : { &dry, &up, &down })
                std::fill (v->begin(), v->end(), 0.0f);
            power = 0.0;
        }
    };

    void makeFilter()
    {
        // Windowed sinc (Kaiser, about 80 dB) that cuts at half the sample rate. Up and down together delay by tapsPerPhase.
        kernel.assign ((std::size_t) (factor * tapsPerPhase + 1), 0.0f);
        const auto bessel = [] (double x)
        {
            auto sum = 1.0, term = 1.0;
            for (int n = 1; n < 40; ++n)
                sum += term *= (x / (2.0 * n)) * (x / (2.0 * n));
            return sum;
        };
        const auto centre = factor * tapsPerPhase / 2;
        std::vector<double> taps (kernel.size());
        auto sum = 0.0;
        for (std::size_t n = 0; n < taps.size(); ++n)
        {
            const auto t = (double) ((int) n - centre), u = t / centre;
            const auto x = pi * 0.96 * t / factor;
            taps[n] = ((int) n == centre ? 1.0 : std::sin (x) / x) * bessel (7.9 * std::sqrt (std::max (0.0, 1.0 - u * u)));
            sum += taps[n];
        }
        for (std::size_t n = 0; n < taps.size(); ++n)
            kernel[n] = (float) (taps[n] / sum);

        phases.assign ((std::size_t) factor, std::vector<float> ((std::size_t) tapsPerPhase + 1, 0.0f));
        for (std::size_t n = 0; n < taps.size(); ++n)
            phases[n % (std::size_t) factor][n / (std::size_t) factor] = (float) (taps[n] / sum * factor);
    }

    void clear() noexcept
    {
        for (auto& channel : channels)
            channel.clear();
        controlCounter = 0;
        gate = 0.0;
        snap = true;
    }

    void setTargets (const Settings& s) noexcept
    {
        const auto amount = [] (double v) { return std::clamp (v, 0.0, 1.0); };
        const auto speedNow = std::clamp (s.speed, 0, (int) speeds.size() - 1);
        jumped = jumped || speedNow != speed;   // another speed has other wow rates, so the movement needs the same catch-up
        speed = speedNow;
        const auto& machine = speeds[(std::size_t) speed];

        mix.target = s.bypassed ? 0.0 : amount (s.mix);
        gain.target = s.bypassed ? 1.0 : std::pow (10.0, s.outputDb / 20.0);
        driveGain.target = std::pow (10.0, (-12.0 + 30.0 * amount (s.drive)) / 20.0);
        // Keeps the loudness of music at about -18 dBFS the same, however hard it is driven.
        const auto typical = driveGain.target * 0.125;
        makeUp.target = std::sqrt (1.0 + 1.5 * typical * typical) / driveGain.target;
        bias.target = 0.3 * amount (s.valve);
        // White noise in the filters below is about 16 dB quieter than its peak. At 100 % the hiss is at -50 dBFS.
        hiss.target = s.bypassed ? 0.0 : amount (s.hiss) * amount (s.hiss) * hissScale (machine);

        const auto warmth = std::clamp (s.warmth, 0.0, 2.0);
        toneTarget = { std::log (machine.lowHz), std::log (machine.bumpHz), machine.bumpDb * warmth,
                       std::log (machine.highHz / std::max (1.0, warmth)), std::log (machine.emphasis), std::min (1.0, warmth),
                       std::clamp (s.wowPercent, 0.0, maxWowPercent) * 0.01, std::clamp (s.flutterPercent, 0.0, maxFlutterPercent) * 0.01 };
    }

    double hissScale (const Speed& machine) noexcept
    {
        hissLow = 1.0 - std::exp (-2.0 * pi * 400.0 / sampleRate);
        hissHigh = 1.0 - std::exp (-2.0 * pi * 7000.0 / sampleRate);
        // Power of white noise (1/3) through the one-pole low-pass; the high-pass takes a few percent more.
        const auto rms = std::sqrt (hissHigh / (2.0 - hissHigh) / 3.0) * 0.96;
        return std::pow (10.0, (-50.0 + machine.hissDb) / 20.0) / rms;
    }

    void updateControls() noexcept
    {
        const auto starting = std::exchange (snap, false);
        if (starting)
        {
            for (auto* p : { &mix, &gain, &driveGain, &makeUp, &bias, &hiss })
                p->value = p->target;
            tone = toneTarget;
        }
        for (std::size_t i = 0; i < tone.size(); ++i)
            tone[i] += controlCoefficient * (toneTarget[i] - tone[i]);

        const auto onePole = [this] (double hz) { return 1.0 - std::exp (-2.0 * pi * hz / fastRate); };
        directCoefficient = onePole (4.0);
        lowCoefficient = onePole (std::exp (tone[0]));
        bump = bell (std::exp (tone[1]), 0.8, tone[2], fastRate);
        treble = { feedOf (warped (std::exp (tone[3]))), 0.0 };
        const auto zero = warped (3000.0), pole = warped (3000.0 * std::exp (tone[4]));
        emphasis = { feedOf (pole), pole / zero };
        deEmphasis = { feedOf (zero), zero / pole };   // the exact opposite
        lossAmount = tone[5];

        // The delay moves in straight lines of 16 samples. After a jump in the project it glides to the new place.
        const auto offset = [this] (double at)
            { return sampleRate * transportSeconds (at / sampleRate, speeds[(std::size_t) speed], tone[6], tone[7]); };
        if (starting)
            delay = transportDelay + offset (clock), correction = 0.0;
        else if (jumped)
            correction = delay - transportDelay - offset (clock);
        jumped = false;
        correction *= correctionDecay;
        const auto next = std::clamp (transportDelay + offset (clock + controlInterval) + correction, 4.0, 2.0 * transportDelay - 1.0);
        delayStep = (next - delay) / controlInterval;
    }

    // Cubic interpolation. The line runs at four times the sample rate, so this costs no treble.
    double read (const std::vector<double>& line, std::size_t newest, double samples) const noexcept
    {
        const auto whole = (std::size_t) samples;
        const auto t = samples - (double) whole;
        const auto at = [&] (std::size_t d) { return line[(newest - d) & lineMask]; };
        const auto y0 = at (whole - 1), y1 = at (whole), y2 = at (whole + 1), y3 = at (whole + 2);
        const auto c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }

    double sampleRate = 48000.0, fastRate = 192000.0;
    int factor = 4, filterDelay = 0, transportDelay = 0, controlCounter = 0, speed = 1;
    std::vector<float> kernel;
    std::vector<std::vector<float>> phases;
    std::size_t lineMask = 0, dryMask = 0, linePosition = 0, dryPosition = 0;
    std::array<Channel, 2> channels;

    Smoothed mix, gain, driveGain, makeUp, bias, hiss;
    std::array<double, 8> tone {}, toneTarget {};
    double controlCoefficient = 1.0, directCoefficient = 0.0, lowCoefficient = 0.0, lossAmount = 1.0;
    Shelf emphasis, deEmphasis, treble;
    Bell bump;
    double hissLow = 0.0, hissHigh = 1.0, meterCoefficient = 1.0;

    double clock = 0.0, delay = 0.0, delayStep = 0.0, correction = 0.0, correctionDecay = 0.0;
    double gate = 0.0, gateOpen = 1.0, gateClose = 1.0, quietSamples = 0.0;
    bool jumped = false, snap = true, idle = true;
    std::uint32_t random = 1;
};
