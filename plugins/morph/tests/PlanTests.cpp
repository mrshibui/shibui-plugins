// SPDX-License-Identifier: GPL-3.0-only
// The way from A to B, and the clock. No MIDI ports and no JUCE.
#include "MorphClock.h"
#include "TestSounds.h"

#include <cstdio>

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

using namespace morph;
using jv::Patch;

static int on (int tone)               { return jv::toneStart (tone) + jv::toneOn; }
static int cell (int tone, int offset) { return jv::toneStart (tone) + offset; }
static int get (const Image& i, int c) { return i[(std::size_t) c]; }

// Everything of the patch that can be heard is in the image. The tones may have changed places.
static bool soundsLike (const Image& image, const Patch& patch, const jv::Order& order)
{
    const auto wanted = jv::reordered (patch, order);
    for (int t = 0; t < 4; ++t)
    {
        if (! jv::isOn (wanted, t))
        {
            if (get (image, on (t)) != 0 && get (image, cell (t, jv::toneLevel)) != 0)
                return false;
            continue;
        }
        const auto cents = [] (int coarse, int fine) { return 100 * coarse + fine; };   // the same pitch can be written in two ways
        if (cents (get (image, cell (t, jv::coarse)), get (image, cell (t, jv::fine))) != cents (jv::at (wanted, t, jv::coarse), jv::at (wanted, t, jv::fine)))
            return false;
        for (int o = 0; o < jv::toneSize; ++o)
            if (o != jv::coarse && o != jv::fine && get (image, cell (t, o)) != jv::at (wanted, t, o))
                return false;
    }
    for (int i = 0; i < jv::commonSize; ++i)
    {
        if (i >= jv::efxType && i < jv::chorusLevel && ! jv::usesEfx (wanted))
            continue;
        if (i >= jv::structure && ! jv::isOn (wanted, (i - jv::structure) / 2 * 2) && ! jv::isOn (wanted, (i - jv::structure) / 2 * 2 + 1))
            continue;
        if (get (image, i) != wanted[(std::size_t) i])
            return false;
    }
    return true;
}

static void testJv()
{
    std::mt19937 generator (5);
    const auto random = [&generator] { return (unsigned) generator(); };
    for (int round = 0; round < 3000; ++round)
    {
        const auto pick = [&random] (int n) { return (int) (random() % (unsigned) n); };
        const auto a = sounds::jvPatch (random(), 1 + pick (15), pick (3) == 0 ? pick (10) : 0, pick (3) == 0 ? pick (10) : 0);
        const auto b = pick (10) == 0 ? a : sounds::jvPatch (random(), 1 + pick (15), pick (3) == 0 ? pick (10) : 0, pick (3) == 0 ? pick (10) : 0);
        const auto glides = pick (2) == 0;
        const auto order = jv::bestOrder (a, b, glides);
        const auto plan = jv::makePlan (a, b, glides);
        CHECK (jv::isAllowed (b, order));
        CHECK (soundsLike (plan.at (0.0), a, { 0, 1, 2, 3 }));
        CHECK (soundsLike (plan.at (1.0), b, order));
        CHECK (std::is_sorted (plan.marks.begin(), plan.marks.end()) || plan.marks.back() == 0.5);

        for (double p : { 0.0, 0.2, 1.0 / 3.0, 0.4, 0.5, 0.6, 2.0 / 3.0, 0.8, 1.0 })   // at rest something is always heard
        {
            const auto image = plan.at (p, false);
            auto loudest = 0;
            for (int t = 0; t < 4; ++t)
                if (get (image, on (t)) != 0)
                    loudest = std::max (loudest, get (image, cell (t, jv::toneLevel)));
            CHECK (loudest > 60);
        }

        auto before = plan.at (0.0);
        for (int step = 1; step <= 400; ++step)
        {
            const auto now = plan.at (step / 400.0);
            for (int i = 0; i < jv::patchSize; ++i)
                CHECK (get (now, i) >= 0 && get (now, i) <= 127);
            for (int t = 0; t < 4; ++t)
            {
                CHECK (get (now, on (t)) == get (before, on (t)));
                auto changes = false;
                if (get (now, cell (t, jv::filterType)) != get (before, cell (t, jv::filterType)))
                    changes = true;
                if (get (now, on (t)) != 0 && changes)   // a sounding note would click
                    CHECK (get (now, cell (t, jv::toneLevel)) == 0 && get (before, cell (t, jv::toneLevel)) == 0);
                CHECK (std::abs (get (now, cell (t, jv::fine)) - get (before, cell (t, jv::fine))) <= 1);   // a sounding note follows this
                CHECK (! glides || std::abs (get (now, cell (t, jv::coarse)) - get (before, cell (t, jv::coarse))) <= 1);
            }
            before = now;
        }
    }

    // Two tones each: B goes to the free places, everything cross fades and nothing jumps in a sounding tone.
    const auto a = sounds::jvPatch (1, 0b0011, 3), b = sounds::jvPatch (2, 0b0011, 5);
    CHECK ((jv::bestOrder (a, b, false) == jv::Order { 2, 3, 0, 1 }));
    const auto fade = jv::makePlan (a, b, false);
    CHECK (std::none_of (fade.marks.begin(), fade.marks.end(), [] (double m) { return m != 0.5; }));
    const auto middle = fade.at (0.5);
    for (int t = 0; t < 4; ++t)
        CHECK (get (middle, cell (t, jv::toneLevel)) > 60);
    const auto start = fade.at (0.0), end = fade.at (1.0);
    for (int step = 0; step <= 20; ++step)   // two voices of the same loudness keep the same power together: the square of the level
    {
        const auto image = fade.at (step / 20.0);
        const auto gain = [&] (int t) { const auto top = std::max (get (start, cell (t, jv::toneLevel)), get (end, cell (t, jv::toneLevel))); return std::pow (get (image, cell (t, jv::toneLevel)) / (double) top, 2.0); };
        CHECK (std::abs (gain (0) * gain (0) + gain (2) * gain (2) - 1.0) < 0.03);
    }

    // Four tones each: one by one, so that three tones always sound.
    const auto full = jv::makePlan (sounds::jvPatch (3, 15), sounds::jvPatch (4, 15), false);
    CHECK (full.marks.size() >= 4);
    for (int step = 0; step <= 1000; ++step)
    {
        const auto image = full.at (step / 1000.0);
        int silent = 0;
        for (int t = 0; t < 4; ++t)
            silent += get (image, cell (t, jv::toneLevel)) == 0 ? 1 : 0;
        CHECK (silent <= 1);
    }

    // A patch that does not differ needs no message.
    const auto same = jv::makePlan (a, a, false);
    CHECK (same.lanes.size() <= 6 && same.at (0.3) == same.at (0.0) && same.marks.empty());
}

static void testMessages()
{
    for (unsigned seed = 0; seed < 40; ++seed)
    {
        const auto plan = jv::makePlan (sounds::jvPatch (seed, 1 + (int) seed % 15), sounds::jvPatch (seed + 100, 1 + (int) (seed * 7) % 15), seed % 2 == 0);
        auto known = plan.at (0.0);
        const auto wanted = plan.at (1.0);
        int messages = 0, longest = 0;
        for (; messages < 1000; ++messages)
        {
            const auto now = plan.guarded (known, wanted);
            const auto next = jv::nextStretch (plan, known, now, 32);
            if (! next)
                break;
            CHECK (next->offset >= 0 && next->offset + next->size <= jv::blockSize (next->block));
            longest = std::max (longest, next->size);
            const auto start = jv::blockStart (next->block) + next->offset;
            std::copy_n (now.begin() + start, next->size, known.begin() + start);
        }
        CHECK (known == wanted);
        CHECK (messages < 60 && longest <= 32 + 13);
    }
}

static void testPro()
{
    std::mt19937 generator (9);
    const auto random = [&generator] { return (unsigned) generator(); };
    for (int round = 0; round < 3000; ++round)
    {
        auto a = pro::controllersOf (sounds::proPreset ("One", random())), b = pro::controllersOf (sounds::proPreset ("Two", random()));
        CHECK (a.count (62) == 0 && a.count (72) == 0);   // the envelope speeds
        const auto glides = random() % 2 == 0;
        const auto plan = pro::makePlan (a, b, glides);
        for (const auto side : { 0, 1 })
        {
            auto& wanted = side == 0 ? a : b;
            const auto image = plan.at (side);
            const auto heard = [&] (const pro::Oscillator& o) { return wanted[o.level] > 0 && (wanted[o.saw] >= 64 || wanted[o.triangle] >= 64 || wanted[o.pulse] >= 64); };
            const auto hearsA = heard (pro::oscillatorA), hearsB = heard (pro::oscillatorB);
            const auto modulates = (hearsA && wanted[54] >= 64) || (wanted[27] > 0 && (wanted[55] >= 64 || wanted[56] >= 64));
            CHECK (hearsA || get (image, 9) == 0 || get (image, 48) + get (image, 49) + get (image, 50) == 0);
            CHECK (hearsB || get (image, 12) == 0 || get (image, 51) + get (image, 52) + get (image, 53) == 0);
            for (const auto& [cc, value] : wanted)
            {
                const auto ofA = cc == 8 || cc == 9 || cc == 10 || (cc >= 48 && cc <= 50) || cc == 54;
                const auto ofB = cc == 11 || cc == 12 || cc == 13 || cc == 14 || (cc >= 51 && cc <= 53);
                if ((ofA && ! hearsA) || (ofB && ! hearsB && ! (modulates && cc != 12)))
                    continue;
                CHECK (get (image, cc) == value);
            }
        }
        auto before = plan.at (0.0);
        for (int step = 1; step <= 300; ++step)
        {
            const auto now = plan.at (step / 300.0);
            for (const auto& o : { pro::oscillatorA, pro::oscillatorB })
                if (get (now, o.saw) != get (before, o.saw) || get (now, o.triangle) != get (before, o.triangle) || get (now, o.pulse) != get (before, o.pulse))
                    CHECK (get (now, o.level) == 0 && get (before, o.level) == 0);
            before = now;
        }
    }
}

static void testClock()
{
    // 120 beats per minute, 4/4: one bar is two seconds. Blocks of 10 ms.
    MorphClock clock;
    clock.bars = 2;
    clock.setSmooth (false);
    MorphClock::Host host { true, 1.0, 0.0, 4.0, 120.0 };
    const auto play = [&] (double seconds)
    {
        for (int i = 0; i < (int) std::lround (seconds * 100.0); ++i)
        {
            host.barStart = std::floor (host.beat / 4.0 + 1.0e-9) * 4.0;
            clock.advance (host, 0.01);
            host.beat += 0.02;
        }
    };
    clock.go();
    play (1.49);
    CHECK (clock.position() == 0.0 && clock.isWaiting());
    play (2.01);   // one bar on its way
    CHECK (std::abs (clock.position() - 0.5) < 0.01);
    clock.go();    // and back
    play (1.0);
    CHECK (std::abs (clock.position() - 0.25) < 0.01);
    clock.go();
    play (3.1);
    CHECK (clock.position() == 1.0 && ! clock.isMoving());

    clock.go();
    clock.hold (0.3);
    play (3.0);
    CHECK (clock.position() == 0.3);

    host.playing = false;   // stopped: at once
    clock.setSmooth (true);
    CHECK (clock.position() == 0.3);
    clock.go();
    play (0.1);
    CHECK (clock.position() > 0.3 && clock.position() < 0.35);
    play (5.0);
    CHECK (clock.position() == 1.0);

    clock.followsSong = true;
    clock.setSmooth (false);
    host.playing = true;
    for (const auto& [beat, wanted] : { std::pair (0.0, 0.0), { 4.0, 0.5 }, { 8.0, 1.0 }, { 12.0, 0.5 }, { 16.0, 0.0 }, { 20.0, 0.5 }, { -2.0, 0.0 } })
    {
        host.beat = beat;
        clock.advance (host, 0.01);
        CHECK (std::abs (clock.position() - wanted) < 1.0e-9);
    }
}

int main()
{
    testJv();
    testMessages();
    testPro();
    testClock();
    std::puts (failures == 0 ? "PASS" : "FAIL");
    return failures != 0;
}
