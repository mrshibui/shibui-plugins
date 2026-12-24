// SPDX-License-Identifier: GPL-3.0-only
// Usage: bevries_engine_tests [hold|capture|ending|limits]
#include "FreezeEngine.h"
#include <cstdio>
#include <functional>
#include <memory>
#include <string>

static int failures = 0;
static void check (bool ok, const char* what, double value = 0.0)
{
    std::printf ("%s %s (%.3f)\n", ok ? "ok      " : "FAILED  ", what, value);
    failures += ok ? 0 : 1;
}

using Settings = FreezeEngine::Settings;
constexpr double pi = 3.14159265358979323846;

struct Rig
{
    explicit Rig (double rate = 48000.0, int blockSize = 512) : sampleRate (rate), block (blockSize)
    {
        settings.mix = 1.0;
        settings.fadeInSeconds = 0.05;
        settings.fadeOutSeconds = 0.5;
        settings.movement = 0.0;
        settings.width = 0.0;
        settings.lowCut = 20.0;
        settings.highCut = 20000.0;
        engine->prepare (rate);
    }

    using Source = std::function<std::pair<double, double> (double)>;

    // Adds the output to left and right.
    void run (double seconds, const Source& source)
    {
        for (auto todo = (long) std::lround (seconds * sampleRate); todo > 0;)
        {
            const auto n = (int) std::min<long> (todo, block);
            std::vector<float> l ((size_t) n), r ((size_t) n);
            for (int i = 0; i < n; ++i)
            {
                const auto x = source ((double) (position + i) / sampleRate);
                l[(size_t) i] = (float) x.first;
                r[(size_t) i] = (float) x.second;
            }
            float* audio[2] { l.data(), r.data() };
            engine->process (audio, 2, n, settings);
            left.insert (left.end(), l.begin(), l.end());
            right.insert (right.end(), r.begin(), r.end());
            position += n;
            todo -= n;
        }
    }

    double rms (double from, double to, const std::vector<float>& x) const
    {
        auto sum = 0.0;
        const auto a = (size_t) (from * sampleRate), b = std::min (x.size(), (size_t) (to * sampleRate));
        for (auto i = a; i < b; ++i)
            sum += (double) x[i] * x[i];
        return 20.0 * std::log10 (std::sqrt (sum / (double) (b - a)) + 1.0e-12);
    }
    double level (double from, double to) const { return rms (from, to, left); }

    double partial (double hz, double from, double to) const
    {
        auto re = 0.0, im = 0.0, total = 0.0;
        for (auto i = (size_t) (from * sampleRate); i < (size_t) (to * sampleRate); ++i)
        {
            const auto w = 0.5 - 0.5 * std::cos (2.0 * pi * ((double) i / sampleRate - from) / (to - from));
            re += w * left[i] * std::cos (2.0 * pi * hz * (double) i / sampleRate);
            im += w * left[i] * std::sin (2.0 * pi * hz * (double) i / sampleRate);
            total += w;
        }
        return 20.0 * std::log10 (2.0 * std::hypot (re, im) / total + 1.0e-12);
    }

    double sampleRate;
    int block;
    long position = 0;
    Settings settings;
    std::unique_ptr<FreezeEngine> engine = std::make_unique<FreezeEngine>();
    std::vector<float> left, right;
};

static Rig::Source tone (double hz, double level = 0.25)
{
    return [=] (double t) { const auto x = level * std::sin (2.0 * pi * hz * t); return std::pair { x, x }; };
}
static std::pair<double, double> nothing (double) { return { 0.0, 0.0 }; }

static Rig::Source noise (double level = 0.1)
{
    auto state = std::make_shared<std::uint32_t> (12345u);
    return [=] (double)
    {
        *state = *state * 1664525u + 1013904223u;
        const auto x = level * ((double) *state / 2147483648.0 - 1.0);
        return std::pair { x, x };
    };
}

static void hold()
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        Rig rig (rate);
        rig.settings.endsAfterSeconds = 600.0;
        rig.run (1.0, tone (220.0));
        rig.settings.freeze = true;
        rig.run (20.0, nothing);
        const auto level = rig.level (2.0, 21.0);
        check (std::abs (level + 15.05) < 0.5, "a held sine keeps its level", level);
        auto low = 100.0, high = -200.0;
        for (double t = 2.0; t < 20.5; t += 0.05)
        {
            low = std::min (low, rig.level (t, t + 0.05));
            high = std::max (high, rig.level (t, t + 0.05));
        }
        check (high - low < 1.0, "without movement it is steady, no pulse or seam", high - low);
        check (rig.partial (220.0, 5.0, 20.0) > -12.8, "and it keeps its pitch to 0.1 Hz", rig.partial (220.0, 5.0, 20.0));
        const auto early = rig.level (1.12, 1.2);
        check (early > -16.5, "the cloud is there within 0.1 second", early);
    }

    for (const auto movement : { 0.0, 0.2, 0.5, 1.0 })
    {
        Rig rig;
        rig.settings.endsAfterSeconds = 600.0;
        rig.settings.movement = movement;
        rig.run (1.0, noise());
        rig.settings.freeze = true;
        rig.run (30.0, nothing);
        const auto difference = rig.level (3.0, 31.0) - 20.0 * std::log10 (0.1 / std::sqrt (3.0));
        check (std::abs (difference) < 2.5, "noise keeps its level at every movement", difference);
        Rig sine;
        sine.settings = rig.settings;
        sine.settings.freeze = false;
        sine.run (1.0, tone (330.0));
        sine.settings.freeze = true;
        sine.run (30.0, nothing);
        check (std::abs (sine.level (3.0, 31.0) + 15.05) < 1.5, "a sine too", sine.level (3.0, 31.0) + 15.05);
    }

    Rig wide;
    wide.settings.width = 1.0;
    wide.settings.movement = 0.5;
    const auto chord = [] (double t)
    {
        auto x = 0.0;
        for (const auto hz : { 110.0, 164.8, 220.0, 277.2, 329.6, 440.0, 659.3, 880.0 })
            x += 0.05 * std::sin (2.0 * pi * hz * t);
        return std::pair { x, x };
    };
    wide.run (1.0, chord);
    wide.settings.freeze = true;
    wide.run (20.0, nothing);
    std::vector<float> sum, difference;
    for (size_t i = 0; i < wide.left.size(); ++i)
    {
        sum.push_back (0.5f * (wide.left[i] + wide.right[i]));
        difference.push_back (0.5f * (wide.left[i] - wide.right[i]));
    }
    check (wide.rms (3.0, 20.0, difference) > wide.level (3.0, 20.0) - 20.0, "width makes a mono sound stereo", wide.rms (3.0, 20.0, difference));
    check (wide.rms (3.0, 20.0, sum) > wide.level (3.0, 20.0) - 3.1, "and mono playback loses 3 dB at most", wide.rms (3.0, 20.0, sum) - wide.level (3.0, 20.0));

    Rig sides;
    sides.run (1.0, [] (double t) { return std::pair { 0.25 * std::sin (2.0 * pi * 300.0 * t), 0.0 }; });
    sides.settings.freeze = true;
    sides.run (5.0, nothing);
    check (sides.rms (2.0, 6.0, sides.right) < -80.0, "a sound on the left stays on the left", sides.rms (2.0, 6.0, sides.right));

    Rig octave;
    octave.settings.octave = 1.0;
    octave.run (1.0, tone (220.0));
    octave.settings.freeze = true;
    octave.run (8.0, nothing);
    check (std::abs (octave.partial (440.0, 3.0, 8.0) + 15.1) < 1.0, "the octave is at twice the pitch", octave.partial (440.0, 3.0, 8.0));

    Rig dark;
    dark.settings.highCut = 500.0;
    dark.run (1.0, tone (2000.0));
    dark.settings.freeze = true;
    dark.run (5.0, nothing);
    check (std::abs (dark.level (2.0, 6.0) + 15.05 + 24.0) < 1.5, "high cut: 24 dB less after two octaves", dark.level (2.0, 6.0) + 15.05);
}

static void capture()
{
    Rig rig;
    rig.run (1.0, tone (200.0));
    check (rig.level (0.1, 1.0) < -200.0, "cloud only: silent before Freeze");
    rig.settings.freeze = true;
    rig.run (3.0, tone (900.0));
    check (rig.partial (200.0, 2.0, 3.5) > -14.0 && rig.partial (900.0, 2.0, 3.5) < -70.0, "holds the moment before the button, not what comes after", rig.partial (900.0, 2.0, 3.5));
    rig.settings.freeze = false;
    rig.run (1.0, tone (900.0));
    check (rig.level (4.6, 5.0) < -200.0, "off: fades out");
    rig.settings.freeze = true;
    rig.run (2.0, tone (900.0));
    check (rig.partial (900.0, 5.5, 7.0) > -14.0 && rig.partial (200.0, 5.5, 7.0) < -70.0, "on again: takes a new moment");

    Rig waiting;
    waiting.settings.freeze = true;
    waiting.run (2.0, nothing);
    check (waiting.engine->currentState() == FreezeEngine::State::waiting, "Freeze in silence waits");
    waiting.run (0.6, tone (300.0));
    waiting.run (3.0, nothing);
    check (std::abs (waiting.level (3.0, 5.5) + 15.05) < 1.0, "and holds the first sound at full level", waiting.level (3.0, 5.5));

    Rig late;
    late.run (1.0, tone (300.0));
    late.run (0.3, nothing);
    late.settings.freeze = true;
    late.run (3.0, nothing);
    check (std::abs (late.level (2.0, 4.0) + 15.05) < 1.0, "just too late still holds the last sound", late.level (2.0, 4.0));

    Rig follow;
    follow.settings.follow = true;
    follow.settings.freeze = true;
    const std::array<double, 3> notes { 200.0, 317.0, 531.0 };
    for (const auto hz : notes)
        follow.run (2.0, [=] (double t)
        {
            const auto x = 0.4 * std::exp (-3.0 * std::fmod (t, 2.0)) * std::sin (2.0 * pi * hz * t);
            return std::pair { x, x };
        });
    follow.run (2.0, nothing);
    for (int i = 0; i < 3; ++i)
    {
        const auto from = 2.0 * i + 0.8;
        const auto own = follow.partial (notes[(size_t) i], from, from + 1.2);
        const auto previous = i > 0 ? follow.partial (notes[(size_t) i - 1], from, from + 1.2) : -200.0;
        check (own > -25.0 && previous < own - 30.0, "follows each new note and leaves the last one", own - previous);
    }

    Rig replace;
    replace.settings.replace = true;
    replace.settings.mix = 0.5;
    replace.run (1.0, tone (300.0));
    check (std::abs (replace.level (0.2, 1.0) + 15.05) < 0.1, "input passes before Freeze", replace.level (0.2, 1.0));
    replace.settings.freeze = true;
    replace.run (3.0, tone (1000.0));
    check (replace.partial (1000.0, 2.0, 4.0) < -70.0, "Mute input holds it back while frozen", replace.partial (1000.0, 2.0, 4.0));
    replace.settings.freeze = false;
    replace.run (2.0, tone (1000.0));
    check (std::abs (replace.level (5.0, 6.0) + 15.05) < 0.1, "and lets it through again", replace.level (5.0, 6.0));

    Rig off;
    off.settings.mix = 0.0;
    off.settings.freeze = true;
    off.run (2.0, tone (300.0));
    auto same = true;
    for (size_t i = 0; i < off.left.size(); ++i)
        same = same && std::abs (off.left[i] - (float) (0.25 * std::sin (2.0 * pi * 300.0 * (double) i / 48000.0))) < 1.0e-6f;
    check (same, "mix at zero gives exactly the input");
}

static void ending()
{
    for (const auto playing : { false, true })
        for (const auto follow : { false, true })
        {
            Rig rig;
            rig.settings.playing = playing;
            rig.settings.follow = follow;
            rig.settings.movement = 1.0;
            rig.settings.endsAfterSeconds = 5.0;
            rig.settings.fadeOutSeconds = 30.0;
            rig.run (1.0, tone (300.0));
            rig.settings.freeze = true;
            rig.run (1.0, tone (300.0));
            rig.run (8.0, nothing);
            check (rig.level (4.0, 4.5) > -20.0, "sounds on without input", rig.level (4.0, 4.5));
            check (rig.level (7.05, 10.0) < -200.0, "silent after Ends after, so a bounce ends");
            rig.run (1.0, tone (500.0));
            rig.run (1.0, nothing);
            check (rig.level (11.0, 12.0) > -20.0, "the next sound is held again", rig.level (11.0, 12.0));
        }

    Rig alive;
    alive.settings.endsAfterSeconds = 5.0;
    alive.run (1.0, tone (300.0));
    alive.settings.freeze = true;
    alive.run (30.0, tone (1000.0, 0.01));
    check (alive.partial (300.0, 25.0, 30.0) > -14.0, "endless while there is input", alive.partial (300.0, 25.0, 30.0));

    Rig stop;
    stop.settings.playing = true;
    stop.run (1.0, tone (300.0));
    stop.settings.freeze = true;
    stop.run (2.0, tone (300.0));
    stop.settings.playing = false;
    stop.run (5.0, nothing);
    check (stop.level (3.1, 3.5) > -30.0 && stop.level (5.1, 8.0) < -200.0, "Stop fades the cloud out in 2 seconds");
    stop.settings.playing = true;
    stop.run (1.0, nothing);
    stop.run (0.5, tone (700.0));
    stop.run (2.0, nothing);
    check (stop.partial (700.0, 9.7, 11.0) > -15.0 && stop.partial (300.0, 9.7, 11.0) < -70.0, "Play with Freeze on takes the first new sound");

    Rig live;
    live.settings.playing = true;
    live.settings.freeze = true;
    live.run (1.0, tone (300.0));
    live.settings.playing = false;
    live.run (4.0, tone (300.0));
    check (live.level (3.1, 5.0) < -200.0, "Stop during a long note does not freeze it again");
}

static void limits()
{
    // The result does not depend on the block size.
    std::vector<float> reference;
    for (const auto block : { 512, 1, 37, 4096 })
    {
        Rig rig (48000.0, block);
        rig.settings.movement = 0.7;
        rig.settings.follow = true;
        rig.settings.freeze = true;
        rig.settings.octave = 0.5;
        const auto pluck = [] (double t) { const auto x = 0.4 * std::exp (-4.0 * std::fmod (t, 0.9)) * std::sin (2.0 * pi * 300.0 * t); return std::pair { x, 0.5 * x }; };
        rig.run (4.0, pluck);
        if (reference.empty())
            reference = rig.left;
        check (rig.left == reference, "the same with other block sizes", block);
    }

    // Anything goes: random settings, silence, bursts, broken samples.
    std::uint32_t state = 77;
    const auto random = [&] { state = state * 1664525u + 1013904223u; return (double) (state >> 8) / 16777216.0; };
    auto worst = 0.0f;
    auto finite = true;
    for (int round = 0; round < 12; ++round)
    {
        Rig rig (round % 3 == 0 ? 44100.0 : round % 3 == 1 ? 48000.0 : 96000.0, 1 + (int) (random() * 900.0));
        for (int part = 0; part < 60; ++part)
        {
            auto& s = rig.settings;
            s.freeze = random() < 0.7;
            s.follow = random() < 0.5;
            s.replace = random() < 0.5;
            s.playing = random() < 0.7;
            s.bypassed = random() < 0.1;
            s.momentSeconds = 2.0 * random();
            s.fadeInSeconds = random() < 0.5 ? 0.01 : 5.0 * random();
            s.fadeOutSeconds = random() < 0.5 ? 0.05 : 5.0 * random();
            s.endsAfterSeconds = 5.0 + random() * 5.0;
            s.movement = random();
            s.width = random();
            s.octave = random();
            s.lowCut = 20.0 + 980.0 * random();
            s.highCut = 500.0 + 19500.0 * random();
            s.mix = random();
            const auto kind = (int) (random() * 5.0);
            const auto hz = 30.0 + 3000.0 * random();
            rig.run (0.3 * random(), [&] (double t) -> std::pair<double, double>
            {
                if (kind == 0) return { 0.0, 0.0 };
                if (kind == 1) return { random() - 0.5, random() - 0.5 };
                if (kind == 2 && random() < 0.001) return { NAN, INFINITY };
                const auto x = 0.5 * std::sin (2.0 * pi * hz * t);
                return { x, kind == 3 ? -x : x };
            });
        }
        for (const auto* x : { &rig.left, &rig.right })
            for (const auto v : *x)
            {
                finite = finite && std::isfinite (v);
                worst = std::max (worst, std::abs (v));
            }
    }
    check (finite, "never a broken sample");
    check (worst < 8.0f, "never an explosion", worst);

    // No clicks when moments follow each other faster than the fades.
    Rig quick;
    quick.settings.follow = true;
    quick.settings.fadeInSeconds = 3.0;
    quick.settings.fadeOutSeconds = 10.0;
    for (int i = 0; i < 24; ++i)
    {
        quick.settings.freeze = i % 2 == 0;
        quick.run (0.4, tone (100.0));
    }
    auto jump = 0.0f;
    for (size_t i = 1; i < quick.left.size(); ++i)
        jump = std::max (jump, std::abs (quick.left[i] - quick.left[i - 1]));
    check (jump < 0.02f, "no clicks", jump);
}

int main (int argc, char* argv[])
{
    const std::string part = argc > 1 ? argv[1] : "";
    if (part.empty() || part == "hold")    hold();
    if (part.empty() || part == "capture") capture();
    if (part.empty() || part == "ending")  ending();
    if (part.empty() || part == "limits")  limits();
    std::printf ("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
