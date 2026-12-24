// SPDX-License-Identifier: GPL-3.0-only
// Tests of the rhythm engine. With "--dump" it prints the hits of every preset, to compare with the web version.
#include "Presets.h"
#include "Sequencer.h"
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <tuple>

using namespace kringloop;

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what);
    failures += ! ok;
}

struct Note
{
    std::int64_t time; bool on; int channel, note, velocity;
    bool operator== (const Note&) const = default;
};
using Notes = std::vector<Note>;

struct Host
{
    Document doc = makeDefaultDocument();
    Sequencer sequencer;
    Sequencer::Transport transport { true, 0.0, 120.0 };
    double rate = 48000.0;
    int scene = 0, onlyRing = -1;
    std::int64_t clock = 0;
    Notes notes;

    void block (int samples)
    {
        sequencer.process (doc, scene, onlyRing, transport, rate, samples, [this] (int s, bool on, int c, int n, int v)
        {
            notes.push_back ({ clock + s, on, c, n, v });
        });
        clock += samples;
        transport.beat += samples * transport.bpm / (60.0 * rate);
        if (transport.looping && transport.beat >= transport.loopEnd)
            transport.beat = transport.loopStart + (transport.beat - transport.loopEnd);
    }
    void run (std::int64_t samples, int size)
    {
        for (; samples > 0; samples -= size)
            block ((int) std::min<std::int64_t> (samples, size));
    }
    int count (int channel) const { return (int) std::count_if (notes.begin(), notes.end(), [=] (const Note& n) { return n.on && n.channel == channel; }); }
};

static Notes sorted (Notes notes)
{
    std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b)
    { return std::tie (a.time, a.on, a.channel, a.note, a.velocity) < std::tie (b.time, b.on, b.channel, b.note, b.velocity); });
    return notes;
}

static bool notesAreClosed (const Notes& notes)
{
    std::set<std::pair<int, int>> open;
    for (const auto& n : notes)
        if (n.on ? ! open.insert ({ n.channel, n.note }).second : open.erase ({ n.channel, n.note }) == 0)
            return false;
    return open.empty();
}

// One ring that plays every sixteenth, on channel 1.
static Document sixteenths()
{
    auto doc = makeDefaultDocument();
    doc.scenes[0] = doc.scenes[1];
    auto& ring = doc.scenes[0].rings[0];
    ring.pulses = 16;
    ring.regenerate();
    return doc;
}

static void dump()
{
    for (const auto& preset : patternPresets())
    {
        auto scene = makeScene (preset);
        for (int r = 0; r < numRings; ++r)
        {
            for (auto& step : scene.rings[(size_t) r].steps)
                step.chance = 100;
            for (int bar = 0; bar < 16; ++bar)
                findHitsInBar (scene, r, bar, 0.0, 1.0e9, preset.bpm, 1, 0, [&] (const Hit& h)
                {
                    std::printf ("%s|%d|%.5f|%d|%d|%d|%.5f\n", preset.name, r, h.beat, h.channel, h.note, h.velocity, h.gateSeconds);
                });
        }
    }
}

int main (int argc, char* argv[])
{
    if (argc > 1 && std::strcmp (argv[1], "--dump") == 0)
        return dump(), 0;

    {
        Host h;
        h.run (4 * 96000, 512);      // 4 bars at 120 BPM
        check (h.count (1) == 16 && h.count (2) == 8, "four on the floor: 4 kicks and 2 snares per bar");
        std::int64_t kicks = 0;
        auto inTime = true;
        for (const auto& n : h.notes)
            if (n.on && n.channel == 1)
                inTime = inTime && std::abs (n.time - 24000 * kicks++) <= 1;
        check (inTime, "kicks are on the beat");
    }
    {
        // Chance, swing, ratchets, conditions and timing shifts together.
        auto doc = makeDefaultDocument();
        doc.scenes[0] = makeScene (patternPresets()[7]);
        for (int r = 0; r < numRings; ++r)
        {
            auto& ring = doc.scenes[0].rings[(size_t) r];
            ring.swing = (std::uint8_t) (60 + 5 * r);
            ring.nudgeMs = (std::int8_t) (r * 12 - 20);
            ring.steps[1].ratchet = 3;
            ring.steps[1].on = 1;
        }
        std::map<int, Notes> bySize;
        for (const auto size : { 1, 37, 512, 8192 })
        {
            Host h;
            h.doc = doc;
            h.run (30 * 48000, size);
            h.transport.playing = false;
            h.block (512);
            check (notesAreClosed (h.notes), "every note is ended once");
            for (auto& n : h.notes) if (n.on) bySize[size].push_back (n);
        }
        const auto near = [&] (int a, int b)
        {
            auto x = sorted (bySize[a]), y = sorted (bySize[b]);
            if (x.size() != y.size() || x.empty()) return false;
            const auto key = [] (const Note& p, const Note& q) { return std::tuple (p.channel, p.time) < std::tuple (q.channel, q.time); };
            std::sort (x.begin(), x.end(), key);
            std::sort (y.begin(), y.end(), key);
            for (size_t i = 0; i < x.size(); ++i)
                if (std::abs (x[i].time - y[i].time) > 1 || x[i].channel != y[i].channel || x[i].note != y[i].note || x[i].velocity != y[i].velocity)
                    return false;
            return true;
        };
        check (near (512, 1) && near (512, 37) && near (512, 8192), "the block size does not change the notes");

        Notes together, single;
        Host all;
        all.doc = doc;
        all.run (10 * 48000, 512);
        for (int r = 0; r < numRings; ++r)
        {
            Host one;
            one.doc = doc;
            one.onlyRing = r;
            one.run (10 * 48000, 512);
            single.insert (single.end(), one.notes.begin(), one.notes.end());
        }
        check (sorted (all.notes) == sorted (single), "four linked copies, one ring each, play the same as one copy");
    }
    for (const auto nudge : { -30, 0, 30 })
    {
        Host h;
        h.doc = sixteenths();
        h.doc.scenes[0].rings[0].nudgeMs = (std::int8_t) nudge;
        while (h.transport.beat < 64.0)
        {
            h.transport.bpm = 60.0 + 200.0 * std::abs (std::sin (h.transport.beat * 0.3));
            h.block (256);
        }
        // The last block may run a little past beat 64.
        check (std::abs (h.count (1) - 256) <= 1, "a changing tempo loses and doubles no notes");
    }
    for (const auto reported : { true, false })
        for (const auto size : { 480, 512, 1000 })
        {
            Host h;
            h.doc = sixteenths();
            h.transport.looping = reported;
            h.transport.loopEnd = 4.0;
            if (reported)
                h.run (8 * 96000, size);
            else
                for (std::int64_t left = 8 * 96000; left > 0; left -= size)     // the host jumps without telling where the loop is
                {
                    h.block ((int) std::min<std::int64_t> (left, size));
                    if (h.transport.beat >= 4.0) h.transport.beat -= 4.0;
                }
            check (reported ? h.count (1) == 128 : std::abs (h.count (1) - 128) <= 8, "a loop of one bar repeats all 16 notes");
        }
    {
        Host h;
        h.doc = sixteenths();
        for (auto& s : h.doc.scenes[0].rings[0].steps) s.chance = 50;
        h.transport.looping = true;
        h.transport.loopEnd = 4.0;
        h.run (2 * 96000, 480);
        std::set<std::int64_t> first, second;
        for (const auto& n : h.notes) if (n.on) (n.time < 96000 ? first : second).insert (n.time % 96000);
        Host again;
        again.doc = h.doc;
        again.transport = { true, 0.0, 120.0, true, 0.0, 4.0 };
        again.run (2 * 96000, 480);
        check (first != second, "each pass through a loop throws the dice again");
        check (h.notes == again.notes, "the same start gives the same notes");
        check (h.count (1) > 6 && h.count (1) < 26, "a chance of 50% plays about half");
    }
    {
        auto doc = sixteenths();
        doc.scenes[1].rings[1].pulses = 16;
        doc.scenes[1].rings[1].regenerate();
        Host h;
        h.doc = doc;
        h.run (30000, 512);          // in bar 1
        h.scene = 1;
        h.run (4 * 96000, 512);
        const auto lastOld = std::find_if (h.notes.rbegin(), h.notes.rend(), [] (const Note& n) { return n.on && n.channel == 1; })->time;
        const auto firstNew = std::find_if (h.notes.begin(), h.notes.end(), [] (const Note& n) { return n.on && n.channel == 2; })->time;
        check (std::abs (lastOld - 90000) <= 1 && std::abs (firstNew - 96000) <= 1, "another scene starts on the next bar line");

        Host song;
        song.doc = doc;
        song.doc.songOn = true;
        song.doc.songLength = 2;
        song.doc.song[0] = { 0, 2 };
        song.doc.song[1] = { 1, 1 };
        song.run (6 * 96000, 512);
        check (song.count (1) == 64 && song.count (2) == 32, "a song of A2 B1 plays two bars A and one bar B, and repeats");
        Host middle;
        middle.doc = song.doc;
        middle.transport.beat = 8.0;
        middle.run (96000, 512);
        check (middle.count (1) == 0 && middle.count (2) == 16, "starting halfway the project gives the right scene");
    }
    {
        Host h;
        h.doc = sixteenths();
        h.transport.beat = -4.0;     // count-in
        h.run (96000 - 512, 512);
        check (h.notes.empty(), "silent during the count-in");
    }
    {
        Host h;
        h.doc = sixteenths();
        h.doc.scenes[0].rings[1] = h.doc.scenes[0].rings[0];     // two rings on one note
        h.run (96000, 512);
        h.transport.playing = false;
        h.block (512);
        check (notesAreClosed (h.notes), "two rings on the same note leave nothing hanging");
    }
    std::printf (failures == 0 ? "PASS\n" : "FAIL: %d\n", failures);
    return failures != 0;
}
