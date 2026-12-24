// SPDX-License-Identifier: GPL-3.0-only
#include "ShadowEngine.h"
#include <iostream>
#include <random>
#include <string>

using namespace schaduw;

static int failures = 0;
static void check (bool ok, const std::string& what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
    failures += ! ok;
}

static void expect (const std::string& heard, const std::string& expected, const std::string& what)
{
    check (heard == expected, what);
    if (heard != expected)
        std::cout << "      heard:    " << heard << "\n      expected: " << expected << "\n";
}

// 1000 samples a second, so a sample is a millisecond. Written as "+72/60@20" (note, velocity, time), "-72@120" or "c1=70@20".
// Channels other than the first come in front: "2:+72/60@20".
struct Host
{
    Host()                           { settings.margin = 0; }

    Engine engine;
    Settings settings;
    int block = 64;
    long time = 0;
    std::string heard;
    std::array<std::array<int, 128>, 16> held {};
    std::array<int, 16> pedal {}, bend {};
    std::array<bool, 16> silenced {};
    bool clean = true, ordered = true;
    long last = 0;
    int shadows = 0;
    struct In { long time; std::array<std::uint8_t, 3> data; };
    std::vector<In> in;
    size_t next = 0;

    Host& send (long t, int a, int b, int c) { in.push_back ({ t, { (std::uint8_t) a, (std::uint8_t) b, (std::uint8_t) c } }); return *this; }
    Host& on (long t, int note, int velocity = 100, int channel = 0)   { return send (t, 0x90 | channel, note, velocity); }
    Host& off (long t, int note, int channel = 0)                      { return send (t, 0x80 | channel, note, 0); }
    Host& note (long from, long to, int n, int velocity = 100)         { on (from, n, velocity); return off (to, n); }
    Host& cc (long t, int number, int value, int channel = 0)          { return send (t, 0xb0 | channel, number, value); }

    void out (int sample, const std::uint8_t* data, int size)
    {
        const auto t = time + sample;
        ordered = ordered && t >= last && sample >= 0 && sample < block;
        last = t;
        const auto kind = data[0] & 0xf0, channel = data[0] & 0x0f;
        const auto at = "@" + std::to_string (t) + " ";
        if (channel > 0)
            heard += std::to_string (channel + 1) + ":";
        if (kind == 0x90 || kind == 0x80)
        {
            auto& key = held[(size_t) channel][data[1]];
            const auto isOn = kind == 0x90 && data[2] > 0;
            clean = clean && (isOn ? key == 0 : key == 1 || silenced[(size_t) channel]);
            key = isOn;
            heard += (isOn ? "+" : "-") + std::to_string (data[1]) + (isOn ? "/" + std::to_string (data[2]) : std::string()) + at;
        }
        else if (kind == 0xb0)
        {
            if (data[1] == 123) held[(size_t) channel].fill (0);
            if (data[1] == 64) pedal[(size_t) channel] = data[2];
            silenced[(size_t) channel] = silenced[(size_t) channel] || data[1] == 123;    // an extra Note Off is harmless then
            heard += "c" + std::to_string (data[1]) + "=" + std::to_string (data[2]) + at;
        }
        else if (kind == 0xe0)
        {
            bend[(size_t) channel] = data[1] + 128 * data[2] - 8192;
            heard += "b" + std::to_string (bend[(size_t) channel]) + at;
        }
        else
            heard += "x" + std::to_string (kind) + "/" + std::to_string (size) + at;
    }

    Host& run (long until, bool bypass = false)
    {
        const auto o = [this] (int s, const std::uint8_t* d, int n) { out (s, d, n); };
        const auto tell = [this] (Engine::News what, int, Engine::Time) { shadows += what == Engine::News::shadowBegins; };
        std::stable_sort (in.begin() + (long) next, in.end(), [] (const In& a, const In& b) { return a.time < b.time; });
        while (time < until)
        {
            const auto size = (int) std::min ((long) block, until - time);
            if (bypass)
                engine.bypass (o, tell);
            else
                engine.beginBlock (settings, 1000.0, size, o, tell);
            for (; next < in.size() && in[next].time < time + size; ++next)
            {
                const auto& i = in[next];
                const auto n = (i.data[0] & 0xe0) == 0xc0 ? 2 : 3;
                if (bypass)
                {
                    engine.bypassed (i.data.data(), n);
                    out ((int) (i.time - time), i.data.data(), n);
                }
                else
                    engine.input (i.data.data(), n, (int) (i.time - time), o, tell);
            }
            if (bypass)
                engine.bypassedBlock (size);
            else
                engine.endBlock (o, tell);
            time += size;
        }
        return *this;
    }

    std::string take() { auto h = heard; heard.clear(); if (! h.empty()) h.pop_back(); return h; }
    bool silent() const
    {
        for (const auto& c : held)
            for (auto k : c)
                if (k != 0) return false;
        for (size_t i = 0; i < 16; ++i)
            if (pedal[i] != 0 || bend[i] != 0) return false;
        return true;
    }
};

static void randomPieces (unsigned first, unsigned last)
{
    auto wrong = 0, notClean = 0, notSilent = 0, notOrdered = 0, shadows = 0;
    for (unsigned seed = first; seed < last; ++seed)
    {
        std::string reference;
        for (const auto block : { 1, 37, 512 })
        {
            std::mt19937 r (seed);
            const auto pick = [&r] (int from, int to) { return from + (int) (r() % (unsigned) (to - from + 1)); };
            Host h;
            h.block = block;
            auto& s = h.settings;
            const auto change = [&]
            {
                s.on = pick (0, 7) > 0;
                s.melodyToo = pick (0, 1) == 1;
                s.channel = pick (-1, 2);
                s.follow = (Follow) pick (0, 2);
                s.low = pick (48, 72);
                s.high = pick (60, 90);
                s.margin = pick (0, 4);
                s.fromVelocity = pick (0, 3) == 0 ? 60 : 1;
                s.skipMs = pick (0, 2) == 0 ? pick (0, 400) : 0;
                s.shift = pick (0, 1) == 0 ? 0 : pick (-24, 24);
                s.laterMs = pick (0, 2) == 0 ? 0 : pick (0, 250);
                s.velocity = pick (5, 120) * 0.01;
            };
            // Every key of the player goes down and up once at a time, as on a keyboard. Settings change on block edges.
            std::array<std::array<bool, 128>, 2> down {};
            long t = 0;
            for (int part = 0; part < 4; ++part)
            {
                change();
                const auto until = (part + 1) * 512L * 37;
                while ((t += pick (0, 9) < 4 ? 0 : pick (1, 700)) < until)
                {
                    const auto c = pick (0, 1), n = pick (50, 85), what = pick (0, 19);
                    auto& key = down[(size_t) c][(size_t) n];
                    if (what < 15)
                    {
                        if (key) h.off (t, n, c); else h.on (t, n, pick (1, 127), c);
                        key = ! key;
                    }
                    else if (what < 18) h.cc (t, what == 15 ? 64 : what == 16 ? 1 : 11, pick (0, 1) * 100, c);
                    else if (what == 18) h.send (t, 0xe0 | c, pick (0, 127), pick (0, 127));
                    else if (pick (0, 5) == 0)
                    {
                        h.cc (t, 123, 0, c);
                        down[(size_t) c].fill (false);
                    }
                }
                t = until;
                h.run (until);
            }
            for (int c = 0; c < 2; ++c)
            {
                for (int n = 0; n < 128; ++n)
                    if (down[(size_t) c][(size_t) n]) h.off (t, n, c);
                h.cc (t, 64, 0, c);
                h.send (t, 0xe0 | c, 0, 64);
            }
            h.run (t + 1024);
            shadows += h.shadows;
            notClean += ! h.clean;
            notSilent += ! h.silent();
            notOrdered += ! h.ordered;
            if (reference.empty()) reference = h.heard;
            else wrong += reference != h.heard;
        }
    }
    check (shadows > 1000, "random pieces: there are shadows (" + std::to_string (shadows) + ")");
    check (notSilent == 0, "random pieces: nothing keeps sounding (" + std::to_string (notSilent) + ")");
    check (notClean == 0, "random pieces: every key goes down and up in turn (" + std::to_string (notClean) + ")");
    check (notOrdered == 0, "random pieces: everything in order (" + std::to_string (notOrdered) + ")");
    check (wrong == 0, "random pieces: the same with every block size (" + std::to_string (wrong) + ")");
}

// Usage: schaduw_tests [first and last random piece]
int main (int argc, char* argv[])
{
    {
        Host h;
        expect (h.note (0, 100, 76).note (200, 300, 65).run (500).take(), "+76/60@20 -76@120", "only the high notes, softer and a little later");
    }
    {
        Host h;
        h.on (0, 64).on (4, 72).on (9, 79).on (12, 76);
        for (auto n : { 64, 72, 79, 76 }) h.off (400, n);
        expect (h.run (600).take(), "+79/60@29 -79@420", "a loosely played chord: only the highest note");
    }
    {
        Host h;
        h.note (0, 12, 72).note (3, 10, 76);
        expect (h.run (300).take(), "+76/60@23 -76@30", "a very short chord too");
    }
    {
        Host h;
        h.settings.follow = Follow::lowest;
        h.note (0, 200, 72).note (3, 200, 76).note (300, 500, 72);
        expect (h.run (700).take(), "+72/60@20 -72@220 +72/60@320 -72@520", "the lowest note");
        h.settings.follow = Follow::every;
        h.note (800, 900, 72).note (800, 900, 76);
        expect (h.run (1200).take(), "+72/60@820 +76/60@820 -72@920 -76@920", "every note");
    }
    {
        Host h;
        expect (h.note (0, 550, 76).note (500, 1000, 74).run (1200).take(), "+76/60@20 +74/60@550 -76@570 -74@1020",
                "legato down: the lower note comes in when the higher one ends");
        expect (h.note (1500, 2050, 74).note (2000, 2500, 76).run (2700).take(), "+74/60@1520 +76/60@2020 -74@2050 -76@2520", "legato up");
    }
    {
        Host h;
        h.note (0, 2000, 84).note (500, 700, 76).note (1000, 2000, 88);
        expect (h.run (2200).take(), "+84/60@20 +88/60@1020 -84@1050 -88@2020", "nothing under a held higher note, and one voice at a time");
    }
    {
        Host h;
        h.settings.margin = 2;
        h.note (0, 100, 70).note (200, 300, 74).note (400, 500, 71).note (600, 700, 60).note (800, 900, 71);
        expect (h.run (1000).take(), "+74/60@220 -74@320 +71/60@420 -71@520", "just outside the range the shadow stays with the melody, but it does not start there");
    }
    {
        Host h;
        h.note (0, 200, 84).note (100, 200, 76);
        expect (h.run (400).take(), "+84/60@20 -84@220", "a lower note that ends together with the higher one gets no shadow after all");
    }
    {
        Host h;
        h.settings.fromVelocity = 90;
        expect (h.note (0, 100, 76, 89).note (200, 300, 76, 90).run (500).take(), "+76/54@220 -76@320", "only loud notes");
    }
    {
        Host h;
        h.settings.skipMs = 200;
        for (int i = 0; i < 6; ++i) h.note (i * 125, i * 125 + 100, 74 + i);
        expect (h.run (1000).take(), "+74/60@20 -74@120 +76/60@270 -76@370 +78/60@520 -78@620", "in a fast run every other note");
        h.settings.follow = Follow::every;
        expect (h.note (2000, 2100, 74).note (2010, 2100, 78).run (2300).take(), "+74/60@2020 +78/60@2030 -74@2120 -78@2120", "but a chord stays whole");
    }
    {
        Host h;
        h.settings.shift = 12;
        h.settings.velocity = 0.001;
        expect (h.note (0, 100, 76).run (300).take(), "+88/1@20 -88@120", "an octave higher, and never without sound");
        h.settings.high = 127;
        expect (h.note (400, 500, 120).run (700).take(), "", "a note above the MIDI range is left out");
    }
    {
        Host h;
        h.settings.channel = 4;
        h.cc (0, 1, 100).cc (10, 11, 50).cc (20, 7, 90).cc (30, 10, 3).cc (35, 64, 127).cc (40, 64, 0).send (50, 0xe0, 0, 80).send (55, 0xe0, 0, 64)
         .send (60, 0xc0, 5, 0).send (70, 0xa0, 76, 9);
        expect (h.run (200).take(), "5:c1=70@20 5:c11=35@30 5:c64=127@55 5:c64=0@60 5:b2048@70 5:b0@75",
                "dynamics are softer; pedal and pitch bend come along; volume, pan and choice of sound do not");
        h.settings.laterMs = 100;
        h.cc (200, 64, 127).run (201);
        h.settings.laterMs = 0;
        h.cc (250, 64, 0);
        expect (h.run (500).take(), "5:c64=127@300 5:c64=0@300", "with a shorter delay the pedal keeps its order");
    }
    {
        Host h;
        h.settings.melodyToo = true;
        h.settings.channel = 1;
        h.cc (0, 1, 100).note (10, 100, 76);
        expect (h.run (300).take(), "c1=100@0 +76/100@10 2:c1=70@20 2:+76/60@30 -76@100 2:-76@120", "melody and shadow, each on its own channel");
        h.settings.channel = -1;
        h.cc (400, 1, 100).note (410, 500, 76);
        expect (h.run (700).take(), "c1=100@400 +76/100@410 -76@500", "on one channel at the same pitch there is no shadow, and one set of controllers");
        check (Engine::hidden (h.settings), "and the window can tell");
        h.settings.shift = 12;
        h.note (800, 1000, 72).note (900, 1000, 84);
        h.settings.follow = Follow::lowest;
        expect (h.run (1300).take(), "+72/100@800 +84/60@820 -84@900 +84/100@900 -72@1000 -84@1000", "the melody takes over a key from the shadow");
    }
    {
        Host h;
        h.on (0, 76).cc (0, 64, 127).run (64);
        h.take();
        h.settings.on = false;
        expect (h.off (200, 76).cc (200, 64, 0).run (300).take(), "-76@64 c64=0@64", "switched off: the shadow ends at once");
    }
    {
        Host h;
        h.on (0, 76).run (64);
        h.take();
        h.settings.shift = -5;
        h.settings.channel = 3;
        expect (h.off (100, 76).run (300).take(), "-76@120", "a note ends where it began, also after new settings");
    }
    {
        Host h;
        h.on (0, 76).run (64);
        h.on (70, 74).cc (70, 64, 127).run (128, true);
        h.off (200, 74).off (200, 76);
        expect (h.run (400).take(), "+76/60@20 -76@64 +74/100@70 c64=127@70 c64=0@128 -74@200", "notes and pedal from before and during bypass end");
        check (h.silent(), "nothing keeps sounding after bypass");
    }
    {
        Host h;
        h.settings.channel = 1;
        h.on (0, 76).run (64);
        h.take();
        expect (h.cc (70, 123, 0).run (128).take(), "2:-76@70 c123=0@70 2:c123=0@70", "All Notes Off reaches the shadow");
    }
    randomPieces (argc > 2 ? (unsigned) std::stoi (argv[1]) : 0, argc > 2 ? (unsigned) std::stoi (argv[2]) : 200);
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures != 0;
}
