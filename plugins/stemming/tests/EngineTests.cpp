// SPDX-License-Identifier: GPL-3.0-only
#include "Listener.h"
#include "Retuner.h"
#include "Tuning.h"
#include <cstdio>
#include <random>
#include <set>
#include <string_view>

using namespace stemming;

static int failures = 0;
static void check (bool ok, const std::string& what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    failures += ! ok;
}

static const Cents& preset (std::string_view name)
{
    for (const auto& p : presets())
        if (name == p.name)
            return p.cents;
    std::printf ("FAIL  no tuning %s\n", name.data());
    std::exit (1);
}

static double interval (const Cents& c, int from, int to) { return 100.0 * (to - from) + c[(size_t) (to % 12)] - c[(size_t) (from % 12)]; }
static bool near (double a, double b, double margin = 0.01) { return std::abs (a - b) <= margin; }

static void testTunings()
{
    const auto fifth = 701.955, third = 386.314;
    const auto& quarter = preset ("MEANTONE 1/4");
    auto pure = 0;
    for (int note = 0; note < 12; ++note)
        pure += near (interval (quarter, note, note + 4), third);
    check (pure == 8, "Quarter-comma meantone has eight pure major thirds");
    check (near (interval (quarter, 0, 7), 696.578), "and its fifths are 696.6 cents");
    check (near (interval (quarter, 8, 15), 737.637), "and the wolf is on G# - Eb");
    check (near (interval (preset ("MEANTONE 1/6"), 0, 7), 698.371) && near (interval (preset ("MEANTONE 1/6"), 0, 4), 393.482), "Sixth-comma meantone");
    check (near (interval (preset ("PYTHAGOREAN"), 0, 7), fifth) && near (interval (preset ("PYTHAGOREAN"), 0, 4), 407.820), "Pythagorean");
    const auto& just = preset ("JUST");
    check (near (interval (just, 0, 4), third) && near (interval (just, 5, 9), third) && near (interval (just, 7, 11), third)
           && near (interval (just, 0, 7), fifth) && near (interval (just, 5, 12), fifth) && near (interval (just, 7, 14), fifth), "Just: the chords on C, F and G are pure");
    check (near (interval (preset ("HARMONICS"), 0, 10), 968.826) && near (interval (preset ("HARMONICS"), 0, 6), 551.318), "Harmonics: the 7th and the 11th overtone");

    // Published values, with the A in its place.
    const auto matches = [] (const char* name, const Cents& wanted)
    {
        const auto heard = onKey (preset (name), 0);
        auto ok = true;
        for (size_t i = 0; i < 12; ++i)
            ok = ok && near (heard[i], wanted[i], 0.11);
        check (ok, std::string (name) + " is as published");
    };
    matches ("VALLOTTI", { 5.9, 0, 2.0, 3.9, -2.0, 7.8, -2.0, 3.9, 2.0, 0, 5.9, -3.9 });
    matches ("YOUNG", { 5.9, -3.9, 2.0, 0, -2.0, 3.9, -5.9, 3.9, -2.0, 0, 2.0, -3.9 });

    auto ok = true;
    for (const auto& p : presets())
        for (int key = 0; key < 12; ++key)
        {
            const auto c = onKey (p.cents, key);
            ok = ok && near (c[9], 0);
            for (int i = 0; i < 12; ++i)
                ok = ok && std::abs (c[(size_t) i]) <= 100.0 && near (interval (c, key, key + i), interval (p.cents, 0, i));
        }
    check (ok, "On another home note all intervals move along, and the A stays");
}

static void testScala()
{
    std::string error;
    const auto text = writeScala ("Test", onKey (preset ("MEANTONE 1/4"), 2), 415.0);
    const auto back = readScala (text, error);
    auto ok = back && back->key == 0 && back->name == "Test";
    if (back)
        for (size_t i = 0; i < 12; ++i)
            ok = ok && near (onKey (back->cents, 0)[i], onKey (preset ("MEANTONE 1/4"), 2)[i], 0.001);
    check (ok, "A saved tuning is the same when it is loaded");
    check (text.find ("! @ABL REFERENCE_PITCH 4 9 415.00000\n") != std::string::npos, "The file for Live has the pitch of the A");

    const auto ratios = readScala ("! x.scl\n!\nJust\n 12\n!\n 16/15\r\n 9/8\n 6/5 minor third\n 5/4\n 4/3\n 45/32\n 3/2\n 8/5\n 5/3\n 9/5\n 15/8\n 2\n", error);
    ok = ratios.has_value() && ! ratios->key;
    if (ratios)
        for (size_t i = 0; i < 12; ++i)
            ok = ok && near (ratios->cents[i], preset ("JUST")[i]);
    check (ok, "Ratios, comments and Windows line ends are read");

    const auto refused = [&] (const std::string& t, const char* part) { error.clear(); return ! readScala (t, error) && error.find (part) != std::string::npos; };
    check (refused ("x\n7\n100.\n", "7 notes"), "A scale with 7 notes is refused");
    check (refused ("", "not a Scala") && refused ("hello\nworld\n", "not a Scala") && refused ("x\n12\n100.\nabc\n", "not a Scala")
           && refused ("x\n12\n100.\n", "not a Scala"), "Other files are refused");
    std::string wide = "x\n12\n";
    for (int i = 1; i <= 12; ++i)
        wide += std::to_string (i * 110) + ".0\n";
    check (refused (wide, "octave"), "A scale without octave is refused");
    check (refused ("x\n12\n10.\n20.\n30.\n40.\n50.\n60.\n70.\n80.\n90.\n100.\n110.\n2/1\n", "more than a semitone"), "Notes too far from their key are refused");
    std::mt19937 random (1);
    for (int i = 0; i < 20000; ++i)
    {
        auto broken = text;
        for (int n = 0; n < 5; ++n)
            broken[random() % broken.size()] = (char) (random() % 256);
        if (const auto scale = readScala (broken, error))
            for (const auto cents : scale->cents)
                if (! std::isfinite (cents))
                    ++failures;
    }
    check (true, "20000 damaged files do no harm");
}

//==============================================================================
static Settings settingsFor (Method method, const Cents& cents, double pitch = 440.0)
{
    Settings s { method, method == Method::chords ? 48 : 2, cents };
    for (auto& c : s.cents)
        c += 1200.0 * std::log2 (pitch / 440.0);
    return s;
}

struct Rig
{
    auto out() { return [this] (const std::uint8_t* d, int size) { listener.hear (d, size); log.emplace_back (d, d + size); }; }

    explicit Rig (Settings s) : settings (s) { set (s); }
    void set (const Settings& s) { settings = s; retuner.begin (s, out()); }
    void play (int a, int b, int c) { const std::uint8_t d[] { (std::uint8_t) a, (std::uint8_t) b, (std::uint8_t) c }; retuner.add (d, 3, out()); }

    // The furthest that any note is from its pitch, in cents.
    double error() const
    {
        auto worst = 0.0;
        for (const auto& n : listener.notes)
            worst = std::max (worst, std::abs (listener.pitchOf (n) - n.key - settings.cents[(size_t) (n.key % 12)] / 100.0) * 100.0);
        return worst;
    }

    Settings settings;
    Retuner retuner;
    Listener listener;
    std::vector<std::vector<std::uint8_t>> log;
};

static void testLine()
{
    const auto meantone = onKey (preset ("MEANTONE 1/4"), 0);
    Rig r (settingsFor (Method::oneLine, meantone));
    auto worst = 0.0;
    for (int key = 0; key < 128; ++key)
    {
        r.play (0x93, key, 80);
        worst = std::max (worst, r.error());
        r.play (0x83, key, 64);
    }
    check (worst < 0.02 && r.listener.notes.empty() && r.log.size() == 3 * 128, "One line: all 128 keys are in tune");
    check (r.log[0][0] == 0xe3 && r.log[1][0] == 0x93, "The bend goes out before the note, on the same channel");

    r.play (0x90, 60, 80);
    r.play (0x90, 64, 80);
    check (r.retuner.isChordInOneLine(), "A chord in one line is noticed");
    r.play (0x80, 64, 64);
    check (r.error() < 0.02 && ! r.retuner.isChordInOneLine(), "The note that is left gets its own pitch back");
    r.play (0xe0, 0, 96);          // the player bends up a semitone
    check (near (r.listener.pitchOf (r.listener.notes[0]), 60 + 1 + meantone[0] / 100, 0.001), "The pitch wheel still works, on top of the tuning");
    r.play (0xb0, 121, 0);
    check (r.error() < 0.02, "Reset all controllers does not reset the tuning");
    r.set (settingsFor (Method::oneLine, preset ("JUST"), 415.0));
    check (r.error() < 0.02, "A note that sounds follows a new tuning");
    r.play (0x90, 60, 90);
    check (r.listener.doubled == 0 && r.listener.notes.size() == 1, "A note that is struck again ends first");
    r.retuner.flush (r.out());
    check (r.listener.notes.empty() && r.listener.channels[0].bend == 0, "Bypass ends the notes and puts the bend back");
}

static void testChords()
{
    const auto just = onKey (preset ("JUST"), 7);
    Rig r (settingsFor (Method::chords, just));
    std::set<int> used;
    for (const auto key : { 43, 55, 59, 62, 67, 71, 74, 79 })
    {
        r.play (0x90, key, 80);
        used.insert (r.listener.notes.back().channel);
    }
    check (r.error() < 0.3 && r.listener.mpe && used.size() == 8 && ! used.contains (0), "Chords: every note its own channel, and all in tune");
    const auto lastPitches = [&] { std::vector<double> p; for (const auto& n : r.listener.notes) p.push_back (r.listener.pitchOf (n)); return p; };
    const auto before = lastPitches();
    r.play (0xe0, 0, 96);
    auto ok = true;
    for (size_t i = 0; i < before.size(); ++i)
        ok = ok && near (lastPitches()[i], before[i] + 1, 0.001);
    check (ok, "The pitch wheel bends the whole chord");
    r.play (0xe0, 0, 64);

    r.log.clear();
    r.play (0xb0, 64, 127);
    r.play (0xa0, 59, 33);
    check (r.log.size() == 2 && r.log[0][0] == 0xb0 && (r.log[1][0] & 0xf0) == 0xd0
           && (r.log[1][0] & 15) == r.listener.notes[2].channel && r.log[1][1] == 33, "Pedal goes to all notes, and pressure to its own");
    for (int key = 80; key < 100; ++key)
        r.play (0x90, key, 80);
    check (r.listener.notes.size() == 15 && r.error() < 0.3 && r.listener.stray == 0, "More than fifteen notes: the oldest makes room");
    r.set (settingsFor (Method::oneLine, just));
    auto bent = 0;
    for (const auto& c : r.listener.channels)
        bent += c.bend != 0;
    check (r.listener.notes.empty() && bent == 0 && ! r.listener.mpe, "Another method ends the notes and puts everything back");

    // A note that fades keeps its pitch as long as there are other channels.
    Rig tail (settingsFor (Method::chords, just));
    tail.play (0x90, 60, 80);
    const auto faded = tail.listener.notes[0];
    const auto pitch = tail.listener.pitchOf (faded);
    tail.play (0x80, 60, 64);
    for (int i = 0; i < 14; ++i)
    {
        tail.play (0x90, 61 + i % 11, 80);
        tail.play (0x80, 61 + i % 11, 64);
    }
    check (near (tail.listener.pitchOf (faded), pitch, 1e-9), "A note that fades is not bent by the next notes");
}

static void testRandomly()
{
    std::mt19937 random (42);
    auto worst = 0.0;
    auto ok = true;
    for (int piece = 0; piece < 600; ++piece)
    {
        const auto method = (Method) (piece % 3);
        const auto any = [&random] { return settingsFor (Method::oneLine, onKey (presets()[random() % numPresets].cents, (int) (random() % 12)), 415.0 + (int) (random() % 50)).cents; };
        Settings s { method, method == Method::chords ? 48 : 2, any() };
        Rig r (s);
        std::set<std::pair<int, int>> held;
        for (int i = 0; i < 400; ++i)
        {
            const auto channel = (int) (random() % 2), key = (int) (30 + random() % 24);
            const auto dice = random() % 20;
            if (dice < 9)       { r.play (0x90 | channel, key, 1 + (int) (random() % 127)); held.insert ({ channel, key }); }
            else if (dice < 18) { if (held.erase ({ channel, key }) > 0) r.play (random() % 2 ? 0x80 | channel : 0x90 | channel, key, 0); }
            else if (dice == 18 && method != Method::session) { s.cents = any(); r.set (s); }
            else if (dice == 19 && random() % 20 == 0) { r.play (0xb0 | channel, 123, 0); if (method == Method::session) for (const auto& [c, k] : held) r.play (0x80 | c, k, 0); held.clear(); }

            if (method == Method::chords)
            {
                worst = std::max (worst, r.error());
                ok = ok && r.listener.notes.size() <= held.size() && r.listener.notes.size() >= std::min<size_t> (held.size(), 1);
            }
            else
                ok = ok && r.listener.notes.size() == held.size();
            if (method == Method::oneLine && ! r.listener.notes.empty())
            {
                // The last note of each channel is in tune.
                for (int c = 0; c < 2; ++c)
                    for (auto n = r.listener.notes.rbegin(); n != r.listener.notes.rend(); ++n)
                        if (n->channel == c)
                        {
                            worst = std::max (worst, 100 * std::abs (r.listener.pitchOf (*n) - n->key - s.cents[(size_t) (n->key % 12)] / 100));
                            break;
                        }
            }
        }
        for (const auto& [c, k] : held)
            r.play (0x80 | c, k, 0);
        ok = ok && r.listener.notes.empty() && (method == Method::session || r.listener.doubled == 0);
    }
    check (ok, "600 random pieces: no note is lost and none keeps sounding");
    check (worst < 0.31, "and every note is in tune, within " + std::to_string (worst) + " cents");
}

int main()
{
    testTunings();
    testScala();
    testLine();
    testChords();
    testRandomly();
    std::printf ("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures != 0;
}
