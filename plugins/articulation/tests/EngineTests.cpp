// SPDX-License-Identifier: GPL-3.0-only
#include "Presets.h"
#include <cstdio>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace articulation;

static int failures = 0;
static void check (bool ok, const std::string& what, const std::string& heard = {})
{
    std::printf ("%s  %s%s\n", ok ? "ok  " : "FAIL", what.c_str(), ok || heard.empty() ? "" : ("   HEARD: " + heard).c_str());
    failures += ! ok;
}

struct In { std::int64_t time; std::uint8_t a, b, c; };
struct Sent
{
    std::int64_t time; int status, channel, key, value;
    bool operator== (const Sent&) const = default;
};

static constexpr std::int64_t ms = 48;      // samples

static In on (std::int64_t t, int key, int velocity = 80, int channel = 0) { return { t * ms, (std::uint8_t) (0x90 | channel), (std::uint8_t) key, (std::uint8_t) velocity }; }
static In off (std::int64_t t, int key, int channel = 0) { return { t * ms, (std::uint8_t) (0x80 | channel), (std::uint8_t) key, 64 }; }

static std::vector<Sent> play (const Settings& settings, const std::vector<In>& events, int block = 512)
{
    const auto engine = std::make_unique<Engine>();
    std::vector<Sent> sent;
    const auto out = [&] (const std::uint8_t* d, int size, std::int64_t time)
    {
        sent.push_back ({ time, d[0] & 0xf0, (d[0] & 15) + 1, d[1], size > 2 ? d[2] : 0 });
    };
    size_t next = 0;
    const auto length = events.back().time + 1000 * ms;
    for (std::int64_t t = 0; t < length; t += block)
    {
        engine->begin (settings, 48000.0, t);
        for (; next < events.size() && events[next].time < t + block; ++next)
            engine->add (&events[next].a, 3, events[next].time, out);
        engine->render (t + block, out);
    }
    return sent;
}

// The articulation each note gets, such as "60:Legato 62:Staccato", from the keyswitch that was sent last.
static std::string hear (const Settings& s, const std::vector<In>& events, const Family& family = families[0])
{
    std::string text;
    auto current = -1;
    for (const auto& e : play (s, events))
        if (e.status == 0x90)
        {
            if (e.key < s.firstKey + numKeyswitches && e.key >= s.firstKey)
                current = e.key - s.firstKey;
            else
                text += (text.empty() ? "" : " ") + std::to_string (e.key) + ":" + (current < 0 ? "none" : family.articulations[(size_t) current]);
        }
    return text;
}

static void expect (const std::string& what, const Settings& s, const std::vector<In>& events, const std::string& expected, const Family& family = families[0])
{
    const auto heard = hear (s, events, family);
    check (heard == expected, what, heard);
}

// Random playing with every setting: nothing hangs, nothing is lost, notes keep their time and get one keyswitch at a time.
static void testRandomly()
{
    auto blocks = true, timing = true, order = true, closed = true;
    for (unsigned seed = 1; seed <= 300; ++seed)
    {
        std::mt19937 random (seed);
        const auto r = [&] (int n) { return (int) (random() % (unsigned) n); };
        Settings s;
        s.firstKey = r (3) != 0 ? 0 : r (30);
        for (auto& key : s.keys)
            key = r (numKeyswitches + 1) - 1;
        s.shortMs = 60 + r (340);
        s.veryShortMs = 20 + r (180);
        s.softBelow = r (128);
        s.live = r (2) != 0;
        s.legatoStart = r (2) != 0;

        std::vector<In> events;
        std::array<std::array<bool, 128>, 2> down {};
        std::int64_t t = 5;
        for (int i = 0; i < 400; ++i)
        {
            t += r (4) == 0 ? 0 : (r (3) != 0 ? r (120) : r (900));
            const auto c = r (2), key = r (12) == 0 ? r (30) : 40 + r (40);
            if (r (15) == 0)
                events.push_back ({ t * ms, (std::uint8_t) (0xb0 | c), 1, (std::uint8_t) r (128) });
            else
            {
                auto& isDown = down[(size_t) c][(size_t) key];
                events.push_back (isDown ? off (t, key, c) : on (t, key, 1 + r (127), c));
                isDown = ! isDown;
            }
        }
        for (int c = 0; c < 2; ++c)
            for (int key = 0; key < 128; ++key)
                if (down[(size_t) c][(size_t) key])
                    events.push_back (off (++t, key, c));

        const auto sent = play (s, events);
        blocks = blocks && sent == play (s, events, 37) && sent == play (s, events, 4096);

        // Notes to play and controllers come out exactly as they went in, late by the delay.
        const auto isSwitch = [&] (int status, int key) { return status != 0xb0 && key >= s.firstKey && key < s.firstKey + numKeyswitches; };
        std::vector<Sent> wanted, heard;
        for (const auto& e : events)
            if (! isSwitch (e.a & 0xf0, e.b))
                wanted.push_back ({ e.time + Engine::delayMs (s) * ms, e.a & 0xf0, (e.a & 15) + 1, e.b, e.c });
        std::array<std::array<int, 128>, 17> open {};
        std::int64_t last = 0;
        for (const auto& e : sent)
        {
            order = order && e.time >= last;
            last = e.time;
            if (! isSwitch (e.status, e.key))
                heard.push_back (e);
            if (e.status != 0xb0)
            {
                auto& n = open[(size_t) e.channel][(size_t) e.key];
                n += e.status == 0x90 ? 1 : -1;
                closed = closed && n >= 0 && n <= 1;
            }
        }
        for (const auto& channel : open)
            for (const auto n : channel)
                closed = closed && n == 0;
        timing = timing && wanted == heard;
    }
    check (blocks, "Random playing: the block size makes no difference");
    check (timing, "Random playing: every note and controller comes out, with the same delay");
    check (order, "Random playing: nothing goes back in time");
    check (closed, "Random playing: every note and keyswitch starts once and ends once");
}

int main()
{
    const Settings s;
    expect ("Long notes that overlap are legato, from the first one", s,
            { on (0, 60), on (500, 62), off (520, 60), on (1000, 64), off (1020, 62), off (1500, 64) }, "60:Legato 62:Legato 64:Legato");
    expect ("A chord that is held is long", s,
            { on (0, 60), on (10, 64), on (25, 67), off (900, 60), off (900, 64), off (905, 67) }, "60:Long 64:Long 67:Long");
    expect ("Chords that overlap stay long", s,
            { on (0, 60), on (0, 64), on (500, 62), on (510, 65), off (520, 60), off (520, 64), off (900, 62), off (900, 65) },
            "60:Long 64:Long 62:Long 65:Long");
    expect ("A melody over a held chord is long", s,
            { on (0, 48), on (0, 55), on (500, 72), off (900, 72), off (900, 48), off (900, 55) }, "48:Long 55:Long 72:Long");
    expect ("Short notes are staccato, very short ones spiccato", s,
            { on (0, 60), off (120, 60), on (250, 60), off (300, 60), on (500, 62), off (650, 62), on (800, 62), off (951, 62) },
            "60:Staccato 60:Spiccato 62:Staccato 62:Legato");
    expect ("A short chord gets one articulation", s,
            { on (0, 60), on (15, 64), off (70, 60), off (110, 64) }, "60:Spiccato 64:Spiccato");
    expect ("Fast notes that do not overlap are no chord", s,
            { on (0, 60), off (30, 60), on (35, 62), off (130, 62) }, "60:Spiccato 62:Staccato");
    expect ("Overlapping fast notes are legato", s,
            { on (0, 60), on (100, 62), off (110, 60), on (200, 64), off (210, 62), off (290, 64) }, "60:Staccato 62:Legato 64:Legato");
    expect ("Soft short notes are pizzicato", s, { on (0, 60, 40), off (60, 60), on (250, 62, 40), off (370, 62) }, "60:Pizzicato 62:Pizzicato");
    expect ("A row of short notes does not flip at the edge of soft", s,
            { on (0, 60, 45), off (60, 60), on (250, 62, 55), off (310, 62), on (500, 64, 70), off (560, 64), on (750, 65, 45), off (810, 65) },
            "60:Pizzicato 62:Pizzicato 64:Spiccato 65:Spiccato");
    expect ("Soft long notes are not pizzicato", s, { on (0, 60, 20), off (800, 60) }, "60:Legato");

    auto t = s;
    t.legatoStart = false;
    expect ("Separate held notes can be long", t,
            { on (0, 60), off (400, 60), on (500, 62), on (900, 64), off (910, 62), off (1200, 64) }, "60:Long 62:Long 64:Legato");
    t = s;
    t.keys = families[2].keys;
    expect ("Brass: short falls back to staccatissimo", t, { on (0, 60, 20), off (120, 60), on (300, 60), off (350, 60) },
            "60:Staccatissimo 60:Staccatissimo", families[2]);
    t.keys = families[3].keys;
    expect ("Discover: legato falls back to long", t, { on (0, 60), on (500, 62), off (510, 60), off (900, 62), on (1000, 60, 30), off (1040, 60) },
            "60:Long 62:Long 60:Pizzicato", families[3]);
    t.keys = { -1, -1, -1, -1, -1 };
    check (play (t, { on (0, 60), off (500, 60) }).size() == 2, "With everything off there are no keyswitches");

    // The player's own keyswitches.
    expect ("A keyswitch held by hand wins, also when it comes a moment after the note", s,
            { on (0, 60), on (0, 8), off (500, 60), off (500, 8), on (500, 62), off (560, 62) }, "60:Tremolo 62:Spiccato");
    t = s;
    t.firstKey = 24;
    expect ("The keyswitches can be moved", t, { on (0, 60), off (60, 60) }, "60:Spiccato");

    // Times.
    {
        const auto sent = play (s, { on (100, 60), off (160, 60) });
        const std::vector<Sent> wanted { { 250 * ms, 0x90, 1, 4, 100 }, { 255 * ms, 0x90, 1, 60, 80 }, { 270 * ms, 0x80, 1, 4, 64 }, { 315 * ms, 0x80, 1, 60, 64 } };
        check (sent == wanted, "The keyswitch goes 5 ms ahead of the note, and the note keeps its length");
        const auto twice = play (s, { on (0, 60), off (60, 60), on (200, 60), off (260, 60), on (4000, 60), off (4060, 60) });
        auto switches = 0;
        for (const auto& e : twice)
            switches += e.status == 0x90 && e.key == 4;
        check (switches == 2, "The same keyswitch is not repeated, except after a rest");
    }

    // Live.
    t = s;
    t.live = true;
    {
        const auto sent = play (t, { on (100, 60), off (900, 60) });
        check (sent.size() > 1 && sent[1].key == 60 && sent[1].time == 102 * ms, "Live: a note is only 2 ms late");
    }
    expect ("Live: a note is expected to be like the one before it", t,
            { on (0, 60), off (60, 60), on (250, 62), off (310, 62), on (500, 64), off (1200, 64), on (1300, 65), off (1900, 65) },
            "60:Legato 62:Spiccato 64:Spiccato 65:Legato");
    expect ("Live: overlapping notes are legato at once", t, { on (0, 60), on (400, 62), off (410, 60), off (900, 62) }, "60:Legato 62:Legato");
    expect ("Live: a short chord stays together", t,
            { on (0, 60), off (60, 60), on (300, 60), on (310, 64), off (360, 60), off (365, 64) }, "60:Legato 60:Spiccato 64:Spiccato");

    // All notes off.
    {
        const auto sent = play (s, { on (0, 60), on (1000, 62), { 1050 * ms, 0xb0, 123, 0 }, off (1200, 60) });
        auto ons = 0, offs = 0;
        for (const auto& e : sent)
            if (e.key >= numKeyswitches && e.status != 0xb0)
                ++(e.status == 0x90 ? ons : offs);
        check (ons == 1 && offs >= 1, "All Notes Off ends what sounds and drops what was still to come");
    }

    // Bypass, which calls flush().
    {
        const auto countEnds = [&s] (std::vector<In> events, std::int64_t flushAt, int key)
        {
            const auto engine = std::make_unique<Engine>();
            auto ends = 0;
            const auto out = [&] (const std::uint8_t* d, int, std::int64_t) { ends += (d[0] & 0xf0) == 0x80 && d[1] == key; };
            engine->begin (s, 48000.0, 0);
            for (const auto& e : events)
                engine->add (&e.a, 3, e.time, out);
            engine->render (flushAt * ms, out);
            engine->flush (flushAt * ms, out);
            return ends;
        };
        check (countEnds ({ on (0, 0), off (500, 0) }, 505, 0) == 1, "Bypass ends a keyswitch by hand that was just released");
        check (countEnds ({ on (0, 0) }, 505, 0) == 1, "and one that is still held");
        check (countEnds ({ off (0, 60) }, 5, 60) == 1, "and a note that began while bypassed");
        check (countEnds ({ on (0, 60), off (500, 60) }, 505, 60) == 1, "and a note that was just released, once");
        check (countEnds ({ on (0, 60), off (50, 60) }, 60, 60) == 0, "but not a note that was never heard");
    }
    testRandomly();
    std::printf ("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures != 0;
}
