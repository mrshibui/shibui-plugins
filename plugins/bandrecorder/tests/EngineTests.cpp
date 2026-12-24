// SPDX-License-Identifier: GPL-3.0-only
// Usage: bandrecorder_engine_tests <sound | transport | ending | limits>
#include "TapeMachine.h"
#include "Presets.h"
#include <chrono>
#include <cstdio>
#include <limits>
#include <string>

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

using Signal = std::vector<float>;
using Settings = TapeMachine::Settings;
static constexpr double pi = 3.14159265358979323846;
struct Stereo { Signal left, right; };

static Signal sine (double frequency, double rate, double seconds, double level = 0.25)
{
    Signal s ((std::size_t) (rate * seconds));
    for (std::size_t i = 0; i < s.size(); ++i)
        s[i] = (float) (level * std::sin (2.0 * pi * frequency * (double) i / rate));
    return s;
}
static Signal noise (std::size_t length, std::uint32_t seed, double level = 0.25)
{
    Signal s (length);
    for (auto& v : s)
    {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        v = (float) (level * (seed / 2147483648.0 - 1.0));
    }
    return s;
}
static void append (Signal& a, const Signal& b) { a.insert (a.end(), b.begin(), b.end()); }

static Stereo run (TapeMachine& engine, Stereo s, const Settings& settings, int block = 512)
{
    for (std::size_t start = 0; start < s.left.size(); start += (std::size_t) block)
    {
        float* audio[] { s.left.data() + start, s.right.data() + start };
        engine.process (audio, 2, (int) std::min ((std::size_t) block, s.left.size() - start), settings);
    }
    return s;
}
static Signal render (const Signal& in, const Settings& settings, double rate = 48000.0, int block = 512)
{
    TapeMachine engine;
    engine.prepare (rate);
    return run (engine, { in, in }, settings, block).left;
}
static double decibels (double ratio) { return 20.0 * std::log10 (std::max (ratio, 1.0e-12)); }
static double rms (const Signal& s, std::size_t from = 0, std::size_t to = SIZE_MAX)
{
    to = std::min (to, s.size());
    double sum = 0.0;
    for (auto i = from; i < to; ++i)
        sum += (double) s[i] * s[i];
    return std::sqrt (sum / (double) std::max<std::size_t> (1, to - from));
}
static double peak (const Signal& s, std::size_t from = 0)
{
    double p = 0.0;
    for (auto i = from; i < s.size(); ++i)
        p = std::isfinite (s[i]) ? std::max (p, (double) std::abs (s[i])) : std::numeric_limits<double>::infinity();
    return p;
}

// Level of one frequency over the second half, through a Blackman-Harris window. Leaves other tones out by more than 90 dB.
static double tone (const Signal& s, double frequency, double rate)
{
    const auto from = s.size() / 2, length = s.size() - from;
    double re = 0.0, im = 0.0, sum = 0.0;
    for (std::size_t i = 0; i < length; ++i)
    {
        const auto u = 2.0 * pi * (double) i / (double) length;
        const auto w = 0.35875 - 0.48829 * std::cos (u) + 0.14128 * std::cos (2 * u) - 0.01168 * std::cos (3 * u);
        const auto a = 2.0 * pi * frequency * (double) i / rate;
        re += w * s[from + i] * std::cos (a);
        im += w * s[from + i] * std::sin (a);
        sum += w;
    }
    return 2.0 * std::sqrt (re * re + im * im) / sum;
}
static Settings steady (int speed, double drive, double valve, double warmth)
{
    Settings s;
    s.speed = speed; s.drive = drive; s.valve = valve; s.warmth = warmth;
    return s;
}
static double response (const Settings& s, double frequency, double rate = 48000.0)
{
    constexpr double level = 0.002;   // quiet, so without distortion
    auto flat = s;
    const auto makeUp = tone (render (sine (1000.0, rate, 0.5, level), s, rate), 1000.0, rate);
    return decibels (tone (render (sine (frequency, rate, frequency < 100.0 ? 2.0 : 0.5, level), flat, rate), frequency, rate) / makeUp);
}

static void testSound()
{
    // Distortion: mostly the third harmonic, growing with the square of the level; the valve control adds the second.
    for (int speed = 0; speed < 3; ++speed)
    {
        const auto harmonic = [&] (const Settings& s, double level, int n)
        {
            const auto out = render (sine (400.0, 48000.0, 0.5, level), s);
            return 100.0 * tone (out, 400.0 * n, 48000.0) / tone (out, 400.0, 48000.0);
        };
        const auto plain = steady (speed, 0.4, 0.0, 0.0);   // 40 % is unity gain
        const auto third = harmonic (plain, 0.35, 3);
        std::printf ("%-18s third harmonic at 0 VU %.2f %%, 12 dB lower %.3f %%\n", TapeMachine::speeds[(std::size_t) speed].name,
                     third, harmonic (plain, 0.35 / 4, 3));
        CHECK (std::abs (third - 1.0) < 0.2);
        CHECK (std::abs (third / harmonic (plain, 0.35 / 4, 3) - 16.0) < 2.0);
        CHECK (harmonic (plain, 0.35, 2) < 0.001);
        const auto valve = harmonic (steady (speed, 0.4, 0.25, 0.0), 0.35, 2);
        CHECK (valve > 0.6 && valve < 2.0);
        const auto offset = render (sine (400.0, 48000.0, 1.0, 0.5), steady (speed, 0.8, 1.0, 1.0));
        double sum = 0.0;
        for (std::size_t i = 24000; i < 48000; ++i)
            sum += offset[i];
        CHECK (std::abs (sum / 24000.0) < 1.0e-3);   // no constant voltage left
    }

    // Treble saturates sooner than bass, and most so at a low speed.
    std::array<double, 3> squeezed {};
    for (int speed = 0; speed < 3; ++speed)
    {
        const auto s = steady (speed, 0.6, 0.0, 0.0);
        const auto squeeze = [&] (double hz)
        {
            const auto quiet = tone (render (sine (hz, 48000.0, 0.5, 0.005), s), hz, 48000.0) / 0.005;
            return decibels (tone (render (sine (hz, 48000.0, 0.5, 0.25), s), hz, 48000.0) / 0.25 / quiet);
        };
        squeezed[(std::size_t) speed] = squeeze (10000.0);
        CHECK (squeeze (10000.0) < squeeze (200.0) - 0.4);
    }
    CHECK (squeezed[0] < squeezed[1] && squeezed[1] < squeezed[2]);

    // Tone. Without warmth it is flat; with it the bass gets fuller and the top softer, less so at a high speed.
    for (int speed = 0; speed < 3; ++speed)
    {
        const auto& machine = TapeMachine::speeds[(std::size_t) speed];
        for (const auto rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            const auto flat = steady (speed, 0.4, 0.0, 0.0);
            for (const auto hz : { 30.0, 100.0, 5000.0, 10000.0, 16000.0, 18000.0 })
                if (std::abs (response (flat, hz, rate)) > 0.35)
                {
                    ++failures;
                    std::printf ("FAILED flat: %.0f Hz at rate %.0f is %.2f dB\n", hz, rate, response (flat, hz, rate));
                }
            const auto warm = steady (speed, 0.4, 0.0, 1.0);
            const auto bump = response (warm, machine.bumpHz, rate), top = response (warm, 14000.0, rate);
            if (rate == 48000.0)
                std::printf ("%-18s %.0f Hz %+.1f dB, 20 Hz %+.1f, 5 kHz %+.1f, 10 kHz %+.1f, 16 kHz %+.1f\n", machine.name, machine.bumpHz, bump,
                             response (warm, 20.0), response (warm, 5000.0), response (warm, 10000.0), response (warm, 16000.0));
            CHECK (bump > 0.6 && bump < 2.6);
            const auto expected = -10.0 * std::log10 (1.0 + std::pow (14000.0 / machine.highHz, 2.0));
            CHECK (std::abs (top - expected) < 0.35);
        }
    }

    // Oversampling keeps mirrored overtones out: 7th harmonic of 5 kHz folds to 13 kHz.
    {
        const auto out = render (sine (5000.0, 48000.0, 0.5, 0.5), steady (1, 0.7, 0.5, 0.0));
        const auto mirrored = decibels (std::max (tone (out, 13000.0, 48000.0), tone (out, 8000.0, 48000.0)) / tone (out, 5000.0, 48000.0));
        std::printf ("mirrored overtones: %.0f dB\n", mirrored);
        CHECK (mirrored < -75.0);
    }

    // Loudness hardly changes with the drive, for noise at -18 dBFS with as much treble as music has.
    for (int step = 0; step <= 10; ++step)
    {
        auto in = noise (48000, 7);
        auto state = 0.0f;
        for (auto& v : in)
            v = state += 0.08f * (v - state);
        const auto scale = (float) (0.125 / rms (in));
        for (auto& v : in)
            v *= scale;
        const auto change = decibels (rms (render (in, steady (1, step * 0.1, 0.25, 0.0)), 24000) / rms (in, 24000));
        if (step % 5 == 0)
            std::printf ("loudness at drive %d %%: %+.2f dB\n", step * 10, change);
        CHECK (std::abs (change) < 1.0);
    }
}

static void testTransport()
{
    // The pitch deviation that comes out, measured from the zero crossings of a tone.
    const auto deviation = [] (const Settings& s, double rate)
    {
        const auto out = render (sine (3000.0, rate, 12.0, 0.1), s, rate);
        auto largest = 0.0;
        const auto window = (std::size_t) (0.004 * rate);
        double last = -1.0;
        std::vector<double> crossings;
        for (auto i = (std::size_t) rate; i < out.size(); ++i)
            if (out[i - 1] < 0.0f && out[i] >= 0.0f)
            {
                last = (double) i - out[i] / ((double) out[i] - out[i - 1]);
                crossings.push_back (last);
            }
        const auto step = window / (std::size_t) (rate / 3000.0);
        for (std::size_t i = step; i < crossings.size(); ++i)
            largest = std::max (largest, std::abs (3000.0 / (rate * (double) step / (crossings[i] - crossings[i - step])) - 1.0));
        return largest * 100.0;
    };
    for (int speed = 0; speed < 3; ++speed)
    {
        auto s = steady (speed, 0.1, 0.0, 0.0);
        CHECK (deviation (s, 48000.0) < 0.002);
        s.wowPercent = 0.2;
        const auto wow = deviation (s, 48000.0);
        s.wowPercent = 0.0;
        s.flutterPercent = 0.2;
        const auto flutter = deviation (s, 44100.0);
        std::printf ("%-18s set to 0.20 %%: wow %.3f %%, flutter %.3f %%\n", TapeMachine::speeds[(std::size_t) speed].name, wow, flutter);
        CHECK (wow > 0.15 && wow < 0.21);
        CHECK (flutter > 0.13 && flutter < 0.21);
        s.wowPercent = 0.5;
        s.flutterPercent = 0.3;
        CHECK (deviation (s, 48000.0) < 0.82);
    }

    // The movement belongs to the place in the project: starting halfway gives the same sound, at any block size.
    auto s = steady (0, 0.4, 0.25, 1.0);
    s.wowPercent = 0.3;
    s.flutterPercent = 0.1;
    const auto in = noise (48000 * 6, 5);
    TapeMachine whole;
    whole.prepare (48000.0);
    whole.moveTo (0.0);
    const auto all = run (whole, { in, in }, s).left;
    TapeMachine half;
    half.prepare (48000.0);
    half.moveTo (96000.0);
    const Signal rest (in.begin() + 96000, in.end());
    const auto late = run (half, { rest, rest }, s, 77).left;
    auto difference = 0.0;
    for (std::size_t i = 48000; i < late.size(); ++i)
        difference = std::max (difference, (double) std::abs (late[i] - all[i + 96000]));
    std::printf ("starting halfway differs by %.0f dB\n", decibels (difference));
    CHECK (difference < 1.0e-3);

    // A jump in the project, or another speed, gives no click: a low tone keeps its smooth shape.
    for (const auto jump : { true, false })
    {
        TapeMachine engine;
        engine.prepare (48000.0);
        s.wowPercent = 0.5;
        s.drive = 0.2;
        s.speed = 0;
        const auto lowTone = sine (100.0, 48000.0, 2.0);
        Signal out;
        Settings now = s;
        for (std::size_t start = 0; start + 480 <= lowTone.size(); start += 480)
        {
            if (start == 48000 && jump) engine.moveTo (3.21e6);
            if (start == 48000 && ! jump) now.speed = 2;
            Signal part (lowTone.begin() + (long) start, lowTone.begin() + (long) start + 480);
            append (out, run (engine, { part, part }, now).left);
        }
        auto normal = 0.0, around = 0.0;
        for (std::size_t i = 24000; i < out.size() - 2; ++i)
        {
            const auto bend = std::abs ((double) out[i] - 2.0 * out[i + 1] + out[i + 2]);
            (i < 47000 ? normal : around) = std::max (i < 47000 ? normal : around, bend);
        }
        CHECK (around < (jump ? normal * 1.6 : 3.0e-4));   // the tone itself also changes with the speed
    }
}

static void testEnding()
{
    // After the last sound the output becomes exactly zero, within the reported tail. Otherwise a bounce does not end.
    for (const auto rate : { 44100.0, 96000.0 })
        for (std::size_t p = 0; p <= presets.size(); ++p)
        {
            const auto& preset = presets[std::min (p, presets.size() - 1)];
            Settings s { preset.speed, preset.drive * 0.01, preset.valve * 0.01, preset.hiss * 0.01, preset.warmth * 0.01, preset.wow, preset.flutter };
            if (p == presets.size())
                s.hiss = 1.0, s.warmth = 2.0, s.drive = 1.0, s.valve = 1.0, s.outputDb = 12.0;
            auto in = noise ((std::size_t) rate, 3, 0.9);
            const auto sound = in.size();
            append (in, Signal ((std::size_t) (rate * 6.0), 0.0f));
            const auto out = render (in, s, rate);
            std::size_t last = 0;
            for (std::size_t i = 0; i < out.size(); ++i)
                if (out[i] != 0.0f)
                    last = i;
            const auto seconds = ((double) last - (double) sound) / rate;
            CHECK (seconds > 0.0 && seconds <= TapeMachine::tailSeconds (s));
            const auto beforeEnd = peak (Signal (out.begin() + (long) (last - (std::size_t) (rate * 0.05)), out.end()));
            if (beforeEnd > 3.0e-5)
            {
                ++failures;
                std::printf ("FAILED ending of %s: still %.0f dB\n", preset.name, decibels (beforeEnd));
            }
            if (s.hiss == 0.0)
                CHECK (peak (out, sound + (std::size_t) (rate * 0.6)) < 1.0e-4);
        }

    // Hiss: silent before the first sound, at its level during a pause, back with the next sound.
    Settings s = steady (1, 0.35, 0.25, 1.0);
    s.hiss = 1.0;
    Signal in (48000, 0.0f);
    append (in, sine (440.0, 48000.0, 1.0));
    append (in, Signal (48000 * 5, 0.0f));
    append (in, sine (440.0, 48000.0, 1.0));
    append (in, Signal (48000, 0.0f));
    for (const auto rate : { 48000.0, 96000.0 })
    {
        TapeMachine engine;
        engine.prepare (rate);
        const auto out = run (engine, { in, in }, s);
        CHECK (peak (Signal (out.left.begin(), out.left.begin() + 48000)) == 0.0);
        if (rate == 48000.0)
        {
            const auto level = decibels (rms (out.left, 48000 * 3, 48000 * 3 + 40000));
            std::printf ("hiss at 100 %%: %.1f dBFS\n", level);
            CHECK (std::abs (level + 50.0) < 1.0);
            CHECK (std::abs (decibels (rms (out.left, 48000 * 8 + 24000)) + 50.0) < 1.0);
            double both = 0.0;
            for (std::size_t i = 48000 * 3; i < 48000 * 3 + 40000; ++i)
                both += (double) out.left[i] * out.right[i];
            CHECK (std::abs (both / 40000.0) < 1.0e-6);   // left and right have their own hiss
        }
    }
}

static void testLimits()
{
    // Mix at zero and bypass give the original back, only later.
    for (const auto rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        TapeMachine engine;
        engine.prepare (rate);
        const auto latency = (std::size_t) engine.latencySamples();
        const auto in = noise (20000, 9);
        Settings s = steady (0, 1.0, 1.0, 2.0);
        s.hiss = 1.0;
        s.outputDb = -6.0;
        s.bypassed = true;
        const auto out = render (in, s, rate);
        auto difference = 0.0;
        for (std::size_t i = 0; i + latency < in.size(); ++i)
            difference = std::max (difference, (double) std::abs (out[i + latency] - in[i]));
        CHECK (difference == 0.0);

        // The tape sound arrives at the reported moment, so a mix below 100 % is no comb filter.
        auto clean = steady (2, 0.0, 0.0, 0.0);
        const auto low = sine (500.0, rate, 0.5, 0.01);
        const auto wet = render (low, clean, rate);
        auto error = 0.0;
        for (std::size_t i = low.size() / 2; i < low.size(); ++i)
            error = std::max (error, (double) std::abs (wet[i] - low[i - latency]));
        std::printf ("%.0f: latency %zu samples, clean signal differs by %.0f dB\n", rate, latency, decibels (error / 0.01));
        CHECK (error < 0.0001);
    }

    // Bad samples do no lasting harm.
    {
        TapeMachine engine;
        engine.prepare (48000.0);
        auto in = sine (440.0, 48000.0, 1.0);
        in[100] = std::numeric_limits<float>::quiet_NaN();
        in[200] = std::numeric_limits<float>::infinity();
        in[300] = 1.0e30f;
        const auto out = run (engine, { in, in }, steady (1, 0.5, 0.5, 1.0)).left;
        CHECK (peak (out) < 20.0);
        CHECK (std::abs (decibels (rms (out, 24000) / rms (in, 24000))) < 3.0);
    }

    // Random settings, block sizes, jumps, pauses and one or two channels.
    std::uint32_t seed = 77;
    const auto next = [&seed] { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed / 4294967296.0; };
    for (const auto rate : { 44100.0, 88200.0, 192000.0 })
    {
        TapeMachine engine;
        engine.prepare (rate);
        auto loudest = 0.0;
        for (int b = 0; b < 1500; ++b)
        {
            Settings s = steady ((int) (next() * 3.0), next(), next(), next() * 2.0);
            s.hiss = next(); s.wowPercent = next() * 0.5; s.flutterPercent = next() * 0.3; s.mix = next(); s.bypassed = next() < 0.1;
            if (next() < 0.1) engine.moveTo (next() * 1.0e9);
            if (next() < 0.01) engine.silence();
            auto part = noise ((std::size_t) (1.0 + next() * 700.0), seed | 1u, next() < 0.3 ? 0.0 : 1.0);
            auto other = part;
            float* audio[] { part.data(), other.data() };
            engine.process (audio, next() < 0.2 ? 1 : 2, (int) part.size(), s);
            loudest = std::max (loudest, peak (part));
        }
        CHECK (loudest < 4.0);
    }

    // Speed.
    for (const auto rate : { 48000.0, 192000.0 })
    {
        Settings s = steady (1, 0.35, 0.25, 1.0);
        s.wowPercent = 0.06; s.flutterPercent = 0.04; s.hiss = 0.2;
        const auto in = noise ((std::size_t) (rate * 4.0), 4);
        const auto start = std::chrono::steady_clock::now();
        render (in, s, rate, 128);
        const auto took = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
        std::printf ("%.0f: stereo takes %.1f %% of one core\n", rate, took / 4.0 * 100.0);
        CHECK (took < 4.0);
    }
}

int main (int argc, char* argv[])
{
    const std::string part = argc > 1 ? argv[1] : "";
    if (part.empty() || part == "sound") testSound();
    if (part.empty() || part == "transport") testTransport();
    if (part.empty() || part == "ending") testEnding();
    if (part.empty() || part == "limits") testLimits();
    std::printf (failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
