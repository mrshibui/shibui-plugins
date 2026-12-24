// SPDX-License-Identifier: GPL-3.0-only
#include "BarClock.h"
#include "WebSounds.h"

#include <cstdio>
#include <set>

using namespace randomizer;

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

static void sameAsWebVersion()
{
    for (const auto& web : webSounds)
    {
        const auto& limits = profiles()[(std::size_t) web.profile].limits;
        const auto sound = newSound (web.seed * 7919, web.profile);
        CHECK (sound == web.sound);
        Rng rng (web.seed);
        Locks locks {};
        locks[filter] = web.seed % 2 != 0;
        CHECK (vary (sound, 0.35, rng, limits, locks) == web.variation);
        CHECK (newGroup (sound, (Group) (web.seed % 4), web.profile, web.seed) == web.reroll);
        CHECK (breed (sound, newSound (web.seed + 5000, (web.profile + 1) % 6), web.seed, limits) == web.child);
    }
}

static void staysSafe()
{
    for (int p = 0; p < numProfiles; ++p)
    {
        const auto& limits = profiles()[(std::size_t) p].limits;
        for (std::uint32_t seed = 1; seed <= 3000; ++seed)
        {
            const auto sound = newSound (seed, p);
            CHECK (isSafe (sound, limits));
            Rng rng (seed);
            CHECK (isSafe (vary (sound, 0.7, rng, limits), limits));
            CHECK (isSafe (breed (sound, newSound (seed + 9999, p), seed, limits), limits));
            for (std::size_t i = 0; i < numKeys; ++i)
                CHECK (cleaned ((Key) i, sound[i]) == sound[i]);
        }
    }
}

static void controllers()
{
    std::set<int> used { unisonCC };
    for (std::size_t i = 0; i < numKeys; ++i)
    {
        CHECK (used.insert (parameters[i].cc).second);
        CHECK (keyForCC (parameters[i].cc) == (Key) i);
    }
    CHECK (! used.contains (7));   // never the volume
    CHECK (! keyForCC (7) && ! keyForCC (65) && ! keyForCC (123));
    CHECK (parameters[lfoFilter].cc == 75 && parameters[lfoPwAB].cc == 76);
    CHECK (cleaned (oscSync, 63) == 0 && cleaned (oscSync, 127) == 64 && cleaned (cutoff, 200) == 127);
}

struct Count { int beats = 0, bars = 0; double firstBar = -1.0; };

static Count play (BarClock& clock, double from, double to, int numerator = 4, int denominator = 4, bool hostTellsBar = true)
{
    Count count;
    const auto barLength = 4.0 * numerator / denominator;
    for (auto p = from; p < to; p += 0.0213)
    {
        const auto bar = std::floor (p / barLength) * barLength;
        const auto lines = clock.advance (true, p, hostTellsBar ? std::optional (bar) : std::nullopt, numerator, denominator);
        count.beats += lines.beat;
        count.bars += lines.bar;
        if (lines.bar && count.firstBar < 0)
            count.firstBar = p;
    }
    return count;
}

static void bars()
{
    for (const auto hostTellsBar : { true, false })
    {
        BarClock clock;
        auto count = play (clock, 0.0, 15.9, 4, 4, hostTellsBar);
        CHECK (count.bars == 3 && count.beats == 15 && count.firstBar >= 4.0 && count.firstBar < 4.03);

        clock.advance (false, 15.9, {}, 4, 4);
        CHECK (play (clock, 2.0, 3.9, 4, 4, hostTellsBar).bars == 0);   // starting halfway is not a bar line

        BarClock logic;   // starts just before the bar
        count = play (logic, -0.024, 7.9, 4, 4, hostTellsBar);
        CHECK (count.bars == 1 && count.beats == 7 && count.firstBar >= 4.0);

        BarClock waltz;
        CHECK (play (waltz, 0.0, 8.9, 3, 4, hostTellsBar).bars == 2);
        BarClock eighths;
        count = play (eighths, 0.0, 5.9, 6, 8, hostTellsBar);
        CHECK (count.bars == 1 && count.beats == 11);

        BarClock cycle;                                               // a cycle of one bar
        play (cycle, 8.0, 12.0, 4, 4, hostTellsBar);
        CHECK (play (cycle, 8.0, 12.0, 4, 4, hostTellsBar).bars == 1);
    }
}

int main()
{
    sameAsWebVersion();
    staysSafe();
    controllers();
    bars();
    std::puts (failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
