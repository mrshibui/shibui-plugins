// SPDX-License-Identifier: GPL-3.0-only
#include "Harmonie.h"
#include <chrono>
#include <cstdio>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace harmonie;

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
using Messages = std::vector<Message>;

static constexpr std::int64_t beat = 24000;   // 120 bpm at 48 kHz
static Message on (std::int64_t t, int note, int velocity = 100, int channel = 0) { return { t, 0x90 | channel, note, velocity }; }
static Message off (std::int64_t t, int note, int channel = 0) { return { t, 0x80 | channel, note, 0 }; }

static Messages play (const Messages& events, std::int64_t length, const Settings& s, int block = 512, bool playing = true, std::int64_t jumpAt = -1)
{
    const auto engine = std::make_unique<Engine>();
    Messages sent;
    const auto out = [&] (const std::uint8_t* d, int, std::int64_t time) { sent.push_back ({ time, d[0], d[1], d[2] }); };
    std::size_t next = 0;
    for (std::int64_t t = 0; t < length;)
    {
        auto end = std::min (length, t + block);
        if (jumpAt > t && jumpAt < end)
            end = jumpAt;
        Position position;
        position.time = t;
        position.beat = (double) t / beat;
        position.beatsPerSample = 1.0 / beat;
        position.barStart = std::floor (position.beat / 4.0) * 4.0;
        position.playing = playing;
        engine->begin (s, 48000.0, position, out);
        if (t == jumpAt)
            engine->jump (t, out);
        for (; next < events.size() && events[next].time < end; ++next)
        {
            const std::uint8_t data[] { (std::uint8_t) events[next].status, (std::uint8_t) events[next].a, (std::uint8_t) events[next].b };
            engine->add (data, 3, events[next].time, out);
        }
        engine->render (end, out);
        t = end;
    }
    return sent;
}

static std::set<int> soundingAt (const Messages& sent, std::int64_t time)
{
    std::set<int> notes;
    for (const auto& m : sent)
        if (m.time <= time)
        {
            if ((m.status & 0xf0) == 0x90) notes.insert (m.a);
            if ((m.status & 0xf0) == 0x80) notes.erase (m.a);
        }
    return notes;
}

static std::set<int> pitchClasses (const std::set<int>& notes)
{
    std::set<int> result;
    for (const auto n : notes) result.insert (n % 12);
    return result;
}

static int count (const Messages& sent, int kind, std::int64_t from, std::int64_t to)
{
    auto n = 0;
    for (const auto& m : sent) n += (m.status & 0xf0) == kind && m.time >= from && m.time < to;
    return n;
}

// Every note ends once, no note starts twice, and the times never go back.
static bool isClean (const Messages& sent, bool mustEnd = true)
{
    std::map<std::pair<int, int>, bool> notes;
    std::int64_t time = 0;
    for (const auto& m : sent)
    {
        if (m.time < time) return false;
        time = m.time;
        auto& sounds = notes[{ m.status & 15, m.a }];
        const auto kind = m.status & 0xf0;
        if (kind == 0x90) { if (sounds) return false; sounds = true; }
        if (kind == 0x80) { if (! sounds) return false; sounds = false; }
    }
    for (const auto& [note, sounds] : notes)
        if (sounds && mustEnd) return false;
    return true;
}

static Messages line (std::initializer_list<int> pitches, std::int64_t step, std::int64_t length)
{
    Messages m;
    std::int64_t t = 0;
    for (const auto p : pitches) { m.push_back (on (t, p)); m.push_back (off (t + length, p)); t += step; }
    std::stable_sort (m.begin(), m.end(), [] (const auto& a, const auto& b) { return a.time < b.time; });
    return m;
}

static void testKeys()
{
    check (Key (9, Scale::minor).note (2) == 0 && Key (9, Scale::minor).raised() == 8, "A minor has C and G sharp");
    check (Key (2, Scale::dorian).note (5) == 11 && Key (4, Scale::phrygian).note (1) == 5 && Key (5, Scale::lydian).note (3) == 11
           && Key (7, Scale::mixolydian).note (6) == 5, "The old scales share the notes of C major");

    const Key minor (9, Scale::minor);
    check (makeChord (minor, 4, Colour::triads, 11).third == 8 && makeChord (minor, 4, Colour::triads, 7).third == 7,
           "The dominant in minor is major, unless the melody has the low seventh");
}

static void testChords()
{
    auto wrong = 0, noRoom = 0, crossed = 0, slow = 0;
    double worst = 0.0;
    std::mt19937 random (1);
    const auto pick = [&] (int low, int high) { return std::uniform_int_distribution<int> (low, high) (random); };
    Harmoniser harmoniser;
    for (int run = 0; run < 1500; ++run)
    {
        Settings s;
        s.key = pick (0, 11);
        s.scale = (Scale) pick (0, 6);
        s.colour = (Colour) pick (0, 3);
        s.spacing = (Spacing) pick (0, 2);
        s.voices = pick (2, maxVoices);
        s.motion = pick (0, 100) * 0.01;
        s.lowest = pick (24, 60);
        Choice last;
        auto melody = pick (60, 90);
        for (int n = 0; n < 12; ++n)
        {
            melody = std::clamp (melody + pick (-5, 5), 48, 100);
            const auto start = std::chrono::steady_clock::now();
            const auto next = harmoniser.choose (s, melody, last);
            const auto time = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
            worst = std::max (worst, time);
            slow += time > 50.0;       // generous, for a busy build machine
            if (! next.chord.exists()) { noRoom += melody - s.lowest > 14; continue; }
            wrong += ! next.chord.contains (melody);
            const Key key (s.key, s.scale);
            auto strange = 0;
            for (int p = 0; p < 12; ++p)
                strange += next.chord.contains (p) && ! key.contains (p) && p != wrap (melody);
            wrong += strange > 0;
            auto above = melody;
            for (int i = 0; i < next.voicing.count; ++i)
            {
                const auto p = next.voicing.pitches[(std::size_t) i];
                crossed += p >= above || p < s.lowest || ! next.chord.contains (p);
                above = p;
            }
            last = next;
        }
    }
    check (wrong == 0, "18000 random notes: the melody is in the chord, and the rest is in the key");
    check (crossed == 0, "The chord stays below the melody and above the lowest note");
    check (noRoom == 0, "There is a chord whenever there is room");
    check (slow == 0, "Slowest choice " + std::to_string (worst) + " ms");
}

static void testLessons()
{
    Harmoniser harmoniser;
    const auto roots = [&] (Settings s, std::vector<int> melody)
    {
        std::vector<int> r;
        Choice last;
        for (const auto m : melody) { last = harmoniser.choose (s, m, last); r.push_back (last.chord.root); }
        return r;
    };
    Settings s;
    check (roots (s, { 72, 74, 71, 72 }) == std::vector<int> { 0, 7, 7, 0 } || roots (s, { 72, 74, 71, 72 }) == std::vector<int> { 0, 2, 7, 0 },
           "C D B C ends with G, C");
    s.scale = Scale::minor;
    s.key = 9;
    check (roots (s, { 69, 71, 68, 69 }).back() == 9 && roots (s, { 69, 71, 68, 69 })[2] == 4, "A B G# A ends with E, Am");

    s = {};
    check (roots (s, { 72, 78, 79 })[1] == 2 && roots (s, { 72, 78, 79 })[2] == 7, "F sharp in C gets D major, and then G");
    s.chordFor[0] = 6;
    check (roots (s, { 72, 74, 72 }) == std::vector<int> ({ 9, roots (s, { 72, 74 })[1], 9 }), "A chord you choose yourself is always used");
}

static void testPlaying()
{
    Settings s;
    const auto separate = play (line ({ 72, 74, 76 }, beat, beat - 1000), 4 * beat, s);
    check (soundingAt (separate, 100).size() == 4 && soundingAt (separate, beat - 500).empty(), "Four notes, and they end with the melody");
    check (isClean (separate) && soundingAt (separate, 100).contains (72), "The melody itself passes");

    const auto legato = play (line ({ 72, 74, 76 }, beat, beat + 3000), 4 * beat, s);
    check (isClean (legato) && soundingAt (legato, beat + 100).size() > 4 && soundingAt (legato, beat + 961).size() == 4,
           "Overlapping notes meet for 20 ms");
    s.singleLine = false;
    check (soundingAt (play (line ({ 72, 74 }, beat, beat + 3000), 4 * beat, s), beat + 2000).contains (72), "Single line off leaves the melody alone");
    s = {};

    // E to G over C major: common notes. Move the melody only a little so that the inner voices can stay.
    s.motion = 0.0;
    s.chordFor = { 1, 1, 1, 1, 1, 1, 1 };
    s.spacing = Spacing::open;
    const auto held = play (line ({ 76, 77 }, beat, beat), 3 * beat, s);
    s.hold = false;
    const auto struck = play (line ({ 76, 77 }, beat, beat), 3 * beat, s);
    check (count (held, 0x90, beat, 2 * beat) < 4 && count (struck, 0x90, beat, 2 * beat) == 4 && isClean (held) && isClean (struck),
           "Notes that stay are held, or played again");
    s = {};
    check (count (play (line ({ 72, 72 }, beat, beat), 3 * beat, s), 0x90, beat, 2 * beat) == 4, "A repeated melody note strikes the whole chord again");

    s.playMelody = false;
    const auto without = play (line ({ 72, 74 }, beat, beat - 100), 3 * beat, s);
    check (soundingAt (without, 100).size() == 3 && ! soundingAt (without, 100).contains (72) && isClean (without), "Melody off leaves only the chord");
    s = {};

    const auto quiet = play ({ on (0, 72, 100), off (100, 72) }, beat, s);
    auto softer = 0;
    for (const auto& m : quiet) softer += (m.status & 0xf0) == 0x90 && m.b == 85;
    check (softer == 3, "The chord is a little softer than the melody");

    const auto low = play ({ on (0, 12), off (100, 12) }, beat, s);
    check (low.size() == 2, "Keyswitches pass without a chord");

    const auto together = play ({ on (0, 60), on (0, 64), on (300, 72), off (beat, 60), off (beat, 64), off (beat, 72) }, 2 * beat, s);
    check (isClean (together) && soundingAt (together, 400).contains (60) && soundingAt (together, 400).contains (64)
           && soundingAt (together, 400).contains (72), "Notes struck together all pass, with the highest as melody");

    s.borrow = false;
    const auto passing = play (line ({ 72, 73, 74 }, beat, beat), 4 * beat, s);
    auto a = soundingAt (passing, 100), b = soundingAt (passing, beat + 100);
    a.erase (72); b.erase (73);
    check (a == b && isClean (passing), "Borrow off: the chord waits below a strange note");
    s = {};

    const auto stopped = play ({ on (0, 72), { 100, 0xb0, 123, 0 }, off (200, 72) }, beat, s);
    check (soundingAt (stopped, 150).size() == 1 && isClean (stopped), "All Notes Off ends the chord");

    const auto channel = play ({ on (0, 72, 100, 4), off (100, 72, 4) }, beat, s);
    auto wrong = 0;
    for (const auto& m : channel) wrong += (m.status & 15) != 4;
    check (wrong == 0 && channel.size() == 8, "The chord uses the channel of the melody");
}

static void testBars()
{
    Settings s;
    s.change = 3;
    const auto eighths = play (line ({ 76, 79, 76, 79, 77, 81, 77, 81, 79, 74 }, beat / 2, beat / 2 - 500), 10 * beat, s);
    check (count (eighths, 0x90, 1, 4 * beat - 1) == 7, "Every bar: the chord waits while the melody moves");
    check (soundingAt (eighths, beat / 2 - 100).size() == 3, "and goes on between separate notes");
    check (count (eighths, 0x90, 4 * beat, 4 * beat + 1) >= 2, "A new bar brings a new chord");
    check (soundingAt (eighths, 8 * beat - 1).size() == 3 && soundingAt (eighths, 8 * beat + 1).empty() && isClean (eighths), "The last chord ends with its bar");

    const auto early = play ({ on (0, 76), off (beat, 76), on (4 * beat - 500, 77), off (5 * beat, 77) }, 9 * beat, s);
    check (soundingAt (early, 4 * beat - 100).size() == 4 && soundingAt (early, 6 * beat).size() == 3 && isClean (early),
           "A note just before the bar belongs to that bar");

    const auto dip = play (line ({ 79, 64 }, beat, beat - 100), 8 * beat, s);
    auto below = soundingAt (dip, beat + 100);
    check (*below.rbegin() == 64 && isClean (dip), "The chord makes room for a melody that goes down");
    check (pitchClasses (soundingAt (dip, 100)).size() <= 3 && pitchClasses (below).size() <= 3, "and stays the same chord");

    const auto jumped = play ({ on (0, 76), off (beat, 76) }, 8 * beat, s, 512, true, 2 * beat);
    check (soundingAt (jumped, 2 * beat - 1).size() == 3 && soundingAt (jumped, 2 * beat).empty(), "A jump in the song ends a waiting chord");

    s.key = 9;
    s.scale = Scale::minor;
    const auto strange = play (line ({ 67, 68, 69 }, beat, beat - 100), 4 * beat, s);
    check (! pitchClasses (soundingAt (strange, beat + 100)).contains (7) && pitchClasses (soundingAt (strange, beat + 100)).contains (4),
           "A strange note does not wait for the bar");
    s.key = 0;
    s.scale = Scale::major;

    s.change = 1;
    const auto free = play ({ on (1000, 72), off (2000, 72), on (3000, 76), off (4000, 76) }, 3 * beat, s, 512, false);
    check (soundingAt (free, 2500).size() == 3 && soundingAt (free, 1000 + beat - 1).size() == 3 && soundingAt (free, 1001 + beat).empty() && isClean (free),
           "With a stopped song the beat starts at your first note");
}

static void testRandom()
{
    std::mt19937 random (7);
    const auto pick = [&] (int low, int high) { return std::uniform_int_distribution<int> (low, high) (random); };
    auto unclean = 0, different = 0, lost = 0;
    for (int run = 0; run < 400; ++run)
    {
        Settings s;
        s.key = pick (0, 11);
        s.scale = (Scale) pick (0, 6);
        s.colour = (Colour) pick (0, 3);
        s.spacing = (Spacing) pick (0, 2);
        s.voices = pick (2, 5);
        s.change = pick (0, 3);
        s.overlapMs = pick (0, 60);
        s.hold = pick (0, 1);
        s.singleLine = pick (0, 1);
        s.borrow = pick (0, 1);
        for (auto& c : s.chordFor) c = pick (0, 3) == 0 ? pick (1, 7) : 0;

        Messages events;
        std::map<int, std::int64_t> ends;
        std::int64_t t = pick (0, 2000);
        for (int n = 0; n < 40; ++n)
        {
            const auto pitch = pick (50, 90);
            const auto grid = pick (0, 1) == 0;
            const std::int64_t length = grid ? pick (1, 8) * beat / 4 : pick (1, 30000);
            if (ends[pitch] <= t)                  // no key is pressed twice
            {
                events.push_back (on (t, pitch, pick (1, 127)));
                events.push_back (off (t + length, pitch));
                ends[pitch] = t + length;
            }
            t += grid ? pick (0, 4) * beat / 4 : pick (0, 20000);
        }
        std::stable_sort (events.begin(), events.end(), [] (const auto& x, const auto& y)
        {
            return x.time != y.time ? x.time < y.time : (x.status & 0xf0) < (y.status & 0xf0);
        });
        const auto length = t + 12 * beat;
        const auto playing = pick (0, 3) > 0;
        const auto first = play (events, length, s, 512, playing);
        unclean += ! isClean (first);
        for (const auto block : { 1, 37, 4096 })
            different += play (events, length, s, block, playing) != first;
        for (const auto& e : events)
            if ((e.status & 0xf0) == 0x90)
                lost += std::find (first.begin(), first.end(), e) == first.end();
    }
    check (unclean == 0, "400 random pieces: every note ends once and never starts twice");
    check (different == 0, "The block size makes no difference");
    check (lost == 0, "No melody note is lost");
}

int main()
{
    testKeys();
    testChords();
    testLessons();
    testPlaying();
    testBars();
    testRandom();
    std::printf ("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
