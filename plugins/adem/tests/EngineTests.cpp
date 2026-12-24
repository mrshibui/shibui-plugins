// SPDX-License-Identifier: GPL-3.0-only
#include "Breather.h"
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <string>
#include <vector>

static int failures = 0;
static void check (bool ok, const std::string& what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    failures += ! ok;
}

struct Message
{
    std::int64_t time;
    int status, a, b;
    bool operator== (const Message&) const = default;
};

static constexpr std::int64_t beat = 24000;   // 120 bpm at 48 kHz
static Message on (std::int64_t t, int note, int velocity = 127, int channel = 0) { return { t, 0x90 | channel, note, velocity }; }
static Message off (std::int64_t t, int note, int channel = 0) { return { t, 0x80 | channel, note, 0 }; }
static Message cc (std::int64_t t, int number, int value, int channel = 0) { return { t, 0xb0 | channel, number, value }; }

static Breather::Settings defaults()
{
    Breather::Settings s;
    s.keyswitchesBelow = 21;
    s.ranges = {{ { true, 30, 100 }, { true, 80, 120 } }};
    return s;
}

static std::vector<Message> play (const std::vector<Message>& events, std::int64_t length, const Breather::Settings& s, int block = 512)
{
    auto settings = s;           // an arc starts at the first sample, and the song keeps playing
    const auto breather = std::make_unique<Breather>();
    breather->reset();
    std::vector<Message> sent;
    const auto out = [&] (const std::uint8_t* d, int, std::int64_t time) { sent.push_back ({ time, d[0], d[1], d[2] }); };
    std::size_t next = 0;
    for (std::int64_t t = 0; t < length; t += block)
    {
        const auto end = std::min (length, t + block);
        breather->setTempo (120.0, 48000.0);
        settings.following.beat = (double) t / beat;
        settings.following.blockTime = t;
        settings.following.beatsPerSample = 1.0 / beat;
        for (; next < events.size() && events[next].time < end; ++next)
        {
            const std::uint8_t data[] { (std::uint8_t) events[next].status, (std::uint8_t) events[next].a, (std::uint8_t) events[next].b };
            breather->process (data, 3, events[next].time, settings, out);
        }
        breather->advance (end - 1, settings, out);
    }
    return sent;
}

// The value of a controller at a moment, or -1.
static int valueAt (const std::vector<Message>& sent, std::int64_t time, int number, int channel = 0)
{
    auto value = -1;
    for (const auto& m : sent)
        if (m.time <= time && m.status == (0xb0 | channel) && m.a == number)
            value = m.b;
    return value;
}

static int largestStep (const std::vector<Message>& sent, int number, std::int64_t from = 0)
{
    auto last = -1, step = 0;
    for (const auto& m : sent)
        if (m.status == 0xb0 && m.a == number)
        {
            if (last >= 0 && m.time >= from) step = std::max (step, std::abs (m.b - last));
            last = m.b;
        }
    return step;
}

static bool isNear (int value, int wanted, int margin = 2) { return std::abs (value - wanted) <= margin; }

int main()
{
    const auto s = defaults();
    {
        const auto sent = play ({ on (100, 60), off (4 * beat, 60) }, 8 * beat, s);
        check (sent.size() > 3 && sent[0] == cc (100, 1, 30) && sent[1] == cc (100, 11, 80) && sent[2] == on (100, 60),
               "Both controllers are at their low value just before the first note");
        check (isNear (valueAt (sent, 2 * beat, 1), 100) && isNear (valueAt (sent, 2 * beat, 11), 120), "Halfway a long note is at its top");
        check (isNear (valueAt (sent, beat, 1), 65) && isNear (valueAt (sent, 3 * beat, 1), 65), "and rises and falls evenly");
        check (valueAt (sent, 8 * beat, 1) == 30 && valueAt (sent, 8 * beat, 11) == 80, "It ends where it began");
        check (largestStep (sent, 1) <= 2, "There are no jumps");
        const auto last = sent.back().time;
        check (last < 6 * beat, "After the fade it is silent");
    }
    {
        const auto sent = play ({ on (0, 60), off (2 * beat, 60) }, 6 * beat, s);
        check (isNear (valueAt (sent, 2 * beat - 1, 1), 100) && isNear (valueAt (sent, 2 * beat + beat / 2, 1), 65)
                   && valueAt (sent, 3 * beat + 500, 1) == 30, "A note that stops at the top fades in one beat");
    }
    {
        const auto loud = play ({ on (0, 60, 127) }, 4 * beat, s), soft = play ({ on (0, 60, 1) }, 4 * beat, s);
        check (isNear (valueAt (loud, 2 * beat, 1), 100) && isNear (valueAt (soft, 2 * beat, 1), 65), "A soft note has a lower top");
        auto fixed = s;
        fixed.velocity = 0.0;
        check (isNear (valueAt (play ({ on (0, 60, 1) }, 4 * beat, fixed), 2 * beat, 1), 100), "unless Velocity is 0");
    }
    {
        // Eight connected quarter notes: two swells, not eight.
        std::vector<Message> line;
        for (int i = 0; i < 8; ++i) { line.push_back (on (i * beat, 60 + i)); line.push_back (off ((i + 1) * beat - 1000, 60 + i)); }
        const auto sent = play (line, 12 * beat, s);
        check (isNear (valueAt (sent, 2 * beat, 1), 100, 4) && isNear (valueAt (sent, 4 * beat, 1), 30, 4)
                   && isNear (valueAt (sent, 6 * beat, 1), 100, 4), "Short notes share a swell");
        check (largestStep (sent, 1) <= 3, "and nothing jumps in between");
        auto each = s;
        each.everyNote = true;
        const auto separate = play (line, 12 * beat, each);
        check (separate != sent && valueAt (separate, 2 * beat, 1) < 70 && largestStep (separate, 1) <= 6, "Every note: they each start their own");
    }
    {
        const auto sent = play ({ on (0, 60), off (4 * beat, 60), on (4 * beat, 62), off (8 * beat, 62) }, 10 * beat, s);
        check (isNear (valueAt (sent, 4 * beat, 1), 30) && isNear (valueAt (sent, 6 * beat, 1), 100), "Two long notes in a row swell twice");
        const auto rest = play ({ on (0, 60), off (beat, 60), on (2 * beat, 60) }, 5 * beat, s);
        check (isNear (valueAt (rest, 4 * beat, 1), 100), "After a rest a swell starts again");
    }
    {
        auto loop = s;
        loop.repeat = true;
        const auto once = play ({ on (0, 60) }, 8 * beat, s), twice = play ({ on (0, 60) }, 8 * beat, loop);
        check (isNear (valueAt (once, 6 * beat, 1), 30) && isNear (valueAt (twice, 6 * beat, 1), 100), "Repeat: a very long note swells again");
        loop.peak = 1.0;
        check (largestStep (play ({ on (0, 60) }, 12 * beat, loop), 1) <= 8, "also without a jump when the peak is at the end");
    }
    {
        auto shape = s;
        shape.peak = 1.0;
        const auto grow = play ({ on (0, 60) }, 6 * beat, shape);
        check (isNear (valueAt (grow, 5 * beat, 1), 100) && largestStep (grow, 1) <= 1, "Peak 100: it grows and stays loud");
        shape.peak = 0.0;
        const auto die = play ({ on (0, 60), off (beat, 60), on (3 * beat, 60) }, 8 * beat, shape);
        check (valueAt (die, 0, 1) == 100 && valueAt (die, 3 * beat, 1) == 100 && valueAt (die, 8 * beat, 1) == 30, "Peak 0: it starts loud and dies away");
    }
    {
        const auto sent = play ({ on (0, 60, 40), on (500, 64, 100), on (900, 67, 60) }, 4 * beat, s);
        const auto single = play ({ on (0, 60, 100) }, 4 * beat, s);
        check (isNear (valueAt (sent, 2 * beat, 1), valueAt (single, 2 * beat, 1)), "The loudest note of a chord counts");
        const auto held = play ({ on (0, 60), on (0, 64), off (beat, 64) }, 4 * beat, s);
        check (isNear (valueAt (held, 2 * beat, 1), 100), "The swell goes on while one key is down");
        const auto pedal = play ({ cc (0, 64, 127), on (0, 60), off (beat, 60), cc (3 * beat, 64, 0) }, 6 * beat, s);
        check (isNear (valueAt (pedal, 2 * beat, 1), 100) && valueAt (pedal, 5 * beat, 1) == 30, "and while the pedal holds a note");
    }
    {
        const auto sent = play ({ on (0, 60), cc (beat, 1, 50), cc (2 * beat, 1, 55), off (3 * beat, 60), on (5 * beat, 60) }, 8 * beat, s);
        check (valueAt (sent, 3 * beat, 1) == 55 && valueAt (sent, 5 * beat - 1, 1) == 55, "Your own CC 1 wins until the end of the phrase");
        check (isNear (valueAt (sent, 2 * beat, 11), 120), "CC 11 goes on by itself");
        check (isNear (valueAt (sent, 7 * beat, 1), 100) && largestStep (sent, 1, 4 * beat) <= 2, "The next phrase starts from your value");
        const auto first = play ({ cc (0, 1, 90), on (0, 60) }, 4 * beat, s), after = play ({ on (0, 60), cc (10, 1, 90) }, 4 * beat, s);
        check (valueAt (first, 0, 1) == 90 && isNear (valueAt (first, 2 * beat, 1), 100) && isNear (valueAt (after, 2 * beat, 1), 100)
                   && largestStep (first, 1) <= 2, "A value together with the first note is only a start");
    }
    {
        const auto sent = play ({ on (0, 12), on (0, 60, 127, 3), on (beat, 60, 127, 5) }, 5 * beat, s);
        check (valueAt (sent, 5 * beat, 1) == -1, "A keyswitch starts nothing");
        check (isNear (valueAt (sent, 2 * beat, 1, 3), 100) && isNear (valueAt (sent, 3 * beat, 1, 5), 100)
                   && isNear (valueAt (sent, 2 * beat, 1, 5), 65), "Every channel breathes on its own");
        auto one = s;
        one.ranges[1].on = false;
        const auto only = play ({ on (0, 60) }, 4 * beat, one);
        check (valueAt (only, 4 * beat, 11) == -1 && valueAt (only, 2 * beat, 1) > 90, "A controller that is off is not sent");
        const auto panic = play ({ on (0, 60), cc (beat, 123, 0) }, 4 * beat, s);
        check (valueAt (panic, 4 * beat, 1) == 30, "All Notes Off ends the phrase");
    }

    {
        // The arc of Dirigent.
        const auto make = [] (std::vector<conductor::Point> points)
        {
            conductor::Arc arc;
            arc.set (points.data(), (int) points.size());
            return arc;
        };
        const auto follow = [&s] (const conductor::Arc& arc, double amount = 1.0) { auto f = s; f.following.arc = &arc; f.following.amount = amount; return f; };
        const std::vector<Message> note { on (0, 60), off (4 * beat, 60) };
        const auto calm = make ({ { 0, 0 } }), full = make ({ { 0, 1 } }), rise = make ({ { 0, 0 }, { 32, 1 } });
        const conductor::Arc none;
        const auto plain = play (note, 6 * beat, s);
        check (play (note, 6 * beat, follow (none)) == plain && play (note, 6 * beat, follow (calm, 0.0)) == plain, "Without an arc, or with ARC 0, nothing changes");
        const auto quiet = play (note, 6 * beat, follow (calm)), loud = play (note, 6 * beat, follow (full));
        check (valueAt (quiet, 2 * beat, 1) == 30 && isNear (valueAt (loud, 2 * beat, 1), 100), "Calm keeps a swell low, a climax lets it reach its top");
        check (isNear (valueAt (loud, 100, 1), 65) && isNear (valueAt (loud, 4 * beat - 1, 1), 65), "and it starts and ends higher there");
        check (isNear (valueAt (play (note, 6 * beat, follow (calm, 0.5)), 2 * beat, 1), 65), "ARC 50 does half");

        std::vector<Message> song;
        for (int i = 0; i < 8; ++i) { song.push_back (on (4 * i * beat, 60 + i)); song.push_back (off (4 * (i + 1) * beat, 60 + i)); }
        const auto sent = play (song, 34 * beat, follow (rise));
        auto grows = true;
        for (int i = 1; i < 8; ++i) grows = grows && valueAt (sent, (4 * i + 2) * beat, 1) > valueAt (sent, (4 * i - 2) * beat, 1);
        check (grows && valueAt (sent, 2 * beat, 1) < 40 && valueAt (sent, 30 * beat, 1) > 90 && largestStep (sent, 1) <= 3, "Eight long notes grow together with the arc");

        const auto drop = make ({ { 0, 1 }, { 2, 1 }, { 2.01f, 0 }, { 40, 0 } });
        const auto dropped = play (note, 6 * beat, follow (drop));
        check (valueAt (dropped, 2 * beat + beat, 1) == 30 && largestStep (dropped, 1) <= 6, "A sudden drop in the arc is quick, but not a jump");
    }

    // Random music with random settings: the result does not depend on the block size, everything that came in goes out
    // in order, and the values stay inside 0 to 127.
    auto wrong = 0;
    for (unsigned seed = 1; seed <= 300; ++seed)
    {
        std::mt19937 generator (seed);
        const auto pick = [&] (int n) { return (int) (generator() % (unsigned) n); };
        auto r = defaults();
        r.length = 0.5 * (1 + pick (32));
        r.peak = pick (101) * 0.01;
        r.velocity = pick (101) * 0.01;
        r.fade = 0.25 * pick (33);
        r.everyNote = pick (2);
        r.repeat = pick (2);
        conductor::Arc arc;
        std::vector<conductor::Point> points;
        for (int i = 0; i < 20; ++i) points.push_back ({ (float) (i * 8 + pick (8)), (float) pick (101) * 0.01f });
        arc.set (points.data(), (int) points.size());
        r.following.arc = pick (2) ? &arc : nullptr;
        r.following.amount = pick (101) * 0.01;
        for (auto& range : r.ranges) range = { pick (4) != 0, pick (128), pick (128) };

        std::vector<Message> events;
        std::int64_t t = 0;
        for (int i = 0; i < 300; ++i)
        {
            t += pick (3) ? pick (3000) : pick (60000);
            const auto kind = pick (20), channel = pick (3), note = 10 + pick (30);
            if (kind < 9) events.push_back (on (t, note, 1 + pick (127), channel));
            else if (kind < 16) events.push_back (off (t, note, channel));
            else events.push_back (cc (t, std::vector<int> { 1, 11, 64, 7, 121, 123 }[(std::size_t) pick (6)], pick (128), channel));
        }
        const auto sent = play (events, t + 200000, r, 512);
        auto ok = sent == play (events, t + 200000, r, 37) && sent == play (events, t + 200000, r, 4096);
        std::size_t found = 0;
        for (std::size_t i = 0; i < sent.size(); ++i)
        {
            ok = ok && sent[i].b >= 0 && sent[i].b <= 127 && (i == 0 || sent[i - 1].time <= sent[i].time);
            if (found < events.size() && sent[i] == events[found]) ++found;
        }
        wrong += ! (ok && found == events.size());
    }
    check (wrong == 0, "300 random pieces, " + std::to_string (wrong) + " wrong");
    std::printf ("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures != 0;
}
