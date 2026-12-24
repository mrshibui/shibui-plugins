// SPDX-License-Identifier: GPL-3.0-only
#include "Engine.h"
#include "KnobListener.h"

#include <fstream>
#include <utility>

using namespace std::chrono_literals;
using recall::Error;
using recall::NoReply;
using recall::Stopped;

namespace p8
{

namespace
{
    // Hosts can load a state several times in a row while a project opens.
    constexpr auto settleTime = 1500ms;
    constexpr auto retryTime  = 5s;
    constexpr auto patience   = 15min;
    constexpr auto echoTime   = 1s;
    constexpr int  pauseBetweenControllers = 6;   // ms: leaves room for notes on the same cable

    class MidiPortConnection final : public Connection
    {
    public:
        explicit MidiPortConnection (Knob knob) : listener (std::move (knob)) {}

        std::unique_ptr<Link> open (const Port& output, const Port& input, const std::atomic<bool>& stop, std::function<void (int, int)> progress) override
        {
            const auto findPort = [] (const std::vector<Port>& available, const Port& wanted)
            {
                if (! wanted.isSet())
                    return Port();
                if (const auto* found = recall::ports::find (available, wanted))
                    return *found;
                throw NoReply (wanted.name + " is not connected.");
            };
            return std::make_unique<recall::PortLink> (findPort (recall::ports::outputs(), output), findPort (recall::ports::inputs(), input), stop, std::move (progress));
        }

        bool listen (const Port& input) override { return listener.connect (input); }
        void stopListening() override            { listener.connect ({}); }

    private:
        randomizer::KnobListener listener;
    };

    std::string label (int number) { return pro800::presetLabel ((std::uint32_t) number); }
    std::string listed (const std::string& name) { return name.empty() ? "(no name)" : name; }   // empty means: no preset there
}

std::unique_ptr<Connection> Connection::toMidiPorts (Knob knob) { return std::make_unique<MidiPortConnection> (std::move (knob)); }

//==============================================================================
Engine::Engine (std::function<void()> changed, std::string file, Connect connect)
    : onChanged (std::move (changed)), namesFile (std::move (file)), known (initialValues()), semaphore (dispatch_semaphore_create (0))
{
    store (initialValues());
    if (std::ifstream in (namesFile); in)
        for (std::string line; std::getline (in, line);)   // "B43 Brass"
            if (line.size() >= 4 && line[0] >= 'A' && line[0] <= 'D' && std::isdigit ((unsigned char) line[1]) && std::isdigit ((unsigned char) line[2]))
                names[(std::size_t) ((line[0] - 'A') * 100 + (line[1] - '0') * 10 + line[2] - '0')] = line.substr (4);
    connection = connect ([this] (int channel, int cc, int value) { knobMoved (channel, cc, value); });
    thread = std::thread ([this] { run(); });
}

Engine::~Engine()
{
    shutdown();
   #if ! __has_feature (objc_arc)
    dispatch_release (semaphore);
   #endif
}

void Engine::shutdown()
{
    stop = true;
    dispatch_semaphore_signal (semaphore);
    if (thread.joinable())
        thread.join();
    connection.reset();
}

//==============================================================================
void Engine::setValue (int control, int value) noexcept
{
    if (values[(std::size_t) control].exchange (value, std::memory_order_relaxed) != value)
        dispatch_semaphore_signal (semaphore);
}

Values Engine::currentValues() const
{
    Values v {};
    for (int i = 0; i < numControls; ++i)
        v[(std::size_t) i] = getValue (i);
    return v;
}

void Engine::store (const Values& v)
{
    for (int i = 0; i < numControls; ++i)
        values[(std::size_t) i] = std::clamp (v[(std::size_t) i], 0, controls[i].max());
}

Sound Engine::getSound() const
{
    const std::scoped_lock lock (mutex);
    auto sound = source;
    sound.values = currentValues();
    return sound;
}

void Engine::setSound (const Sound& sound)
{
    {
        const std::scoped_lock lock (mutex);
        source = sound;
        store (sound.values);
        ++generation;
    }
    onChanged();
    dispatch_semaphore_signal (semaphore);
}

void Engine::load (const Settings& newSettings, const Sound& sound)
{
    {
        const std::scoped_lock lock (mutex);
        const auto old = std::exchange (settings, newSettings);
        const auto samePlace = old.output == settings.output && old.channel == settings.channel;
        const auto wasOpening = opening.has_value();
        source = sound;
        store (sound.values);
        ++generation;
        opening.reset();
        nextListenCheck = {};

        // An undo in the host loads a state too. If the synth has the whole sound already, the differences are enough.
        if (! (samePlace && complete && ! wasOpening))
        {
            status = {};
            known = currentValues();
            complete = false;
            const auto isNew = sound.base.empty() && known == initialValues();
            if (settings.sendOnOpen && settings.output.isSet() && ! isNew)
            {
                const auto due = Clock::now() + settleTime;
                opening = Opening { due, due + patience };
                status = { Level::busy, "Project opened, sending the sound...", 0 };
                statusEnds = Clock::time_point::max();
            }
        }
    }
    onChanged();
    dispatch_semaphore_signal (semaphore);
}

Settings Engine::getSettings() const
{
    const std::scoped_lock lock (mutex);
    return settings;
}

void Engine::changeSettings (const std::function<void (Settings&)>& edit)
{
    {
        const std::scoped_lock lock (mutex);
        const auto before = settings;
        edit (settings);
        settings.channel = std::clamp (settings.channel, 1, 16);
        if (settings == before)
            return;
        nextListenCheck = {};
        if (before.output != settings.output || before.channel != settings.channel)
        {
            // Another place: assume that it has this sound, until Send or Get. Do not replace anything by itself.
            opening.reset();
            known = currentValues();
            complete = false;
            status = {};
            retryLive = {};
        }
    }
    onChanged();
    dispatch_semaphore_signal (semaphore);
}

Engine::Status Engine::getStatus() const
{
    const std::scoped_lock lock (mutex);
    return Clock::now() < statusEnds ? status : Status();
}

void Engine::setStatus (Level level, std::string text)
{
    const std::scoped_lock lock (mutex);
    status = { level, std::move (text), 0 };
    statusEnds = level == Level::good ? Clock::now() + 6s : Clock::time_point::max();
}

void Engine::show (Level level, std::string text) { setStatus (level, std::move (text)); }

//==============================================================================
void Engine::run()
{
    while (! stop)
    {
        std::function<void()> job;
        try
        {
            updateListening();
            sendWhenOpened();
            sendDifferences();
            {
                const std::scoped_lock lock (mutex);
                if (! jobs.empty())
                {
                    job = std::move (jobs.front());
                    jobs.pop_front();
                }
            }
            if (job)
            {
                job();
                continue;
            }
            if (nextName >= 0)
            {
                readSomeNames();
                continue;
            }
        }
        catch (const Stopped&) { return; }

        auto next = Clock::time_point::max();
        {
            const std::scoped_lock lock (mutex);
            if (opening)                              next = opening->due;
            else if (retryLive > Clock::now())        next = retryLive;
            if (settings.follow && settings.input.isSet()) next = std::min (next, nextListenCheck);
        }
        const auto until = next == Clock::time_point::max() ? DISPATCH_TIME_FOREVER
                         : dispatch_time (DISPATCH_TIME_NOW, std::max<std::int64_t> (1000000, std::chrono::nanoseconds (next - Clock::now()).count()));
        dispatch_semaphore_wait (semaphore, until);
        while (dispatch_semaphore_wait (semaphore, DISPATCH_TIME_NOW) == 0) {}   // many controls may have moved
    }
}

std::unique_ptr<Link> Engine::open (const Settings& s, bool withInput)
{
    if (! s.output.isSet())
        throw Error ("Choose the port to the PRO-800 first.");
    if (withInput && ! s.input.isSet())
        throw Error ("Choose the port from the PRO-800 first.");
    return connection->open (s.output, withInput ? s.input : Port(), stop, [this] (int done, int total)
    {
        const std::scoped_lock lock (mutex);
        status.percent = 100 * done / total;
    });
}

void Engine::addJob (std::string busyText, std::function<std::string (Link&, const Settings&, std::uint32_t)> work)
{
    const std::scoped_lock lock (mutex);
    jobs.push_back ([this, text = std::move (busyText), action = std::move (work)]
    {
        Settings s;
        std::uint32_t startedAt;
        {
            const std::scoped_lock jobLock (mutex);
            s = settings;
            startedAt = generation;
            busy = true;
        }
        setStatus (Level::busy, text);
        try
        {
            const auto link = open (s, true);
            const auto result = action (*link, s, startedAt);
            setStatus (result.empty() ? Level::idle : Level::good, result);
        }
        catch (const Stopped&) { throw; }
        catch (const std::exception& e) { setStatus (Level::error, e.what()); }
        const std::scoped_lock jobLock (mutex);
        busy = false;
    });
    dispatch_semaphore_signal (semaphore);
}

void Engine::checkStill (const Settings& s, std::uint32_t startedAt) const
{
    if (generation != startedAt)
        throw Error ("The sound was replaced in the meantime. Try again.");
    if (settings.output != s.output)
        throw Error ("The connection changed. Try again.");
}

//==============================================================================
int Engine::nextDifference() const
{
    for (int i = 0; i < numControls; ++i)
        if (const auto k = (cursor + i) % numControls; known[(std::size_t) k] != getValue (k))
            return k;
    return -1;
}

// Sends one control that differs. Returns false when there is none.
bool Engine::sendOne (Link& link, const Settings& s)
{
    int control, value, before;
    {
        const std::scoped_lock lock (mutex);
        if (settings.output != s.output)
            throw Error ("The connection changed. Nothing more was sent.");
        control = nextDifference();
        if (control < 0)
            return false;
        value = getValue (control);
        before = std::exchange (known[(std::size_t) control], value);
        cursor = (control + 1) % numControls;

        const auto now = Clock::now();
        std::erase_if (recentlySent, [now] (const Sent& e) { return e.time + echoTime < now; });
        recentlySent.push_back ({ now, controls[control].cc, toCC (controls[control], value) });
    }
    try
    {
        link.send ({ (std::uint8_t) (0xb0 | (s.channel - 1)), controls[control].cc, (std::uint8_t) toCC (controls[control], value) });
    }
    catch (...)
    {
        const std::scoped_lock lock (mutex);
        known[(std::size_t) control] = before == value ? -1 : before;   // it still differs
        throw;
    }
    link.wait (pauseBetweenControllers);
    return true;
}

void Engine::sendDifferences()
{
    Settings s;
    {
        const std::scoped_lock lock (mutex);
        if (opening || ! settings.live || ! settings.output.isSet() || Clock::now() < retryLive || nextDifference() < 0)
            return;
        s = settings;
    }
    try
    {
        const auto link = open (s, false);
        for (int i = 0; i < 8; ++i)   // then let other copies of the plug-in and other work go first
            if (! sendOne (*link, s))
                break;
    }
    catch (const Stopped&) { throw; }
    catch (const std::exception& e)
    {
        setStatus (Level::warning, e.what());
        const std::scoped_lock lock (mutex);
        retryLive = Clock::now() + 2s;
        return;
    }
    {
        const std::scoped_lock lock (mutex);
        if (retryLive != Clock::time_point())
        {
            retryLive = {};
            status = {};
        }
    }
    dispatch_semaphore_signal (semaphore);   // look again
}

//==============================================================================
// Finds the channel of the synth. Returns why it would not listen to controllers, or nothing.
std::string Engine::checkReception (Link& link, const Bytes& synthSettings, Settings& s)
{
    if (pro800::byteAt (synthSettings, 10) > 17)
        return "MIDI RX Channel on the PRO-800 is off.";
    const auto channel = pro800::receiveChannel (link, synthSettings) + 1;
    if (pro800::byteAt (synthSettings, 10) != 0)   // 0 listens to every channel
    {
        const std::scoped_lock lock (mutex);
        if (settings.channel == s.channel)
            settings.channel = channel;
        s.channel = channel;
    }
    return (pro800::byteAt (synthSettings, 21) & 2) == 0 ? "Set MIDI CC Mode on the PRO-800 to RX or TX RX." : "";
}

// Makes the synth equal to the sound. If the preset is still in its memory, that goes first: it is exact, and it holds
// what no controller can reach. The controllers follow for what was changed since.
std::string Engine::match (Link& link, Settings s, std::uint32_t startedAt)
{
    Sound sound;
    {
        const std::scoped_lock lock (mutex);
        sound = source;
    }

    Values start;
    start.fill (-1);
    bool found = false;
    std::string problem;
    if (s.input.isSet())
    {
        const auto synthSettings = pro800::readSettings (link);
        problem = checkReception (link, synthSettings, s);
        if (sound.number >= 0)
        {
            const auto onSynth = pro800::readPreset (link, (std::uint32_t) sound.number);
            found = ! onSynth.empty() && onSynth == sound.base;
            if (! onSynth.empty() && (found || problem.empty()))
                pro800::select (link, synthSettings, (std::uint32_t) sound.number);
            if (found)
                start = valuesOf (sound.base);
        }
        link.wait (300);
    }

    int total;
    {
        const std::scoped_lock lock (mutex);
        checkStill (s, startedAt);
        known = start;
        total = 0;
        for (int i = 0; i < numControls; ++i)
            total += known[(std::size_t) i] != getValue (i);
        if (total > 0 && ! problem.empty())
        {
            known = currentValues();
            throw Error (problem + " Now it does not take the changes to this sound.");
        }
        retryLive = {};
    }
    for (int i = 0; i < 4 * numControls && sendOne (link, s); ++i)   // automation may keep moving meanwhile
        link.progress (std::min (i + 1, total), total);

    const std::scoped_lock lock (mutex);
    complete = true;
    if (found)
        return total == 0 ? "Sent: preset " + label (sound.number) + ", unchanged." : "Sent: preset " + label (sound.number) + " with your changes.";
    if (! s.input.isSet())
        return "Sent. Choose a From port to have the preset recalled too.";
    return sound.number >= 0 ? "Sent as controllers: preset " + label (sound.number) + " on the synth is different now." : "Sent as controllers.";
}

void Engine::sendWhenOpened()
{
    Settings s;
    Clock::time_point due;
    std::uint32_t startedAt;
    {
        const std::scoped_lock lock (mutex);
        if (! opening || Clock::now() < opening->due)
            return;
        s = settings;
        due = opening->due;
        startedAt = generation;
        busy = true;
    }

    const auto finish = [&] (Level level, std::string text, bool again)
    {
        {
            const std::scoped_lock lock (mutex);
            busy = false;
            if (! opening || opening->due != due)
                return;                         // the host loaded another state, or someone pressed Get
            if (again && Clock::now() < opening->giveUp)
                opening->due = Clock::now() + retryTime;
            else
                opening.reset();
        }
        setStatus (level, std::move (text));
    };

    try
    {
        const auto link = open (s, s.input.isSet());
        finish (Level::good, match (*link, s, startedAt), false);
    }
    catch (const Stopped&) { throw; }
    catch (const NoReply& e)        { finish (Level::warning, std::string ("Waiting for the PRO-800. ") + e.what(), true); }
    catch (const std::exception& e) { finish (Level::error, e.what(), false); }
}

void Engine::send()
{
    {
        const std::scoped_lock lock (mutex);
        opening.reset();
        jobs.push_back ([this]
        {
            Settings s;
            std::uint32_t startedAt;
            {
                const std::scoped_lock jobLock (mutex);
                s = settings;
                startedAt = generation;
                busy = true;
            }
            setStatus (Level::busy, "Sending...");
            try
            {
                const auto link = open (s, s.input.isSet());
                setStatus (Level::good, match (*link, s, startedAt));
            }
            catch (const Stopped&) { throw; }
            catch (const std::exception& e) { setStatus (Level::error, e.what()); }
            const std::scoped_lock jobLock (mutex);
            busy = false;
        });
    }
    dispatch_semaphore_signal (semaphore);
}

//==============================================================================
void Engine::get()
{
    addJob ("Reading the synth...", [this] (Link& link, Settings s, std::uint32_t startedAt)
    {
        const auto synthSettings = pro800::readSettings (link);
        const auto number = (int) pro800::selectedPreset (synthSettings);
        const auto problem = checkReception (link, synthSettings, s);
        const auto data = pro800::readPreset (link, (std::uint32_t) number);
        if (data.empty())
            throw Error ("Preset " + label (number) + " is empty.");
        {
            const std::scoped_lock lock (mutex);
            checkStill (s, startedAt);
            source = { {}, data, number, pro800::presetName (data) };
            store (valuesOf (data));
            known = currentValues();
            complete = true;
            opening.reset();
            ++generation;
            setPresetName (number, listed (source.name));
        }
        onChanged();
        if (! problem.empty())
            throw Error ("Read " + label (number) + ". " + problem);
        return "Read preset " + label (number) + " as it is stored.";
    });
}

void Engine::loadPreset (int number)
{
    addJob ("Loading preset " + label (number) + "...", [this, number] (Link& link, Settings s, std::uint32_t startedAt)
    {
        const auto synthSettings = pro800::readSettings (link);
        const auto problem = checkReception (link, synthSettings, s);
        const auto data = pro800::readPreset (link, (std::uint32_t) number);
        if (data.empty())
        {
            const std::scoped_lock lock (mutex);
            setPresetName (number, {});
            throw Error ("Preset " + label (number) + " is empty.");
        }
        {
            const std::scoped_lock lock (mutex);
            checkStill (s, startedAt);
        }
        pro800::select (link, synthSettings, (std::uint32_t) number);
        {
            const std::scoped_lock lock (mutex);
            source = { {}, data, number, pro800::presetName (data) };
            store (valuesOf (data));
            known = currentValues();
            complete = true;
            opening.reset();
            ++generation;
            setPresetName (number, listed (source.name));
        }
        onChanged();
        if (! problem.empty())
            throw Error ("Loaded " + label (number) + ". " + problem);
        return "Loaded preset " + label (number) + ".";
    });
}

void Engine::lookAt (int number, std::function<void (std::string)> whenDone)
{
    addJob ("Looking at preset " + label (number) + "...", [this, number, done = std::move (whenDone)] (Link& link, const Settings&, std::uint32_t)
    {
        const auto data = pro800::readPreset (link, (std::uint32_t) number);
        const auto name = data.empty() ? std::string() : listed (pro800::presetName (data));
        {
            const std::scoped_lock lock (mutex);
            setPresetName (number, name);
        }
        done (name);
        return std::string();
    });
}

void Engine::save (int number, std::string newName)
{
    addJob ("Saving to preset " + label (number) + "...", [this, number, name = std::move (newName)] (Link& link, const Settings& s, std::uint32_t startedAt)
    {
        Bytes data;
        {
            const std::scoped_lock lock (mutex);
            data = makePreset (source.base, currentValues(), name.substr (0, (std::size_t) nameLength));
        }
        const auto address = (std::uint32_t) number;
        const auto synthSettings = pro800::readSettings (link);   // before anything changes: is the synth there?
        pro800::command (link, pro800::message ({ 0x78, pro800::low (address), pro800::high (address) }, data));

        // The synth answers before it has stored the preset.
        const auto same = [&data] (Bytes onSynth)
        {
            onSynth.resize (std::max (onSynth.size(), data.size()), 0);
            auto expected = data;
            expected.resize (onSynth.size(), 0);
            return onSynth == expected;
        };
        auto stored = pro800::read (link, address);
        for (int i = 0; i < 10 && ! same (stored); ++i)
        {
            link.wait (300);
            stored = pro800::read (link, address);
        }
        if (! same (stored))
            throw Error ("The PRO-800 did not store preset " + label (number) + " correctly. Save it again.");
        pro800::select (link, synthSettings, address);
        {
            const std::scoped_lock lock (mutex);
            setPresetName (number, listed (pro800::presetName (stored)));
            checkStill (s, startedAt);
            source = { {}, stored, number, pro800::presetName (stored) };
            known = valuesOf (stored);          // a control that moved in the meantime goes to the synth again
            complete = true;
            opening.reset();
        }
        onChanged();
        return "Saved to preset " + label (number) + " and checked.";
    });
}

//==============================================================================
Engine::Names Engine::getNames() const
{
    const std::scoped_lock lock (mutex);
    return names;
}

void Engine::setPresetName (int number, std::string name)
{
    auto& entry = names[(std::size_t) number];
    if (entry == name)
        return;
    entry = std::move (name);
    if (nextName < 0)
        saveNames();
}

void Engine::saveNames() const
{
    if (namesFile.empty())
        return;
    std::ofstream out (namesFile, std::ios::trunc);
    for (std::size_t i = 0; i < names.size(); ++i)
        if (names[i])
            out << label ((int) i) << ' ' << *names[i] << '\n';
}

void Engine::readNames()
{
    nextName = 0;
    dispatch_semaphore_signal (semaphore);
}

void Engine::stopReadingNames() { nextName = -1; }

void Engine::readSomeNames()
{
    try
    {
        const auto link = open (getSettings(), true);
        for (int i = 0; i < 8; ++i)
        {
            auto number = nextName.load();
            if (number < 0)
                break;
            setStatus (Level::busy, "Reading names: " + label (number));
            const auto data = pro800::read (*link, (std::uint32_t) number);
            const auto valid = pro800::isPresetData (data);
            const auto name = valid ? listed (pro800::presetName (data)) : std::string();
            const std::scoped_lock lock (mutex);
            if (valid || data.empty())
                names[(std::size_t) number] = name;
            nextName.compare_exchange_strong (number, number + 1 < (int) pro800::presets ? number + 1 : -1);
        }
    }
    catch (const Stopped&) { throw; }
    catch (const std::exception& e)
    {
        nextName = -1;
        {
            const std::scoped_lock lock (mutex);
            saveNames();
        }
        return setStatus (Level::error, e.what());
    }
    if (nextName < 0)
    {
        {
            const std::scoped_lock lock (mutex);
            saveNames();
        }
        setStatus (Level::good, "The names are in the preset menu.");
    }
}

//==============================================================================
void Engine::updateListening()
{
    Port input;
    {
        const std::scoped_lock lock (mutex);
        if (Clock::now() < nextListenCheck)
            return;
        nextListenCheck = Clock::now() + 3s;
        if (settings.follow)
            input = settings.input;
    }
    if (! input.isSet())
    {
        if (std::exchange (listening, false))
            connection->stopListening();
        return;
    }
    const auto isThere = connection->listen (input);
    const std::scoped_lock lock (mutex);
    if (isThere && ! listening)
        listenFrom = Clock::now() + 500ms;   // the synth first empties what it had waiting
    listening = isThere;
}

void Engine::knobMoved (int channel, int cc, int value)
{
    {
        const std::scoped_lock lock (mutex);
        const auto now = Clock::now();
        const auto control = indexOfCC (cc);
        if (control < 0 || ! settings.follow || opening || busy || now < listenFrom || channel != settings.channel - 1)
            return;
        for (const auto& e : recentlySent)
            if (e.cc == cc && e.value == value && now < e.time + echoTime)
                return;
        const auto newValue = fromCC (controls[control], value);
        known[(std::size_t) control] = newValue;
        if (values[(std::size_t) control].exchange (newValue) == newValue)
            return;
    }
    onChanged();
}

} // namespace p8
