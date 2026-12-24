// SPDX-License-Identifier: GPL-3.0-only
// Usage: kamer_engine_tests <decay | ending | sound | limits>
#include "RoomEngine.h"
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

using Signal = std::vector<float>;
using Settings = RoomEngine::Settings;
static constexpr double pi = 3.14159265358979323846;
struct Stereo { Signal left, right; };

static Signal sine (double frequency, double rate, double seconds, double level = 0.25)
{
    Signal s ((std::size_t) (rate * seconds));
    for (std::size_t i = 0; i < s.size(); ++i)
        s[i] = (float) (level * std::sin (2.0 * pi * frequency * (double) i / rate));
    return s;
}
static Signal noise (std::size_t length, std::uint32_t seed, double level = 0.25)
{
    Signal s (length);
    for (auto& v : s)
    {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        v = (float) (level * (seed / 2147483648.0 - 1.0));
    }
    return s;
}
static Signal silence (double rate, double seconds) { return Signal ((std::size_t) (rate * seconds), 0.0f); }
static void append (Signal& a, const Signal& b) { a.insert (a.end(), b.begin(), b.end()); }

static Stereo run (RoomEngine& engine, Stereo s, const Settings& settings, int block = 512)
{
    for (std::size_t start = 0; start < s.left.size(); start += (std::size_t) block)
    {
        float* channels[] { s.left.data() + start, s.right.data() + start };
        engine.process (channels, 2, (int) std::min ((std::size_t) block, s.left.size() - start), settings);
    }
    return s;
}
static Stereo render (const Stereo& in, const Settings& settings, double rate = 48000.0, int block = 512)
{
    RoomEngine engine;
    engine.prepare (rate);
    return run (engine, in, settings, block);
}
static double energy (const Signal& s, std::size_t from = 0, std::size_t to = SIZE_MAX)
{
    double sum = 0.0;
    for (auto i = from; i < std::min (to, s.size()); ++i)
        sum += (double) s[i] * s[i];
    return sum;
}
static double peak (const Signal& s, std::size_t from = 0)
{
    double p = 0.0;
    for (auto i = from; i < s.size(); ++i)
        p = std::isfinite (s[i]) ? std::max (p, (double) std::abs (s[i])) : std::numeric_limits<double>::infinity();
    return p;
}
static double decibels (double ratio) { return 20.0 * std::log10 (std::max (ratio, 1.0e-12)); }

// Two band-pass filters after each other, about an octave wide.
static Signal band (Signal s, double hz, double rate)
{
    for (int pass = 0; pass < 2; ++pass)
    {
        const auto w = 2.0 * pi * hz / rate, alpha = std::sin (w) / 2.8;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (auto& v : s)
        {
            const double x = v, y = (alpha * (x - x2) + 2.0 * std::cos (w) * y1 - (1.0 - alpha) * y2) / (1.0 + alpha);
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            v = (float) y;
        }
    }
    return s;
}

// Time to die away by 60 dB, from the slope between -5 and -30 dB (Schroeder).
static double decayTime (const Signal& response, double rate)
{
    std::vector<double> rest (response.size() + 1, 0.0);
    for (auto i = response.size(); i-- > 0;)
        rest[i] = rest[i + 1] + (double) response[i] * response[i];
    std::size_t a = 0, b = 0;
    while (a < response.size() && rest[a] > rest[0] * std::pow (10.0, -0.5)) ++a;
    while (b < response.size() && rest[b] > rest[0] * std::pow (10.0, -3.0)) ++b;
    return 60.0 / 25.0 * (double) (b - a) / rate;
}

static Stereo impulseResponse (const Settings& s, double rate, double seconds)
{
    auto left = silence (rate, seconds), right = left;
    left[0] = right[0] = 0.5f;
    return render ({ left, right }, s, rate);
}

static void testDecay()
{
    for (int r = 0; r < (int) rooms.size(); ++r)
        for (const auto rate : { 48000.0, 96000.0 })
        {
            if (rate > 48000.0 && r % 4 != 0)
                continue;
            Settings s;
            s.room = r;
            s.distance = 1.0;
            const auto wanted = RoomEngine::decayTimes (s);
            const auto response = impulseResponse (s, rate, 1.5 * std::max (wanted.low, wanted.mid) + 0.5).left;
            const auto low = decayTime (band (response, 100.0, rate), rate), mid = decayTime (band (response, 1000.0, rate), rate),
                       high = decayTime (band (response, 6000.0, rate), rate);
            std::printf ("%-16s %.0f Hz: bass %.2f (%.2f), middle %.2f (%.2f), treble %.2f (%.2f) s\n", rooms[(std::size_t) r].name, rate,
                         low, wanted.low, mid, wanted.mid, high, wanted.high);
            CHECK (std::abs (mid / wanted.mid - 1.0) < 0.2);
            CHECK (std::abs (low / wanted.low - 1.0) < 0.35);
            CHECK (std::abs (high / wanted.high - 1.0) < 0.3);
        }

    Settings s;   // the knobs
    s.room = 6;
    s.distance = 1.0;
    const auto measure = [&] { return decayTime (band (impulseResponse (s, 48000.0, 5.0).left, 1000.0, 48000.0), 48000.0); };
    const auto normal = measure();
    s.decay = 0.5;
    CHECK (std::abs (measure() / normal - 0.5) < 0.08);
    s.decay = 1.0;
    s.damping = 1.0;
    CHECK (std::abs (measure() / normal - 0.6) < 0.12);
}

static void testEnding()
{
    // After the sound the output reaches exact silence, within the time that is reported to the host.
    for (int r = 0; r < (int) rooms.size(); ++r)
        for (const auto decay : { 0.25, 1.0, 2.0 })
        {
            if (decay != 1.0 && r % 4 != 0)
                continue;
            Settings s;
            s.room = r;
            s.decay = decay;
            s.size = decay == 2.0 ? 1.5 : 1.0;
            s.preDelayMs = decay == 2.0 ? 150.0 : 0.0;
            s.speaker = r % 3 == 0 ? 0 : 1 + r % 7;
            s.drive = r % 2 ? 0.5 : 0.0;
            const auto tail = RoomEngine::tailSeconds (s);
            auto in = noise (24000, 1, 1.0);
            append (in, silence (48000.0, tail + 1.0));
            const auto out = render ({ in, in }, s);
            auto last = out.left.size();
            while (last > 0 && out.left[last - 1] == 0.0f && out.right[last - 1] == 0.0f)
                --last;
            const auto seconds = (double) last / 48000.0 - 0.5;
            double step = 0.0;
            for (auto i = last > 48 ? last - 48 : 0; i < last; ++i)
                step = std::max (step, (double) std::abs (out.left[i]));
            std::printf ("%-16s decay x%.2f: silent after %.2f s (reported %.2f s), switched off at %.0f dB\n",
                         rooms[(std::size_t) r].name, decay, seconds, tail, decibels (step));
            CHECK (seconds > 0.2 && seconds < tail);
            CHECK (step < 2.0e-5);
        }

    { // new sound after the silence gives the same room again
        Settings s;
        s.room = 1;
        RoomEngine engine;
        engine.prepare (48000.0);
        auto in = noise (4800, 7);
        append (in, silence (48000.0, 6.0));
        const auto first = run (engine, { in, in }, s), second = run (engine, { in, in }, s);
        CHECK (first.left.back() == 0.0f);
        CHECK (std::abs (decibels (std::sqrt (energy (first.left) / energy (second.left)))) < 0.3);
    }
    { // a host that starts somewhere else does not hear the old tail
        Settings s;
        s.room = 7;
        RoomEngine engine;
        engine.prepare (48000.0);
        const auto in = noise (24000, 7), quiet = silence (48000.0, 0.5);
        run (engine, { in, in }, s);
        engine.silence();
        CHECK (peak (run (engine, { quiet, quiet }, s).left) == 0.0);
        run (engine, { in, in }, s);
        CHECK (peak (run (engine, { quiet, quiet }, s).left) > 0.01);
    }
    { // a gap shorter than the tail does not cut the tail
        Settings s;
        s.room = 7;
        s.distance = 1.0;
        auto in = noise (4800, 7);
        append (in, silence (48000.0, 3.0));
        const auto out = render ({ in, in }, s);
        CHECK (energy (out.left, out.left.size() - 4800) > 0.0);
    }
}

static void testSound()
{
    { // the block size of the host makes no difference
        Settings s;
        s.room = 3;
        s.speaker = 2;
        s.drive = 0.5;
        const auto l = noise (24000, 3), r = noise (24000, 4);
        const auto a = render ({ l, r }, s), b = render ({ l, r }, s, 48000.0, 37), c = render ({ l, r }, s, 48000.0, 1);
        CHECK (a.left == b.left && a.right == b.right && a.left == c.left);
    }
    { // bypass and mix at zero give the input back
        const Stereo in { sine (440.0, 44100.0, 1.0), sine (550.0, 44100.0, 1.0) };
        for (const auto bypassed : { false, true })
        {
            Settings s;
            s.speaker = 3;
            s.drive = 1.0;
            s.mix = bypassed ? 1.0 : 0.0;
            s.outputDb = bypassed ? 12.0 : 0.0;
            s.bypassed = bypassed;
            const auto out = render (in, s, 44100.0);
            CHECK (out.left == in.left && out.right == in.right);
        }
    }
    { // distance 0 is the direct sound alone, distance 100 has no direct sound
        const Stereo in { noise (48000, 3), noise (48000, 4) };
        Settings s;
        s.distance = 0.0;
        CHECK (render (in, s).left == in.left);
        s.distance = 1.0;
        CHECK (std::abs (impulseResponse (s, 48000.0, 0.1).left[0]) < 1.0e-6);
    }
    { // about equally loud: every room, every distance, every loudspeaker (with noise that has less treble, as music has)
        auto l = noise (96000, 3, 1.0), r = noise (96000, 4, 1.0);
        for (auto* c : { &l, &r })
            for (double low = 0.0; auto& v : *c)
                v = (float) (low += 0.06 * (v - low));
        for (int room = 0; room < (int) rooms.size(); ++room)
        {
            std::printf ("%-16s", rooms[(std::size_t) room].name);
            for (const auto distance : { 0.25, 0.5, 0.75, 1.0 })
            {
                Settings s;
                s.room = room;
                s.distance = distance;
                const auto out = render ({ l, r }, s);
                const auto level = 0.5 * decibels ((energy (out.left) + energy (out.right)) / (energy (l) + energy (r)));
                std::printf ("  %.0f%%: %5.1f dB", distance * 100.0, level);
                CHECK (std::abs (level) < 4.0);
            }
            std::printf ("\n");
        }
        for (int speaker = 1; speaker < (int) speakers.size(); ++speaker)
        {
            Settings s;
            s.speaker = speaker;
            s.distance = 0.0;
            const auto out = render ({ l, l }, s);
            const auto level = 0.5 * decibels (energy (out.left) / energy (l));
            std::printf ("%-18s %5.1f dB\n", speakers[(std::size_t) speaker].name, level);
            CHECK (std::abs (level) < 3.0);
        }
    }
    { // the loudspeaker does what the display shows, and is one source
        for (int speaker = 1; speaker < (int) speakers.size(); ++speaker)
            for (const auto hz : { 100.0, 500.0, 1200.0, 2500.0, 6000.0 })
            {
                Settings s;
                s.speaker = speaker;
                s.distance = 0.0;
                const auto in = sine (hz, 48000.0, 1.0);
                const auto out = render ({ in, in }, s);
                const auto level = 0.5 * decibels (energy (out.left, 24000) / energy (in, 24000));
                CHECK (std::abs (level - RoomEngine::speakerDecibels (s, hz, 48000.0)) < 0.5);
            }
        Settings s;
        s.speaker = 1;
        s.distance = 0.0;
        const auto out = render ({ noise (4800, 1), silence (48000.0, 0.1) }, s);
        CHECK (out.left == out.right && energy (out.left) > 0.0);
    }
    { // the room is wide, and mono at width 0
        Settings s;
        s.room = 6;
        s.distance = 1.0;
        const auto l = noise (96000, 3);
        auto out = render ({ l, l }, s);
        double cross = 0.0;
        for (std::size_t i = 48000; i < l.size(); ++i)
            cross += (double) out.left[i] * out.right[i];
        const auto same = cross / std::sqrt (energy (out.left, 48000) * energy (out.right, 48000));
        const auto balance = 0.5 * decibels (energy (out.left, 48000) / energy (out.right, 48000));
        std::printf ("left and right alike: %.2f, balance %.1f dB\n", same, balance);
        CHECK (std::abs (same) < 0.4);
        CHECK (std::abs (balance) < 1.5);
        s.width = 0.0;
        out = render ({ l, l }, s);
        CHECK (out.left == out.right);
    }
}

static void testLimits()
{
    { // changing everything while a tone sounds: no clicks. A click has energy far above the tone.
        RoomEngine engine;
        engine.prepare (48000.0);
        const auto tone = sine (220.0, 48000.0, 0.5);
        const auto treble = [] (const Signal& s) { return peak (band (s, 12000.0, 48000.0), 200); };
        Settings s;
        double phase = 0.0;
        double worst = 0.0;
        const auto part = [&] (double seconds)
        {
            Signal in ((std::size_t) (48000.0 * seconds));
            for (auto& v : in)
            {
                v = (float) (0.25 * std::sin (phase));
                phase = std::fmod (phase + 2.0 * pi * 220.0 / 48000.0, 2.0 * pi);
            }
            return run (engine, { in, in }, s).left;
        };
        part (1.0);
        const auto change = [&] (const char* what)
        {
            auto out = part (0.1);
            const auto level = treble (out);
            append (out, part (0.6));
            const auto after = std::max (level, treble (out));
            std::printf ("change of %-10s %.0f dB\n", what, decibels (after));
            worst = std::max (worst, after);
        };
        s.room = 7;          change ("room");
        s.size = 0.6;        change ("size");
        s.preDelayMs = 90.0; change ("pre-delay");
        s.distance = 1.0;    change ("distance");
        s.decay = 0.3;       change ("decay");
        s.damping = 1.0;     change ("damping");
        s.speaker = 1;       change ("speaker");
        s.speaker = 5;       change ("speaker");
        s.character = 0.0;   change ("character");
        s.speaker = 0;       change ("speaker");
        s.width = 0.0;       change ("width");
        s.mix = 0.3;         change ("mix");
        CHECK (worst < 0.004);
    }
    { // NaN and infinity do not get stuck
        RoomEngine engine;
        engine.prepare (48000.0);
        auto bad = sine (440.0, 48000.0, 0.1);
        bad[100] = std::numeric_limits<float>::quiet_NaN();
        bad[200] = std::numeric_limits<float>::infinity();
        Settings s;
        s.drive = 0.5;
        CHECK (std::isfinite (peak (run (engine, { bad, bad }, s).left)));
        const auto good = sine (440.0, 48000.0, 0.5);
        CHECK (energy (run (engine, { good, good }, s).left) > 1.0);
    }
    { // loud input, all sample rates, settings that jump, one channel: stays bounded, and still ends
        for (const auto rate : { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            RoomEngine engine;
            engine.prepare (rate);
            const auto in = noise ((std::size_t) (rate * 0.15), 5, 1.0);
            double worst = 0.0;
            Settings s;
            for (int i = 0; i < 24; ++i)
            {
                s.room = i % 9;
                s.speaker = (i * 5) % 8;
                s.size = 0.5 + 0.25 * (i % 5);
                s.decay = i % 2 ? 2.0 : 0.25;
                s.damping = i % 3 ? 0.0 : 1.0;
                s.preDelayMs = i % 4 * 50.0;
                s.drive = i % 4 ? 1.0 : 0.0;
                s.distance = 0.25 * (i % 5);
                worst = std::max (worst, peak (run (engine, { in, in }, s).left));
            }
            CHECK (worst < 12.0);
            s.decay = 0.25;
            const auto quiet = silence (rate, 4.0);
            const auto out = run (engine, { quiet, quiet }, s);
            CHECK (out.left.back() == 0.0f);

            auto mono = in;
            float* one[] { mono.data() };
            engine.process (one, 1, (int) mono.size(), Settings());
            CHECK (peak (mono) > 0.1 && peak (mono) < 12.0);
        }
    }
    { // speed
        RoomEngine engine;
        engine.prepare (48000.0);
        Settings s;
        s.room = 8;
        s.speaker = 1;
        s.drive = 0.5;
        const auto in = noise (480000, 5);
        const auto start = std::chrono::steady_clock::now();
        run (engine, { in, in }, s);
        const auto seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
        std::printf ("load at 48 kHz: %.1f %% of one core\n", seconds * 10.0);
        CHECK (seconds < 5.0);
    }
}

int main (int argc, char* argv[])
{
    const std::string part = argc > 1 ? argv[1] : "";
    if (part == "decay")       testDecay();
    else if (part == "ending") testEnding();
    else if (part == "sound")  testSound();
    else if (part == "limits") testLimits();
    else { std::puts ("Name a part: decay, ending, sound or limits"); return 2; }
    std::puts (failures == 0 ? "All tests passed" : "Tests failed");
    return failures == 0 ? 0 : 1;
}
