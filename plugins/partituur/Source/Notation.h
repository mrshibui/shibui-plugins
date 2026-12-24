// SPDX-License-Identifier: GPL-3.0-only
// Turns a take into notation: bars, voices, note values, ties, triplets, spelling. No JUCE in here.
#pragma once

#include "Take.h"
#include <array>
#include <limits>
#include <map>
#include <numeric>
#include <string>
#include <tuple>
#include <utility>

namespace partituur
{

inline constexpr int quarter = 24;      // ticks: a thirty-second is 3, a note of a triplet of eighths is 8

struct Bar
{
    int start = 0, length = 0;          // in ticks
    int num = 4, den = 4, number = 1;
    bool irregular = false;             // shorter than its time signature
    double bpm = 120;
};

struct Head { int pitch = 0; bool tiedBack = false, tiedOn = false; };     // sounding pitch

struct Element                          // a note, chord or rest
{
    int start = 0, length = 0;          // in ticks, from the start of the bar
    int type = 0, dots = 0;             // 0 = whole, 1 = half ... 5 = thirty-second
    bool wholeBar = false, staccato = false;
    int tuplet = 0;                     // 0, or the type of the notes that are three in the time of two
    bool tupletStart = false, tupletStop = false;
    std::array<char, 3> beams { ' ', ' ', ' ' };        // b(egin), c(ontinue), e(nd), f(orward) or k (back) hook
    std::vector<Head> heads;            // empty = rest
};

struct PartBar
{
    std::array<std::array<std::vector<Element>, 2>, 2> voices;      // [staff][voice]
    const char* dynamic = nullptr;
};

struct ScorePart
{
    int part = 0, instrument = 0;
    std::vector<PartBar> bars;
};

struct Score
{
    int fifths = 0;
    std::vector<Bar> bars;
    std::vector<ScorePart> parts;
    int notes = 0;                      // in the score
    int withoutPart = 0, tooEarly = 0;  // left out: no part listens to the channel, or before the start of the song
    int strayChannel = 0;               // a channel without a part, 1 to 16
};

//==============================================================================
struct Spelling { int step = 0, alter = 0, octave = 4; };     // step: 0 = C ... 6 = B

// Chooses the name that is nearest to the key on the circle of fifths. C is 0, G is 1, F is -1.
inline Spelling spell (int pitch, int fifths)
{
    const auto pc = ((pitch % 12) + 12) % 12;
    auto line = (pc * 7) % 12;                      // one of the names of this key on the piano
    while (line < fifths - 3) line += 12;
    while (line > fifths + 8) line -= 12;
    const auto letter = ((line + 1) % 7 + 7) % 7;   // F C G D A E B
    Spelling s;
    s.step = std::array { 3, 0, 4, 1, 5, 2, 6 }[(size_t) letter];
    s.alter = (line + 1 - letter) / 7;
    s.octave = (pitch - s.alter - std::array { 0, 2, 4, 5, 7, 9, 11 }[(size_t) s.step]) / 12 - 1;
    return s;
}

struct Transposition { int fifths, chromatic, diatonic; };    // key as written, and from written to sounding

inline Transposition transpositionOf (const Instrument& i, int fifths)
{
    Transposition t { fifths, i.chromatic, i.diatonic };
    if (i.chromatic != 0)
        t.fifths += i.chromatic == -7 ? 1 : 2;      // in F, in B flat
    if (t.fifths > 7)
    {
        t.fifths -= 12;                             // flats instead of more than seven sharps
        --t.diatonic;
    }
    return t;
}

//==============================================================================
class Notator
{
public:
    static Score write (const Take& take, const Settings& settings)
    {
        Notator n { take, settings };
        n.run();
        return std::move (n.score);
    }

private:
    Notator (const Take& t, const Settings& s) : take (t), settings (s) {}

    struct Tone
    {
        double start, end;              // in ticks
        double played;                  // length before it was adjusted
        int pitch, velocity, staff = 0, voice = 0;
        int from = 0, to = 0;           // in the score
        bool staccato = false;
    };

    struct Unit { int start, length, step = 0; bool triplet = false; };     // mostly a beat

    const Take& take;
    const Settings& settings;
    Score score;

    //==============================================================================
    void run()
    {
        std::array<std::vector<Tone>, numParts> parts;
        std::array<std::vector<Unit>, numParts> grids;
        std::array<std::vector<const Note*>, 32> sources;
        for (const auto& note : take.notes)
        {
            const auto part = partOf (settings, note.source);
            if (note.pitch < std::max (12, settings.ignoreBelow))       // MusicXML starts at C0
                continue;
            if (part < 0 || settings.parts[(size_t) part].instrument == 0)
            {
                ++score.withoutPart;
                score.strayChannel = note.source < 16 ? note.source + 1 : 0;
                continue;
            }
            sources[note.source & 31].push_back (&note);
        }

        // Everything from one source can be a little late, for example by the chord window of Divisi.
        for (size_t s = 0; s < sources.size(); ++s)
        {
            if (sources[s].empty())
                continue;
            const auto late = findDelay (sources[s]);
            const auto part = (size_t) partOf (settings, (int) s);
            for (const auto* note : sources[s])
            {
                const auto shift = late * 0.001 * take.tempoAt (note->start) / 60.0;
                const auto start = (note->start - shift) * quarter;
                // While a key is held, its length is not known yet.
                const auto length = note->length > 0.0 ? note->length * quarter : (double) quarter;
                if (start < -1.5)
                    ++score.tooEarly;
                else
                    parts[part].push_back ({ std::max (0.0, start), start + std::max (0.05, length), 0.0, note->pitch, note->velocity });
            }
        }

        auto end = 0.0;
        for (const auto& tones : parts)
            for (const auto& t : tones)
                end = std::max (end, t.end);
        makeBars ((int) std::ceil (end) + quarter);
        makeUnits();

        auto firstTick = std::numeric_limits<int>::max(), lastTick = 0;
        for (auto& tones : parts)
        {
            if (tones.empty())
                continue;
            const auto instrument = settings.parts[(size_t) (&tones - parts.data())].instrument;
            grids[(size_t) (&tones - parts.data())] = placeOnGrid (tones, instruments[(size_t) instrument].staves);
            for (const auto& t : tones)
            {
                firstTick = std::min (firstTick, t.from);
                lastTick = std::max (lastTick, t.to);
            }
        }

        std::erase_if (score.bars, [&] (const Bar& b) { return b.start + b.length <= firstTick || b.start >= lastTick; });
        score.fifths = settings.key == Settings::autoKey ? findKey (parts) : settings.key;

        for (int p = 0; p < numParts; ++p)
        {
            const auto instrument = settings.parts[(size_t) p].instrument;
            if (instrument != 0)
                writePart (p, instrument, parts[(size_t) p], grids[(size_t) p]);
        }
    }

    //==============================================================================
    // The delay in milliseconds that brings most notes on the grid.
    double findDelay (const std::vector<const Note*>& notes) const
    {
        if (notes.size() < 6)
            return 0.0;
        const auto steps = settings.shortest == 32 ? 8.0 : 4.0;     // in a quarter
        std::vector<std::pair<double, double>> places;      // in steps, and steps per millisecond
        auto fastest = 1.0;
        for (const auto* n : notes)
        {
            const auto bpm = take.tempoAt (n->start);
            places.push_back ({ n->start * steps, steps * bpm / 60000.0 });
            fastest = std::max (fastest, bpm);
        }
        const auto cost = [&] (double ms)
        {
            auto sum = 0.0;
            for (const auto& [place, speed] : places)
            {
                const auto x = place - ms * speed;
                const auto d = x - std::round (x);
                sum += std::min (d * d, 0.09);
            }
            return sum / (double) places.size();
        };
        const auto limit = std::min (60.0, 0.4 * 60000.0 / (steps * fastest));     // well under half a step
        const auto none = cost (0.0);
        auto best = 0.0, lowest = none;
        for (auto ms = 1.0; ms <= limit; ms += 1.0)
            for (const auto x : { ms, -ms })
                if (const auto c = cost (x); c < lowest - 1.0e-9)
                {
                    lowest = c;
                    best = x;
                }
        return lowest < 0.6 * none ? best : 0.0;
    }

    //==============================================================================
    void makeBars (int end)
    {
        const auto toTicks = [] (double position) { return (int) std::lround (position * 4.0) * (quarter / 4); };
        auto meters = take.meters;
        if (meters.empty())
            meters.push_back ({});
        std::erase_if (meters, [] (const Meter& m) { return m.den > 16 || barLength (m.num, m.den) < 0.25; });
        if (meters.empty())
            meters.push_back ({});

        auto tick = 0, number = 1;
        const auto add = [&] (const Meter& m, int length)
        {
            const auto full = toTicks (barLength (m.num, m.den));
            score.bars.push_back ({ tick, length, m.num, m.den, number++, length != full, take.tempoAt (tick / (double) quarter) });
            tick += length;
        };

        // Bars before the first known barline follow the same pattern.
        const auto& first = meters.front();
        const auto firstStart = toTicks (first.start), firstLength = toTicks (barLength (first.num, first.den));
        if (const auto rest = firstStart % firstLength; firstStart > 0 && rest > 0)
            add (first, rest);

        for (size_t i = 0; tick < end;)
        {
            while (i + 1 < meters.size() && toTicks (meters[i + 1].start) <= tick)
                ++i;
            const auto length = toTicks (barLength (meters[i].num, meters[i].den));
            const auto next = i + 1 < meters.size() ? toTicks (meters[i + 1].start) : std::numeric_limits<int>::max();
            add (meters[i], std::min (length, next - tick));
        }
    }

    // Compound: 6/8, 9/8, 12/8, 3/8. A beat is then three notes.
    static bool isCompound (const Bar& b) { return b.den >= 8 && b.num % 3 == 0; }

    static std::vector<int> beatsOf (const Bar& bar)
    {
        std::vector<int> beats;
        const auto note = 4 * quarter / bar.den;
        const auto group = isCompound (bar) ? 3 * note : (bar.den < 8 ? note : (bar.den == 8 ? 2 : 4) * note);
        auto left = bar.length;
        for (; left >= group; left -= group)
            beats.push_back (group);
        if (left > 0)
        {
            if (beats.empty() || bar.den < 8 || bar.irregular)
                beats.push_back (left);
            else
                beats.back() += left;       // 7/8 is 2 + 2 + 3
        }
        return beats;
    }

    std::vector<Unit> units;

    void makeUnits()
    {
        for (const auto& bar : score.bars)
        {
            auto tick = bar.start;
            for (const auto beat : beatsOf (bar))
                for (auto left = beat; left > 0;)
                {
                    const auto length = bar.den <= 4 ? std::min (left, quarter) : left;
                    units.push_back ({ tick, length });
                    tick += length;
                    left -= length;
                }
        }
    }

    size_t unitAt (const std::vector<Unit>& u, double tick) const
    {
        const auto next = std::upper_bound (u.begin(), u.end(), tick, [] (double t, const Unit& x) { return t < x.start; });
        return next == u.begin() ? 0 : (size_t) (next - u.begin()) - 1;
    }

    int finest() const { return 4 * quarter / settings.shortest; }

    //==============================================================================
    // Fills in where the notes start and end in the score. Returns how each beat was divided.
    std::vector<Unit> placeOnGrid (std::vector<Tone>& tones, int staves)
    {
        std::sort (tones.begin(), tones.end(), [] (const Tone& a, const Tone& b) { return std::tie (a.start, a.pitch) < std::tie (b.start, b.pitch); });

        // Notes that start almost together are one chord.
        struct Group { size_t first, end; double time; int tick = 0; };
        std::vector<Group> groups;
        for (size_t i = 0; i < tones.size();)
        {
            const auto window = std::min (0.4 * finest(), 0.035 * take.tempoAt (tones[i].start / quarter) / 60.0 * quarter);
            auto j = i + 1;
            auto sum = tones[i].start;
            for (; j < tones.size() && tones[j].start - tones[i].start <= window; ++j)
                sum += tones[j].start;
            groups.push_back ({ i, j, sum / (double) (j - i) });
            i = j;
        }

        // Find for every beat the coarsest division that fits what was played.
        auto grid = units;
        std::vector<std::vector<double>> onsets (grid.size());
        for (const auto& g : groups)
        {
            const auto u = unitAt (grid, g.time);
            onsets[u].push_back (g.time - grid[u].start);
        }
        std::vector<double> gain (grid.size(), 0.0);        // how much better triplets fit
        for (size_t u = 0; u < grid.size(); ++u)
        {
            const auto length = grid[u].length;
            const auto fit = [&] (int step, double penalty)
            {
                auto cost = penalty, last = -1.0;
                for (const auto t : onsets[u])
                {
                    const auto slot = std::min ((double) length, std::round (t / step) * step);
                    cost += (t - slot) * (t - slot) + (slot <= last ? 30.0 : 0.0);
                    last = slot;
                }
                return cost;
            };
            auto straight = fit (length, 0.0);
            grid[u].step = length;
            for (const auto& [step, penalty] : { std::pair { 12, 1.0 }, { 6, 4.0 }, { 3, 5.0 } })
                if (step >= finest() && step < length && length % step == 0)
                    if (const auto c = fit (step, penalty); c < straight)
                    {
                        straight = c;
                        grid[u].step = step;
                    }
            if (! settings.triplets || length != quarter || onsets[u].empty())
                continue;
            auto triplet = fit (8, 5.5);
            auto step = 8;
            if (finest() <= 6)
                if (const auto c = fit (4, 8.0); c < triplet)
                {
                    triplet = c;
                    step = 4;
                }
            gain[u] = straight - triplet;
            // One note is little to go on. It can still belong to a triplet of quarters, see below.
            const auto inside = std::count_if (onsets[u].begin(), onsets[u].end(), [] (double t) { return t > 2.0 && t < 22.0; });
            if (gain[u] > 0.0 && (inside > 1 || onsets[u].size() > 1 || gain[u] > 1.0))
            {
                grid[u].step = step;
                grid[u].triplet = true;
            }
        }
        // A beat that fits both ways follows its neighbour.
        for (size_t u = 0; u + 1 < grid.size(); ++u)
        {
            const auto follow = [&] (Unit& to, const Unit& from, double g, const std::vector<double>& in)
            {
                if (from.triplet && ! to.triplet && to.length == quarter && g > -5.0
                    && std::any_of (in.begin(), in.end(), [] (double t) { return t > 2.0 && t < 22.0 && std::abs (t - 12.0) > 2.0; }))
                {
                    to.triplet = true;
                    to.step = 8;
                }
            };
            follow (grid[u], grid[u + 1], gain[u], onsets[u]);
            follow (grid[u + 1], grid[u], gain[u + 1], onsets[u + 1]);
        }

        for (auto& g : groups)
        {
            const auto& u = grid[unitAt (grid, g.time)];
            g.tick = u.start + std::min (u.length, (int) std::round ((g.time - u.start) / u.step) * u.step);
            for (auto i = g.first; i < g.end; ++i)
            {
                tones[i].from = g.tick;
                tones[i].played = tones[i].end - tones[i].start;
                tones[i].staff = staves == 2 && tones[i].pitch < 60 ? 1 : 0;
            }
        }
        const auto endStep = [&] (const Unit& u) { return u.triplet ? std::min (u.step, 8) : settings.fewRests ? std::max (finest(), std::min (u.step, 6)) : finest(); };
        const auto small = [&] (int tick) { return std::max (grid[unitAt (grid, tick)].triplet ? 8 : 6, finest()); };

        for (auto& t : tones)
        {
            const auto& u = grid[unitAt (grid, t.end)];
            // Let go in a beat where nothing starts: an eighth is exact enough.
            const auto step = settings.fewRests && u.start > t.from && onsets[unitAt (grid, t.end)].empty() ? std::max (12, finest()) : endStep (u);
            t.to = u.start + std::min (u.length, (int) std::round ((t.end - u.start) / step) * step);
            const auto& own = grid[unitAt (grid, t.from)];
            t.to = std::max (t.to, std::min (own.start + own.length, t.from + endStep (own)));
        }

        for (int staff = 0; staff < staves; ++staff)
        {
            std::map<int, std::vector<Tone*>> chords;
            for (auto& t : tones)
                if (t.staff == staff)
                    chords[t.from].push_back (&t);

            for (auto c = chords.begin(); c != chords.end(); ++c)
            {
                const auto start = c->first;
                const auto next = std::next (c) == chords.end() ? std::numeric_limits<int>::max() : std::next (c)->first;
                auto longest = 0;
                for (const auto* t : c->second)
                    longest = std::max (longest, t->to);
                for (auto* t : c->second)
                {
                    if (longest - t->to <= small (start))
                        t->to = longest;                // the keys of a chord never go up at exactly the same time
                    if (settings.fewRests && t->to < next)
                    {
                        const auto& u = grid[unitAt (grid, t->to)];
                        const auto limit = std::min (next, t->to == u.start ? t->to : u.start + u.length);
                        const auto gap = limit - t->end;        // as played
                        if (limit - t->to <= small (t->to) || (gap <= 0.5 * quarter && gap < 0.24 * (limit - start)))
                            t->to = limit;
                    }
                    if (t->to > next && t->to - next <= small (next) && t->to - next <= (next - start) / 2 + 1)
                        t->to = next;                   // legato: fingers overlap
                }
            }
            // The same key can't be down twice.
            std::array<Tone*, 128> before {};
            for (auto& [tick, chord] : chords)
                for (auto* t : chord)
                {
                    auto*& old = before[(size_t) t->pitch & 127];
                    if (old != nullptr && old->from == t->from)
                    {
                        old->to = std::max (old->to, t->to);
                        t->to = t->from;                // twice the same note
                        continue;
                    }
                    if (old != nullptr)
                        old->to = std::min (old->to, t->from);
                    old = t;
                }
        }
        std::erase_if (tones, [] (const Tone& t) { return t.to <= t.from; });
        for (auto& t : tones)
        {
            const auto written = t.to - t.from;
            t.staccato = t.played < 0.5 * written && written >= 8 && written <= quarter;
        }
        for (int staff = 0; staff < staves; ++staff)
            assignVoices (tones, staff);
        score.notes += (int) tones.size();
        return grid;
    }

    // One voice, unless notes of different lengths sound together: then the lower ones go to a second voice.
    static void assignVoices (std::vector<Tone>& tones, int staff)
    {
        auto longest = 0;
        for (const auto& t : tones)
            longest = std::max (longest, t.to - t.from);
        for (auto& t : tones)
        {
            if (t.staff != staff)
                continue;
            // The notes are sorted by start.
            auto i = std::lower_bound (tones.begin(), tones.end(), t.from - longest, [] (const Tone& x, int from) { return x.from < from; });
            for (; i != tones.end() && i->from < t.to; ++i)
            {
                const auto& other = *i;
                if (other.staff == staff && other.to > t.from && (other.from != t.from || other.to != t.to) && other.pitch > t.pitch)
                {
                    t.voice = 1;
                    break;
                }
            }
        }
    }

    //==============================================================================
    static int findKey (const std::array<std::vector<Tone>, numParts>& parts)
    {
        std::array<double, 12> weight {};
        for (const auto& tones : parts)
            for (const auto& t : tones)
                weight[(size_t) t.pitch % 12] += std::min (t.to - t.from, 4 * quarter);

        // How well each step fits a key, from listening tests by Krumhansl and Kessler.
        static constexpr std::array major { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        static constexpr std::array minor { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        const auto mean = std::accumulate (weight.begin(), weight.end(), 0.0) / 12.0;
        auto best = 0.0;
        auto fifths = 0;
        for (const auto isMinor : { false, true })
            for (int tonic = 0; tonic < 12; ++tonic)
            {
                const auto& profile = isMinor ? minor : major;
                const auto profileMean = std::accumulate (profile.begin(), profile.end(), 0.0) / 12.0;
                auto sum = 0.0, size = 0.0;
                for (int i = 0; i < 12; ++i)
                {
                    const auto p = profile[(size_t) i] - profileMean;
                    sum += (weight[(size_t) (tonic + i) % 12] - mean) * p;
                    size += p * p;
                }
                const auto fit = sum / std::sqrt (size);
                if (fit > best * (1.0 + 1.0e-9))
                {
                    best = fit;
                    fifths = ((isMinor ? tonic + 3 : tonic) * 7) % 12;
                    if (fifths > 6)
                        fifths -= 12;
                }
            }
        return fifths;
    }

    //==============================================================================
    void writePart (int part, int instrument, const std::vector<Tone>& tones, const std::vector<Unit>& grid)
    {
        ScorePart result { part, instrument, std::vector<PartBar> (score.bars.size()) };
        const auto staves = instruments[(size_t) instrument].staves;
        for (int staff = 0; staff < staves; ++staff)
            for (int voice = 0; voice < 2; ++voice)
            {
                std::vector<const Tone*> mine;
                for (const auto& t : tones)
                    if (t.staff == staff && t.voice == voice)
                        mine.push_back (&t);
                size_t first = 0;
                for (size_t b = 0; b < score.bars.size(); ++b)
                {
                    const auto& bar = score.bars[b];
                    std::vector<const Tone*> inBar;
                    for (auto i = first; i < mine.size() && mine[i]->from < bar.start + bar.length; ++i)
                        if (mine[i]->to > bar.start)
                            inBar.push_back (mine[i]);
                    while (first < mine.size() && mine[first]->to <= bar.start)
                        ++first;
                    if (voice == 0 || ! inBar.empty())
                        result.bars[b].voices[(size_t) staff][(size_t) voice] = writeVoice (bar, inBar, grid);
                }
            }
        if (settings.dynamics)
            addDynamics (result, tones);
        score.parts.push_back (std::move (result));
    }

    //==============================================================================
    // How strong a place in the bar is. A note should not hide a place that is stronger than where it starts.
    struct Pulse
    {
        explicit Pulse (const Bar& bar) : beats (beatsOf (bar)), length (bar.length), compound (isCompound (bar)) {}

        int at (int tick) const
        {
            if (tick == 0 || tick == length)
                return 6;
            auto start = 0;
            const auto middle = beats.size() < 4 ? 0 : (beats.size() + 1) / 2;
            for (size_t b = 0; b < beats.size(); ++b)
            {
                if (tick == start)
                    return b == middle ? 5 : (compound ? 4 : 3);
                if (tick < start + beats[b])
                {
                    const auto inside = tick - start;
                    if (beats[b] == 2 * quarter)
                        return inside % 24 == 0 ? 2 : inside % 12 == 0 ? 1 : inside % 6 == 0 ? 0 : -1;
                    return inside % 12 == 0 ? 2 : inside % 6 == 0 ? 1 : 0;
                }
                start += beats[b];
            }
            return 0;
        }

        std::vector<int> beats;
        int length;
        bool compound;
    };

    static bool setValue (Element& e, int ticks)
    {
        for (int type = 0; type <= 5; ++type)
        {
            const auto plain = (4 * quarter) >> type;
            if (ticks == plain || 2 * ticks == 3 * plain)
            {
                e.type = type;
                e.dots = ticks != plain;
                return true;
            }
        }
        return false;
    }

    // Cuts a time into note values. "add" gets each piece, from left to right.
    template <typename Add>
    static void split (int from, int to, bool rest, const Pulse& pulse, Add&& add)
    {
        auto strongest = -10, cut = 0;
        const auto begin = pulse.at (from);
        for (auto t = from + 3 - from % 3; t < to; t += 3)
            if (const auto s = pulse.at (t); s > strongest || (s == strongest && begin >= s))
            {
                strongest = s;
                cut = t;
            }
        Element e;
        e.start = from;
        e.length = to - from;
        if (setValue (e, e.length))
        {
            const auto inTheMiddle = e.dots == 0 && 2 * cut == from + to && begin >= strongest - 1 && strongest < 5 - pulse.compound;
            const auto across = e.dots == 0 && e.type == 1 && begin == 3 && strongest == 5 && 2 * cut == from + to;     // a half in the middle of 4/4
            const auto fits = begin >= strongest && (! rest || e.dots == 0 || pulse.compound);
            if (cut == 0 || fits || (! rest && (inTheMiddle || across)))
            {
                add (e);
                return;
            }
        }
        if (cut == 0)
            return;
        split (from, cut, rest, pulse, add);
        split (cut, to, rest, pulse, add);
    }

    // The same inside a triplet, where the pieces are a multiple of 4 ticks. "from" and "to" count from its start.
    template <typename Add>
    static void splitTriplet (int from, int to, Add&& add)
    {
        for (auto t = from; t < to;)
        {
            Element e;
            e.start = t;
            for (auto length = to - t; length > 0; length -= 4)
                if (setValue (e, length * 3 / 2) && (t % 8 == 0 || length == 4 || t % 16 == length % 16))
                {
                    e.length = length;
                    break;
                }
            if (e.length == 0)
                return;
            add (e);
            t += e.length;
        }
    }

    static std::vector<Element> writeVoice (const Bar& bar, const std::vector<const Tone*>& tones, const std::vector<Unit>& grid)
    {
        std::vector<Element> result;
        if (tones.empty())
        {
            Element e;
            e.length = bar.length;
            e.wholeBar = true;
            return { e };
        }

        // Cut where something starts or stops.
        std::vector<int> cuts { 0, bar.length };
        for (const auto* t : tones)
            for (const auto x : { t->from - bar.start, t->to - bar.start })
                if (x > 0 && x < bar.length)
                    cuts.push_back (x);
        std::sort (cuts.begin(), cuts.end());
        cuts.erase (std::unique (cuts.begin(), cuts.end()), cuts.end());

        // The triplets this voice needs: beats in which something happens.
        struct Area { int start, length, type; };
        std::vector<Area> triplets;
        const auto happens = [&] (int from, int to) { return std::any_of (cuts.begin(), cuts.end(), [&] (int c) { return c > from && c < to; }); };
        for (const auto& u : grid)
            if (const auto start = u.start - bar.start; u.triplet && start >= 0 && start < bar.length && happens (start, start + u.length))
                if (std::any_of (cuts.begin(), cuts.end(), [&] (int c) { return c > start && c < start + u.length && c % 12 != 0; }))
                    triplets.push_back ({ start, u.length, 3 });
        // Two beats become a triplet of quarters when that says it all.
        for (size_t i = 0; i + 1 < triplets.size(); ++i)
        {
            const auto start = triplets[i].start;
            if (start % (2 * quarter) == 0 && triplets[i + 1].start == start + quarter && bar.den <= 4
                && ! std::any_of (cuts.begin(), cuts.end(), [&] (int c) { return c > start && c < start + 2 * quarter && (c - start) % 16 != 0; }))
            {
                triplets[i] = { start, 2 * quarter, 2 };
                triplets.erase (triplets.begin() + (std::ptrdiff_t) i + 1);
            }
        }
        for (const auto& t : triplets)
        {
            cuts.push_back (t.start);
            cuts.push_back (t.start + t.length);
        }
        std::sort (cuts.begin(), cuts.end());
        cuts.erase (std::unique (cuts.begin(), cuts.end()), cuts.end());

        const Pulse pulse (bar);
        for (size_t c = 0; c + 1 < cuts.size(); ++c)
        {
            const auto from = cuts[c], to = cuts[c + 1];
            std::vector<const Tone*> sounding;
            for (const auto* t : tones)
                if (t->from <= bar.start + from && t->to >= bar.start + to)
                    sounding.push_back (t);
            std::sort (sounding.begin(), sounding.end(), [] (const Tone* a, const Tone* b) { return a->pitch < b->pitch; });

            const auto add = [&] (Element e)
            {
                for (const auto* t : sounding)
                {
                    e.heads.push_back ({ t->pitch, t->from < bar.start + e.start, t->to > bar.start + e.start + e.length });
                    e.staccato = e.staccato || (t->staccato && ! e.heads.back().tiedBack && ! e.heads.back().tiedOn);
                }
                result.push_back (std::move (e));
            };
            const auto area = std::find_if (triplets.begin(), triplets.end(), [&] (const Area& a) { return from >= a.start && from < a.start + a.length; });
            if (area == triplets.end())
                split (from, to, sounding.empty(), pulse, add);
            else
                splitTriplet (from - area->start, to - area->start, [&] (Element e)
                {
                    e.start += area->start;
                    e.tuplet = area->type;
                    e.tupletStart = e.start == area->start;
                    e.tupletStop = e.start + e.length == area->start + area->length;
                    add (std::move (e));
                });
        }
        addBeams (result, pulse);
        return result;
    }

    static void addBeams (std::vector<Element>& elements, const Pulse& pulse)
    {
        // Half a bar of plain eighths gets one beam in 2/4 and 4/4, otherwise every beat has its own.
        std::vector<int> starts;
        const auto pairs = ! pulse.compound && pulse.beats.size() % 2 == 0
            && std::all_of (pulse.beats.begin(), pulse.beats.end(), [] (int b) { return b == quarter; });
        for (int b = 0, tick = 0; b < (int) pulse.beats.size(); tick += pulse.beats[(size_t) b++])
        {
            auto joined = pairs && b % 2 == 1;
            for (const auto& e : elements)
                if (joined && e.start < tick + quarter && e.start + e.length > tick - quarter)
                    joined = e.type == 3 && e.dots == 0 && e.tuplet == 0 && ! e.heads.empty();
            if (! joined)
                starts.push_back (tick);
        }

        const auto groupOf = [&] (const Element& e) { return std::upper_bound (starts.begin(), starts.end(), e.start) - starts.begin(); };
        for (size_t i = 0; i < elements.size();)
        {
            auto end = i + 1;
            if (elements[i].type >= 3 && ! elements[i].heads.empty())
                while (end < elements.size() && elements[end].type >= 3 && ! elements[end].heads.empty() && groupOf (elements[end]) == groupOf (elements[i]))
                    ++end;
            if (end - i > 1)
                for (auto e = i; e < end; ++e)
                    for (int level = 0; level < elements[e].type - 2; ++level)
                    {
                        const auto left = e > i && elements[e - 1].type - 2 > level;
                        const auto right = e + 1 < end && elements[e + 1].type - 2 > level;
                        elements[e].beams[(size_t) level] = left && right ? 'c' : right ? 'b' : left ? 'e' : (e == i ? 'f' : 'k');
                    }
            i = end;
        }
    }

    //==============================================================================
    // A sign where the loudness of a bar is clearly different from the last sign.
    void addDynamics (ScorePart& part, const std::vector<Tone>& tones) const
    {
        static constexpr std::array names { "pp", "p", "mp", "mf", "f", "ff" };
        static constexpr std::array limits { 0.0, 32.0, 48.0, 64.0, 80.0, 96.0, 128.0 };
        auto last = -1;
        size_t first = 0;
        for (size_t b = 0; b < score.bars.size(); ++b)
        {
            const auto end = score.bars[b].start + score.bars[b].length;
            auto sum = 0.0, count = 0.0;
            for (; first < tones.size() && tones[first].from < end; ++first)
            {
                sum += tones[first].velocity;
                ++count;
            }
            if (count < 1.0)
                continue;
            const auto mean = sum / count;
            const auto level = std::clamp ((int) (mean / 16.0) - 1, 0, 5);
            if (last >= 0 && (level == last || (mean > limits[(size_t) last] - 5.0 && mean < limits[(size_t) last + 1] + 5.0)))
                continue;
            last = level;
            part.bars[b].dynamic = names[(size_t) level];
        }
    }
};

} // namespace partituur
