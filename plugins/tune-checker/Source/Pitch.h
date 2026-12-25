// SPDX-License-Identifier: GPL-3.0-only
// Measures pitch. Plain C++ without JUCE, so that it can be tested on its own.
//
// detect() and NoteTracker follow single notes while you play. measureVoices() takes a recording of several notes that
// sound together and finds the pitch of each. That works because the notes lie within one octave, so that no overtone
// of one note falls on another note.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <deque>
#include <numeric>
#include <optional>
#include <vector>

namespace tune
{

constexpr double pi = 3.14159265358979323846;

inline double noteToHz (double note, double referenceA) { return referenceA * std::exp2 ((note - 69.0) / 12.0); }
inline double hzToNote (double hz, double referenceA)   { return 69.0 + 12.0 * std::log2 (hz / referenceA); }

inline double median (std::vector<double> v)
{
    if (v.empty())
        return 0.0;
    std::sort (v.begin(), v.end());
    const auto half = v.size() / 2;
    return v.size() % 2 != 0 ? v[half] : 0.5 * (v[half - 1] + v[half]);
}

constexpr double lowestHz = 27.0, highestHz = 2500.0;

struct Window { int sum, longestLag; int size() const { return sum + longestLag + 2; } };

inline Window detectionWindow (double sampleRate)
{
    return { (int) (0.043 * sampleRate), (int) (sampleRate / lowestHz) };
}

// The strength of one frequency in a piece of sound.
inline double strengthAt (const float* x, int size, double hz, double sampleRate)
{
    const auto step = std::polar (1.0, -2.0 * pi * hz / sampleRate), fade = std::polar (1.0, 2.0 * pi / size);
    std::complex<double> turn = 1.0, window = 1.0, total = 0.0;
    for (int i = 0; i < size; ++i, turn *= step, window *= fade)
        total += turn * ((double) x[i] * (0.5 - 0.5 * window.real()));
    return std::abs (total);
}

// The pitch of a single note in Hz, or nothing for silence, noise and chords. Needs detectionWindow().size() samples.
// The method is McLeod's normalised square difference: how well the sound matches itself, moved by one period.
inline std::optional<double> detect (const float* x, double sampleRate)
{
    const auto [sum, longestLag] = detectionWindow (sampleRate);
    double energy = 0.0;
    for (int i = 0; i < sum; ++i)
        energy += (double) x[i] * x[i];
    if (energy / sum < 1.0e-7)   // -70 dB
        return {};

    std::vector<double> match ((std::size_t) longestLag + 2);
    auto movedEnergy = energy;
    for (int lag = 0; lag < (int) match.size(); ++lag)
    {
        float product = 0.0f;
        const auto* moved = x + lag;
        std::array<float, 8> lanes {};
        int i = 0;
        for (; i + 8 <= sum; i += 8)
            for (std::size_t k = 0; k < 8; ++k)
                lanes[k] += x[i + (int) k] * moved[i + (int) k];
        product = std::accumulate (lanes.begin(), lanes.end(), 0.0f);
        for (; i < sum; ++i)
            product += x[i] * moved[i];
        match[(std::size_t) lag] = 2.0 * product / (energy + movedEnergy + 1.0e-12);
        movedEnergy += (double) x[lag + sum] * x[lag + sum] - (double) x[lag] * x[lag];
    }
    const auto at = [&] (int lag) { return match[(std::size_t) lag]; };

    // The first peak that is nearly as high as the highest one, after the match has once been lost.
    int start = 1;
    while (start < longestLag && at (start) > 0.0)
        ++start;
    start = std::max (start, (int) (sampleRate / highestHz));
    auto best = 0.0;
    for (int lag = start; lag <= longestLag; ++lag)
        best = std::max (best, at (lag));
    if (best < 0.92)
        return {};

    const auto isPeak = [&] (int lag) { return at (lag) >= at (lag - 1) && at (lag) > at (lag + 1); };
    const auto top = [&] (int lag)     // between the samples, through a parabola
    {
        const auto a = at (lag - 1), b = at (lag), c = at (lag + 1), bend = a - 2.0 * b + c;
        return lag + (bend < 0.0 ? 0.5 * (a - c) / bend : 0.0);
    };
    auto period = 0.0;
    for (int lag = start; lag <= longestLag && period == 0.0; ++lag)
        if (at (lag) > 0.95 * best && isPeak (lag))
            period = top (lag);
    if (period == 0.0)
        return {};

    // Measured over several periods the result is more precise.
    for (int n = 2; n * period < longestLag - 2; ++n)
    {
        const auto middle = (int) std::lround (n * period);
        const auto reach = std::max (1, (int) (period * 0.02));
        auto peak = middle;
        for (int lag = middle - reach; lag <= std::min (longestLag, middle + reach); ++lag)
            if (at (lag) > at (peak))
                peak = lag;
        if (! isPeak (peak) || at (peak) < 0.9 * best)
            break;
        period = top (peak) / n;
    }

    // A chord can repeat itself too, but then its common ground tone is not in the sound.
    const auto hz = sampleRate / period;
    const auto size = sum + longestLag;
    const auto ground = strengthAt (x, size, hz, sampleRate);
    auto strongest = ground;
    for (int n = 2; n <= 20 && n * hz < 0.45 * sampleRate; ++n)
        strongest = std::max (strongest, strengthAt (x, size, n * hz, sampleRate));
    if (ground < 0.03 * strongest)
        return {};
    return hz;
}

struct Reading
{
    int note = -1;               // MIDI note, -1 for nothing
    double cents = 0.0;          // from the nearest note
    bool steady = false;         // held long enough, without vibrato or glide: only then it can be judged
    bool operator== (const Reading&) const = default;
};

// Turns separate measurements, one every 40 ms or so, into notes.
class NoteTracker
{
public:
    static constexpr std::size_t skip = 3, needed = 8;   // the attack does not count, then a third of a second
    static constexpr double steadyWithin = 6.0;

    Reading add (std::optional<double> hz, double referenceA)
    {
        if (! hz)
        {
            if (++missed > 2)
                reset();
            return current;
        }
        missed = 0;
        const auto pitch = hzToNote (*hz, referenceA);
        if (count > 0 && std::abs (pitch - last) > 0.4)
            reset();
        last = pitch;
        if (++count <= skip)
            return current;
        recent.push_back (pitch);
        if (recent.size() > needed)
            recent.pop_front();

        const auto middle = median ({ recent.begin(), recent.end() });
        const auto [low, high] = std::minmax_element (recent.begin(), recent.end());
        // Close to the middle between two notes, stay with the note that was there.
        if (current.note < 0 || std::abs (middle - current.note) > 0.55)
            current.note = (int) std::lround (middle);
        current.cents = 100.0 * (middle - current.note);
        current.steady = recent.size() == needed && 100.0 * (*high - *low) <= steadyWithin;
        return current;
    }

    void reset() { recent.clear(); current = {}; count = 0; missed = 0; }

private:
    std::deque<double> recent;
    Reading current;
    double last = 0.0;
    std::size_t count = 0;
    int missed = 0;
};

struct Voice
{
    bool found = false;
    double cents = 0.0;          // from the tuning, not from the other voices
    bool operator== (const Voice&) const = default;
};

constexpr int numVoices = 8;

// Eight different notes within an octave. The gaps make the pattern recognisable when the whole synth is off.
constexpr std::array<int, numVoices> voiceOffsets { 0, 1, 3, 4, 6, 7, 9, 10 };
constexpr int lowestVoiceNote = 72;   // as it sounds: high enough to keep semitones apart
constexpr double voiceSeconds = 3.0;

inline std::array<Voice, numVoices> measureVoices (const std::vector<float>& x, double sampleRate, int lowestNote, double referenceA)
{
    constexpr int reach = 105;   // cents on either side
    std::array<std::vector<double>, numVoices> spectra;
    const auto step = std::max (1, (int) (sampleRate / 4000.0));
    const auto size = (int) x.size() / step;

    for (std::size_t v = 0; v < numVoices; ++v)
    {
        // Moves the note to 0 Hz and averages, so that less is left to calculate. Not less than 4000 values a second:
        // the other notes would fold back onto this one.
        const auto centre = noteToHz (lowestNote + voiceOffsets[v], referenceA);
        std::vector<std::complex<double>> slow ((std::size_t) size);
        const auto turnStep = std::polar (1.0, -2.0 * pi * centre / sampleRate);
        std::complex<double> turn = 1.0;
        for (int i = 0; i < size; ++i)
        {
            for (int k = 0; k < step; ++k, turn *= turnStep)
                slow[(std::size_t) i] += turn * (double) x[(std::size_t) (i * step + k)];
            turn /= std::abs (turn);
            slow[(std::size_t) i] *= 0.5 - 0.5 * std::cos (2.0 * pi * (i + 0.5) / size);
        }
        for (int cents = -reach; cents <= reach; ++cents)
        {
            const auto away = centre * (std::exp2 (cents / 1200.0) - 1.0);
            const auto s = std::polar (1.0, -2.0 * pi * away * step / sampleRate);
            std::complex<double> t = 1.0, total = 0.0;
            for (const auto& value : slow)
            {
                total += value * t;
                t *= s;
            }
            spectra[v].push_back (std::abs (total));
        }
    }

    // How far the synth as a whole is off: where the pattern of the notes fits best.
    auto loudest = 1.0e-9;
    for (const auto& s : spectra)
        loudest = std::max (loudest, *std::max_element (s.begin(), s.end()));
    int common = 0;
    auto bestScore = -1.0e9;
    for (int g = -60; g <= 60; ++g)
    {
        auto score = 0.0;
        for (const auto& s : spectra)
        {
            auto most = 0.0;
            for (int d = -44; d <= 44; ++d)
                most = std::max (most, s[(std::size_t) (reach + g + d)] * (1.0 - std::abs (d) / 45.0));
            score += std::log10 (most / loudest + 1.0e-3);
        }
        if (score > bestScore + 1.0e-9 || (score > bestScore - 1.0e-9 && std::abs (g) < std::abs (common)))
        {
            bestScore = score;
            common = g;
        }
    }

    std::array<Voice, numVoices> voices;
    for (std::size_t v = 0; v < numVoices; ++v)
    {
        const auto& s = spectra[v];
        auto peak = reach + common;
        for (int i = reach + common - 45; i <= reach + common + 45; ++i)
            if (s[(std::size_t) i] > s[(std::size_t) peak])
                peak = i;
        const auto edge = peak == reach + common - 45 || peak == reach + common + 45;   // the flank of something else
        if (edge || s[(std::size_t) peak] < 0.02 * loudest)
            continue;
        // Two oscillators that are slightly apart make two peaks: take the middle of what is there.
        auto weight = 0.0, sum = 0.0;
        for (int i = std::max (0, peak - 45); i <= std::min (2 * reach, peak + 45); ++i)
            if (const auto m = s[(std::size_t) i]; m > 0.25 * s[(std::size_t) peak] && std::abs (i - reach - common) <= 50)
            {
                weight += m * m;
                sum += m * m * (i - reach);
            }
        voices[v] = { true, sum / weight };
    }
    return voices;
}

} // namespace tune
