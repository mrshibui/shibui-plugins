// SPDX-License-Identifier: GPL-3.0-only
#include "Pitch.h"

#include <cstdio>
#include <random>
#include <string>

using namespace tune;

static int failures = 0;
static void check (bool ok, const std::string& what)
{
    std::printf ("%s %s\n", ok ? "ok     " : "FAILED ", what.c_str());
    failures += ok ? 0 : 1;
}

enum Shape { sine, saw, square };

static void add (std::vector<float>& x, double hz, double level, Shape shape, double rate, double phase = 0.0)
{
    for (int n = 1; n * hz < 0.45 * rate && n <= (shape == sine ? 1 : 60); n += shape == square ? 2 : 1)
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] += (float) (level / n * std::sin (2.0 * pi * n * (hz * (double) i / rate + phase)));
}

static std::vector<float> note (double n, Shape shape, double rate, double reference = 440.0)
{
    std::vector<float> x ((std::size_t) detectionWindow (rate).size());
    add (x, noteToHz (n, reference), 0.2, shape, rate, 0.13);
    return x;
}

int main()
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
        for (const auto shape : { sine, saw, square })
        {
            auto worst = 0.0;
            auto all = true;
            for (int n = 24; n <= 96; ++n)
                for (const auto cents : { -31.0, 0.0, 4.0 })
                {
                    const auto hz = detect (note (n + cents / 100.0, shape, rate).data(), rate);
                    all = all && hz.has_value();
                    if (hz)
                        worst = std::max (worst, std::abs (100.0 * (hzToNote (*hz, 440.0) - n) - cents));
                }
            check (all && worst < 0.7, "single notes C1 to C7, shape " + std::to_string (shape) + " at " + std::to_string ((int) rate) + ": worst error " + std::to_string (worst) + " cents");
        }

    {
        std::mt19937 random (1);
        std::normal_distribution<float> hiss (0.0f, 0.004f);
        auto x = note (57.05, saw, 48000.0);
        for (auto& v : x) v += hiss (random);
        const auto hz = detect (x.data(), 48000.0);
        check (hz && std::abs (hzToNote (*hz, 440.0) - 57.05) < 0.01, "a note with some hiss");
        for (auto& v : x) v = hiss (random) * 20.0f;
        check (! detect (x.data(), 48000.0), "noise is not a note");
        std::fill (x.begin(), x.end(), 0.0f);
        check (! detect (x.data(), 48000.0), "silence is not a note");
    }

    int wrong = 0;
    for (const auto& chord : std::vector<std::vector<int>> { { 0, 4, 7 }, { 0, 3, 7 }, { 0, 4, 7, 11 }, { 0, 5, 9 }, { 0, 2, 7 } })
        for (int root = 48; root < 72; ++root)
            for (const auto shape : { sine, saw })
            {
                std::vector<float> x ((std::size_t) detectionWindow (48000.0).size());
                for (std::size_t i = 0; i < chord.size(); ++i)
                    add (x, noteToHz (root + chord[i], 440.0), 0.1, shape, 48000.0, 0.21 * (double) i);
                if (const auto hz = detect (x.data(), 48000.0))
                {
                    ++wrong;
                    std::printf ("        root %d, third %d, shape %d: heard as %.2f\n", root, chord[1], shape, hzToNote (*hz, 440.0));
                }
            }
    check (wrong == 0, "chords are not taken for a note (" + std::to_string (wrong) + " of 240)");

    // Notes in time: steady, with vibrato, and a glide.
    const auto track = [] (auto pitchAt, int readings)
    {
        NoteTracker tracker;
        Reading r;
        for (int i = 0; i < readings; ++i)
            r = tracker.add (noteToHz (pitchAt (i * 0.04), 440.0), 440.0);
        return r;
    };
    const auto steady = track ([] (double) { return 60.07; }, 20);
    check (steady.note == 60 && steady.steady && std::abs (steady.cents - 7.0) < 0.1, "a steady note is judged");
    check (! track ([] (double) { return 60.07; }, 6).steady, "a very short note is not judged");
    check (! track ([] (double t) { return 60.0 + 0.1 * std::sin (2.0 * pi * 5.0 * t); }, 60).steady, "vibrato is not judged");
    check (! track ([] (double t) { return 60.0 + t; }, 30).steady, "a glide is not judged");
    {
        NoteTracker tracker;
        for (int i = 0; i < 20; ++i) tracker.add (440.0, 440.0);
        check (tracker.add (std::nullopt, 440.0).note == 69 && (tracker.add (std::nullopt, 440.0), tracker.add (std::nullopt, 440.0).note) == -1, "a note ends after a short silence");
    }

    // Eight notes together, each voice with an error of its own, on top of an error of the whole synth.
    const auto together = [] (double common, const std::array<double, numVoices>& errors, Shape shape, double rate, int missing, double secondOscillator, double hissLevel, double loudness)
    {
        std::vector<float> x ((std::size_t) (voiceSeconds * rate));
        for (int v = 0; v < numVoices; ++v)
            if (v != missing)
            {
                const auto n = lowestVoiceNote + voiceOffsets[(std::size_t) v] + (common + errors[(std::size_t) v]) / 100.0;
                add (x, noteToHz (n, 440.0), loudness * (v % 3 == 0 ? 0.4 : 1.0), shape, rate, 0.17 * v);
                if (secondOscillator != 0.0)
                    add (x, noteToHz (n + secondOscillator / 100.0, 440.0), loudness * (v % 3 == 0 ? 0.4 : 1.0), shape, rate, 0.31 * v);
            }
        std::mt19937 random (2);
        std::normal_distribution<float> hiss (0.0f, (float) hissLevel);
        for (auto& v : x) v += hiss (random);
        return x;
    };
    const std::array<double, numVoices> errors { 0.0, 3.0, -6.5, 12.0, -1.0, 0.5, -18.0, 7.0 };
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
        for (const auto common : { 0.0, 25.0, -40.0 })
        {
            const auto voices = measureVoices (together (common, errors, saw, rate, -1, 0.0, 0.002, 0.05), rate, lowestVoiceNote, 440.0);
            auto worst = 0.0;
            for (std::size_t v = 0; v < numVoices; ++v)
                worst = std::max (worst, voices[v].found ? std::abs (voices[v].cents - common - errors[v]) : 999.0);
            check (worst < 0.6, "eight voices at once, synth " + std::to_string ((int) common) + " cents off, at " + std::to_string ((int) rate) + ": worst error " + std::to_string (worst));
        }
    for (int missing = 0; missing < numVoices; ++missing)
    {
        const auto voices = measureVoices (together (10.0, errors, square, 48000.0, missing, 0.0, 0.002, 0.05), 48000.0, lowestVoiceNote, 440.0);
        auto right = true;
        for (int v = 0; v < numVoices; ++v)
            right = right && voices[(std::size_t) v].found == (v != missing)
                 && (v == missing || std::abs (voices[(std::size_t) v].cents - 10.0 - errors[(std::size_t) v]) < 0.6);
        if (! right)
            for (const auto& v : voices)
                std::printf ("        %d %.2f\n", v.found, v.cents);
        check (right, "voice " + std::to_string (missing + 1) + " silent, the others still right");
    }
    {
        const auto voices = measureVoices (together (0.0, errors, saw, 48000.0, -1, 8.0, 0.002, 0.03), 48000.0, lowestVoiceNote, 440.0);
        auto worst = 0.0;
        for (std::size_t v = 0; v < numVoices; ++v)
            worst = std::max (worst, voices[v].found ? std::abs (voices[v].cents - 4.0 - errors[v]) : 999.0);
        check (worst < 2.0, "two oscillators 8 cents apart give the middle: worst error " + std::to_string (worst));
    }
    std::printf ("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
