// SPDX-License-Identifier: GPL-3.0-only
// Holds a moment of sound for as long as you like. Plain C++, no JUCE, so the tests can run it on its own.
//
// The input always runs into a short memory. Freeze copies the last part of it to a voice, which plays it back as
// overlapping spectra: four long windows at a time, each with the loudness per frequency of the held moment. Every
// partial keeps turning at its own measured frequency, so there is no loop and no seam. Movement lets the phases
// wander and lets the voice roam slowly through the held moment. A new moment gets its own voice and fades over.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

class FreezeEngine
{
public:
    struct Settings
    {
        bool freeze = false;
        bool follow = false;            // take a new moment after every attack
        bool replace = false;           // mute the input while the cloud sounds
        double momentSeconds = 0.5;     // the part of the past that the cloud roams through
        double fadeInSeconds = 1.0, fadeOutSeconds = 4.0;
        double endsAfterSeconds = 60.0; // silent this long after the last input
        double movement = 0.35, width = 0.6, octave = 0.0;   // 0 to 1
        double lowCut = 40.0, highCut = 12000.0;             // Hz
        double mix = 0.5;               // 0 only input, 0.5 both at full level, 1 only cloud
        double outputDb = 0.0;
        bool playing = false;           // the host's transport
        bool bypassed = false;
    };

    enum class State { ready, waiting, frozen, ending };

    static constexpr double maxMomentSeconds = 2.0, maxLookBackSeconds = 0.5;
    static constexpr double lifeThreshold = 1.0e-4;    // -80 dB: anything louder keeps the cloud alive
    static constexpr double soundThreshold = 1.0e-3;   // -60 dB: loud enough to freeze
    static constexpr double stopFadeSeconds = 2.0;
    static constexpr int overlap = 4, numVoices = 4, numBands = 96;
    static constexpr double lowestBand = 40.0, highestBand = 16000.0;

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        order = 14;                     // 16384 samples, 0.34 s at 48 kHz
        for (auto rate = sampleRate; rate > 50000.0; rate *= 0.5)
            ++order;
        size = 1 << order;
        hop = size / overlap;
        step = size / 8;
        stageSpacing = size / 256;

        window.resize ((std::size_t) size);
        for (int i = 0; i < size; ++i)
            window[(std::size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / size));
        twiddles.resize ((std::size_t) size / 2);
        for (int i = 0; i < size / 2; ++i)
            twiddles[(std::size_t) i] = { (float) std::cos (2.0 * pi * i / size), (float) -std::sin (2.0 * pi * i / size) };
        prepareLoudness();

        memorySize = (int) std::ceil (sampleRate * (maxMomentSeconds + maxLookBackSeconds + 0.25)) + size + step;
        for (auto& channel : memory)
            channel.assign ((std::size_t) memorySize, 0.0f);
        const auto heldSize = (std::size_t) (std::ceil (sampleRate * maxMomentSeconds) + size + step + 2);
        for (auto& voice : voices)
        {
            voice = {};
            for (auto& channel : voice.held)
                channel.assign (heldSize, 0.0f);
            for (auto* buffer : { &voice.now, &voice.before })
                buffer->assign ((std::size_t) size, {});
            for (auto* pair : { &voice.phase, &voice.octavePhase })
                for (auto& channel : *pair)
                    channel.assign ((std::size_t) size / 2 + 1, {});
            for (auto& channel : voice.sum)
                channel.assign ((std::size_t) size, 0.0f);
        }
        magnitudes.assign ((std::size_t) size / 2 + 1, 0.0f);
        tone.assign ((std::size_t) size / 2 + 1, 1.0f);
        bandOf.resize ((std::size_t) size / 2 + 1);
        for (int k = 0; k <= size / 2; ++k)
        {
            const auto hz = std::max (1.0, k * sampleRate / size);
            bandOf[(std::size_t) k] = (int) std::floor (numBands * std::log (hz / lowestBand) / std::log (highestBand / lowestBand));
        }
        toneLow = toneHigh = -1.0;
        randomState = 0x2545f491u;      // the same cloud in every bounce

        writePosition = 0;
        held = -1;
        soundAge = soundRun = sinceAttack = quiet = never;
        soundRun = 0;
        attackPending = blocked = wasPlaying = wasFrozen = false;
        fast = slow = 0.0;
        alive = 1.0;
        inputLevel = 1.0;
        const auto over = [this] (double seconds) { return 1.0 - std::exp (-1.0 / (seconds * sampleRate)); };
        fastFall = over (0.03);
        slowRise = over (0.12);
        slowFall = over (0.25);
        smoothing = over (0.02);
        snap = true;
        for (auto& b : bands)
            b = 0.0f;
        state = State::ready;
    }

    // Processes one or two channels in place.
    void process (float* const* audio, int numChannels, int numSamples, const Settings& s) noexcept
    {
        const auto active = std::min (numChannels, 2);
        const auto dryTarget = s.bypassed ? 1.0 : std::min (1.0, 2.0 * (1.0 - s.mix));
        const auto wetTarget = s.bypassed ? 0.0 : std::min (1.0, 2.0 * s.mix);
        const auto outTarget = s.bypassed ? 1.0 : std::pow (10.0, s.outputDb / 20.0);
        if (std::exchange (snap, false))
        {
            dry = dryTarget;
            wet = wetTarget;
            out = outTarget;
        }
        followTransport (s);
        followFreeze (s);

        const auto fadeInStep = 1.0 / std::max (1.0, s.fadeInSeconds * sampleRate);
        const auto fadeOutStep = 1.0 / std::max (1.0, s.fadeOutSeconds * sampleRate);
        const auto endsAfter = (std::int64_t) (s.endsAfterSeconds * sampleRate);
        const auto endingFade = endingSeconds (s) * sampleRate;

        for (int i = 0; i < numSamples; ++i)
        {
            std::array<float, 2> in {};
            auto loudest = 0.0f;
            for (int c = 0; c < active; ++c)
            {
                const auto x = audio[c][i];
                in[(std::size_t) c] = std::isfinite (x) ? x : 0.0f;   // one bad sample must not end up in the cloud
                loudest = std::max (loudest, std::abs (in[(std::size_t) c]));
            }
            for (int c = 0; c < 2; ++c)
                memory[(std::size_t) c][(std::size_t) writePosition] = in[(std::size_t) c];
            if (++writePosition == memorySize)
                writePosition = 0;

            listen (loudest);
            if (s.freeze && ! blocked && (held < 0 || (s.follow && attackPending)))
                tryCapture (s);

            // The end: a cloud without new input fades out, so that a bounce ends too.
            const auto left = (double) (endsAfter - quiet);
            const auto aliveTarget = std::clamp (left / endingFade, 0.0, 1.0);
            alive = aliveTarget < alive ? aliveTarget : std::min (aliveTarget, alive + 1.0 / endingFade);
            if (alive <= 0.0 && anyVoice())
                silence();

            std::array<double, 2> cloud {};
            for (auto& voice : voices)
                if (voice.active)
                    play (voice, cloud, s, fadeInStep);

            const auto muted = s.replace && held >= 0 && voices[(std::size_t) held].running && ! s.bypassed;
            inputLevel = std::clamp (inputLevel + (muted ? -fadeInStep : fadeOutStep), 0.0, 1.0);
            dry += smoothing * (dryTarget - dry);
            wet += smoothing * (wetTarget - wet);
            out += smoothing * (outTarget - out);
            const auto dryNow = dry * equalPower (s.bypassed ? 1.0 : inputLevel), wetNow = wet * alive;
            for (int c = 0; c < active; ++c)
                audio[c][i] = (float) (out * (dryNow * in[(std::size_t) c] + wetNow * cloud[(std::size_t) c]));
        }

        if (! anyVoice())
            for (auto& b : bands)
                b = 0.0f;
        secondsLeft = (float) std::max (0.0, s.endsAfterSeconds - (double) quiet / sampleRate);
        state = held >= 0 ? State::frozen : s.freeze ? State::waiting : anyVoice() ? State::ending : State::ready;
    }

    // For the display; may be called from any thread.
    State currentState() const noexcept { return state.load(); }
    float bandLevel (int i) const noexcept { return bands[(std::size_t) i].load(); }
    float secondsUntilEnd() const noexcept { return secondsLeft.load(); }

private:
    static constexpr double pi = 3.14159265358979323846;
    static constexpr std::int64_t never = (std::int64_t) 1 << 50;

    struct Complex
    {
        float re = 0.0f, im = 0.0f;
        Complex operator+ (Complex o) const noexcept { return { re + o.re, im + o.im }; }
        Complex operator- (Complex o) const noexcept { return { re - o.re, im - o.im }; }
        Complex operator* (Complex o) const noexcept { return { re * o.re - im * o.im, re * o.im + im * o.re }; }
        Complex operator* (float f) const noexcept { return { re * f, im * f }; }
        Complex conjugate() const noexcept { return { re, -im }; }
        float power() const noexcept { return re * re + im * im; }
    };
    using Spectrum = std::vector<Complex>;

    struct Voice
    {
        bool active = false, running = false, releasing = false;
        double fade = 0.0, releaseStep = 0.0;

        std::array<std::vector<float>, 2> held;   // the moment, newest sample first
        int heldTarget = 0, heldCount = 0;        // copied in small parts
        std::int64_t source = 0;                  // where in the memory sample 0 is
        double range = 0.0, roam = 0.0;           // samples, radians

        int stage = 0, wait = 0, frame = 0;       // the next spectrum is made in four stages, spread over time
        Spectrum now, before;
        std::array<Spectrum, 2> phase, octavePhase;   // the last spectrum that was played
        std::array<std::vector<float>, 2> sum;    // overlapping windows
        int readPosition = 0, untilHop = 0;
        double firstEnergy = 0.0, level = 1.0, boost = 1.0;
        struct Side { float now = 0.0f, target = 0.0f; };
        std::array<Side, numBands + 1> spread {}, lean {};   // -1 to 1: difference in phase and level of left and right
    };

    double endingSeconds (const Settings& s) const noexcept { return std::min ({ 3.0, s.endsAfterSeconds / 3.0 }); }
    static double equalPower (double x) noexcept { return x >= 1.0 ? 1.0 : std::sin (0.5 * pi * x); }

    // -1 to 1
    float random() noexcept
    {
        randomState ^= randomState << 13;
        randomState ^= randomState >> 17;
        randomState ^= randomState << 5;
        return (float) ((double) randomState / 2147483648.0 - 1.0);
    }

    bool anyVoice() const noexcept
    {
        return std::any_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.active; });
    }

    void silence() noexcept
    {
        for (auto& voice : voices)
            voice.active = false;
        held = -1;
    }

    void release (Voice& voice, double seconds) noexcept
    {
        const auto wanted = 1.0 / std::max (1.0, seconds * sampleRate);
        voice.releaseStep = voice.releasing ? std::max (voice.releaseStep, wanted) : wanted;
        voice.releasing = true;
    }

    void followTransport (const Settings& s) noexcept
    {
        if (wasPlaying && ! s.playing)   // Stop: fade out, and do not catch the same sound again
        {
            for (auto& voice : voices)
                release (voice, stopFadeSeconds);
            held = -1;
            attackPending = false;
            blocked = true;
        }
        if (! wasPlaying && s.playing && held < 0)   // Play: wait for the first new sound
        {
            soundRun = 0;
            soundAge = never;
            blocked = false;
        }
        wasPlaying = s.playing;
    }

    void followFreeze (const Settings& s) noexcept
    {
        if (s.freeze && ! wasFrozen)
        {
            blocked = false;
            attackPending = false;
        }
        if (! s.freeze && held >= 0)
        {
            release (voices[(std::size_t) held], s.fadeOutSeconds);
            held = -1;
        }
        wasFrozen = s.freeze;
    }

    // Keeps track of silence, sound and attacks in the input.
    void listen (double loudest) noexcept
    {
        quiet = loudest > lifeThreshold ? 0 : std::min (quiet + 1, never);
        if (loudest > soundThreshold)
        {
            if (soundAge > size)
                soundRun = 0;           // the first sound after a silence
            soundAge = 0;
        }
        else
            soundAge = std::min (soundAge + 1, never);
        if (soundAge <= size)
            soundRun = std::min (soundRun + 1, never);
        else if (blocked)
        {
            soundRun = 0;               // the sound from before Stop does not count
            blocked = false;
        }

        fast = std::max (loudest, fast + fastFall * (loudest - fast));
        slow += (fast > slow ? slowRise : slowFall) * (fast - slow);
        sinceAttack = std::min (sinceAttack + 1, never);
        if (fast > 2.0 * slow && fast > 3.0 * soundThreshold && sinceAttack > hop)
        {
            sinceAttack = 0;
            attackPending = true;
        }
    }

    void tryCapture (const Settings& s) noexcept
    {
        // Wait until the new sound fills the window, or until it is over. That also leaves the last chord behind.
        const auto isNew = held >= 0;
        const auto sounding = std::max<std::int64_t> (0, (isNew ? std::min (soundRun, sinceAttack) : soundRun) - soundAge);
        const auto isOver = soundAge > (std::int64_t) (0.05 * sampleRate) && sounding > 0;
        if (soundAge > (std::int64_t) (maxLookBackSeconds * sampleRate) || ! (sounding >= size * 9 / 10 || isOver))
            return;

        auto* free = &voices[0];
        for (auto& voice : voices)
            if (! voice.active || (free->active && voice.fade < free->fade))
                free = &voice;
        if (free->active)               // all in use: clear the softest one first, which takes a moment
        {
            if (free != (held >= 0 ? &voices[(std::size_t) held] : nullptr))
                release (*free, 0.03);
            return;
        }

        if (! anyVoice())
            alive = 1.0;
        if (held >= 0)
            release (voices[(std::size_t) held], s.fadeInSeconds);
        held = (int) (free - voices.data());
        attackPending = false;
        quiet = 0;
        start (*free, (int) soundAge, std::min (s.momentSeconds, maxMomentSeconds) * sampleRate, (double) (sounding - size / 2));
        free->boost = isNew ? 1.0 : boostFor (sounding);
    }

    // A sound shorter than the window fills only its newest part and would come out too soft.
    double boostFor (std::int64_t sounding) const noexcept
    {
        auto part = 0.0, whole = 0.0;
        for (int i = 0; i < size; ++i)
        {
            const auto w = (double) window[(std::size_t) i] * window[(std::size_t) i];
            whole += w;
            if (i >= size - sounding)
                part += w;
        }
        return std::clamp (std::sqrt (whole / std::max (part, 1.0e-9)), 1.0, 3.0);
    }

    void start (Voice& voice, int age, double range, double available) noexcept
    {
        voice.active = true;
        voice.running = voice.releasing = false;
        voice.fade = voice.roam = 0.0;
        voice.range = std::floor (std::clamp (available, 0.0, range));
        voice.source = writePosition - 1 - age;
        voice.heldTarget = size + step + (int) voice.range;
        voice.heldCount = 0;
        voice.stage = voice.frame = voice.readPosition = 0;
        voice.wait = stageSpacing;
        for (auto* pair : { &voice.phase, &voice.octavePhase })
            for (auto& channel : *pair)
                std::fill (channel.begin(), channel.end(), Complex {});
        for (auto& channel : voice.sum)
            std::fill (channel.begin(), channel.end(), 0.0f);
        for (auto* side : { &voice.spread, &voice.lean })
            for (auto& x : *side)
                x.now = x.target = random() < 0.0f ? -1.0f : 1.0f;
        copy (voice, size + step);      // enough for the first window
    }

    void copy (Voice& voice, int count) noexcept
    {
        const auto end = std::min (voice.heldTarget, voice.heldCount + count);
        auto from = (int) (((voice.source - voice.heldCount) % memorySize + memorySize) % memorySize);
        for (; voice.heldCount < end; ++voice.heldCount)
        {
            for (std::size_t c = 0; c < 2; ++c)
                voice.held[c][(std::size_t) voice.heldCount] = memory[c][(std::size_t) from];
            from = from == 0 ? memorySize - 1 : from - 1;
        }
    }

    void play (Voice& voice, std::array<double, 2>& cloud, const Settings& s, double fadeInStep) noexcept
    {
        if (voice.heldCount < voice.heldTarget)
            copy (voice, 32);
        if (voice.stage < 4 && --voice.wait <= 0)
        {
            makeSpectrum (voice, s);
            voice.wait = stageSpacing;
        }
        if (! voice.running)
        {
            if (voice.stage == 4)       // the first four windows overlap from the start, so the cloud is there at once
            {
                add (voice, (overlap - 1 - voice.frame) * hop);
                voice.stage = 0;
                if (++voice.frame == overlap)
                {
                    voice.running = true;
                    voice.untilHop = hop;
                }
            }
            if (voice.releasing)
                voice.active = false;
            return;
        }

        voice.fade += voice.releasing ? -voice.releaseStep : fadeInStep;
        if (voice.fade <= 0.0)
        {
            voice.active = false;
            return;
        }
        voice.fade = std::min (1.0, voice.fade);
        const auto gain = equalPower (voice.fade);
        for (std::size_t c = 0; c < 2; ++c)
        {
            auto& x = voice.sum[c][(std::size_t) voice.readPosition];
            cloud[c] += gain * x;
            x = 0.0f;
        }
        voice.readPosition = (voice.readPosition + 1) & (size - 1);
        if (--voice.untilHop == 0)
        {
            add (voice, 0);
            voice.stage = 0;
            voice.wait = stageSpacing;
            voice.untilHop = hop;
        }
    }

    // Adds the finished window to the sum, without its first part.
    void add (Voice& voice, int skip) noexcept
    {
        for (int i = skip; i < size; ++i)
        {
            const auto to = (std::size_t) ((voice.readPosition + i - skip) & (size - 1));
            voice.sum[0][to] += voice.now[(std::size_t) i].re;
            voice.sum[1][to] += voice.now[(std::size_t) i].im;
        }
    }

    void makeSpectrum (Voice& voice, const Settings& s) noexcept
    {
        const auto position = (int) (voice.range * (0.5 - 0.5 * std::cos (voice.roam)));
        switch (voice.stage)
        {
            case 0: loadWindow (voice, voice.now, position);           break;
            case 1: loadWindow (voice, voice.before, position + step); break;
            case 2: turnPhases (voice, s);                             break;
            default:
                transform (voice.now);  // the inverse, as turnPhases swapped the real and imaginary parts
                for (int i = 0; i < size; ++i)
                {
                    const auto x = voice.now[(std::size_t) i];
                    voice.now[(std::size_t) i] = Complex { x.im, x.re } * (window[(std::size_t) i] / (float) size);
                }
                if (voice.range > 0.0)  // at most a quarter of the original speed
                    voice.roam = std::fmod (voice.roam + 0.5 * s.movement * hop / voice.range, 2.0 * pi);
                break;
        }
        ++voice.stage;
    }

    // Left goes in the real part and right in the imaginary part, so one transform does both.
    void loadWindow (Voice& voice, Spectrum& to, int position) noexcept
    {
        auto energy = 0.0;
        for (int i = 0; i < size; ++i)
        {
            const auto from = (std::size_t) (position + size - 1 - i);
            const auto x = Complex { voice.held[0][from], voice.held[1][from] } * window[(std::size_t) i];
            to[(std::size_t) i] = x;
            energy += (double) x.power();
        }
        if (&to == &voice.now)          // roaming over a loud attack or a fading note must not change the volume
        {
            if (voice.frame == 0 && ! voice.running)
                voice.firstEnergy = energy;
            voice.level = energy > 0.0 ? std::clamp (std::sqrt (voice.firstEnergy / energy), 0.25, 4.0) : 0.0;
        }
        transform (to);
    }

    std::array<Complex, 2> separate (const Spectrum& both, int k) const noexcept
    {
        const auto a = both[(std::size_t) k], b = both[(std::size_t) ((size - k) & (size - 1))].conjugate();
        const auto l = (a + b) * 0.5f, d = (a - b) * 0.5f;
        return { l, Complex { d.im, -d.re } };
    }

    void turnPhases (Voice& voice, const Settings& s) noexcept
    {
        updateTone (s);
        const auto half = size / 2;
        const auto movement = (float) std::clamp (s.movement, 0.0, 1.0);
        const auto gain = (float) (voice.level * voice.boost * loudness (movement));
        const auto octave = (float) (0.7 * s.octave);
        const auto first = voice.frame == 0 && ! voice.running;

        for (auto* side : { &voice.spread, &voice.lean })   // left and right change places now and then
            for (auto& x : *side)
            {
                if (std::abs (random()) < 0.06f * movement)
                    x.target = -x.target;
                x.now += 0.15f * (x.target - x.now);
            }

        // Split the packed transform in left (kept in now) and right (kept in before), after measuring the peaks.
        auto& left = spectra[0];
        auto& right = spectra[1];
        auto& leftBefore = spectra[2];
        auto& rightBefore = spectra[3];
        for (auto& x : spectra)
            x.resize ((std::size_t) half + 1);
        for (int k = 0; k <= half; ++k)
        {
            const auto i = (std::size_t) k;
            const auto n = separate (voice.now, k), b = separate (voice.before, k);
            left[i] = n[0];
            right[i] = n[1];
            leftBefore[i] = b[0];
            rightBefore[i] = b[1];
            magnitudes[i] = n[0].power() + n[1].power();
        }

        auto& result = voice.now;
        std::fill (result.begin(), result.end(), Complex {});
        std::array<Spectrum*, 2> next { &spectra[4], &spectra[5] }, nextOctave { &spectra[6], &spectra[7] };
        for (auto* x : { next[0], next[1], nextOctave[0], nextOctave[1] })
            std::fill (x->begin(), x->end(), Complex {});
        std::array<float, numBands> levels {};

        // Every peak takes the bins around it along, up to the lowest point before the next peak.
        for (int start = 1; start < half;)
        {
            auto peak = start;
            while (peak + 1 < half && magnitudes[(std::size_t) peak + 1] >= magnitudes[(std::size_t) peak])
                ++peak;
            auto end = peak + 1;
            while (end < half && magnitudes[(std::size_t) end] < magnitudes[(std::size_t) end - 1])
                ++end;
            const auto p = (std::size_t) peak;

            if (magnitudes[p] > 1.0e-12f)
            {
                const auto useRight = right[p].power() > left[p].power();
                const auto x = useRight ? right[p] : left[p];
                const auto turned = x * (useRight ? rightBefore[p] : leftBefore[p]).conjugate();
                const auto expected = 2.0 * pi * peak * step / size;
                const auto deviation = std::remainder (std::atan2 ((double) turned.im, (double) turned.re) - expected, 2.0 * pi);
                const auto perSample = (expected + deviation) / step;
                const auto analysed = std::atan2 ((double) x.im, (double) x.re);
                const auto wander = pi * movement * (double) random();
                const auto channel = (std::size_t) (useRight ? 1 : 0);

                const auto angle = [&] (const Spectrum& last, std::size_t bin, double advance)
                {
                    const auto y = last[bin];
                    if (first || y.power() <= 0.0f)
                        return pi * (double) random();   // spreads an attack in the held moment over the whole window
                    return std::atan2 ((double) y.im, (double) y.re) + advance + wander - analysed;
                };
                const auto place = [&] (double turn, int shift, float amount, std::array<Spectrum*, 2>& keep)
                {
                    const auto target = std::clamp (peak + shift, 0, half);
                    // Left and right differ by at most a quarter turn, so that mono loses 3 dB at most.
                    const auto side = std::clamp (bandOf[(std::size_t) target] + 1, 0, numBands);
                    const auto apart = 0.25 * pi * std::clamp (s.width, 0.0, 1.0) * (double) voice.spread[(std::size_t) side].now;
                    const auto lean = (float) (0.4 * std::clamp (s.width, 0.0, 1.0)) * voice.lean[(std::size_t) side].now;
                    const auto unit = [] (double a) { return Complex { (float) std::cos (a), (float) std::sin (a) }; };
                    const auto rotation = unit (turn), leftTurn = unit (-apart), rightTurn = unit (apart);
                    for (int k = start; k < end && k + shift < half; ++k)
                    {
                        const auto from = (std::size_t) k, to = (std::size_t) (k + shift);
                        const auto l = left[from] * rotation, r = right[from] * rotation;
                        (*keep[0])[to] = (*keep[0])[to] + l;
                        (*keep[1])[to] = (*keep[1])[to] + r;
                        const auto scale = gain * amount * tone[to];
                        const auto a = l * leftTurn * (scale * (1.0f + lean)), b = r * rightTurn * (scale * (1.0f - lean));
                        // a + i b, and its mirror image for the negative frequencies
                        result[to] = result[to] + Complex { a.re - b.im, a.im + b.re };
                        auto& mirror = result[(std::size_t) size - to];
                        mirror = mirror + Complex { a.re + b.im, b.re - a.im };
                        if (const auto band = bandOf[to]; band >= 0 && band < numBands)
                            levels[(std::size_t) band] += a.power() + b.power();
                    }
                };

                place (angle (voice.phase[channel], p, perSample * hop), 0, 1.0f, next);
                const auto higher = (int) std::lround (2.0 * perSample * size / (2.0 * pi));
                if (octave > 0.0f && higher > peak && higher < half)
                    place (angle (voice.octavePhase[channel], (std::size_t) higher, 2.0 * perSample * hop), higher - peak, octave, nextOctave);
            }
            start = end;
        }

        for (std::size_t c = 0; c < 2; ++c)
        {
            std::swap (voice.phase[c], *next[c]);
            std::swap (voice.octavePhase[c], *nextOctave[c]);
        }
        for (auto& x : result)          // for the inverse transform
            std::swap (x.re, x.im);
        if (held < 0 || &voice == &voices[(std::size_t) held])
            for (std::size_t b = 0; b < levels.size(); ++b)
                bands[b] = std::sqrt (levels[b]) * 4.0f / (float) size;
    }

    // Windows whose phases wander add up to less than windows that are in step. This makes up for it.
    void prepareLoudness()
    {
        for (int d = 0; d < overlap; ++d)
        {
            auto sum = 0.0;
            for (int i = 0; i + d * hop < size; ++i)
                sum += std::pow ((double) window[(std::size_t) i] * window[(std::size_t) (i + d * hop)], 2.0);
            together[(std::size_t) d] = sum / hop * (d == 0 ? 1.0 : 2.0);
        }
        for (auto& x : spectra)
            x.assign ((std::size_t) size / 2 + 1, {});
    }

    double loudness (double movement) const noexcept
    {
        const auto kept = movement < 1.0e-6 ? 1.0 : std::sin (pi * movement) / (pi * movement);
        auto power = 0.0, factor = 1.0;
        for (const auto x : together)
        {
            power += x * factor;
            factor *= kept;
        }
        return 1.0 / std::sqrt (power);
    }

    void updateTone (const Settings& s) noexcept
    {
        if (std::abs (s.lowCut - toneLow) < 1.0e-6 && std::abs (s.highCut - toneHigh) < 1.0e-6)
            return;
        toneLow = s.lowCut;
        toneHigh = s.highCut;
        for (std::size_t k = 0; k < tone.size(); ++k)   // 12 dB per octave on both sides
        {
            const auto hz = std::max (1.0, (double) k * sampleRate / size);
            const auto low = std::pow (toneLow / hz, 4.0), high = std::pow (hz / toneHigh, 4.0);
            tone[k] = (float) ((toneLow <= 20.0 ? 1.0 : 1.0 / std::sqrt (1.0 + low)) * (toneHigh >= 20000.0 ? 1.0 : 1.0 / std::sqrt (1.0 + high)));
        }
    }

    void transform (Spectrum& x) const noexcept
    {
        const auto n = (std::size_t) size;
        for (std::size_t i = 1, j = 0; i < n; ++i)
        {
            auto bit = n >> 1;
            for (; j & bit; bit >>= 1)
                j ^= bit;
            j ^= bit;
            if (i < j)
                std::swap (x[i], x[j]);
        }
        for (std::size_t length = 2; length <= n; length <<= 1)
        {
            const auto middle = length / 2, stride = n / length;
            for (std::size_t block = 0; block < n; block += length)
                for (std::size_t k = 0; k < middle; ++k)
                {
                    const auto a = x[block + k], b = x[block + k + middle] * twiddles[k * stride];
                    x[block + k] = a + b;
                    x[block + k + middle] = a - b;
                }
        }
    }

    double sampleRate = 48000.0;
    int order = 14, size = 0, hop = 0, step = 0, stageSpacing = 0, memorySize = 0, writePosition = 0;
    std::vector<float> window, magnitudes, tone;
    std::vector<int> bandOf;
    Spectrum twiddles;
    std::array<Spectrum, 8> spectra;    // working space, shared by the voices
    std::array<double, overlap> together {};
    double toneLow = -1.0, toneHigh = -1.0;

    std::array<std::vector<float>, 2> memory;
    std::array<Voice, numVoices> voices;
    int held = -1;                      // the voice that is held now
    std::int64_t soundAge = 0, soundRun = 0, sinceAttack = 0, quiet = 0;   // samples
    bool attackPending = false, blocked = false, wasPlaying = false, wasFrozen = false, snap = true;
    double fast = 0.0, slow = 0.0, fastFall = 0.0, slowRise = 0.0, slowFall = 0.0;
    double alive = 1.0, inputLevel = 1.0, dry = 1.0, wet = 1.0, out = 1.0, smoothing = 0.0;
    std::uint32_t randomState = 1;

    std::array<std::atomic<float>, numBands> bands {};
    std::atomic<float> secondsLeft { 0.0f };
    std::atomic<State> state { State::ready };
};
