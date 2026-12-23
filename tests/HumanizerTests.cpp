// SPDX-License-Identifier: GPL-3.0-only
#include "Humanizer.h"
#include <cstdio>
#include <map>
#include <memory>
#include <vector>

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

using Event = Humanizer::Event;
static constexpr std::int64_t ms = 48, mean = (std::int64_t) Humanizer::meanDelayMs * ms;

struct Rig
{
    std::unique_ptr<Humanizer> humanizer = std::make_unique<Humanizer>();
    Humanizer::Settings settings;
    std::vector<Event> heard;

    Rig()
    {
        humanizer->reset();
        settings.timingMs = 14; settings.driftMs = 8; settings.velocity = 6; settings.swell = 8;
        settings.sectionSeed = 11; settings.playerSeed = 22;
    }
    auto sink() { return [this] (const Event& e) { heard.push_back (e); }; }
    static double beat (std::int64_t time) { return (double) time / 24000.0; }   // 120 bpm at 48 kHz

    void send (int status, int d1, int d2, std::int64_t time)
    {
        humanizer->render (time, sink());
        const std::uint8_t bytes[] { (std::uint8_t) status, (std::uint8_t) d1, (std::uint8_t) d2 };
        humanizer->process (bytes, 3, time, beat (time), settings, sink());
    }
    void finish() { humanizer->render (std::int64_t { 1 } << 50, sink()); }
    const Event* find (int status, int d1, int nth = 0) const
    {
        for (const auto& e : heard)
            if (e.data[0] == status && e.data[1] == d1 && nth-- == 0)
                return &e;
        return nullptr;
    }
};

// Small generator, so that every run tests the same notes.
struct Dice { std::uint32_t x = 1; int operator() (int n) { x = x * 1664525u + 1013904223u; return (int) ((x >> 8) % (std::uint32_t) n); } };

int main()
{
    { // everything at zero: only the fixed delay is left
        Rig r;
        r.settings.timingMs = r.settings.driftMs = r.settings.velocity = r.settings.swell = 0;
        r.send (0x90, 60, 100, 1000);
        r.send (0x80, 60, 30, 9000);
        r.finish();
        CHECK (r.heard.size() == 2);
        CHECK (r.heard[0].time == 1000 + mean && r.heard[0].data[2] == 100);
        CHECK (r.heard[1].time == 9000 + mean && r.heard[1].data[2] == 30);
    }
    { // a key struck again in a chord: its earlier Note Off never lands after the new Note On
        for (int seed = 1; seed <= 500; ++seed)
        {
            Rig r;
            r.settings.playerSeed = (std::uint64_t) seed;
            r.settings.timingMs = 40;
            r.send (0x90, 60, 80, 1000);
            r.send (0x80, 60, 0, 5000);
            r.send (0x90, 60, 90, 5100);
            r.send (0x90, 64, 90, 5100);
            r.send (0x80, 60, 0, 30000);
            r.send (0x80, 64, 0, 30000);
            r.finish();
            const auto* off = r.find (0x80, 60);
            const auto* again = r.find (0x90, 60, 1);
            CHECK (off != nullptr && again != nullptr && off->time <= again->time);
        }
    }
    { // struck twice without a Note Off, then bypassed before the second one starts: the first one still ends
        Rig r;
        r.send (0x90, 60, 80, 1000);
        r.send (0x90, 60, 90, 1000 + 3 * mean);
        r.humanizer->render (1002 + 3 * mean, r.sink());
        CHECK (r.find (0x90, 60) != nullptr && r.find (0x90, 60, 1) == nullptr);
        r.humanizer->flush (1002 + 3 * mean, r.sink());
        CHECK (r.find (0x80, 60) != nullptr);
    }
    { // offsets stay inside their limits, are centred, and really vary
        Rig r;
        std::int64_t sum = 0, low = mean, high = -mean;
        const int notes = 4000;
        for (int i = 0; i < notes; ++i)
        {
            r.send (0x90, 60, 80, i * 12000);
            r.send (0x80, 60, 0, i * 12000 + 6000);
        }
        r.finish();
        int n = 0, loudest = 0, softest = 127;
        for (const auto& e : r.heard)
            if (e.data[0] == 0x90)
            {
                const auto offset = e.time - n++ * 12000 - mean;
                sum += offset; low = std::min (low, offset); high = std::max (high, offset);
                loudest = std::max (loudest, (int) e.data[2]); softest = std::min (softest, (int) e.data[2]);
            }
        CHECK (n == notes);
        CHECK (low >= -22 * ms && high <= 22 * ms);
        CHECK (low < -12 * ms && high > 12 * ms);
        CHECK (std::abs (sum / notes) < ms);
        CHECK (loudest <= 94 && softest >= 66 && loudest > 88 && softest < 72);
    }
    { // the same place in the song gives the same variation, another player or take a different one
        Rig a, b, c;
        c.settings.playerSeed = 23;
        for (auto* r : { &a, &b, &c })
            for (int i = 0; i < 50; ++i) { r->send (0x90, 60 + i % 5, 80, i * 9000 + (r == &b ? 1 : 0)); r->send (0x80, 60 + i % 5, 0, i * 9000 + 5000); }
        int different = 0;
        for (auto* r : { &a, &b, &c }) r->finish();
        CHECK (a.heard.size() == b.heard.size() && a.heard.size() == c.heard.size());
        for (std::size_t i = 0; i < a.heard.size(); ++i)
        {
            CHECK (std::abs (a.heard[i].time - b.heard[i].time) <= 3);    // b plays one sample later
            different += std::abs (a.heard[i].time - c.heard[i].time) > ms ? 1 : 0;
        }
        CHECK (different > 50);
    }
    { // together: two copies with other players come closer, and at 100% they strike at the same moment
        double spread[3] {};
        for (int step = 0; step < 3; ++step)
        {
            Rig a, b;
            b.settings.playerSeed = 23;
            for (auto* r : { &a, &b })
            {
                r->settings.together = step * 0.5;
                for (int i = 0; i < 400; ++i)
                {
                    const auto note = r == &a ? 60 : 72;
                    r->send (0x90, note, 80, i * 12000);
                    r->send (0x80, note, 0, i * 12000 + 6000);
                }
                r->finish();
            }
            for (int i = 0; i < 400; ++i)
            {
                const auto *x = a.find (0x90, 60, i), *y = b.find (0x90, 72, i);
                spread[step] += (double) std::abs (x->time - y->time) / (400.0 * ms);
                if (step == 2) CHECK (x->time == y->time && x->data[2] == y->data[2]);
                CHECK (std::abs (x->time - i * 12000 - mean) <= 22 * ms);
            }
        }
        CHECK (spread[0] > 4.0 && spread[1] > 0.4 * spread[0] && spread[1] < 0.6 * spread[0]);
    }
    { // legato stays legato, and separate notes stay separate, at every place in the song
        for (int i = 0; i < 2000; ++i)
        {
            const auto t = (std::int64_t) i * 7001;
            Rig overlap, apart, touching;
            overlap.send (0x90, 60, 80, t);  overlap.send (0x90, 62, 80, t + 12000);  overlap.send (0x80, 60, 0, t + 12010);  overlap.finish();
            CHECK (overlap.find (0x80, 60)->time > overlap.find (0x90, 62)->time);
            apart.send (0x90, 60, 80, t);  apart.send (0x80, 60, 0, t + 11990);  apart.send (0x90, 62, 80, t + 12000);  apart.finish();
            CHECK (apart.find (0x80, 60)->time <= apart.find (0x90, 62)->time);
            touching.send (0x90, 60, 80, t);  touching.send (0x80, 60, 0, t + 12000);  touching.send (0x90, 60, 80, t + 12000);  touching.finish();
            CHECK (touching.heard.size() == 3 && touching.heard[1].data[0] == 0x80 && touching.heard[2].data[0] == 0x90);
        }
    }
    { // very short notes are not swallowed, and runs keep their order
        for (int i = 0; i < 2000; ++i)
        {
            const auto t = (std::int64_t) i * 7001;
            Rig r;
            for (int n = 0; n < 6; ++n) { r.send (0x90, 60 + n, 80, t + n * 600); r.send (0x80, 60 + n, 0, t + n * 600 + 500); }
            r.finish();
            for (int n = 0; n < 6; ++n)
            {
                CHECK (r.find (0x80, 60 + n)->time - r.find (0x90, 60 + n)->time >= 249);
                if (n > 0) CHECK (r.find (0x90, 60 + n)->time > r.find (0x90, 59 + n)->time);
            }
        }
    }
    { // a chord is spread
        Rig r;
        for (int note : { 48, 55, 60, 64 }) r.send (0x90, note, 80, 5000);
        r.finish();
        CHECK (r.heard.size() == 4 && r.heard[3].time - r.heard[0].time > 2 * ms);
    }
    { // articulations are never late: keyswitches, program changes and controllers are not delayed
        Rig r;
        r.settings.keyswitchesBelow = 21;
        r.send (0x90, 12, 100, 500);
        r.send (0xb0, 32, 5, 500);
        r.send (0x90, 60, 100, 500);
        r.send (0x80, 12, 0, 600);
        r.finish();
        CHECK (r.heard[0].time == 500 && r.heard[0].data[1] == 12 && r.heard[0].data[2] == 100);
        CHECK (r.heard[1].time == 500 && r.heard[1].data[1] == 32);
        CHECK (r.heard[2].time == 600);
        CHECK (r.heard[3].data[1] == 60);
    }
    { // moving the keyswitch limit during a note does not leave it hanging
        Rig r;
        r.send (0x90, 30, 100, 0);
        r.settings.keyswitchesBelow = 48;
        r.send (0x80, 30, 0, 200);
        r.finish();
        CHECK (r.heard.size() == 2 && r.heard[0].data[0] == 0x90 && r.heard[1].data[0] == 0x80);
    }
    { // CC 1 breathes during a long note, within its limits, and only then
        Rig r;
        r.settings.dynamics = 8;
        r.humanizer->tick (0, 0, r.settings, r.sink());
        r.send (0x90, 60, 80, 0);
        r.humanizer->tick (480, 0.02, r.settings, r.sink());
        r.finish();
        CHECK (r.heard.size() == 1);                         // no CC 1 from the track: nothing is made up
        r.send (0xb0, 1, 64, 1000);
        for (int i = 3; i < 1000; ++i) r.humanizer->tick (i * 480, Rig::beat (i * 480), r.settings, r.sink());
        r.finish();
        int low = 127, high = 0;
        for (const auto& e : r.heard) if (e.data[0] == 0xb0) { low = std::min (low, (int) e.data[2]); high = std::max (high, (int) e.data[2]); }
        CHECK (low >= 56 && low < 62 && high <= 72 && high > 66);
        r.send (0xb0, 1, 0, 500000);
        r.finish();
        CHECK (r.heard.back().data[2] == 0);
        r.send (0x80, 60, 0, 500100);
        r.finish();
        const auto count = r.heard.size();
        for (int i = 1100; i < 1400; ++i) r.humanizer->tick (i * 480, Rig::beat (i * 480), r.settings, r.sink());
        r.finish();
        CHECK (r.heard.size() == count);
    }
    { // All Notes Off and bypass: what sounds is ended, what has not started never starts
        Rig r;
        r.send (0x90, 60, 80, 0);
        r.send (0x90, 62, 80, 20000);
        r.send (0xb0, 123, 0, 20001);
        r.finish();
        CHECK (r.heard.size() == 3 && r.heard[1].data[0] == 0x80 && r.heard[1].data[1] == 60 && r.heard[2].data[1] == 123);
        r.send (0x90, 60, 80, 40000);
        r.humanizer->render (50000, r.sink());
        r.humanizer->flush (50000, r.sink());
        CHECK (r.heard.size() == 5 && r.heard[4].data[0] == 0x80 && r.humanizer->getNumPending() == 0);
    }
    { // two minutes of dense random playing: every note starts and ends, in order, whatever the settings do
        Dice dice;
        Rig r;
        r.settings.timingMs = 40; r.settings.driftMs = 20;
        std::map<int, bool> down;
        std::int64_t t = 0;
        int sent = 0;
        for (int i = 0; i < 20000; ++i)
        {
            t += dice (600);
            const auto note = 40 + dice (24);
            if (i % 500 == 0) { r.settings.timingMs = dice (41); r.settings.driftMs = dice (21); }
            const auto on = ! down[note];
            r.send (on ? 0x90 : 0x80, note, on ? 1 + dice (127) : 0, t);
            down[note] = on;
            ++sent;
        }
        for (auto& [note, isDown] : down)
            if (isDown) { r.send (0x80, note, 0, t + 1000); ++sent; }
        r.finish();
        CHECK ((int) r.heard.size() == sent);
        std::map<int, bool> sounding;
        std::int64_t previous = 0;
        for (const auto& e : r.heard)
        {
            const auto on = e.data[0] == 0x90;
            CHECK (sounding[e.data[1]] != on);
            sounding[e.data[1]] = on;
            CHECK (e.time >= previous);
            previous = e.time;
        }
        for (auto& [note, isSounding] : sounding) CHECK (! isSounding);
    }
    { // Dirigent: full tension changes nothing, calm is softer and moves half as much
        const auto play = [] (const conductor::Arc* arc)
        {
            Rig r;
            r.settings.following = { arc, 1.0, 0.0, 0, 1.0 / 24000.0 };
            for (int i = 0; i < 64; ++i)
            {
                r.send (0x90, 60 + i % 12, 100, i * 12000 + 6000);
                r.send (0x80, 60 + i % 12, 0, i * 12000 + 14000);
            }
            r.send (0x90, 10, 100, 64 * 12000);
            r.finish();
            return r.heard;
        };
        const auto make = [] (float from, float to)
        {
            const conductor::Point points[] { { 0.0f, from }, { 32.0f, to } };
            conductor::Arc arc;
            arc.set (points, 2);
            return arc;
        };
        const auto full = make (1, 1), calm = make (0, 0), rise = make (0, 1);
        const conductor::Arc none;
        const auto plain = play (nullptr), a = play (&full), b = play (&calm), c = play (&rise), d = play (&none);
        CHECK (plain.size() == 129 && a.size() == plain.size() && b.size() == plain.size() && d.size() == plain.size());
        auto wide = 0.0, narrow = 0.0, first = 0.0, last = 0.0;
        for (std::size_t i = 0; i < plain.size(); ++i)
        {
            CHECK (a[i].time == plain[i].time && a[i].data == plain[i].data && d[i].time == plain[i].time && d[i].data == plain[i].data);
            if (plain[i].rank != 2) continue;
            CHECK (b[i].data[2] >= 30 && b[i].data[2] <= 50);   // 40, and half of 14 around it
        }
        for (int i = 0; i < 64; ++i)
        {
            const auto offset = [i] (const std::vector<Event>& heard)
            {
                auto n = 0;
                for (const auto& e : heard) if (e.rank == 2 && n++ == i) return (double) (e.time - (i * 12000 + 6000) - mean);
                return 0.0;
            };
            wide += std::abs (offset (plain));
            narrow += std::abs (offset (b));
        }
        CHECK (narrow > 0.45 * wide && narrow < 0.55 * wide);
        auto n = 0;
        for (const auto& e : c) if (e.rank == 2) { if (n < 8) first += e.data[2] / 8.0; if (n >= 56 && n < 64) last += e.data[2] / 8.0; ++n; }
        CHECK (first < 60 && last > 85);
    }
    { // more notes than fit: the first ones go early, nothing is lost
        Rig r;
        for (int i = 0; i < 5000; ++i) r.send (0xb0, 7, i & 127, 100);
        r.finish();
        CHECK (r.heard.size() == 5000);
    }
    std::puts (failures == 0 ? "All tests passed" : "Tests failed");
    return failures == 0 ? 0 : 1;
}
