// SPDX-License-Identifier: GPL-3.0-only
// The sound of an old record or radio. Plain C++, no JUCE, so the tests can run it on its own.
//
//   input > mono > drive > low cut, horn, high cut > wow and flutter > + noise and crackle > mix > output
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

class ArchiveEngine
{
public:
    enum class Medium { record, radio };

    struct Settings
    {
        Medium medium = Medium::record;
        double lowCutHz = 150.0, highCutHz = 5000.0;
        double horn = 0.0, drive = 0.0;               // 0 to 1
        double noise = 0.0, crackle = 0.0;            // 0 to 1
        double wowPercent = 0.0, flutterPercent = 0.0; // peak pitch deviation
        bool mono = true;
        double mix = 1.0;                             // 0 to 1
        double outputDb = 0.0;
        bool noiseRunning = true;                     // false fades noise and crackle out
        bool bypassed = false;                        // true fades to the delayed input
    };

    static constexpr double recordRevsPerSecond = 78.26 / 60.0;
    static constexpr double maxWowPercent = 1.5, maxFlutterPercent = 0.5;

    void prepare (double newSampleRate, std::uint32_t seed = 1)
    {
        sampleRate = newSampleRate;
        latency = (int) std::ceil (sampleRate * 0.004);
        std::size_t size = 1;
        while (size < (std::size_t) latency * 2 + 8)
            size *= 2;
        for (auto& channel : channels)
        {
            channel = {};
            channel.wetLine.assign (size, 0.0f);
            channel.dryLine.assign (size, 0.0f);
        }
        mask = size - 1;
        writePosition = 0;
        controlCounter = 0;
        random.state = seed != 0 ? seed : 1;
        wowPhase = flutterPhase = platterPhase = humPhase = 0.0;
        drift = {};
        driftPhase = 0.0;
        flutterNoise = rumble = 0.0;
        burst = burstDecay = 0.0;
        for (auto& scratch : scratches)
            scratch = { random.unipolar(), 0.4 + 0.6 * random.unipolar() };

        const auto fast = 1.0 - std::exp (-1.0 / (0.02 * sampleRate));
        const auto slow = 1.0 - std::exp (-1.0 / (0.15 * sampleRate));
        for (auto* s : { &mono, &mix, &gain, &medium, &noise, &crackle, &wow, &flutter, &driveMix, &driveGain })
            s->coefficient = fast;
        running.coefficient = slow;
        controlCoefficient = 1.0 - std::exp (-controlInterval / (0.03 * sampleRate));
        flutterNoiseCoefficient = 1.0 - std::exp (-2.0 * pi * 12.0 / sampleRate);
        rumbleCoefficient = 1.0 - std::exp (-2.0 * pi * 35.0 / sampleRate);
        snap = true;
    }

    int latencySamples() const noexcept { return latency; }

    // Processes one or two channels in place.
    void process (float* const* audio, int numChannels, int numSamples, const Settings& settings) noexcept
    {
        setTargets (settings);
        const auto active = std::min (numChannels, 2);

        for (int i = 0; i < numSamples; ++i)
        {
            if (controlCounter == 0)
                updateFilters();
            controlCounter = (controlCounter + 1) % controlInterval;

            std::array<double, 2> in {};
            for (int c = 0; c < active; ++c)
            {
                const auto x = audio[c][i];
                in[(std::size_t) c] = std::isfinite (x) ? (double) x : 0.0;   // one bad sample must not stay in the filters
            }

            const auto monoNow = active == 2 ? mono.next() : 1.0;
            const auto middle = active == 2 ? 0.5 * (in[0] + in[1]) : in[0];
            const auto delay = nextDelay();
            const auto dirt = nextDirt (monoNow);
            const auto mixNow = mix.next(), gainNow = gain.next();
            const auto driveMixNow = driveMix.next(), driveGainNow = driveGain.next();
            const auto driveTrim = std::pow (driveGainNow, -0.6);

            for (int c = 0; c < active; ++c)
            {
                auto& channel = channels[(std::size_t) c];
                auto x = in[(std::size_t) c] + monoNow * (middle - in[(std::size_t) c]);

                x += driveMixNow * (channel.saturate (x * driveGainNow) * driveTrim - x);
                for (auto& filter : channel.tone)
                    x = filter.process (x);

                channel.wetLine[writePosition] = (float) x;
                channel.dryLine[writePosition] = (float) in[(std::size_t) c];

                const auto wet = read (channel.wetLine, delay) + dirt[(std::size_t) c];
                const auto dry = (double) channel.dryLine[(writePosition - (std::size_t) latency) & mask];
                audio[c][i] = (float) (gainNow * (dry + mixNow * (wet - dry)));
            }
            writePosition = (writePosition + 1) & mask;
        }
    }

    // Gain of the low cut, horn and high cut at one frequency, for the display.
    static double toneDecibels (const Settings& settings, double frequency, double rate = 48000.0)
    {
        double magnitude = 1.0;
        for (const auto& c : makeTone (settings.lowCutHz, settings.highCutHz, settings.horn, rate))
            magnitude *= c.magnitude (frequency, rate);
        return 20.0 * std::log10 (std::max (magnitude, 1.0e-9));
    }

private:
    static constexpr double pi = 3.14159265358979323846;
    static constexpr int controlInterval = 16;

    struct Random
    {
        std::uint32_t state = 1;
        std::uint32_t next() noexcept
        {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            return state;
        }
        double unipolar() noexcept { return next() * (1.0 / 4294967296.0); }
        double bipolar() noexcept  { return unipolar() * 2.0 - 1.0; }
    };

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
        static Coefficients bandPass (double f, double q, double rate) { auto c = make (f, q, rate); c.direct = 0; c.band = c.k; return c; }
        static Coefficients bell (double f, double q, double decibels, double rate)
        {
            const auto a = std::pow (10.0, decibels / 40.0);
            auto c = make (f, q * a, rate);
            c.band = c.k * (a * a - 1.0);
            return c;
        }
        double magnitude (double frequency, double rate) const
        {
            // s = j * w, with w relative to the filter's own frequency after the bilinear transform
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
    };

    using Tone = std::array<Coefficients, 7>;
    static Tone makeTone (double lowCut, double highCut, double horn, double rate)
    {
        // Two fourth-order Butterworth filters, with the resonances of a horn or small speaker in between.
        return { Coefficients::highPass (lowCut, 0.5412, rate), Coefficients::highPass (lowCut, 1.3066, rate),
                 Coefficients::bell (850.0, 2.2, 10.0 * horn, rate), Coefficients::bell (1350.0, 3.0, -5.0 * horn, rate),
                 Coefficients::bell (2100.0, 3.0, 9.0 * horn, rate),
                 Coefficients::lowPass (highCut, 0.5412, rate), Coefficients::lowPass (highCut, 1.3066, rate) };
    }

    struct Channel
    {
        std::array<Filter, 7> tone;
        Filter noiseHigh, noiseLow, tick, pop, dirtLow;
        std::vector<float> wetLine, dryLine;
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

    struct Scratch { double phase = 0.0, level = 0.0; };

    void setTargets (const Settings& s) noexcept
    {
        const auto amount = [] (double v) { return std::clamp (v, 0.0, 1.0); };
        mono.target = s.mono ? 1.0 : 0.0;
        mix.target = s.bypassed ? 0.0 : amount (s.mix);
        gain.target = s.bypassed ? 1.0 : std::pow (10.0, s.outputDb / 20.0);
        medium.target = s.medium == Medium::radio ? 1.0 : 0.0;
        noise.target = amount (s.noise) * amount (s.noise);
        crackle.target = amount (s.crackle);
        wow.target = std::clamp (s.wowPercent, 0.0, maxWowPercent) * 0.01;
        flutter.target = std::clamp (s.flutterPercent, 0.0, maxFlutterPercent) * 0.01;
        driveMix.target = std::min (1.0, amount (s.drive) * 5.0);
        driveGain.target = std::pow (10.0, amount (s.drive) * 24.0 / 20.0);
        running.target = s.noiseRunning ? 1.0 : 0.0;
        toneTarget = { std::log (std::max (s.lowCutHz, 10.0)), std::log (std::max (s.highCutHz, 200.0)), amount (s.horn) };

        if (std::exchange (snap, false))
        {
            for (auto* p : { &mono, &mix, &gain, &medium, &noise, &crackle, &wow, &flutter, &driveMix, &driveGain, &running })
                p->value = p->target;
            toneNow = toneTarget;
        }
    }

    void updateFilters() noexcept
    {
        for (std::size_t i = 0; i < toneNow.size(); ++i)
            toneNow[i] += controlCoefficient * (toneTarget[i] - toneNow[i]);
        const auto highCut = std::exp (toneNow[1]);
        const auto tone = makeTone (std::exp (toneNow[0]), highCut, toneNow[2], sampleRate);
        const auto radio = medium.value;

        for (auto& channel : channels)
        {
            for (std::size_t i = 0; i < tone.size(); ++i)
                channel.tone[i].c = tone[i];
            channel.noiseHigh.c = Coefficients::highPass (500.0 - 250.0 * radio, 0.6, sampleRate);
            channel.noiseLow.c = Coefficients::lowPass (7000.0 - 3500.0 * radio, 0.5, sampleRate);
            channel.tick.c = Coefficients::bandPass (3000.0 - 1200.0 * radio, 0.9, sampleRate);
            channel.pop.c = Coefficients::bandPass (420.0, 0.8, sampleRate);
            // The surface of a record is heard outside the range of the recording; radio noise goes through the speaker.
            channel.dirtLow.c = Coefficients::lowPass (highCut * (1.7 - 0.7 * radio), 0.7, sampleRate);
        }
    }

    static double advance (double& phase, double increment) noexcept
    {
        phase += increment;
        const auto wrapped = phase >= 1.0;
        if (wrapped)
            phase -= 1.0;
        return wrapped ? 1.0 : 0.0;
    }

    // Delay in samples. A deviation of d at frequency f needs a delay that swings d / (2 pi f) seconds.
    double nextDelay() noexcept
    {
        const auto wowRate = recordRevsPerSecond + medium.value * (0.9 - recordRevsPerSecond);
        constexpr double flutterRate = 6.5;
        advance (wowPhase, wowRate / sampleRate);
        advance (flutterPhase, flutterRate / sampleRate);

        // Slow drift: a new random target every second, with a gentle curve in between.
        if (advance (driftPhase, 1.0 / sampleRate) > 0.0)
            drift = { drift[1], random.bipolar() };
        const auto curve = driftPhase * driftPhase * (3.0 - 2.0 * driftPhase);
        const auto drifting = drift[0] + curve * (drift[1] - drift[0]);

        flutterNoise += flutterNoiseCoefficient * (random.bipolar() - flutterNoise);

        const auto wowNow = wow.next(), flutterNow = flutter.next();
        const auto seconds = wowNow * (0.8 * std::sin (2.0 * pi * wowPhase) / (2.0 * pi * wowRate) + 0.2 * drifting / 3.0)
                           + flutterNow * (0.8 * std::sin (2.0 * pi * flutterPhase) / (2.0 * pi * flutterRate)
                                           + 0.0004 * std::sqrt (sampleRate / 48000.0) * flutterNoise * 10.0);
        return std::clamp ((double) latency + seconds * sampleRate, 2.0, 2.0 * latency);
    }

    double read (const std::vector<float>& line, double delay) const noexcept
    {
        const auto whole = (std::size_t) delay;
        const auto t = delay - (double) whole;
        const auto at = [&] (std::size_t d) { return (double) line[(writePosition - d) & mask]; };
        const auto y0 = at (whole - 1), y1 = at (whole), y2 = at (whole + 1), y3 = at (whole + 2);
        const auto c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }

    std::array<double, 2> nextDirt (double monoNow) noexcept
    {
        const auto radio = medium.next();
        const auto runningNow = running.next();
        const auto noiseNow = noise.next() * runningNow, crackleNow = crackle.next();
        const auto side = 1.0 - monoNow;

        advance (platterPhase, recordRevsPerSecond / sampleRate);
        advance (humPhase, 100.0 / sampleRate);

        // Hiss. In stereo the second channel gets its own noise.
        const auto hissA = random.bipolar(), hissB = random.bipolar();
        const auto swish = 1.0 + (1.0 - radio) * 0.3 * std::sin (2.0 * pi * platterPhase);
        rumble += rumbleCoefficient * (random.bipolar() - rumble);
        const auto low = (1.0 - radio) * rumble * 1.5 * std::sqrt (sampleRate / 48000.0)
                       + radio * 0.05 * (std::sin (2.0 * pi * humPhase) + 0.4 * std::sin (4.0 * pi * humPhase));

        // Crackle: many small ticks, a few pops, and scratches that return on every turn of the record.
        std::array<double, 2> tick {}, pop {};
        const auto strike = [&] (std::array<double, 2>& target, double level)
        {
            const auto pan = side * 0.7 * random.bipolar();
            const auto signedLevel = random.bipolar() < 0.0 ? -level : level;
            target[0] += signedLevel * (1.0 - pan);
            target[1] += signedLevel * (1.0 + pan);
        };
        const auto perSample = crackleNow / sampleRate;
        if (random.unipolar() < perSample * (45.0 - 38.0 * radio))
        {
            const auto u = random.unipolar();
            const auto level = 0.08 + 0.9 * u * u * u * u;
            if (radio < 0.5)
                strike (tick, level);
            else
            {
                burst = std::max (burst, level);
                burstDecay = std::exp (-1.0 / (sampleRate * (0.002 + 0.02 * random.unipolar())));
            }
        }
        if (radio < 0.5)
        {
            if (random.unipolar() < perSample * 1.5)
                strike (pop, 0.4 + 0.6 * random.unipolar());
            for (auto& scratch : scratches)
                if (platterPhase >= scratch.phase && platterPhase < scratch.phase + recordRevsPerSecond / sampleRate && crackleNow > 0.35)
                    strike (pop, scratch.level * (crackleNow - 0.35) * (0.6 + 0.4 * random.unipolar()));
        }
        burst *= burstDecay;

        // An impulse through a filter gets quieter as the sample rate goes up, noise density does so too.
        const auto impulse = sampleRate / 48000.0 * 2.2 * crackleNow * runningNow;
        const auto density = std::sqrt (sampleRate / 48000.0);

        std::array<double, 2> result {};
        for (std::size_t c = 0; c < 2; ++c)
        {
            auto& channel = channels[c];
            const auto hiss = c == 0 ? hissA : monoNow * hissA + side * hissB;
            auto x = noiseNow * 0.35 * (low + density * swish * channel.noiseLow.process (channel.noiseHigh.process (hiss)));
            x += impulse * (channel.tick.process (tick[c]) + 2.5 * channel.pop.process (pop[c]));
            x += crackleNow * runningNow * density * 0.6 * burst * hiss;
            result[c] = channel.dirtLow.process (x);
        }
        return result;
    }

    double sampleRate = 48000.0;
    int latency = 0, controlCounter = 0;
    std::size_t mask = 0, writePosition = 0;
    bool snap = true;

    std::array<Channel, 2> channels;
    Smoothed mono, mix, gain, medium, noise, crackle, wow, flutter, driveMix, driveGain, running;
    std::array<double, 3> toneNow {}, toneTarget {};
    double controlCoefficient = 1.0;

    Random random;
    double wowPhase = 0.0, flutterPhase = 0.0, platterPhase = 0.0, humPhase = 0.0, driftPhase = 0.0;
    std::array<double, 2> drift {};
    double flutterNoise = 0.0, flutterNoiseCoefficient = 0.0, rumble = 0.0, rumbleCoefficient = 0.0;
    double burst = 0.0, burstDecay = 0.0;
    std::array<Scratch, 3> scratches;
};
