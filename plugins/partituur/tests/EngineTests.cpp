// SPDX-License-Identifier: GPL-3.0-only
// Tests of the recorder and the notation. With a folder as argument it also writes the scores of the random test there,
// so that another program can check them.
#include "MusicXml.h"
#include <cstdio>
#include <fstream>
#include <random>
#include <set>

using namespace partituur;

static int failures = 0;
static void check (bool ok, const std::string& what, const std::string& heard = {})
{
    std::printf ("%s  %s%s\n", ok ? "ok  " : "FAIL", what.c_str(), ok || heard.empty() ? "" : ("   FOUND: " + heard).c_str());
    failures += ! ok;
}
static void expect (const std::string& what, const std::string& found, const std::string& expected)
{
    check (found == expected, what, found + "   EXPECTED: " + expected);
}

static Note note (double start, double length, int pitch, int source = 0, int velocity = 80)
{
    return { start, length, (std::uint8_t) source, (std::uint8_t) pitch, (std::uint8_t) velocity, 1 };
}

// One voice of a bar as text: "72:q" is a quarter, "h." a dotted half, "s" a sixteenth, "t" a
// thirty-second, "e3" an eighth of a triplet, "~" a tie, "'" a staccato dot and "-" a rest.
static std::string describe (const Score& score, size_t part, size_t bar, size_t staff = 0, size_t voice = 0)
{
    std::string text;
    for (const auto& e : score.parts[part].bars[bar].voices[staff][voice])
    {
        text += text.empty() ? "" : " ";
        for (const auto& h : e.heads)
            text += (&h == e.heads.data() ? "" : "+") + std::to_string (h.pitch);
        text += e.heads.empty() ? "-" : ":";
        text += e.wholeBar ? "bar" : std::array { "w", "h", "q", "e", "s", "t" }[(size_t) e.type];
        text += e.dots ? "." : "";
        text += e.tuplet ? "3" : "";
        text += e.staccato ? "'" : "";
        text += ! e.heads.empty() && e.heads.front().tiedOn ? "~" : "";
    }
    return text;
}

static Settings melody()
{
    Settings s;
    s.parts[0] = { 31, 1 };
    s.dynamics = false;
    s.key = 0;
    return s;
}

// Notes one after another, with these lengths. A negative length is a rest.
static Take line (const std::vector<double>& lengths, double gap = 0.0, int num = 4, int den = 4, double bpm = 100.0)
{
    Take t;
    t.meters.push_back ({ 0, num, den, 1 });
    t.tempos.push_back ({ 0, bpm, 1 });
    auto position = 0.0;
    auto pitch = 60;
    for (const auto l : lengths)
    {
        if (l > 0)
            t.notes.push_back (note (position, l * (1.0 - gap), pitch++));
        position += std::abs (l);
    }
    return t;
}

static std::string bars (const Take& t, const Settings& s, size_t part = 0)
{
    const auto score = Notator::write (t, s);
    std::string text;
    for (size_t b = 0; b < score.bars.size(); ++b)
        text += (b == 0 ? "" : " | ") + describe (score, part, b);
    return text;
}

static void testRhythm()
{
    const auto s = melody();
    const auto third = 1.0 / 3.0;
    expect ("Simple values", bars (line ({ 1, 0.5, 0.5, 0.25, 0.25, 0.5, 0.75, 0.25 }), s), "60:q 61:e 62:e 63:s 64:s 65:e 66:e. 67:s");
    expect ("Triplet of eighths", bars (line ({ third, third, third, 1, 2 }), s), "60:e3 61:e3 62:e3 63:q 64:h");
    expect ("Triplet of a quarter and an eighth", bars (line ({ 2 * third, third, 3 }), s), "60:q3 61:e3 62:q~ 62:h");
    expect ("Triplet of quarters", bars (line ({ 2 * third, 2 * third, 2 * third, 2 }), s), "60:q3 61:q3 62:q3 63:h");
    expect ("Off the beat", bars (line ({ 0.5, 1, 0.5, 1.5, 0.5 }), s), "60:e 61:q 62:e 63:q. 64:e");
    expect ("The middle of the bar stays visible", bars (line ({ 1.5, 1, 1.5 }), s), "60:q. 61:e~ 61:e 62:e~ 62:q");
    expect ("A half in the middle", bars (line ({ 1, 2, 1 }), s), "60:q 61:h 62:q");
    expect ("Over the barline", bars (line ({ 3, 2, 3 }), s), "60:h. 61:q~ | 61:q 62:q~ 62:h");
    expect ("Rests", bars (line ({ 1, -0.5, 0.5, -1, 1 }), s), "60:q -e 61:e -q 62:q");
    expect ("6/8", bars (line ({ 0.5, 0.5, 0.5, 1, 0.5, 1.5, 1.5, 3 }, 0, 6, 8), s), "60:e 61:e 62:e 63:q 64:e | 65:q. 66:q. | 67:h.");
    expect ("6/8: the second beat stays visible", bars (line ({ 1, 1, 1 }, 0, 6, 8), s), "60:q 61:e~ 61:e 62:q");
    expect ("3/4", bars (line ({ 1, 2, 0.5, 1, 1.5 }, 0, 3, 4), s), "60:q 61:h | 62:e 63:q 64:e~ 64:q");
    expect ("7/8 is 2 + 2 + 3", bars (line ({ 0.5, 0.5, 1, 1.5, 3.5 }, 0, 7, 8), s), "60:e 61:e 62:q 63:q. | 64:h~ 64:q.");
    expect ("5/4 is 3 + 2", bars (line ({ 1, 3, 1 }, 0, 5, 4), s), "60:q 61:h~ 61:q 62:q");
    expect ("2/2", bars (line ({ 1, 2, 1, 0.5, 0.5, 3 }, 0, 2, 2), s), "60:q 61:h 62:q | 63:e 64:e 65:q~ 65:h");

    expect ("Short gaps between notes disappear", bars (line ({ 1, 0.5, 0.5, 2 }, 0.2), s), "60:q 61:e 62:e 63:h");
    auto exact = s;
    exact.fewRests = false;
    expect ("or stay when asked", bars (line ({ 1, 0.5, 0.5, 2 }, 0.25), exact), "60:e. -s 61:e 62:e 63:q. -e");
    expect ("Very short notes get a dot", bars (line ({ 1, 1, 0.5, 0.5, 1 }, 0.6), s), "60:e -e 61:e -e 62:e' 63:e' 64:e -e");
    auto coarse = s;
    coarse.shortest = 8;
    expect ("Shortest note an eighth", bars (line ({ 0.6, 0.4, 1.1, 0.9, 1 }), coarse), "60:e 61:e 62:q 63:q 64:q");
    auto fine = s;
    fine.shortest = 32;
    expect ("Thirty-seconds", bars (line ({ 0.125, 0.125, 0.25, 0.5, 3 }), fine), "60:t 61:t 62:s 63:e 64:q~ 64:h");
    auto straight = s;
    straight.triplets = false;
    expect ("No triplets", bars (line ({ third, third, third, 3 }), straight), "60:s 61:e 62:s 63:q~ 63:h");
}

static void testBarsAndVoices()
{
    const auto s = melody();
    {
        Take t = line ({ 1, 1, 1, 1 });
        t.meters = { { 0, 4, 4, 1 }, { 8, 3, 4, 1 }, { 14, 4, 4, 1 } };
        for (auto& n : t.notes)
            n.start += 7;
        t.notes.push_back (note (14, 4, 80));
        const auto score = Notator::write (t, s);
        check (score.bars.size() == 4 && score.bars[0].number == 2 && score.bars[1].num == 3 && score.bars[3].num == 4,
               "The score starts at the first bar with a note, with its own number, and follows the meter");
    }
    {
        Take t = line ({ 1, 4 });
        t.meters = { { 1, 4, 4, 1 } };
        expect ("Upbeat", bars (t, s), "60:q | 61:w");
        check (Notator::write (t, s).bars[0].irregular, "is an irregular bar");
    }
    {
        Take t = line ({ 1, 1, 1, 1 });
        t.notes.push_back (note (0, 4, 48));
        const auto score = Notator::write (t, s);
        expect ("Held note under a melody", describe (score, 0, 0), "60:q 61:q 62:q 63:q");
        expect ("goes to the second voice", describe (score, 0, 0, 0, 1), "48:w");
    }
    {
        Take t;
        for (const auto p : { 60, 64, 67 })
            t.notes.push_back (note (0.001 * p - 0.06, 1.9 + 0.001 * p, p));
        expect ("Keys of a chord are not exactly together", bars (t, s), "60+64+67:h -h");
        t.notes.push_back (note (1.97, 1.0, 72));
        t.notes[0].length = 2.05;
        expect ("Legato: fingers overlap", bars (t, s), "60+64+67:h 72:q -q");
    }
    {
        Take t = line ({ 1, 1, 2 });
        t.notes.push_back (note (0.01, 1, 60));
        t.notes.push_back (note (0, 1, 12));
        expect ("Doubled notes and keyswitches are left out", bars (t, s), "60:q 61:q 62:h");
    }
    {
        auto piano = s;
        applyTemplate (piano, 4);
        Take t = line ({ 2, 2 });
        t.notes.push_back (note (0, 4, 40));
        const auto score = Notator::write (t, piano);
        check (describe (score, 0, 0, 0) == "60:h 61:h" && describe (score, 0, 0, 1) == "40:w", "Piano has two staves");
    }
    check (Notator::write ({}, s).bars.empty() && ! MusicXmlWriter::write (Notator::write ({}, s), "").empty(), "An empty take gives no bars");
}

static void testParts()
{
    // Divisi with all sections: a channel for each.
    auto s = makeDefaults();
    Take t;
    const std::array chord { 72, 67, 64, 60, 48 };
    for (int p = 0; p < 5; ++p)
        t.notes.push_back (note (0, 4, chord[(size_t) p], p));
    auto score = Notator::write (t, s);
    check (score.parts.size() == 5, "Five parts");
    auto right = true;
    for (size_t p = 0; p < 5; ++p)
        right = right && describe (score, p, 0) == std::to_string (chord[p]) + ":w";
    check (right, "Each channel is a part");

    // A copy for each part, all on channel 1.
    for (int p = 0; p < 5; ++p)
        t.notes[(size_t) p].source = (std::uint8_t) (16 + p);
    score = Notator::write (t, s);
    right = true;
    for (size_t p = 0; p < 5; ++p)
        right = right && describe (score, p, 0) == std::to_string (chord[p]) + ":w";
    check (right, "Each copy is a part");

    t.notes.push_back (note (0, 1, 60, 9));
    score = Notator::write (t, s);
    check (score.withoutPart == 1 && score.strayChannel == 10, "A channel without a part is reported");

    // The chord window of Divisi makes everything 30 ms late, which is a lot of a sixteenth at this speed.
    auto lateTake = line ({ 0.25, 0.25, 0.5, 0.25, 0.75, 1, 1 }, 0.1, 4, 4, 190.0);
    const auto expected = bars (lateTake, melody());
    for (auto& n : lateTake.notes)
        n.start += 0.030 * 190.0 / 60.0;
    expect ("The delay of Divisi is taken out", bars (lateTake, melody()), expected);
}

static void testSpelling()
{
    const auto name = [] (int pitch, int fifths)
    {
        const auto n = spell (pitch, fifths);
        return std::string (1, "CDEFGAB"[n.step]) + (n.alter > 0 ? std::string ((size_t) n.alter, '#') : std::string ((size_t) -n.alter, 'b')) + std::to_string (n.octave);
    };
    check (name (60, 0) == "C4" && name (70, 0) == "Bb4" && name (66, 0) == "F#4", "Names in C");
    check (name (66, -4) == "Gb4" && name (71, -6) == "Cb5" && name (60, 7) == "B#3", "Names in other keys, with the right octave", name (71, -6) + name (60, 7));
    auto right = true;
    for (int key = -7; key <= 7; ++key)
        for (int p = 0; p < 128; ++p)
        {
            const auto n = spell (p, key);
            right = right && 12 * (n.octave + 1) + std::array { 0, 2, 4, 5, 7, 9, 11 }[(size_t) n.step] + n.alter == p && std::abs (n.alter) <= 2;
        }
    check (right, "Every name is the right pitch");

    for (int i = 1; i < numInstruments; ++i)
        for (int key = -7; key <= 7; ++key)
        {
            const auto& instrument = instruments[(size_t) i];
            const auto t = transpositionOf (instrument, key);
            const auto written = spell (60 - t.chromatic, t.fifths), sounding = spell (60, key);
            // The name of the note has to move by the same number of steps.
            right = right && std::abs (t.fifths) <= 7 && (written.step + 7 * written.octave) + t.diatonic == sounding.step + 7 * sounding.octave;
        }
    check (right, "Transposing instruments");

    const auto keyOf = [] (std::initializer_list<int> scale, int tonic)
    {
        auto s = melody();
        s.key = Settings::autoKey;
        Take t;
        auto position = 0.0;
        for (const auto p : scale) { t.notes.push_back (note (position, 1, tonic + p)); position += 1; }
        t.notes.push_back (note (position, 4, tonic));
        return Notator::write (t, s).fifths;
    };
    check (keyOf ({ 0, 2, 4, 5, 7, 9, 11, 7, 4 }, 62) == 2, "Finds D major");
    check (keyOf ({ 0, 2, 3, 5, 7, 8, 11, 7, 3 }, 60) == -3, "Finds C minor");
}

static void testRecorder()
{
    using T = Event::Type;
    const auto s = melody();
    Take take;
    Recorder r;
    const auto send = [&] (T type, double position, int pitch = 0, int part = -1) { r.handle ({ type, 0, (std::uint8_t) pitch, 80, (std::int8_t) part, position, 100.0 }, take); };
    const auto play = [&] (double position, double length, int pitch) { send (T::noteOn, position, pitch); send (T::noteOff, position + length, pitch); };
    const auto text = [&] { return bars (take, s); };

    send (T::noteOn, 0, 50);
    send (T::noteOff, 1, 50);
    check (take.notes.empty(), "Nothing is written while the song stands still");
    send (T::start, 0);
    play (0, 2, 60);
    play (2, 2, 62);
    play (4, 4, 64);
    send (T::stop, 8);
    expect ("Recording", text(), "60:h 62:h | 64:w");
    send (T::start, 0);
    send (T::position, 8);
    send (T::stop, 8);
    expect ("Listening back keeps it", text(), "60:h 62:h | 64:w");
    send (T::start, 2);
    play (2, 2, 70);
    send (T::stop, 4);
    expect ("Playing again replaces only that passage", text(), "60:h 70:h | 64:w");
    send (T::start, 0);
    send (T::position, 1);
    play (2, 2, 71);
    send (T::stop, 4);
    expect ("also what came before the first new note", text(), "-h 71:h | 64:w");
    send (T::start, 4);
    send (T::noteOn, 4, 72);
    send (T::start, 4);
    expect ("A loop ends held notes", std::to_string (r.getNumHeld()), "0");
    send (T::stop, 5);

    // Logic plays the first note of a song a little before bar 1, and not at the same place each time.
    take = {};
    for (const auto early : { -0.024, -0.0179, -0.017899, -0.024 })
    {
        send (T::start, early);
        play (early, 0.9, 60);
        play (1, 0.9, 62);
        send (T::stop, 4);
    }
    check (take.notes.size() == 2, "A first note just before bar 1 is replaced as well");
    send (T::start, 0.01);
    send (T::position, 0.5);
    play (1, 0.9, 65);
    send (T::stop, 4);
    check (take.notes.size() == 2, "but it stays when nothing new is played there");

    // A second copy writes its own part and leaves the others alone.
    Recorder other;
    const auto before = take.notes.size();
    other.handle ({ T::start, 0, 0, 0, 3, 0, 0 }, take);
    other.handle ({ T::noteOn, 0, 40, 80, 3, 0, 0 }, take);
    other.handle ({ T::stop, 0, 0, 0, 3, 8, 0 }, take);
    check (take.notes.size() == before + 1, "A copy only replaces its own part");

    Take m;
    Recorder rm;
    const auto mark = [&] (T type, double position, int num, int den, double bpm = 0) { rm.handle ({ type, 0, (std::uint8_t) num, (std::uint8_t) den, -1, position, bpm }, m); };
    mark (T::start, 0, 0, 0);
    mark (T::meter, 0, 4, 4);
    mark (T::meter, 8, 3, 4);
    mark (T::meter, 14, 4, 4);
    mark (T::stop, 18, 0, 0);
    mark (T::start, 8, 0, 0);
    mark (T::meter, 8, 3, 4);
    mark (T::stop, 11, 0, 0);
    check (m.meters.size() == 3, "The bars stay when you play from the middle");
    mark (T::start, 0, 0, 0);
    mark (T::meter, 0, 4, 4);
    mark (T::position, 20, 0, 0);
    mark (T::stop, 20, 0, 0);
    check (m.meters.size() == 1, "Changed bars replace the old ones");
}

// What a score sounds like: start, end and pitch, with ties joined.
using Sounds = std::multiset<std::tuple<int, int, int>>;
static Sounds soundsOf (const Score& score, size_t part, bool& valid)
{
    Sounds sounds;
    for (size_t staff = 0; staff < 2; ++staff)
        for (size_t voice = 0; voice < 2; ++voice)
        {
            std::map<int, std::pair<int, int>> open;        // pitch: start, end
            for (size_t b = 0; b < score.bars.size(); ++b)
            {
                auto position = 0;
                const auto& elements = score.parts[part].bars[b].voices[staff][voice];
                for (const auto& e : elements)
                {
                    auto value = (96 >> e.type) * (e.dots ? 3 : 2) / 2;
                    if (e.tuplet)
                        value = value * 2 / 3;
                    valid = valid && e.start == position && (e.wholeBar || value == e.length);
                    position += e.length;
                    for (const auto& h : e.heads)
                    {
                        const auto start = score.bars[b].start + e.start, end = start + e.length;
                        if (h.tiedBack)
                        {
                            valid = valid && open.contains (h.pitch) && open[h.pitch].second == start;
                            open[h.pitch].second = end;
                        }
                        else
                        {
                            valid = valid && ! open.contains (h.pitch);
                            open[h.pitch] = { start, end };
                        }
                        if (! h.tiedOn)
                        {
                            sounds.insert ({ open[h.pitch].first, open[h.pitch].second, h.pitch });
                            open.erase (h.pitch);
                        }
                    }
                }
                valid = valid && (elements.empty() || position == score.bars[b].length);
            }
            valid = valid && open.empty();
        }
    return sounds;
}

static void testRandom (const std::string& folder)
{
    std::mt19937 random (22);
    const auto pick = [&] (int low, int high) { return std::uniform_int_distribution<int> (low, high) (random); };
    const std::array<std::pair<int, int>, 11> meters {{ { 4, 4 }, { 3, 4 }, { 2, 4 }, { 5, 4 }, { 6, 8 }, { 9, 8 }, { 12, 8 }, { 7, 8 }, { 5, 8 }, { 2, 2 }, { 7, 4 } }};
    auto valid = true, same = true, sameOnsets = true, closed = true;
    auto humanTotal = 0, humanRight = 0;
    for (int round = 0; round < 1500; ++round)
    {
        // A line on the grid has to come back exactly, whatever the meter is.
        auto s = melody();
        s.fewRests = false;
        s.shortest = pick (0, 1) ? 16 : 32;
        const auto [num, den] = meters[(size_t) pick (0, (int) meters.size() - 1)];
        std::vector<double> lengths;
        const auto unit = s.shortest == 16 ? 0.25 : 0.125;
        for (int i = 0; i < 30; ++i)
            lengths.push_back ((pick (0, 5) == 0 ? -1 : 1) * unit * pick (1, 12));
        lengths.push_back (1);
        auto take = line (lengths, 0, num, den);
        auto score = Notator::write (take, s);
        Sounds expected;
        for (const auto& n : take.notes)
            expected.insert ({ (int) std::lround (n.start * 24), (int) std::lround ((n.start + n.length) * 24), n.pitch });
        same = same && soundsOf (score, 0, valid) == expected;

        // The same with human timing: how many starts are right?
        if (s.shortest == 16)
        {
            std::normal_distribution<double> error (0.0, 0.010 * 100.0 / 60.0);      // 10 ms
            for (auto& n : take.notes)
            {
                n.start = std::max (0.0, n.start + error (random));
                n.length *= 0.9;
            }
            s.fewRests = true;
            const auto human = soundsOf (Notator::write (take, s), 0, valid);
            std::set<std::pair<int, int>> starts;
            for (const auto& [start, end, pitch] : human)
                starts.insert ({ start, pitch });
            for (const auto& [start, end, pitch] : expected)
            {
                ++humanTotal;
                humanRight += starts.contains ({ start, pitch });
            }
        }

        // Anything at all, over all parts: the bars have to add up, and no note may get lost.
        Settings any = makeDefaults();
        applyTemplate (any, pick (0, 4));
        any.shortest = std::array { 8, 16, 32 }[(size_t) pick (0, 2)];
        any.triplets = pick (0, 1) != 0;
        any.fewRests = pick (0, 1) != 0;
        any.key = pick (0, 1) ? Settings::autoKey : pick (-7, 7);
        any.ignoreBelow = 0;
        Take wild;
        wild.tempos = { { 0, (double) pick (40, 240), 1 } };
        auto bar = 0.0;
        for (int i = 0; i < pick (1, 4); ++i)
        {
            const auto [n, d] = meters[(size_t) pick (0, (int) meters.size() - 1)];
            wild.meters.push_back ({ bar + pick (0, 3) * 0.25, n, d, 1 });
            bar += barLength (n, d) * pick (1, 5) + 1;
        }
        std::uniform_real_distribution<double> where (0.0, 24.0), shape (0.0, 1.0);
        std::vector<int> numbers (16);
        for (int i = 0; i < pick (1, 120); ++i)
        {
            const auto source = pick (0, 1) ? pick (0, 15) : 0;
            wild.notes.push_back (note (where (random), 6.0 * std::pow (shape (random), 3.0), pick (12, 127), source, pick (1, 127)));
        }
        score = Notator::write (wild, any);
        size_t count = 0;
        for (size_t p = 0; p < score.parts.size(); ++p)
            count += soundsOf (score, p, valid).size();
        sameOnsets = sameOnsets && (int) count == score.notes;
        closed = closed && score.notes + score.withoutPart <= (int) wild.notes.size();
        if (! folder.empty() && round < 60)
        {
            std::ofstream (folder + "/line" + std::to_string (round) + ".musicxml") << MusicXmlWriter::write (Notator::write (line (lengths, 0, num, den), melody()), "Line");
            std::ofstream (folder + "/wild" + std::to_string (round) + ".musicxml") << MusicXmlWriter::write (score, "Wild & <free>");
        }
    }
    check (same, "Random lines on the grid come back exactly");
    check (valid, "Every bar adds up, and every tie arrives");
    check (sameOnsets && closed, "Every note is in the score once");
    const auto percent = 100.0 * humanRight / humanTotal;
    check (percent > 97.0, "Human timing (10 ms, 100 bpm): " + std::to_string (percent) + "% of the notes start in the right place");
}

int main (int argc, char* argv[])
{
    testRhythm();
    testBarsAndVoices();
    testParts();
    testSpelling();
    testRecorder();
    testRandom (argc > 1 ? argv[1] : "");
    std::printf ("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures != 0;
}
