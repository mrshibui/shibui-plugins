// SPDX-License-Identifier: GPL-3.0-only
#include "ArchiveEngine.h"
#include <cstdio>
#include <functional>
#include <limits>

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

using Signal = std::vector<float>;
using Settings = ArchiveEngine::Settings;
static constexpr double pi = 3.14159265358979323846;

static Signal sine (double frequency, double rate, double seconds, double level = 0.25)
{
    Signal s ((std::size_t) (rate * seconds));
    for (std::size_t i = 0; i < s.size(); ++i)
        s[i] = (float) (level * std::sin (2.0 * pi * frequency * (double) i / rate));
    return s;
}

struct Stereo { Signal left, right; };

static Stereo run (ArchiveEngine& engine, Stereo s, const Settings& settings, int block = 512)
{
    for (std::size_t start = 0; start < s.left.size(); start += (std::size_t) block)
    {
        float* channels[] { s.left.data() + start, s.right.data() + start };
        engine.process (channels, 2, (int) std::min ((std::size_t) block, s.left.size() - start), settings);
    }
    return s;
}

static Stereo render (const Stereo& in, const Settings& settings, double rate = 48000.0, int block = 512, std::uint32_t seed = 1)
{
    ArchiveEngine engine;
    engine.prepare (rate, seed);
    return run (engine, in, settings, block);
}

static double rms (const Signal& s, std::size_t from = 0)
{
    double sum = 0.0;
    for (auto i = from; i < s.size(); ++i)
        sum += (double) s[i] * s[i];
    return std::sqrt (sum / (double) (s.size() - from));
}
static double peak (const Signal& s)
{
    double p = 0.0;
    for (auto v : s)
        p = std::isfinite (v) ? std::max (p, (double) std::abs (v)) : std::numeric_limits<double>::infinity();
    return p;
}
static double decibels (double ratio) { return 20.0 * std::log10 (std::max (ratio, 1.0e-12)); }

// Gain for a sine, after the filters have settled.
static double gainAt (double frequency, const Settings& settings, double rate = 48000.0)
{
    const auto in = sine (frequency, rate, 1.0);
    const auto from = in.size() / 2;
    return decibels (rms (render ({ in, in }, settings, rate).left, from) / rms (in, from));
}

// Largest deviation in percent of the pitch of a 1 kHz sine, from the times between zero crossings.
static double pitchDeviation (const Settings& settings, double rate, double seconds = 12.0)
{
    const auto in = sine (1000.0, rate, seconds);
    const auto out = render ({ in, in }, settings, rate).left;
    std::vector<double> crossings;
    for (std::size_t i = (std::size_t) (rate * 0.2); i < out.size(); ++i)
        if (out[i - 1] < 0.0f && out[i] >= 0.0f)
            crossings.push_back ((double) i - out[i] / (double) (out[i] - out[i - 1]));
    double worst = 0.0;
    for (std::size_t i = 10; i < crossings.size(); ++i)   // over 10 periods, so 10 ms
        worst = std::max (worst, std::abs (10.0 * rate / (crossings[i] - crossings[i - 10]) / 1000.0 - 1.0));
    return worst * 100.0;
}

int main()
{
    Settings open;
    open.lowCutHz = 20.0;
    open.highCutHz = 16000.0;

    { // bandwidth: flat inside, steep outside, and the display curve tells the same story
        Settings s;
        s.lowCutHz = 300.0;
        s.highCutHz = 3000.0;
        s.horn = 0.5;
        for (const auto f : { 75.0, 150.0, 300.0, 850.0, 1000.0, 2100.0, 3000.0, 6000.0 })
            CHECK (std::abs (gainAt (f, s) - ArchiveEngine::toneDecibels (s, f)) < 0.3);
        s.horn = 0.0;
        CHECK (std::abs (gainAt (1000.0, s)) < 0.3);
        CHECK (std::abs (gainAt (300.0, s) + 3.0) < 0.3);
        CHECK (gainAt (75.0, s) < -45.0);
        CHECK (gainAt (12000.0, s) < -45.0);
        CHECK (std::abs (gainAt (3000.0, s, 96000.0) + 3.0) < 0.3);
        CHECK (std::abs (gainAt (3000.0, s, 44100.0) + 3.0) < 0.3);
    }
    { // mono: both sides equal; switched off: a silent side stays silent
        const auto in = Stereo { sine (440.0, 48000.0, 1.0), Signal (48000, 0.0f) };
        auto s = open;
        s.noise = s.crackle = 0.6;
        const auto folded = render (in, s);
        CHECK (folded.left == folded.right);
        s.noise = s.crackle = 0.0;
        s.mono = false;
        CHECK (peak (render (in, s).right) < 1.0e-6);
    }
    { // stereo noise differs per side
        auto s = open;
        s.mono = false;
        s.noise = 0.5;
        const auto silence = Stereo { Signal (48000, 0.0f), Signal (48000, 0.0f) };
        const auto out = render (silence, s);
        CHECK (out.left != out.right);
        CHECK (std::abs (decibels (rms (out.left) / rms (out.right))) < 2.0);
    }
    { // wow and flutter: the pitch moves by the amount on the panel, at every sample rate
        for (const auto rate : { 44100.0, 96000.0 })
            for (const auto medium : { ArchiveEngine::Medium::record, ArchiveEngine::Medium::radio, ArchiveEngine::Medium::film })
            {
                auto s = open;
                s.medium = medium;
                CHECK (pitchDeviation (s, rate) < 0.01);
                s.wowPercent = 1.0;
                const auto wow = pitchDeviation (s, rate);
                s.wowPercent = 0.0;
                s.flutterPercent = 0.5;
                const auto flutter = pitchDeviation (s, rate);
                std::printf ("%.0f Hz: wow 1.0 %% measured %.2f %%, flutter 0.5 %% measured %.2f %%\n", rate, wow, flutter);
                CHECK (wow > 0.75 && wow < 1.1);
                CHECK (flutter > 0.35 && flutter < 0.75);
            }
    }
    { // silence in, all dirt off: exact silence out
        auto s = open;
        s.wowPercent = 1.0;
        s.drive = s.horn = s.wear = s.blend = s.compression = s.room = 1.0;
        CHECK (peak (render ({ Signal (48000, 0.0f), Signal (48000, 0.0f) }, s).left) < 1.0e-12);
    }
    { // wear and blend: still mono when mono is on, and a silent side stays silent when it is off
        auto s = open;
        s.wear = s.blend = s.noise = s.crackle = 0.7;
        const auto in = Stereo { sine (440.0, 48000.0, 1.0), Signal (48000, 0.0f) };
        const auto folded = render (in, s);
        CHECK (folded.left == folded.right);
        s.noise = s.crackle = 0.0;
        s.mono = false;
        CHECK (peak (render (in, s).right) < 1.0e-6);
        CHECK (std::abs (gainAt (440.0, s)) < 4.0);
    }
    { // blend: the noise passes the same filters as the music
        auto s = Settings();
        s.highCutHz = 1500.0;
        s.noise = 0.8;
        const Signal silence (96000, 0.0f);
        const auto onTop = rms (render ({ silence, silence }, s).left, 24000);
        s.blend = 1.0;
        const auto through = rms (render ({ silence, silence }, s).left, 24000);
        CHECK (decibels (through / onTop) < -1.0 && decibels (through / onTop) > -20.0);
    }
    { // noise and crackle: louder with the knob, about equally loud at every sample rate, gone when stopped
        for (const auto medium : { ArchiveEngine::Medium::record, ArchiveEngine::Medium::radio, ArchiveEngine::Medium::film })
        {
            const auto level = [&] (double noise, double crackle, double rate)
            {
                Settings s;
                s.medium = medium;
                s.noise = noise;
                s.crackle = crackle;
                const Signal silence ((std::size_t) (rate * 20.0), 0.0f);
                const auto out = render ({ silence, silence }, s, rate).left;
                if (rate == 48000.0)
                    std::printf ("noise %.1f crackle %.1f: rms %.1f dB, peak %.1f dB\n", noise, crackle, decibels (rms (out)), decibels (peak (out)));
                return decibels (rms (out));
            };
            CHECK (level (0.8, 0.0, 48000.0) > level (0.4, 0.0, 48000.0) + 6.0);
            CHECK (level (0.0, 0.8, 48000.0) > level (0.0, 0.3, 48000.0) + 6.0);
            CHECK (std::abs (level (0.5, 0.0, 48000.0) - level (0.5, 0.0, 96000.0)) < 1.5);
            CHECK (std::abs (level (0.0, 0.5, 48000.0) - level (0.0, 0.5, 96000.0)) < 3.0);
        }
        ArchiveEngine engine;
        engine.prepare (48000.0);
        Settings s;
        s.noise = s.crackle = 0.8;
        const Stereo silence { Signal (96000, 0.0f), Signal (96000, 0.0f) };
        CHECK (rms (run (engine, silence, s).left) > 1.0e-3);
        s.noiseRunning = false;
        run (engine, silence, s);
        CHECK (peak (run (engine, silence, s).left) < 1.0e-4);
    }
    { // compression: levels move towards -18 dB, and that level itself stays
        auto s = open;
        const auto gain = [&] (double level)
        {
            const auto in = sine (1000.0, 48000.0, 3.0, std::pow (10.0, level / 20.0));
            return decibels (rms (render ({ in, in }, s).left, 96000) / rms (in, 96000));
        };
        CHECK (std::abs (gain (-6.0)) < 0.1);
        s.compression = 1.0;
        std::printf ("compression: -6 dB %+.1f, -18 dB %+.1f, -30 dB %+.1f, -60 dB %+.1f\n", gain (-6.0), gain (-18.0), gain (-30.0), gain (-60.0));
        CHECK (std::abs (gain (-18.0)) < 1.0);
        CHECK (std::abs (gain (-6.0) + 9.6) < 1.0);
        CHECK (std::abs (gain (-30.0) - 9.6) < 1.0);
        CHECK (gain (-60.0) < 15.5);
    }
    { // room: a tail that is gone within about a second and a half, at every sample rate
        for (const auto rate : { 44100.0, 96000.0 })
        {
            auto s = open;
            s.room = 1.0;
            const auto n = (std::size_t) rate;
            auto in = sine (500.0, rate, 3.0);
            std::fill (in.begin() + (std::ptrdiff_t) n / 2, in.end(), 0.0f);
            const auto out = render ({ in, in }, s, rate).left;
            const Signal early (out.begin() + (std::ptrdiff_t) (n * 6 / 10), out.begin() + (std::ptrdiff_t) (n * 7 / 10));
            std::printf ("room: %.1f dB after 0.1 s, %.1f dB after 1.5 s\n", decibels (rms (early)), decibels (rms (out, 2 * n)));
            CHECK (rms (early) > 0.005);
            CHECK (decibels (rms (out, 2 * n)) < -85.0);
        }
    }
    { // the block size of the host makes no difference
        auto s = Settings();
        s.noise = s.crackle = s.drive = s.horn = s.compression = s.room = s.wear = s.blend = 0.5;
        s.wowPercent = 0.5;
        const auto in = Stereo { sine (440.0, 48000.0, 1.0), sine (550.0, 48000.0, 1.0) };
        const auto a = render (in, s, 48000.0, 512), b = render (in, s, 48000.0, 37), c = render (in, s, 48000.0, 1);
        CHECK (a.left == b.left && a.right == b.right && a.left == c.left);
    }
    { // bypass and mix at zero give the input back, only later by the reported latency
        const auto in = Stereo { sine (440.0, 44100.0, 1.0), sine (550.0, 44100.0, 1.0) };
        for (const auto bypassed : { false, true })
        {
            Settings s;
            s.noise = s.crackle = s.drive = 1.0;
            s.mix = bypassed ? 1.0 : 0.0;
            s.outputDb = bypassed ? 12.0 : 0.0;
            s.bypassed = bypassed;
            ArchiveEngine engine;
            engine.prepare (44100.0);
            const auto out = run (engine, in, s);
            const auto latency = (std::size_t) engine.latencySamples();
            double worst = 0.0;
            for (auto i = latency; i < out.left.size(); ++i)
                worst = std::max ({ worst, (double) std::abs (out.left[i] - in.left[i - latency]),
                                    (double) std::abs (out.right[i] - in.right[i - latency]) });
            CHECK (worst < 1.0e-6);
        }
    }
    { // NaN and infinity do not get stuck
        ArchiveEngine engine;
        engine.prepare (48000.0);
        auto bad = sine (440.0, 48000.0, 0.1);
        bad[100] = std::numeric_limits<float>::quiet_NaN();
        bad[200] = std::numeric_limits<float>::infinity();
        Settings s;
        s.drive = 0.5;
        CHECK (std::isfinite (peak (run (engine, { bad, bad }, s).left)));
        const auto good = sine (440.0, 48000.0, 0.5);
        CHECK (rms (run (engine, { good, good }, s).left) > 0.05);
    }
    { // everything at its maximum, loud input, all sample rates, settings that jump: stays bounded
        for (const auto rate : { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            ArchiveEngine engine;
            engine.prepare (rate);
            const auto in = sine (1000.0, rate, 0.25, 1.0);
            double worst = 0.0;
            for (int i = 0; i < 16; ++i)
            {
                Settings s;
                s.medium = (ArchiveEngine::Medium) (i % 3);
                s.lowCutHz = i % 3 ? 20.0 : 1000.0;
                s.highCutHz = i % 2 ? 16000.0 : 1500.0;
                s.horn = s.drive = s.noise = s.crackle = i % 4 ? 1.0 : 0.0;
                s.compression = s.room = s.wear = s.blend = i % 3 ? 1.0 : 0.0;
                s.wowPercent = 1.5;
                s.flutterPercent = 0.5;
                s.mono = i % 5 != 0;
                worst = std::max (worst, peak (run (engine, { in, in }, s).left));
            }
            CHECK (worst < 12.0);
        }
    }
    std::puts (failures == 0 ? "All tests passed" : "Tests failed");
    return failures == 0 ? 0 : 1;
}
