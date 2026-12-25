// SPDX-License-Identifier: GPL-3.0-only
#include "Engine.h"

namespace tune
{

Sender openMidiPort (const recall::Port& port)
{
    // Never stopped from outside: the notes that were started have to be ended too.
    static const std::atomic<bool> never { false };
    auto link = std::make_shared<recall::PortLink> (port, recall::Port(), never, [] (int, int) {});
    return [link] (const recall::Bytes& message) { link->send (message); };
}

Engine::Engine (OpenPort open) : Thread ("Tune Checker"), openPort (std::move (open))
{
    startThread();
}

Engine::~Engine()
{
    cancelCheck = true;
    stopThread (15000);   // another copy may be using the port
}

void Engine::prepare (double sampleRate)
{
    const std::scoped_lock lock (ringMutex);
    const auto size = (std::size_t) (sampleRate * (voiceSeconds + 1.0));
    if (! juce::exactlyEqual (sampleRate, rate.load()) || ring.size() != size)
    {
        ring = std::vector<std::atomic<float>> (size);
        rate = sampleRate;
        written = 0;
    }
}

void Engine::push (const float* const* channels, int numChannels, int numSamples) noexcept
{
    if (ring.empty() || numChannels == 0)
        return;
    const auto start = written.load (std::memory_order_relaxed);
    auto position = (std::size_t) (start % (std::int64_t) ring.size());
    const auto gain = 1.0f / (float) numChannels;
    for (int i = 0; i < numSamples; ++i)
    {
        auto x = 0.0f;
        for (int c = 0; c < numChannels; ++c)
            x += channels[c][i];
        ring[position].store (std::isfinite (x) ? x * gain : 0.0f, std::memory_order_relaxed);
        if (++position == ring.size())
            position = 0;
    }
    written.store (start + numSamples, std::memory_order_release);
}

bool Engine::latest (std::vector<float>& out, int size) const
{
    const auto end = written.load (std::memory_order_acquire);
    if (end < size || size > (int) ring.size())
        return false;
    out.resize ((std::size_t) size);
    auto position = (std::size_t) ((end - size) % (std::int64_t) ring.size());
    for (auto& x : out)
    {
        x = ring[position].load (std::memory_order_relaxed);
        if (++position == ring.size())
            position = 0;
    }
    return true;
}

void Engine::changeSettings (const std::function<void (Settings&)>& change)
{
    const std::scoped_lock lock (viewMutex);
    change (view.settings);
    view.settings.channel = juce::jlimit (1, 16, view.settings.channel);
}

void Engine::startCheck()
{
    const std::scoped_lock lock (viewMutex);
    if (view.check == Check::running)
        return;
    view.check = Check::running;
    view.voices = {};
    view.message = "Listening to one note...";
    cancelCheck = false;
    checkWanted = true;
    notify();
}

void Engine::stopCheck() { cancelCheck = true; }

void Engine::clear()
{
    const std::scoped_lock lock (viewMutex);
    view.recent.clear();
    view.worst = {};
    noteIsListed = false;
}

Engine::View Engine::getView() const
{
    const std::scoped_lock lock (viewMutex);
    return view;
}

double Engine::middleOf (const std::array<Voice, numVoices>& voices)
{
    std::vector<double> found;
    for (const auto& v : voices)
        if (v.found)
            found.push_back (v.cents);
    return median (found);
}

void Engine::run()
{
    while (! threadShouldExit())
    {
        if (checkWanted.exchange (false))
        {
            checkVoices();
            tracker.reset();
        }
        else
        {
            follow();
        }
        wait (40);
    }
}

void Engine::follow()
{
    std::optional<double> hz;
    {
        const std::scoped_lock lock (ringMutex);
        const auto now = written.load();
        if (rate > 0.0 && now != lastSeen && latest (work, detectionWindow (rate).size()))
            hz = detect (work.data(), rate);
        lastSeen = now;
    }

    const auto reading = tracker.add (hz, reference);
    const std::scoped_lock lock (viewMutex);
    if (reading.note != view.now.note)
        noteIsListed = false;
    view.now = reading;
    if (! reading.steady)
        return;

    const Judged judged { reading.note, reading.cents };
    if (noteIsListed && ! view.recent.empty())
        view.recent.back() = judged;
    else
        view.recent.push_back (judged);
    noteIsListed = true;
    if (view.recent.size() > numRecent)
        view.recent.erase (view.recent.begin());
    if (view.worst.note < 0 || std::abs (judged.cents) > std::abs (view.worst.cents))
        view.worst = judged;
}

void Engine::waitForSound (double seconds)
{
    const auto start = written.load();
    auto last = start;
    auto lastChange = juce::Time::getMillisecondCounter();
    for (;;)
    {
        if (threadShouldExit() || cancelCheck)
            throw Cancelled();
        const auto now = written.load();
        if (now < last)
            throw Problem ("The audio settings changed. Try again.");
        if ((double) (now - start) >= seconds * rate)
            return;
        const auto time = juce::Time::getMillisecondCounter();
        if (now != last)
            lastChange = time;
        else if (time - lastChange > 2000)
            throw Problem ("No audio comes in. Turn on input monitoring on this track.");
        last = now;
        wait (5);
    }
}

Reading Engine::listenToOneNote()
{
    NoteTracker one;
    Reading reading;
    auto loudest = 0.0f;
    const auto size = detectionWindow (rate).size();
    for (int i = 0; i < 75; ++i)   // three seconds, for sounds that start slowly
    {
        waitForSound (0.04);
        {
            const std::scoped_lock lock (ringMutex);
            if (! latest (work, size))
                continue;
        }
        for (const auto x : work)
            loudest = std::max (loudest, std::abs (x));
        reading = one.add (detect (work.data(), rate), reference);
        if (reading.steady)
            return reading;
    }
    if (loudest < 1.0e-3f)
        throw Problem ("The synth is not heard here. Check the port, the channel and input monitoring.");
    if (reading.note < 0)
        throw Problem ("No clear pitch. Choose a plain sound: one oscillator, no noise.");
    return reading;
}

void Engine::checkVoices()
{
    Sender send;
    std::vector<int> playing;
    const auto settings = getView().settings;
    const auto status = (std::uint8_t) (settings.channel - 1);
    const auto noteOn = [&] (int note)
    {
        playing.push_back (note);
        send ({ (std::uint8_t) (0x90 | status), (std::uint8_t) note, 100 });
    };
    const auto allOff = [&]
    {
        for (const auto note : std::exchange (playing, {}))
        {
            try { send ({ (std::uint8_t) (0x80 | status), (std::uint8_t) note, 0 }); }
            catch (const std::exception&) {}   // the port is gone, try the others all the same
        }
    };
    const auto finish = [&] (Check result, const juce::String& message)
    {
        allOff();
        const std::scoped_lock lock (viewMutex);
        view.check = result;
        view.message = message;
    };

    try
    {
        if (! settings.output.isSet())
            throw Problem ("Choose the MIDI port to the synth first.");
        if (written.load() == 0)
            throw Problem ("No audio comes in. Turn on input monitoring on this track.");
        send = openPort (settings.output);

        // One note first: is the synth there, and at which octave does this sound play?
        constexpr int first = 60;
        noteOn (first);
        const auto heard = listenToOneNote();
        allOff();
        const auto transposed = heard.note - first;
        auto lowest = lowestVoiceNote - transposed;
        while (lowest + voiceOffsets.back() > 108) lowest -= 12;
        while (lowest < 24)                        lowest += 12;
        waitForSound (0.2);

        // Eight different notes held together need eight voices, in whatever order the synth hands them out.
        {
            const std::scoped_lock lock (viewMutex);
            view.message = "Measuring eight voices...";
        }
        for (const auto offset : voiceOffsets)
        {
            noteOn (lowest + offset);
            waitForSound (0.03);
        }
        waitForSound (0.8 + voiceSeconds);
        {
            const std::scoped_lock lock (ringMutex);
            latest (work, (int) (voiceSeconds * rate));
        }
        allOff();

        const auto voices = measureVoices (work, rate, lowest + transposed, reference);
        const auto found = std::count_if (voices.begin(), voices.end(), [] (const auto& v) { return v.found; });
        {
            const std::scoped_lock lock (viewMutex);
            view.voices = voices;
        }

        const auto allowed = limit.load();
        const auto middle = middleOf (voices);
        const auto apart = std::count_if (voices.begin(), voices.end(), [&] (const auto& v) { return v.found && std::abs (v.cents - middle) > allowed; });
        const auto amount = [] (double cents) { return juce::String (std::abs (cents), 1) + " cents " + (cents < 0.0 ? "low" : "high"); };
        if (found < numVoices)
            finish (Check::done, "Only " + juce::String ((int) found) + " of 8 voices heard. Use a sound that holds, without Unison or Arp.");
        else if (apart > 0)
            finish (Check::done, juce::String ((int) apart) + (apart == 1 ? " voice differs" : " voices differ") + " from the rest. Press TUNE on the synth.");
        else if (std::abs (middle) > allowed)
            finish (Check::done, "The voices agree, but the synth is " + amount (middle) + ". Turn MASTER TUNE.");
        else
            finish (Check::done, "All eight voices are in tune.");
    }
    catch (const Cancelled&)         { finish (Check::none, {}); }
    catch (const std::exception& e)  { finish (Check::failed, juce::String::fromUTF8 (e.what())); }
}

} // namespace tune
