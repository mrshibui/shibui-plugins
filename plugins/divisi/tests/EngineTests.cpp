// SPDX-License-Identifier: GPL-3.0-only
#include "Presets.h"
#include <cstdio>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace divisi;

static int failures = 0;
static void check (bool ok, const std::string& what, const std::string& heard = {})
{
    std::printf ("%s  %s%s\n", ok ? "ok  " : "FAIL", what.c_str(), ok || heard.empty() ? "" : ("   HEARD: " + heard).c_str());
    failures += ! ok;
}

struct In { std::int64_t time; std::uint8_t a, b, c; };
struct Sent
{
    std::int64_t time; int status, channel, pitch, value;
    bool operator== (const Sent&) const = default;
    auto operator<=> (const Sent&) const = default;
};

static In on (std::int64_t t, int key, int velocity = 80, int channel = 0) { return { t, (std::uint8_t) (0x90 | channel), (std::uint8_t) key, (std::uint8_t) velocity }; }
static In off (std::int64_t t, int key, int channel = 0) { return { t, (std::uint8_t) (0x80 | channel), (std::uint8_t) key, 64 }; }

struct Player
{
    Settings settings = makeDefaults();
    int only = -1, block = 512;
    std::unique_ptr<Engine> engine = std::make_unique<Engine>();
    std::vector<Sent> sent;

    std::vector<Sent>& play (const std::vector<In>& events, std::int64_t length)
    {
        const auto out = [this] (const std::uint8_t* d, int size, std::int64_t time)
        {
            sent.push_back ({ time, d[0] & 0xf0, (d[0] & 15) + 1, d[1], size > 2 ? d[2] : 0 });
        };
        size_t next = 0;
        for (std::int64_t t = 0; t < length; t += block)
        {
            engine->begin (settings, only, 48000.0, t, out);
            for (; next < events.size() && events[next].time < t + block; ++next)
                engine->add (&events[next].a, 3, events[next].time, out);
            engine->render (t + block, out);
        }
        return sent;
    }

    // What sounds at the end, per channel, such as "67 64 60 48 36".
    std::string chord() const
    {
        std::map<int, std::multiset<int, std::greater<>>> notes;
        for (const auto& s : sent)
        {
            if (s.status == 0x90) notes[s.channel].insert (s.pitch);
            if (s.status == 0x80)
                if (const auto i = notes[s.channel].find (s.pitch); i != notes[s.channel].end())
                    notes[s.channel].erase (i);
        }
        std::string text;
        for (int c = 1; c <= numSections; ++c)
        {
            std::string part;
            for (const auto n : notes[c])
                part += (part.empty() ? "" : "+") + std::to_string (n);
            text += (c > 1 ? " " : "") + (part.empty() ? std::string ("-") : part);
        }
        return text;
    }
};

static void expectChord (const std::string& what, const std::vector<In>& events, const std::string& expected, const Settings& settings = makeDefaults())
{
    Player p;
    p.settings = settings;
    p.play (events, 96000);
    check (p.chord() == expected, what + ": " + expected, p.chord());
}

static std::vector<In> chordAt (std::int64_t t, std::initializer_list<int> keys)
{
    std::vector<In> v;
    for (const auto k : keys) v.push_back (on (t, k));
    return v;
}

static std::vector<In> randomMusic (unsigned seed, int count, std::int64_t& length)
{
    std::mt19937 random (seed);
    std::vector<In> events;
    std::int64_t t = 100;
    for (int i = 0; i < count; ++i)
    {
        const auto size = 1 + (int) (random() % 7);
        for (int n = 0; n < size; ++n)
        {
            const auto start = t + (std::int64_t) (random() % 1600);
            const auto key = 22 + (int) (random() % 80);
            events.push_back (on (start, key, 1 + (int) (random() % 127)));
            events.push_back (off (start + 200 + (std::int64_t) (random() % 30000), key));
        }
        t += (std::int64_t) (random() % 20000);
    }
    std::stable_sort (events.begin(), events.end(), [] (const In& a, const In& b) { return a.time < b.time; });
    length = events.back().time + 5000;
    return events;
}

int main()
{
    expectChord ("Four notes", chordAt (0, { 60, 64, 67, 72 }), "72 67 64 60 48");
    expectChord ("Order of arrival does not matter", chordAt (0, { 72, 60, 67, 64 }), "72 67 64 60 48");
    expectChord ("Rolled within the window", { on (0, 60), on (300, 64), on (700, 67), on (1200, 72) }, "72 67 64 60 48");
    expectChord ("Two notes are shared evenly", chordAt (0, { 60, 67 }), "67 67 60 60 48");
    expectChord ("One note is for everybody", chordAt (0, { 60 }), "60 60 60 60 48");
    expectChord ("One high note is not for celli and basses", chordAt (0, { 88 }), "88 88 - - -");
    expectChord ("Seven notes are divided, none is left out", chordAt (0, { 48, 55, 60, 64, 67, 72, 76 }), "76 72+67 64+60 55+48 36",
                 [] { auto s = makeDefaults(); s.sections[2].low = 60; return s; }());
    expectChord ("Low notes stay out of the violins", chordAt (0, { 40, 47, 52 }), "- - 52 47+40 28");
    expectChord ("Basses play at pitch if an octave down is too low", chordAt (0, { 28, 60 }), "60 60 60 60 28");

    auto resting = makeDefaults();
    resting.doubleNotes = false;
    {
        Player p;
        p.settings = resting;
        p.play (chordAt (0, { 60, 67 }), 48000);
        auto ons = 0;
        for (const auto& s : p.sent) ons += s.status == 0x90;
        check (ons == 3, "Rest: two notes for two sections and the basses", p.chord());
    }
    {
        auto one = makeDefaults();
        one.maxNotes = 1;
        Player p;
        p.settings = one;
        p.play (chordAt (0, { 55, 60, 64, 67, 72, 76 }), 48000);
        check (p.chord().find ('+') == std::string::npos && p.engine->getLeftOut() == 2, "At most one note each: two are left out", p.chord());
        check (p.chord().substr (0, 2) == "76" && p.chord().find ("55") != std::string::npos, "but never the top or the bottom", p.chord());
    }

    // Notes that are held.
    expectChord ("Melody over a held chord", { on (0, 48), on (0, 55), on (0, 60), on (0, 72), off (24000, 72), on (24000, 74) }, "74 60 55 48 36");
    expectChord ("Letting go does not move the others", { on (0, 60), on (0, 64), on (0, 67), on (0, 72), off (24000, 72) }, "- 67 64 60 48");
    expectChord ("Held arpeggio: sections that play together part for new notes", { on (0, 48), on (12000, 55), on (24000, 64) }, "64 55 48 48 36");
    {
        Player p;
        p.play ({ on (0, 60), on (0, 64), on (0, 67), on (0, 72), on (24000, 74), off (24300, 72) }, 48000);
        std::int64_t newOn = 0, oldOff = 0;
        for (const auto& s : p.sent)
        {
            if (s.status == 0x90 && s.pitch == 74 && s.channel == 1) newOn = s.time;
            if (s.status == 0x80 && s.pitch == 72 && s.channel == 1) oldOff = s.time;
        }
        check (oldOff - newOn == 300, "Legato overlap stays in one section");
        check (p.chord() == "74 67 64 60 48", "and the others hold on", p.chord());
    }
    {
        Player p;
        p.play ({ on (0, 60), on (24000, 60), off (30000, 60) }, 48000);
        check (p.chord() == "- - - - -", "A repeated note without a note-off ends", p.chord());
    }
    {
        Player p;
        p.play ({ on (0, 60, 80, 0), on (5000, 60, 80, 3), off (9000, 60, 0) }, 24000);
        const auto held = p.chord();
        check (held == "60 60 60 60 48" && p.sent.size() == 5, "The same key on two channels is one note", held);
    }

    // Everything else.
    {
        Player p;
        p.play ({ { 100, 0xb0, 1, 90 }, on (200, 12), off (400, 12), { 500, 0xe0, 0, 70 } }, 4096);
        check (p.sent.size() == 20 && p.sent[0] == Sent { 100, 0xb0, 1, 1, 90 } && p.sent[4] == Sent { 100, 0xb0, 5, 1, 90 }
                   && p.sent[5] == Sent { 200, 0x90, 1, 12, 80 } && p.sent[10].time == 400,
               "Controllers and keyswitches go to all sections, without delay");
    }
    {
        auto same = makeDefaults();
        for (auto& s : same.sections) s.channel = 1;
        Player p;
        p.settings = same;
        p.play ({ on (0, 60), on (0, 67), off (9000, 60), off (9000, 67) }, 24000);
        check (p.sent.size() == 6, "Sections on one channel do not double notes", std::to_string (p.sent.size()));
    }
    {
        Player p;
        p.play ({ on (0, 60), on (0, 67), { 9000, 0xb0, 123, 0 } }, 24000);
        check (p.chord() == "- - - - -", "All notes off", p.chord());
    }
    {
        const std::vector<In> events { on (0, 60), on (100, 67), { 4000, 0xb0, 123, 0 } };   // in one large block, after the chord is due
        Player small, large;
        small.block = 64;
        large.block = 8192;
        check (small.play (events, 24576) == large.play (events, 24576) && ! small.sent.empty(), "All notes off in the same block as the chord");
    }
    {
        auto s = makeDefaults();
        s.sections[4].low = 24;
        s.keyswitchesBelow = 36;
        Player p;
        p.settings = s;
        p.play (chordAt (0, { 43, 55, 62, 67 }), 24000);
        check (p.chord().ends_with (" 43"), "The low octave does not land on a keyswitch", p.chord());
    }
    {
        Player p;
        p.play ({ on (0, 12), on (100, 12, 80, 1) }, 512);
        check (p.sent.size() == 5, "A keyswitch from two channels is sent once", std::to_string (p.sent.size()));
        p.sent.clear();
        for (auto& s : p.settings.sections) s.channel += 5;
        const auto out = [&p] (const std::uint8_t* d, int, std::int64_t time) { p.sent.push_back ({ time, d[0] & 0xf0, (d[0] & 15) + 1, d[1], d[2] }); };
        p.engine->begin (p.settings, -1, 48000.0, 512, out);
        for (const auto& e : { off (600, 12), off (700, 12, 1) })
            p.engine->add (&e.a, 3, e.time, out);
        check (p.sent.size() == 5 && p.sent[0].channel == 1 && p.sent[4].channel == 5, "A keyswitch ends on the channel where it started");
    }
    {
        Player p;
        p.play ({ { 100, 0xb0, 64, 127 }, { 100, 0xe0, 0, 90 } }, 512);
        p.sent.clear();
        p.settings.sections[0].channel = 9;
        p.engine->begin (p.settings, -1, 48000.0, 512, [&p] (const std::uint8_t* d, int, std::int64_t time) { p.sent.push_back ({ time, d[0] & 0xf0, (d[0] & 15) + 1, d[1], d[2] }); });
        check (p.sent == std::vector<Sent> { { 512, 0xb0, 1, 64, 0 }, { 512, 0xe0, 1, 0, 64 } }, "Pedal and pitch bend are let go on a channel that is not used any more");
    }
    {
        Player p;
        p.settings.windowMs = 0;
        p.play (chordAt (700, { 60, 64, 67, 72 }), 4096);
        check (p.chord() == "72 67 64 60 48" && p.sent.front().time == 700, "Window 0: notes at the same moment, no delay", p.chord());
        Player q;
        q.play (chordAt (700, { 60 }), 4096);
        check (q.sent.front().time == 700 + 1440, "Window 30 ms: exactly 30 ms later");
    }

    // Random music.
    auto closed = true, sameBlocks = true, sameCopies = true, inOrder = true, inside = true;
    for (unsigned seed = 1; seed <= 300; ++seed)
    {
        std::int64_t length = 0;
        const auto music = randomMusic (seed, 40, length);
        auto settings = makeDefaults();
        settings.sections = families[seed % 3].values;
        settings.doubleNotes = seed % 4 != 0;
        settings.maxNotes = 1 + (int) (seed / 3 % 4);
        settings.windowMs = (int) (seed % 5) * 10;

        Player all;
        all.settings = settings;
        auto reference = all.play (music, length);

        std::map<std::pair<int, int>, int> open;
        std::int64_t last = 0;
        for (const auto& s : reference)
        {
            inOrder = inOrder && s.time >= last;
            last = s.time;
            auto& n = open[{ s.channel, s.pitch }];
            n += s.status == 0x90 ? 1 : -1;
            closed = closed && (n == 0 || n == 1);
            const auto& section = settings.sections[(size_t) s.channel - 1];
            inside = inside && s.pitch >= section.low && s.pitch <= section.high;
        }
        for (const auto& [note, n] : open) closed = closed && n == 0;

        Player small;
        small.settings = settings;
        small.block = 37;
        sameBlocks = sameBlocks && small.play (music, length) == reference;

        std::vector<Sent> together;
        for (int s = 0; s < numSections; ++s)
        {
            Player copy;
            copy.settings = settings;
            copy.only = s;
            copy.block = 64 << s;
            const auto& part = copy.play (music, length);
            together.insert (together.end(), part.begin(), part.end());
        }
        std::sort (together.begin(), together.end());
        std::sort (reference.begin(), reference.end());
        sameCopies = sameCopies && together == reference;
    }
    check (closed, "Random music: every note ends, no note starts twice");
    check (inOrder, "Random music: in order of time");
    check (inside, "Random music: always inside the range of the section");
    check (sameBlocks, "Random music: the block size makes no difference");
    check (sameCopies, "Random music: five copies with a section each make the same music as one");

    std::printf (failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures != 0;
}
