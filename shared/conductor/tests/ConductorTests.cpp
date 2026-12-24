// SPDX-License-Identifier: GPL-3.0-only
// The arc, and the music stand between real processes.
#include "Stand.h"
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <csignal>
#include <random>
#include <vector>
#include <sys/wait.h>
#include <unistd.h>

using namespace conductor;

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what);
    failures += ! ok;
}

static Score makeScore (const std::vector<Point>& points, bool conducting = true)
{
    Score score { conducting, {} };
    score.arc.set (points.data(), (int) points.size());
    return score;
}

// Runs a test in another process and gives its answer.
template <typename Function>
static bool inOtherProcess (Function&& function)
{
    std::fflush (stdout);
    const auto child = fork();
    if (child == 0)
        _exit (function() ? 0 : 1);
    int status = 1;
    waitpid (child, &status, 0);
    return WIFEXITED (status) && WEXITSTATUS (status) == 0;
}

static void testArc()
{
    const auto arc = makeScore ({ { 0, 0.2f }, { 16, 0.5f }, { 32, 1.0f }, { 48, 0.1f } }).arc;
    check (std::abs (arc.at (16) - 0.5) < 1e-6 && std::abs (arc.at (32) - 1.0) < 1e-6, "The arc goes through its points");
    check (std::abs (arc.at (-10) - 0.2) < 1e-6 && std::abs (arc.at (100) - 0.1) < 1e-6, "and stays level before and after");
    check (Arc().at (5) >= 1.0, "Without points everything plays in full");

    std::mt19937 random (1);
    std::uniform_real_distribution<float> unit;
    auto within = true, smooth = true;
    for (int n = 0; n < 2000; ++n)
    {
        std::vector<Point> points;
        auto beat = 0.0f;
        for (int i = 0, count = 1 + (int) (unit (random) * 31); i < count; ++i)
            points.push_back ({ beat += 1.0f + unit (random) * 40.0f, unit (random) });
        const auto line = makeScore (points).arc;
        for (std::size_t i = 0; i + 1 < points.size(); ++i)
        {
            const auto [low, high] = std::minmax (points[i].tension, points[i + 1].tension);
            auto last = line.at (points[i].beat);
            for (int step = 1; step <= 50; ++step)
            {
                const auto value = line.at (points[i].beat + (points[i + 1].beat - points[i].beat) * (float) step / 50.0f);
                within = within && value >= low - 1e-5 && value <= high + 1e-5;
                smooth = smooth && std::abs (value - last) <= 0.08;
                last = value;
            }
        }
    }
    check (within, "2000 random arcs never leave the space between their points");
    check (smooth, "and never jump");

    Arc bad;
    const Point swapped[] { { 4, 0 }, { 4, 1 } }, high[] { { 0, 1.5f } }, none[] { { 0, NAN } };
    check (! bad.set (swapped, 2) && ! bad.set (high, 1) && ! bad.set (none, 1) && ! bad.set (swapped, 0) && bad.isEmpty(), "Bad points are refused");
}

static void testStand (const std::string& folder)
{
    const auto score = makeScore ({ { 0, 0.25f }, { 64, 1.0f } });
    Stand stand (folder);
    check (stand.open(), "The stand opens");
    Score found;
    check (! stand.read (0, 1000000, found), "At first nobody conducts");
    check (stand.conduct (0, 11, score, 1000000) && stand.read (0, 1000100, found) && found == score, "The arc arrives");
    check (! stand.read (1, 1000100, found), "but not in another group");

    check (inOtherProcess ([&]
    {
        Stand other (folder);
        Score there;
        if (! other.open() || ! other.read (0, 1000200, there) || ! (there == score) || other.conduct (0, 22, there, 1000200))
            return false;
        other.follow (0, 5, 1000200);
        return true;
    }), "Another process reads the same arc, and can't take the group");
    check (stand.countFollowers (0, 1000300) == 1 && stand.countFollowers (1, 1000300) == 0, "The conductor sees that process");
    check (stand.countFollowers (0, 1000200 + Stand::timeoutMs) == 0, "until it is silent for a while");

    check (stand.conduct (0, 11, makeScore ({ { 0, 1 } }, false), 1000400) && stand.read (0, 1000400, found) && ! found.conducting, "Conducting can be off");
    check (! stand.read (0, 1000400 + Stand::timeoutMs, found), "A conductor that crashed is gone after a while");
    check (stand.conduct (0, 22, score, 1000500 + Stand::timeoutMs) && ! stand.conduct (0, 11, score, 1000600 + Stand::timeoutMs), "and then another can take over");
    stand.stopConducting (0, 22);
    check (! stand.read (0, 1000600 + Stand::timeoutMs, found) && stand.conduct (0, 11, score, 1000600 + Stand::timeoutMs), "A conductor that leaves frees the group at once");

    std::vector<std::unique_ptr<Stand>> orchestra;
    for (int i = 0; i < 300; ++i)
    {
        orchestra.push_back (std::make_unique<Stand> (folder));
        orchestra.back()->open();
        orchestra.back()->follow (2, 100 + (std::uint64_t) i, 5000000);
    }
    check (stand.countFollowers (2, 5000000) == 256, "300 followers do no harm");
    for (int i = 0; i < 300; ++i)
        orchestra[(std::size_t) i]->follow (-1, 100 + (std::uint64_t) i, 0);
    check (stand.countFollowers (2, 5000000) == 0, "and they can all leave");

    std::remove ((folder + "/stand-1").c_str());
    Stand late (folder);
    check (late.open() && stand.open() && stand.conduct (0, 11, score, 6000000) && late.read (0, 6000000, found) && found == score,
           "After /tmp has been cleaned everyone finds each other again");
}

// One process keeps writing arcs of which all points are equal. Another must never see a mix of two.
static void testTorn (const std::string& folder)
{
    check (inOtherProcess ([&]
    {
        const auto writer = fork();
        Stand stand (folder);
        if (! stand.open())
            _exit (1);
        if (writer == 0)
        {
            for (int n = 0; ; ++n)
            {
                std::vector<Point> points;
                for (int i = 0; i < Arc::maxPoints; ++i)
                    points.push_back ({ (float) i, (float) (n % 100) * 0.01f });
                stand.conduct (3, 33, makeScore (points), Stand::currentTime());
            }
        }
        auto good = 0, wrong = 0, changes = 0;
        auto last = -1.0f;
        for (const auto end = Stand::currentTime() + 2000; Stand::currentTime() < end;)
            if (Score score; stand.read (3, Stand::currentTime(), score))
            {
                ++good;
                for (int i = 1; i < score.arc.getNumPoints(); ++i)
                    wrong += score.arc[i].tension < score.arc[0].tension || score.arc[0].tension < score.arc[i].tension;
                changes += last < score.arc[0].tension || score.arc[0].tension < last;
                last = score.arc[0].tension;
            }
        kill (writer, SIGKILL);
        waitpid (writer, nullptr, 0);
        std::printf ("      %d arcs read, %d changes, %d mixed\n", good, changes, wrong);
        return good > 100 && changes > 50 && wrong == 0;
    }), "Reading while another process writes never gives half an arc");
}

static void testSafety (const std::string& folder)
{
    const auto link = folder + "-link", open = folder + "-open";
    check (symlink (folder.c_str(), link.c_str()) == 0 && ! Stand (link).open(), "A link instead of the folder is refused");
    mkdir (open.c_str(), 0700);
    chmod (open.c_str(), 0777);
    check (! Stand (open).open(), "and so is a folder that others can write in");
    check (! Stand ("/nowhere/at/all").open(), "Without a folder nothing breaks");
    unlink (link.c_str());
    rmdir (open.c_str());
}

int main()
{
    char name[] = "/tmp/shibui-conductor-test-XXXXXX";
    if (mkdtemp (name) == nullptr)
        return 2;
    testArc();
    testStand (name);
    testTorn (name);
    testSafety (name);
    std::remove ((std::string (name) + "/stand-1").c_str());
    rmdir (name);
    std::printf ("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures != 0;
}
