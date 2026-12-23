// SPDX-License-Identifier: GPL-3.0-only
// Usage: ruimteplan_engine_tests [place | recorded | hall | limits]
#include "StageEngine.h"
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <string>

using Settings = StageEngine::Settings;
struct Stereo { std::vector<float> left, right; };

static int failures = 0;
static void check (bool ok, const std::string& what)
{
    std::printf ("%s  %s\n", ok ? "ok    " : "FAILED", what.c_str());
    failures += ok ? 0 : 1;
}
static std::string text (double v) { char b[32]; std::snprintf (b, sizeof b, "%.2f", v); return b; }
static double decibels (double v) { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

static double rms (const std::vector<float>& x, std::size_t from = 0, std::size_t to = std::numeric_limits<std::size_t>::max())
{
    to = std::min (to, x.size());
    double sum = 0.0;
    for (auto i = from; i < to; ++i)
        sum += (double) x[i] * x[i];
    return std::sqrt (sum / (double) std::max<std::size_t> (1, to - from));
}
static double level (const Stereo& s, std::size_t from = 0, std::size_t to = std::numeric_limits<std::size_t>::max())
{ return decibels (std::hypot (rms (s.left, from, to), rms (s.right, from, to)) / std::sqrt (2.0)); }
static double sides (const Stereo& s, std::size_t from = 0) { return decibels (rms (s.right, from)) - decibels (rms (s.left, from)); }   // above 0 is right

static Stereo noise (double seconds, bool mono, double rate = 48000.0, unsigned seed = 1)
{
    std::mt19937 random (seed);
    std::normal_distribution<float> normal (0.0f, 0.1f);
    Stereo s;
    for (int i = 0; i < (int) (seconds * rate); ++i)
    {
        s.left.push_back (normal (random));
        s.right.push_back (mono ? s.left.back() : normal (random));
    }
    return s;
}
static void run (StageEngine& engine, Stereo& s, const Settings& settings, std::size_t block = 512)
{
    for (std::size_t i = 0; i < s.left.size(); i += block)
        engine.process (&s.left[i], &s.right[i], (int) std::min (block, s.left.size() - i), settings);
}
static Stereo render (Stereo s, const Settings& settings, double rate = 48000.0, std::size_t block = 512)
{
    StageEngine engine;
    engine.prepare (rate);
    run (engine, s, settings, block);
    return s;
}
static Settings dryAt (double x, double depth, double width = 1.0)
{
    Settings s;
    s.place = { x, depth, width };
    s.hallAmount = 0.0;
    return s;
}
static Stereo tone (double seconds, double frequency)
{
    Stereo s;
    for (int i = 0; i < (int) (seconds * 48000.0); ++i)
        s.left.push_back ((float) (0.3 * std::sin (6.283185307179586 * frequency * i / 48000.0)));
    s.right = s.left;
    return s;
}

static void testPlace()
{
    const auto mono = noise (2.0, true);
    check (std::abs (sides (render (mono, dryAt (0.0, 5.0)))) < 0.01, "the middle is the middle");
    check (std::abs (level (render (mono, dryAt (0.0, std::sqrt (64.0 - 2.1 * 2.1) - 3.0))) - level (mono)) < 0.6, "at 8 m a dry sound keeps its level");
    double last = -100.0;
    auto rising = true;
    for (double x = -10.0; x <= 10.0; x += 1.0)
    {
        const auto side = sides (render (mono, dryAt (x, 4.0)));
        rising = rising && side > last;
        last = side;
    }
    check (rising && last < 25.0, "from left to right without a jump; at the edge the other side is " + text (last) + " dB softer");
    const auto left = sides (render (mono, dryAt (-5.0, 4.0))), right = sides (render (mono, dryAt (5.0, 4.0)));
    check (std::abs (left + right) < 0.05, "left and right mirror each other: " + text (left) + " and " + text (right) + " dB");

    const auto front = render (mono, dryAt (0.0, 3.0)), back = render (mono, dryAt (0.0, 15.0));
    check (level (front) - level (back) > 4.0 && level (front) - level (back) < 9.0, "15 m is " + text (level (front) - level (back)) + " dB softer than 3 m");
    const auto heard = [] (double frequency, double depth) { return level (render (tone (1.0, frequency), dryAt (0.0, depth)), 24000); };
    const auto duller = (heard (10000.0, 3.0) - heard (10000.0, 15.0)) - (heard (200.0, 3.0) - heard (200.0, 15.0));
    check (duller > 1.5 && duller < 6.0, "and at 10 kHz another " + text (duller) + " dB");

    // Width: how much the two sides differ.
    const auto difference = [] (const Stereo& s)
    {
        std::vector<float> side, middle;
        for (std::size_t i = 0; i < s.left.size(); ++i) { side.push_back (s.left[i] - s.right[i]); middle.push_back (s.left[i] + s.right[i]); }
        return decibels (rms (side)) - decibels (rms (middle));
    };
    const auto stereo = noise (2.0, false);
    const auto narrow = difference (render (stereo, dryAt (0.0, 4.0, 1.0))), wide = difference (render (stereo, dryAt (0.0, 4.0, 8.0))), far = difference (render (stereo, dryAt (0.0, 15.0, 8.0)));
    check (wide > narrow + 8.0 && far < wide - 4.0, "a wide section is wider, and narrower again from far away");
    check (difference (render (stereo, dryAt (0.0, 4.0, 0.0))) < -80.0, "width zero is one spot");

    auto several = dryAt (0.0, 4.0, 4.0);
    several.players = 1.0;
    const auto section = render (mono, several);
    const auto real = difference (render (stereo, dryAt (0.0, 4.0, 4.0)));
    check (std::abs (difference (section) - real) < 2.0, "players make a mono sound as wide as a stereo recording: " + text (difference (section)) + " against " + text (real) + " dB");
    const auto one = render (mono, dryAt (0.0, 4.0, 4.0));
    double worst = 0.0;
    for (std::size_t i = 0; i < one.left.size(); ++i)
        worst = std::max (worst, std::abs ((double) section.left[i] + section.right[i] - one.left[i] - one.right[i]));
    check (worst < 1.0e-5, "and disappear in mono");
}

static void testRecorded()
{
    const auto input = noise (1.5, false);
    for (const auto& section : sections)
    {
        Settings s;
        s.recorded = true;
        s.hallAmount = 1.0;
        s.players = 1.0;
        s.place = s.seat = { section.modern.x, section.modern.depth, section.width };
        s.place.x += 1.0e-6;   // rounding of a slider
        s.outputDb = 1.0e-6;
        const auto out = render (input, s);
        if (out.left != input.left || out.right != input.right)
            check (false, std::string (section.name) + " changes on its own seat");
    }
    check (true, "on its own seat every sample stays the same, also with the hall fully open");

    // Record a section on its seat with the engine itself, move it, and compare with playing it there from the start.
    const auto mono = noise (2.0, true);
    double worstPlace = 0.0, worstLevel = 0.0;
    for (const auto& from : sections)
        for (const auto& to : sections)
        {
            auto s = dryAt (from.modern.x, from.modern.depth, 0.0);
            const auto recording = render (mono, s);
            const auto wanted = render (mono, dryAt (to.modern.x, to.modern.depth, 0.0));
            s.recorded = true;
            s.seat = { from.modern.x, from.modern.depth, 2.0 };
            s.place = { to.modern.x, to.modern.depth, 2.0 };
            const auto moved = render (recording, s);
            worstPlace = std::max (worstPlace, std::abs (sides (moved) - sides (wanted)));
            worstLevel = std::max (worstLevel, std::abs (level (moved) - level (wanted)));
        }
    check (worstPlace < 0.1, "a moved recording comes from the new place, not from both: at most " + text (worstPlace) + " dB off");
    check (worstLevel < 1.0, "and at the level of that place: at most " + text (worstLevel) + " dB off");

    // The hall in a recording is on both sides and has to stay there.
    Settings s;
    s.recorded = true;
    s.hallAmount = 0.0;
    s.seat = { sections[1].modern.x, sections[1].modern.depth, sections[1].width };
    s.place = { sections[1].antiphonal.x, sections[1].antiphonal.depth, sections[1].width };
    const auto hall = render (input, s);
    double product = 0.0;
    for (std::size_t i = 0; i < hall.left.size(); ++i) product += (double) hall.left[i] * hall.right[i];
    product /= (double) hall.left.size() * rms (hall.left) * rms (hall.right);
    check (std::abs (sides (hall)) < 1.0 && std::abs (product) < 0.1,
           "the recorded hall stays wide when the second violins cross the stage: balance " + text (sides (hall)) + " dB, correlation " + text (product));

    // More hall only when it moves back.
    auto pulse = noise (3.0, true);
    std::fill (pulse.left.begin() + 24000, pulse.left.end(), 0.0f);
    std::fill (pulse.right.begin() + 24000, pulse.right.end(), 0.0f);
    s.hallAmount = 1.0;
    s.seat = { 0.0, 6.0, 2.0 };
    s.place = { 0.0, 3.0, 2.0 };
    const auto nearer = level (render (pulse, s), 30000, 48000);
    s.place.depth = 9.0;
    const auto further = level (render (pulse, s), 30000, 48000);
    s.place.depth = 14.0;
    const auto furthest = level (render (pulse, s), 30000, 48000);
    check (nearer < -200.0, "moving forward adds no hall");
    check (further > -80.0 && furthest > further + 3.0, "moving back does: " + text (further) + " and " + text (furthest) + " dB");
}

static void testHall()
{
    auto burst = noise (1.0, true);
    for (int pass = 0; pass < 2; ++pass)      // middle tones, because every pitch has its own decay time
    {
        float low = 0.0f;
        for (auto& v : burst.left)
            v = low += 0.12f * (v - low);
    }
    burst.right = burst.left;
    burst.left.resize (48000 * 9);
    burst.right.resize (48000 * 9);
    for (std::size_t h = 0; h < halls.size(); ++h)
    {
        Settings s;
        s.hall = (int) h;
        s.hallAmount = 1.0;
        const auto out = render (burst, s);
        // Decay time from the slope between 0.15 and 0.15 + a third of the decay time.
        const auto window = [&] (double t) { const auto from = (std::size_t) ((1.0 + t) * 48000.0); return level (out, from, from + 7200); };
        const auto span = halls[h].mid / 3.0;
        const auto measured = -60.0 * span / (window (0.15 + span) - window (0.15));
        check (std::abs (measured / halls[h].mid - 1.0) < 0.15, std::string (halls[h].name) + ": decays in " + text (measured) + " s, asked " + text (halls[h].mid) + " s");
        std::size_t last = 0;
        for (std::size_t i = 0; i < out.left.size(); ++i)
            if (out.left[i] != 0.0f || out.right[i] != 0.0f)
                last = i;
        const auto end = (double) last / 48000.0 - 1.0;
        check (end < StageEngine::tailSeconds (s), "    exact silence after " + text (end) + " s, reported " + text (StageEngine::tailSeconds (s)) + " s");
    }

    // The hall against the direct sound: 6 dB more for twice the distance.
    const auto balance = [&] (double depth)
    {
        Settings s;
        s.place = { 0.0, depth, 1.0 };
        s.hallAmount = 0.5;
        s.air = 0.0;
        const auto with = render (burst, s);
        s.hallAmount = 0.0;
        return level (with, 55000, 80000) - level (render (burst, s), 0, 48000);
    };
    const auto step = balance (12.7) - balance (4.6);   // 7.9 and 15.8 m to the microphones
    check (std::abs (step - 6.0) < 1.0, "twice as far has " + text (step) + " dB more hall");

    // Reflections come first from the side where the section sits.
    Stereo click { std::vector<float> (9600), std::vector<float> (9600) };
    click.left[0] = click.right[0] = 1.0f;
    Settings s;
    s.place = { -8.0, 6.0, 1.0 };
    s.hallAmount = 1.0;
    const auto out = render (click, s);
    Stereo first { { out.left.begin() + 200, out.left.begin() + 1200 }, { out.right.begin() + 200, out.right.begin() + 1200 } };
    check (sides (first) < -3.0, "on the left the first reflections come from the left: " + text (-sides (first)) + " dB");
    const auto late = render (burst, s);
    Stereo tail { { late.left.begin() + 60000, late.left.begin() + 90000 }, { late.right.begin() + 60000, late.right.begin() + 90000 } };
    check (std::abs (sides (tail)) < 1.5, "the hall itself is on both sides");
}

static void testLimits()
{
    std::mt19937 random (7);
    const auto pick = [&] (double a, double b) { return std::uniform_real_distribution<double> (a, b) (random); };
    const auto anySettings = [&]
    {
        Settings s;
        s.recorded = pick (0, 1) < 0.4;
        s.place = { pick (-10, 10), pick (0.5, 17), pick (0, 14) };
        s.seat = { pick (-10, 10), pick (0.5, 17), pick (0, 14) };
        s.players = pick (0, 1);
        s.air = pick (0, 2);
        s.hall = (int) pick (0, 3.99);
        s.hallAmount = pick (0, 1) < 0.2 ? 0.0 : pick (0, 1);
        s.decay = pick (0.5, 1.5);
        s.bypassed = pick (0, 1) < 0.1;
        return s;
    };

    // The block size makes no difference.
    auto same = true;
    for (int i = 0; i < 4; ++i)
    {
        const auto s = anySettings();
        const auto input = noise (0.7, false, 48000.0, 20u + (unsigned) i);
        const auto a = render (input, s, 48000.0, 512), b = render (input, s, 48000.0, 37);
        same = same && a.left == b.left && a.right == b.right;
    }
    check (same, "the block size makes no difference");

    // Anything can change at any moment, at every sample rate.
    for (const auto rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        StageEngine engine;
        engine.prepare (rate);
        double loudest = 0.0;
        auto finite = true;
        for (int i = 0; i < 120; ++i)
        {
            auto s = noise (0.05, i % 2 == 0, rate, (unsigned) i);
            if (i % 9 == 0) s.left[5] = std::numeric_limits<float>::quiet_NaN();
            if (i % 11 == 0) s.right[9] = std::numeric_limits<float>::infinity();
            run (engine, s, anySettings(), 64 + (std::size_t) i);
            for (const auto* c : { &s.left, &s.right })
                for (const auto v : *c) { finite = finite && std::isfinite (v); loudest = std::max (loudest, (double) std::abs (v)); }
        }
        check (finite && loudest < 4.0, text (rate / 1000.0) + " kHz: stays finite, peak " + text (loudest));
    }

    // Dragging a section and changing the hall must not click. A low tone makes a click easy to see.
    StageEngine engine;
    engine.prepare (48000.0);
    Settings s;
    s.hallAmount = 0.8;
    double previous[2] {}, slope[2] {}, bend = 0.0, calm = 0.0;
    int n = 0;
    for (int b = 0; b < 1500; ++b)
    {
        float l[64], r[64];
        for (int i = 0; i < 64; ++i, ++n)
            l[i] = r[i] = (float) (0.5 * std::sin (2.0 * 3.14159265358979 * 110.0 * n / 48000.0));
        if (b > 500)
        {
            s.place.x = -8.0 + 16.0 * (b % 200) / 200.0;
            s.place.depth = 1.0 + (b % 130) * 0.1;
            s.hall = (b / 250) % 4;
            s.hallAmount = b > 1200 ? 0.0 : 0.8;
            s.recorded = b > 1350;
        }
        engine.process (l, r, 64, s);
        for (int i = 0; i < 64; ++i)
            for (int c = 0; c < 2; ++c)
            {
                const auto v = (double) (c == 0 ? l[i] : r[i]);
                const auto turn = std::abs (v - previous[c] - slope[c]);
                slope[c] = v - previous[c];
                previous[c] = v;
                if (b > 500) bend = std::max (bend, turn);
                else if (b > 400) calm = std::max (calm, turn);
            }
    }
    check (bend < 0.004, "no clicks while everything moves: " + text (1000.0 * bend) + " against " + text (1000.0 * calm) + " at rest (x 0.001)");

    // Bypass gives back the input.
    s = {};
    s.bypassed = true;
    const auto input = noise (1.0, false);
    const auto out = render (input, s);
    double worst = 0.0;
    for (std::size_t i = 4800; i < input.left.size(); ++i)
        worst = std::max (worst, (double) std::abs (out.left[i] - input.left[i]));
    check (worst < 1.0e-6, "bypass is the input");

    // After silence() nothing of the old sound comes back.
    engine.prepare (48000.0);
    s = {};
    s.hallAmount = 1.0;
    auto loud = noise (1.0, false);
    run (engine, loud, s);
    engine.silence();
    Stereo empty { std::vector<float> (48000), std::vector<float> (48000) };
    run (engine, empty, s);
    check (rms (empty.left) == 0.0 && rms (empty.right) == 0.0, "a jump in the song drops the hall");

    // And after the hall was off for a while either.
    run (engine, loud, s);
    s.hallAmount = 0.0;
    Stereo pause { std::vector<float> (24000), std::vector<float> (24000) };
    run (engine, pause, s);
    s.hallAmount = 1.0;
    Stereo again { std::vector<float> (48000), std::vector<float> (48000) };
    run (engine, again, s);
    check (rms (again.left) < 1.0e-6, "turning the hall on again brings back no old sound");
}

int main (int argc, char* argv[])
{
    const std::string part = argc > 1 ? argv[1] : "all";
    const auto wants = [&] (const char* name) { return part == name || part == "all"; };
    if (wants ("place"))    testPlace();
    if (wants ("recorded")) testRecorded();
    if (wants ("hall"))     testHall();
    if (wants ("limits"))   testLimits();
    std::printf ("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
