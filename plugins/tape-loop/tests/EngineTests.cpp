// SPDX-License-Identifier: GPL-3.0-only
// Usage: tape_engine_tests [repeats | wear | ending | limits]    without a name: everything
#include "TapeEngine.h"
#include <cstdio>
#include <limits>
#include <string>

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

using Signal = std::vector<float>;
using Settings = TapeEngine::Settings;
static constexpr double pi = 3.14159265358979323846;
static constexpr double rate = 48000.0;

struct Stereo { Signal left, right; };

static Stereo run (TapeEngine& engine, Stereo s, const Settings& settings, int block = 512)
{
    for (std::size_t start = 0; start < s.left.size(); start += (std::size_t) block)
    {
        float* channels[] { s.left.data() + start, s.right.data() + start };
        engine.process (channels, 2, (int) std::min ((std::size_t) block, s.left.size() - start), settings);
    }
    return s;
}

static Stereo render (const Signal& in, const Settings& settings, double sampleRate = rate, int block = 512)
{
    TapeEngine engine;
    engine.prepare (sampleRate);
    return run (engine, { in, in }, settings, block);
}

static Signal silence (double seconds, double sampleRate = rate) { return Signal ((std::size_t) (seconds * sampleRate), 0.0f); }

// A sine from the start, with soft edges, followed by silence.
static Signal tone (double hz, double length, double total, double level = 0.25, double sampleRate = rate)
{
    auto s = silence (total, sampleRate);
    for (std::size_t i = 0; i < std::min (s.size(), (std::size_t) (length * sampleRate)); ++i)
    {
        const auto t = (double) i / sampleRate;
        const auto edge = std::clamp (std::min (t, length - t) / 0.01, 0.0, 1.0);
        s[i] = (float) (level * edge * std::sin (2.0 * pi * hz * t));
    }
    return s;
}

static double rms (const Signal& s, double from, double to, double sampleRate = rate)
{
    double sum = 0.0;
    const auto a = (std::size_t) (from * sampleRate), b = std::min (s.size(), (std::size_t) (to * sampleRate));
    for (auto i = a; i < b; ++i)
        sum += (double) s[i] * s[i];
    return std::sqrt (sum / (double) (b - a));
}
static double peak (const Signal& s, double from = 0.0, double sampleRate = rate)
{
    double p = 0.0;
    for (auto i = (std::size_t) (from * sampleRate); i < s.size(); ++i)
        p = std::isfinite (s[i]) ? std::max (p, (double) std::abs (s[i])) : std::numeric_limits<double>::infinity();
    return p;
}
static double decibels (double ratio) { return 20.0 * std::log10 (std::max (ratio, 1.0e-12)); }

static Settings clean (double loop, double repeats = 12.0)
{
    Settings s;
    s.loopSeconds = loop;
    s.repeats = repeats;
    s.mix = 1.0;
    return s;
}

static void testRepeats()
{
    { // without wear every pass is an exact copy, only softer
        const auto s = clean (1.0, 12.0);
        const auto in = tone (440.0, 0.5, 6.0);
        const auto out = render (in, s).left;
        CHECK (peak (Signal (out.begin(), out.begin() + 48000)) == 0.0);
        for (int pass = 1; pass < 6; ++pass)
        {
            const auto gain = std::pow (TapeEngine::feedbackFor (12.0), pass - 1);
            double worst = 0.0;
            for (std::size_t i = 0; i < 24000; ++i)
                worst = std::max (worst, std::abs (out[i + (std::size_t) pass * 48000] - gain * in[i]));
            CHECK (worst < 1.0e-6);
        }
        CHECK (std::abs (decibels (std::pow (TapeEngine::feedbackFor (12.0), 12)) + 60.0) < 0.01);
    }
    { // mix: input only, both, tape only; and bypass gives the input back
        const auto in = tone (440.0, 0.5, 2.0);
        auto s = clean (1.0);
        s.mix = 0.0;
        CHECK (render (in, s).left == in);
        s.mix = 0.5;
        const auto both = render (in, s).left;
        CHECK (std::abs (rms (both, 0.0, 0.5) / rms (in, 0.0, 0.5) - 1.0) < 1.0e-4);
        CHECK (std::abs (rms (both, 1.0, 1.5) / rms (in, 0.0, 0.5) - 1.0) < 1.0e-3);
        s.bypassed = true;
        s.outputDb = 12.0;
        s.hiss = s.drive = 1.0;
        CHECK (render (in, s).left == in);
    }
    { // Record off: the loop goes on, new sound stays off it
        TapeEngine engine;
        engine.prepare (rate);
        auto s = clean (1.0);
        const auto first = tone (440.0, 0.5, 1.0);
        run (engine, { first, first }, s);
        s.recording = false;
        run (engine, { silence (0.6), silence (0.6) }, s);
        const auto solo = tone (3000.0, 0.3, 0.4);
        run (engine, { solo, solo }, s);                             // plays while the tape is bare there
        const auto after = run (engine, { silence (1.0), silence (1.0) }, s).left;
        CHECK (rms (after, 0.05, 0.45) > 0.05);
        CHECK (rms (after, 0.65, 0.95) < 1.0e-5);
    }
    { // another loop length halfway: no clicks
        TapeEngine engine;
        engine.prepare (rate);
        const auto in = tone (200.0, 4.0, 4.0);
        run (engine, { in, in }, clean (1.0));
        const auto out = run (engine, { silence (1.5), silence (1.5) }, clean (0.7)).left;
        double step = 0.0;
        for (std::size_t i = 1; i < 24000; ++i)
            step = std::max (step, (double) std::abs (out[i] - out[i - 1]));
        std::printf ("largest step after a new loop length: %.4f, level %.2f\n", step, peak (out));
        CHECK (peak (out) > 0.2);
        CHECK (step < 1.6 * peak (out) * 2.0 * pi * 200.0 / rate);
    }
    { // the block size of the host makes no difference
        auto s = clean (0.4);
        s.dulling = s.dropouts = s.wobble = s.hiss = s.drive = 0.5;
        const auto in = tone (440.0, 0.5, 2.0);
        const auto a = render (in, s, rate, 512), b = render (in, s, rate, 37);
        CHECK (a.left == b.left && a.right == b.right);
        CHECK (a.left != a.right);   // hiss and dropouts differ per side
    }
}

// Largest deviation in percent of the pitch of a sine, from the times between zero crossings.
static double pitchDeviation (const Signal& s, double hz, double from, double to, double sampleRate = rate)
{
    std::vector<double> crossings;
    for (auto i = (std::size_t) (from * sampleRate); i < (std::size_t) (to * sampleRate); ++i)
        if (s[i - 1] < 0.0f && s[i] >= 0.0f)
            crossings.push_back ((double) i - s[i] / (double) (s[i] - s[i - 1]));
    double worst = 0.0;
    for (std::size_t i = 20; i < crossings.size(); ++i)   // over 20 periods
        worst = std::max (worst, std::abs (20.0 * sampleRate / (crossings[i] - crossings[i - 20]) / hz - 1.0));
    return worst * 100.0;
}

static void testWear()
{
    { // duller on every pass
        auto s = clean (1.0, 60.0);
        s.dulling = 0.4;
        const auto low = render (tone (300.0, 0.8, 7.0), s).left, high = render (tone (5000.0, 0.8, 7.0), s).left;
        double before = 0.0;
        for (int pass = 1; pass <= 6; ++pass)
        {
            const auto difference = decibels (rms (high, pass + 0.1, pass + 0.7) / rms (low, pass + 0.1, pass + 0.7));
            std::printf ("dulling, pass %d: 5 kHz is %.1f dB below 300 Hz\n", pass, -difference);
            CHECK (difference < before - 2.0);
            before = difference;
        }
    }
    for (const auto sampleRate : { 44100.0, 96000.0 })   // less stable on every pass
    {
        auto s = clean (3.0, 60.0);
        s.wobble = 1.0;
        const auto out = render (tone (1000.0, 2.9, 15.0, 0.25, sampleRate), s, sampleRate).left;
        const auto first = pitchDeviation (out, 1000.0, 3.1, 5.8, sampleRate), fourth = pitchDeviation (out, 1000.0, 12.1, 14.8, sampleRate);
        std::printf ("wobble at %.0f Hz: %.2f %% on pass 1, %.2f %% on pass 4\n", sampleRate, first, fourth);
        CHECK (first > 0.3 && first < 1.5);
        CHECK (fourth > first * 1.3);
    }
    { // dropouts: at the same place, deeper on every pass, and different for another seed
        auto s = clean (2.0, 60.0);
        s.dropouts = 0.8;
        const auto levels = [&] (int pass)
        {
            static Signal out;
            out = render (tone (1000.0, 2.0, 12.0), s).left;
            std::vector<double> v;
            for (int i = 1; i < 99; ++i)
                v.push_back (rms (out, pass * 2.0 + i * 0.02, pass * 2.0 + (i + 1) * 0.02));
            const auto top = *std::max_element (v.begin(), v.end());
            for (auto& x : v)
                x = decibels (x / top);
            return v;
        };
        const auto first = levels (1), fifth = levels (5);
        const auto deepest = (std::size_t) (std::min_element (first.begin(), first.end()) - first.begin());
        std::printf ("deepest dropout: %.1f dB on pass 1, %.1f dB there on pass 5\n", first[deepest], fifth[deepest]);
        CHECK (first[deepest] < -2.0);
        CHECK (fifth[deepest] < 3.0 * first[deepest]);
        s.seed = 99;
        CHECK (levels (1) != first);
    }
    { // hiss: nothing before the first sound, then louder with the knob and about equal at every sample rate
        const auto level = [] (double amount, double sampleRate)
        {
            auto s = clean (1.0);
            s.hiss = amount;
            return decibels (rms (render (tone (440.0, 0.1, 6.0, 0.001, sampleRate), s, sampleRate).left, 5.2, 5.9, sampleRate));
        };
        std::printf ("hiss 25 %%: %.1f dB, 100 %%: %.1f dB\n", level (0.25, rate), level (1.0, rate));
        CHECK (level (1.0, rate) > level (0.5, rate) + 6.0);
        CHECK (std::abs (level (1.0, rate) - level (1.0, 96000.0)) < 1.5);
        auto s = clean (1.0);
        s.hiss = 1.0;
        CHECK (peak (render (silence (2.0), s).left) == 0.0);
    }
    { // drive: a loud sound gets more harmonics on every pass, and never grows
        auto s = clean (1.0, 60.0);
        s.drive = 0.8;
        const auto out = render (tone (200.0, 0.8, 9.0, 0.7), s).left;
        CHECK (rms (out, 2.1, 2.7) < rms (out, 1.1, 1.7));
        CHECK (rms (out, 8.1, 8.7) < rms (out, 2.1, 2.7));
    }
}

static void testEnding()
{
    { // everything at its maximum still ends at the time on the panel, and is completely silent after it
        auto s = clean (2.0, 60.0);
        s.dropouts = s.wobble = s.hiss = s.drive = 1.0;
        s.endsAfterSeconds = 8.0;
        s.playing = true;
        const auto out = render (tone (440.0, 1.0, 12.0), s).left;
        CHECK (rms (out, 4.0, 4.9) > 1.0e-3);
        CHECK (peak (out, 9.05) == 0.0);
        CHECK (peak (out, 8.5) > 0.0);
        CHECK (std::abs (TapeEngine::tailSeconds (s) - 8.0) < 1.0e-9);
    }
    { // few repeats end sooner, so the hiss does not go on for nothing
        auto s = clean (0.5, 2.0);
        s.hiss = 1.0;
        s.endsAfterSeconds = 60.0;
        CHECK (std::abs (TapeEngine::tailSeconds (s) - 6.5) < 1.0e-9);
        CHECK (peak (render (tone (440.0, 0.4, 8.0), s).left, 6.95) == 0.0);
    }
    { // the old sound does not come back with new sound after the end
        auto s = clean (2.0, 60.0);
        s.endsAfterSeconds = 5.0;
        TapeEngine engine;
        engine.prepare (rate);
        const auto old = tone (440.0, 1.9, 7.5);
        run (engine, { old, old }, s);
        const auto out = run (engine, { tone (440.0, 0.2, 4.0), silence (4.0) }, s).left;
        CHECK (rms (out, 0.0, 1.95) == 0.0);
        CHECK (rms (out, 2.0, 2.2) > 0.05);
        CHECK (rms (out, 2.3, 3.9) < 1.0e-6);
    }
    { // new sound during the fade brings the loop back
        auto s = clean (1.0, 60.0);
        s.endsAfterSeconds = 6.0;
        TapeEngine engine;
        engine.prepare (rate);
        const auto old = tone (440.0, 0.9, 5.5);
        run (engine, { old, old }, s);
        const auto soft = tone (440.0, 0.1, 2.0, 0.01);
        CHECK (rms (run (engine, { soft, soft }, s).left, 0.6, 0.8) > 0.05);
    }
    { // Stop fades and wipes the tape
        auto s = clean (1.0, 60.0);
        s.playing = true;
        TapeEngine engine;
        engine.prepare (rate);
        const auto in = tone (440.0, 0.9, 1.5);
        run (engine, { in, in }, s);
        s.playing = false;
        const auto out = run (engine, { silence (4.0), silence (4.0) }, s).left;
        CHECK (rms (out, 0.6, 0.8) > 1.0e-3);
        CHECK (peak (out, 2.01) == 0.0);
        s.playing = true;
        CHECK (peak (run (engine, { silence (2.0), silence (2.0) }, s).left) == 0.0);
    }
    { // Start right after Stop: old sound is gone, and the first note is on the tape from its first sample
        auto s = clean (1.0, 60.0);
        s.playing = true;
        TapeEngine engine;
        engine.prepare (rate);
        const auto in = tone (440.0, 0.9, 1.5);
        run (engine, { in, in }, s);
        s.playing = false;
        run (engine, { silence (0.3), silence (0.3) }, s);
        s.playing = true;
        const Signal fresh = [] { auto x = silence (2.0); for (std::size_t i = 0; i < 4800; ++i) x[i] = 0.5f; return x; }();
        const auto out = run (engine, { fresh, fresh }, s).left;
        CHECK (std::abs (out[48000] - 0.5f) < 1.0e-3f && std::abs (out[48100] - 0.5f) < 1.0e-3f);
        CHECK (rms (out, 0.01, 0.99) == 0.0);
        CHECK (rms (out, 1.11, 1.99) < 1.0e-6);
    }
    { // A host that goes on processing after Stop, with an instrument that rings out: the tape stays empty
        auto s = clean (1.0, 60.0);
        s.hiss = 0.25;
        // sounds at full level up to Stop, then dies away: 60 dB in the given time
        const auto ringing = [] (double release, double total)
        {
            auto x = silence (total);
            for (std::size_t i = 0; i < x.size(); ++i)
                x[i] = (float) (0.25 * std::pow (10.0, -3.0 * (double) i / rate / release) * std::sin (2.0 * pi * 440.0 * (double) i / rate));
            return x;
        };
        for (const auto release : { 0.5, 3.0, 8.0 })
            for (const auto prepareAgain : { false, true })   // some hosts prepare the plug-in again at Stop
            {
                TapeEngine engine;
                engine.prepare (rate);
                s.playing = true;
                const auto in = tone (440.0, 3.0, 3.0);
                run (engine, { in, in }, s);
                s.playing = false;
                if (prepareAgain)
                    engine.prepare (rate);
                const auto tail = ringing (release, 20.0);
                CHECK (peak (run (engine, { tail, tail }, s).left, 2.01) == 0.0);
                s.playing = true;   // and nothing of the ringing comes back at the next start
                CHECK (peak (run (engine, { silence (3.0), silence (3.0) }, s).left) == 0.0);
            }

        // the same with echoes, Erase during the ringing, and soft noise from an open input
        TapeEngine engine;
        engine.prepare (rate);
        s.playing = true;
        const auto in = tone (440.0, 1.0, 1.0);
        run (engine, { in, in }, s);
        s.playing = false;
        auto echoes = silence (20.0);
        for (std::size_t i = 0; i < echoes.size(); ++i)
            echoes[i] = i % 36000 < 9600 ? (float) (0.2 * std::pow (0.7, (double) (i / 36000)) * std::sin (2.0 * pi * 440.0 * (double) i / rate))
                                         : (float) (0.0005 * std::sin ((double) i * 1.7));
        run (engine, { Signal (echoes.begin(), echoes.begin() + 24000), Signal (echoes.begin(), echoes.begin() + 24000) }, s);
        engine.requestErase();
        const Signal rest (echoes.begin() + 24000, echoes.end());
        CHECK (peak (run (engine, { rest, rest }, s).left, 0.02) == 0.0);

        // playing along without the transport still works once it has been quiet
        const auto note = tone (440.0, 0.5, 3.0);
        const auto out = run (engine, { note, note }, s).left;
        CHECK (rms (out, 1.1, 1.4) > 0.05);

        // Start while the old sound still rings: records at once
        s.hiss = 0.0;
        s.playing = true;
        run (engine, { in, in }, s);
        s.playing = false;
        const auto tail = ringing (8.0, 3.0);
        run (engine, { tail, tail }, s);
        s.playing = true;
        const auto again = run (engine, { note, note }, s).left;
        CHECK (rms (again, 0.0, 0.99) == 0.0);
        CHECK (rms (again, 1.1, 1.4) > 0.05);
    }
    { // Erase; and on a bare tape it does not start the hiss
        auto s = clean (1.0, 60.0);
        TapeEngine engine;
        engine.prepare (rate);
        const auto in = tone (440.0, 0.9, 1.5);
        run (engine, { in, in }, s);
        s.hiss = 1.0;
        engine.requestErase();
        CHECK (peak (run (engine, { silence (3.0), silence (3.0) }, s).left, 0.02) == 0.0);
        engine.requestErase();
        CHECK (peak (run (engine, { silence (1.0), silence (1.0) }, s).left) == 0.0);
    }
}

static void testLimits()
{
    { // NaN and infinity do not get on the tape
        auto bad = tone (440.0, 0.1, 3.0);
        bad[100] = std::numeric_limits<float>::quiet_NaN();
        bad[200] = std::numeric_limits<float>::infinity();
        const auto out = render (bad, clean (0.5)).left;
        CHECK (std::isfinite (peak (out)));
        CHECK (rms (out, 0.5, 0.6) > 0.05);
    }
    for (const auto sampleRate : { 22050.0, 44100.0, 96000.0, 192000.0 })   // loud input, settings that jump: stays bounded
    {
        TapeEngine engine;
        engine.prepare (sampleRate);
        const auto in = tone (100.0, 0.2, 0.2, 1.0, sampleRate);
        double worst = 0.0;
        for (int i = 0; i < 32; ++i)
        {
            Settings s;
            s.loopSeconds = i % 3 ? 0.2 : 0.35;
            s.repeats = i % 4 ? 60.0 : 1.0;
            s.dulling = i % 5 ? 0.0 : 1.0;
            s.dropouts = s.wobble = i % 2;
            s.hiss = s.drive = i % 7 ? 1.0 : 0.0;
            s.mix = 1.0;
            s.seed = (std::uint32_t) i;
            worst = std::max (worst, peak (run (engine, { in, in }, s).left));
        }
        CHECK (worst > 0.1 && worst < 2.5);
    }
    { // the longest loop fits
        const auto out = render (tone (440.0, 0.1, 60.5, 0.25, 22050.0), clean (60.0), 22050.0).left;
        CHECK (rms (out, 60.02, 60.08, 22050.0) > 0.05);
        CHECK (rms (out, 0.0, 59.9, 22050.0) == 0.0);
    }
}

int main (int argc, char* argv[])
{
    const std::string part = argc > 1 ? argv[1] : "";
    if (part.empty() || part == "repeats") testRepeats();
    if (part.empty() || part == "wear")    testWear();
    if (part.empty() || part == "ending")  testEnding();
    if (part.empty() || part == "limits")  testLimits();
    std::puts (failures == 0 ? "All tests passed" : "Tests failed");
    return failures == 0 ? 0 : 1;
}
