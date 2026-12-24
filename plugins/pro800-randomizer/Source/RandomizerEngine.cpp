// SPDX-License-Identifier: GPL-3.0-only
#include "RandomizerEngine.h"

#include <pthread/qos.h>

using namespace std::chrono_literals;
using namespace randomizer;

namespace
{
    constexpr auto settleTime = 1500ms;    // hosts can load a state several times in a row while a project opens
    constexpr auto retryTime  = 5s;
    constexpr auto patience   = 15min;
    constexpr auto portCheck  = 2s;
    constexpr int pauseMs = 3;             // between two controllers, as in the web version
    constexpr std::size_t maxHistory = 100;
    constexpr double amounts[] { 0.15, 0.35, 0.7 };
    constexpr auto favoritesFormat = "pro800-randomizer-favorites";

    juce::String fromStd (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

    // Sounds are stored by controller number, so that they stay the same if a parameter ever gets another name.
    juce::String toText (const Sound& sound)
    {
        juce::StringArray parts;
        for (std::size_t i = 0; i < numKeys; ++i)
            parts.add (juce::String (parameters[i].cc) + "=" + juce::String (sound[i]));
        return parts.joinIntoString (" ");
    }

    std::optional<Sound> fromText (const juce::String& text)
    {
        Sound sound {};
        std::array<bool, numKeys> present {};
        for (const auto& part : juce::StringArray::fromTokens (text, " ", {}))
            if (const auto key = keyForCC (part.upToFirstOccurrenceOf ("=", false, false).getIntValue()))
            {
                sound[*key] = cleaned (*key, part.fromFirstOccurrenceOf ("=", false, false).getIntValue());
                present[*key] = true;
            }
        if (std::find (present.begin(), present.end(), false) != present.end())
            return {};
        return sound;
    }

    // The web version uses these two controllers the other way round (see Sound.h).
    const char* webId (std::size_t key)
    {
        return key == lfoPwAB ? parameters[lfoFilter].id : key == lfoFilter ? parameters[lfoPwAB].id : parameters[key].id;
    }

    constexpr const char* suffixes[] { ", edited", ", varied", ", part renewed" };

    juce::String withSuffix (juce::String label, const char* suffix)
    {
        for (const auto* s : suffixes)
            if (label.endsWith (s))
                label = label.dropLastCharacters ((int) std::strlen (s));
        return label + suffix;
    }

    juce::String cleanName (const juce::String& name) { return name.trim().substring (0, 40); }

    int freeNumber (const RandomizerEngine::Finds& finds)
    {
        if (finds.empty())
            return 1;
        if (finds.rbegin()->first < RandomizerEngine::maxFinds)
            return finds.rbegin()->first + 1;
        for (int n = 1; n <= RandomizerEngine::maxFinds; ++n)
            if (! finds.contains (n))
                return n;
        return 0;
    }
}

RandomizerEngine::RandomizerEngine (std::function<void()> callback)
    : onChanged (std::move (callback)), thread ([this] { run(); })
{
}

RandomizerEngine::~RandomizerEngine()
{
    shutdown();
    dispatch_release (semaphore);
}

void RandomizerEngine::shutdown()
{
    stop = true;
    signal();
    if (thread.joinable())
        thread.join();
}

//==============================================================================
void RandomizerEngine::transport (bool nowPlaying, bool beat, bool bar)
{
    lastBlock = juce::Time::getMillisecondCounter();
    const auto changed = playing.exchange (nowPlaying) != nowPlaying;
    if (beat) ++beats;
    if (bar)  ++bars;
    if (beat || bar || changed)
        signal();
}

void RandomizerEngine::trigger (Action action)
{
    ++(action == Action::vary ? varyCount : newCount);
    signal();
}

void RandomizerEngine::automateFind (int find)
{
    automatedFind = find;
    signal();
}

// Logic does not run a MIDI FX on a track without an instrument. The buttons have to work there too.
bool RandomizerEngine::isPlaying() const
{
    return playing && juce::Time::getMillisecondCounter() - lastBlock < 300;
}

//==============================================================================
RandomizerEngine::View RandomizerEngine::getView() const
{
    const std::scoped_lock lock (mutex);
    View v;
    v.settings = settings;
    v.status = status;
    v.level = level;
    v.finds = finds;
    if (const auto* entry = current())
    {
        v.sound = entry->sound;
        v.label = entry->label;
        v.find = entry->find;
    }
    v.canGoBack = position > 0;
    v.canGoForward = position + 1 < history.size();
    v.canUndelete = deleted.has_value();
    v.isWaiting = waiting.has_value();
    v.hearsSynth = hearsSynth;
    return v;
}

int RandomizerEngine::getFind() const
{
    const std::scoped_lock lock (mutex);
    return current() != nullptr ? current()->find : 0;
}

void RandomizerEngine::changeSettings (const std::function<void (Settings&)>& change)
{
    {
        const std::scoped_lock lock (mutex);
        const auto before = settings;
        change (settings);
        if (settings == before)
            return;
        if (settings.autoBars != before.autoBars)
            barsPassed = 0;
        if (settings.output != before.output || settings.channel != before.channel)
        {
            openAt.reset();      // the person is choosing another connection: do not send by itself any more
            lastSent.reset();
            status.clear();
            level = Level::idle;
        }
    }
    signal();
    onChanged();
}

void RandomizerEngine::request (Action action, int argument)
{
    {
        const std::scoped_lock lock (mutex);
        requests.push_back ({ action, argument });
    }
    signal();
}

// The first change to a sound makes a new step in the history, so that Back returns to how it was.
RandomizerEngine::Entry& RandomizerEngine::entryForEdit()
{
    if (! editing)
    {
        auto entry = history[position];
        entry.label = withSuffix (entry.label, suffixes[0]);
        entry.find = 0;
        Work unused;
        show (std::move (entry), unused);
        editing = true;
    }
    return history[position];
}

void RandomizerEngine::setValue (Key key, int value)
{
    {
        const std::scoped_lock lock (mutex);
        if (current() == nullptr || current()->sound[key] == cleaned (key, value))
            return;
        entryForEdit().sound[key] = cleaned (key, value);
        edits[key] = cleaned (key, value);
    }
    signal();
    onChanged();
}

//==============================================================================
void RandomizerEngine::keep()
{
    {
        const std::scoped_lock lock (mutex);
        if (current() == nullptr || current()->find != 0)
            return;
        const auto number = freeNumber (finds);
        if (number == 0)
        {
            level = Level::warning;
            status = "There is room for " + juce::String (maxFinds) + " finds. Delete one first.";
        }
        else
        {
            auto& entry = history[position];
            entry.label = juce::String (profiles()[(std::size_t) settings.profile].label) + " " + juce::String (number);
            entry.find = number;
            finds[number] = { entry.label, entry.sound };
            editing = false;
            level = Level::good;
            status = "Kept as number " + juce::String (number) + ". Save your project to keep it.";
        }
    }
    onChanged();
}

void RandomizerEngine::rename (int number, const juce::String& name)
{
    {
        const std::scoped_lock lock (mutex);
        const auto found = finds.find (number);
        if (found == finds.end() || cleanName (name).isEmpty())
            return;
        found->second.name = cleanName (name);
        for (auto& entry : history)
            if (entry.find == number)
                entry.label = found->second.name;
    }
    onChanged();
}

void RandomizerEngine::remove (int number)
{
    {
        const std::scoped_lock lock (mutex);
        const auto found = finds.find (number);
        if (found == finds.end())
            return;
        deleted = *found;
        finds.erase (found);
        for (auto& entry : history)
            if (entry.find == number)
                entry.find = 0;
        level = Level::idle;
        status = "Deleted " + deleted->second.name + ".";
    }
    onChanged();
}

void RandomizerEngine::undelete()
{
    {
        const std::scoped_lock lock (mutex);
        if (! deleted)
            return;
        const auto number = finds.contains (deleted->first) ? freeNumber (finds) : deleted->first;
        if (number == 0)
            return;
        finds[number] = deleted->second;
        deleted.reset();
        level = Level::idle;
        status = finds[number].name + " is back as number " + juce::String (number) + ".";
    }
    onChanged();
}

int RandomizerEngine::importFinds (const juce::String& json)
{
    const auto file = juce::JSON::parse (json);
    const auto* list = file["favorites"].getArray();
    if (file["format"].toString() != favoritesFormat || list == nullptr)
        return -1;

    int added = 0;
    {
        const std::scoped_lock lock (mutex);
        for (const auto& item : *list)
        {
            Sound sound {};
            bool complete = true;
            for (std::size_t i = 0; i < numKeys; ++i)
            {
                const auto value = item["sound"][webId (i)];
                complete = complete && (value.isInt() || value.isInt64() || value.isDouble());
                sound[i] = cleaned ((Key) i, juce::roundToInt ((double) value));
            }
            const auto number = freeNumber (finds);
            if (! complete || number == 0)
                continue;
            const auto name = cleanName (item["name"].toString());
            finds[number] = { name.isEmpty() ? "Sound " + juce::String (number) : name, sound };
            ++added;
        }
    }
    onChanged();
    return added;
}

juce::String RandomizerEngine::exportFinds() const
{
    juce::Array<juce::var> list;
    {
        const std::scoped_lock lock (mutex);
        for (const auto& [number, find] : finds)
        {
            auto sound = std::make_unique<juce::DynamicObject>();
            for (std::size_t i = 0; i < numKeys; ++i)
                sound->setProperty (webId (i), (int) find.sound[i]);
            auto item = std::make_unique<juce::DynamicObject>();
            item->setProperty ("name", find.name);
            item->setProperty ("note", "");
            item->setProperty ("sound", sound.release());
            list.add (item.release());
        }
    }
    auto file = std::make_unique<juce::DynamicObject>();
    file->setProperty ("format", favoritesFormat);
    file->setProperty ("version", 1);
    file->setProperty ("favorites", list);
    return juce::JSON::toString (file.release());
}

//==============================================================================
void RandomizerEngine::sleep (std::optional<Clock::duration> time)
{
    dispatch_semaphore_wait (semaphore, time ? dispatch_time (DISPATCH_TIME_NOW, std::chrono::nanoseconds (*time).count()) : DISPATCH_TIME_FOREVER);
}

void RandomizerEngine::run()
{
    pthread_set_qos_class_self_np (QOS_CLASS_USER_INITIATED, 0);

    KnobListener listener ([this] (int channel, int controller, int value)
    {
        {
            const std::scoped_lock lock (mutex);
            if (channel != settings.channel - 1 || heard.size() > 1000)
                return;
            heard.emplace_back (controller, value);
        }
        signal();
    });
    auto nextPortCheck = Clock::now();
    recall::Port listeningTo;

    while (! stop)
    {
        std::unique_lock lock (mutex);
        const auto input = settings.input;
        if (input != listeningTo || (input.isSet() && Clock::now() >= nextPortCheck))
        {
            lock.unlock();                           // the listener's callback uses the mutex
            const auto connected = listener.connect (input);
            listeningTo = input;
            nextPortCheck = Clock::now() + portCheck;
            lock.lock();
            hearsSynth = connected;
        }

        const auto before = current() != nullptr ? std::optional (*current()) : std::nullopt;
        const auto work = collect();
        const auto changed = before != (current() != nullptr ? std::optional (*current()) : std::nullopt);
        const auto settingsNow = settings;

        std::optional<Clock::duration> time;
        const auto wakeWithin = [&] (Clock::duration t) { time = time ? std::min (*time, t) : t; };
        if (waiting)        wakeWithin (50ms);       // to notice that the host has stopped
        if (input.isSet())  wakeWithin (portCheck);
        if (openAt)         wakeWithin (std::max<Clock::duration> (*openAt - Clock::now(), 1ms));
        lock.unlock();

        if (changed)
            onChanged();
        if (work.sound || ! work.values.empty())
            deliver (work, settingsNow);
        else
            sleep (time);
    }
}

RandomizerEngine::Work RandomizerEngine::collect()
{
    Work work;

    for (const auto& [controller, value] : std::exchange (heard, {}))
        if (const auto key = keyForCC (controller); key && current() != nullptr && current()->sound[*key] != cleaned (*key, value))
        {
            entryForEdit().sound[*key] = cleaned (*key, value);
            edits.erase (*key);
            if (lastSent)
                (*lastSent)[*key] = cleaned (*key, value);
        }

    const auto beatsNow = beats.load(), barsNow = bars.load();
    const auto beatPassed = beatsNow != beatsSeen, barPassed = barsNow != barsSeen;
    barsPassed += (int) (barsNow - barsSeen);
    beatsSeen = beatsNow;
    barsSeen = barsNow;

    for (const auto n = newCount.load(); newSeen != n; newSeen = n)
        requests.push_back ({ Action::newSound, 0 });
    for (const auto n = varyCount.load(); varySeen != n; varySeen = n)
        requests.push_back ({ Action::vary, 0 });

    const auto playingNow = isPlaying();
    if (playingNow && ! wasPlaying)
        barsPassed = 0;
    wasPlaying = playingNow;
    if (waiting && (! playingNow || barPassed || (beatPassed && settings.when != When::bar)))
        perform (*std::exchange (waiting, {}), work);

    for (const auto& r : std::exchange (requests, {}))
    {
        const auto isSearch = r.action != Action::back && r.action != Action::forward && r.action != Action::resend;
        if (isSearch && playingNow && settings.when != When::now)
            waiting = r;
        else
            perform (r, work);
    }

    if (const auto find = automatedFind.exchange (0); find != 0)
        perform ({ Action::showFind, find }, work);

    if (settings.autoBars > 0 && barsPassed >= settings.autoBars && playingNow)
        perform ({ settings.autoVaries && current() != nullptr ? Action::vary : Action::newSound, 0 }, work);

    if (openAt && Clock::now() >= *openAt)
    {
        openAt.reset();
        if (current() != nullptr && ! work.sound)
        {
            work.sound = current()->sound;
            work.isOpening = true;
        }
    }

    if (work.sound)
    {
        if (openAt)                                  // still waiting for the synth: keep trying with this sound
        {
            openAt.reset();
            work.isOpening = true;
        }
        level = Level::busy;
        status = "Sending...";
    }
    else
        work.values.assign (edits.begin(), edits.end());
    edits.clear();
    return work;
}

void RandomizerEngine::show (Entry entry, Work& work)
{
    if (! history.empty())
        history.resize (position + 1);
    history.push_back (std::move (entry));
    if (history.size() > maxHistory)
        history.erase (history.begin());
    position = history.size() - 1;
    editing = false;
    barsPassed = 0;
    work.sound = history[position].sound;
}

void RandomizerEngine::perform (const Request& request, Work& work)
{
    const auto profile = settings.profile;
    const auto& limits = profiles()[(std::size_t) profile].limits;
    const juce::String profileName = profiles()[(std::size_t) profile].label;
    const auto* now = current();

    switch (request.action)
    {
        case Action::newSound:
            show ({ randomizer::newSound ((std::uint32_t) random(), profile, now != nullptr ? &now->sound : nullptr, settings.locks), "New: " + profileName }, work);
            break;

        case Action::vary:
            if (now == nullptr)
                return perform ({ Action::newSound, 0 }, work);
            {
                Rng rng ((std::uint32_t) random());
                show ({ randomizer::vary (now->sound, amounts[settings.amount], rng, limits, settings.locks), withSuffix (now->label, suffixes[1]) }, work);
            }
            break;

        case Action::newGroup:
            if (now == nullptr)
                return perform ({ Action::newSound, 0 }, work);
            show ({ randomizer::newGroup (now->sound, (Group) request.argument, profile, (std::uint32_t) random()),
                    withSuffix (now->label, suffixes[2]) }, work);
            break;

        case Action::breed:
            if (finds.size() >= 2)
            {
                const auto a = std::next (finds.begin(), (long) (random() % finds.size()));
                auto b = std::next (finds.begin(), (long) (random() % (finds.size() - 1)));
                if (std::distance (finds.begin(), b) >= std::distance (finds.begin(), a))
                    ++b;
                show ({ randomizer::breed (a->second.sound, b->second.sound, (std::uint32_t) random(), limits),
                        a->second.name + " x " + b->second.name }, work);
            }
            break;

        case Action::showFind:
            if (const auto found = finds.find (request.argument); found != finds.end())
                show ({ found->second.sound, found->second.name, found->first }, work);
            break;

        case Action::back:
        case Action::forward:
            // Looking back at a sound that went by: do not replace it by the next one.
            settings.autoBars = 0;
            waiting.reset();
            if (request.action == Action::back ? position > 0 : position + 1 < history.size())
            {
                position = request.action == Action::back ? position - 1 : position + 1;
                editing = false;
                work.sound = history[position].sound;
            }
            break;

        case Action::resend:
            if (now != nullptr)
                work.sound = now->sound;
            break;
    }
}

void RandomizerEngine::deliver (const Work& work, const Settings& s)
{
    const auto report = [this] (Level newLevel, const juce::String& text)
    {
        const std::scoped_lock lock (mutex);
        level = newLevel;
        status = text;
    };

    std::uint32_t startedAt;
    std::optional<Sound> before;
    {
        const std::scoped_lock lock (mutex);
        startedAt = generation;
        before = lastSent;
    }

    std::vector<std::pair<std::uint8_t, std::uint8_t>> controllers;
    if (work.sound)
    {
        // What differs from the last sound goes first, so that the change is heard at once.
        controllers.emplace_back (unisonCC, (std::uint8_t) 0);
        for (const auto wanted : { true, false })
            for (std::size_t i = 0; i < numKeys; ++i)
                if ((! before || (*before)[i] != (*work.sound)[i]) == wanted)
                    controllers.emplace_back (parameters[i].cc, (*work.sound)[i]);
    }
    else
        for (const auto& [key, value] : work.values)
            controllers.emplace_back (parameters[key].cc, value);

    try
    {
        if (! s.output.isSet())
            return report (Level::warning, "Choose the port to the synth to hear this sound.");
        const auto available = recall::ports::outputs();
        const auto* port = recall::ports::find (available, s.output);
        if (port == nullptr)
            throw recall::NoReply (s.output.name + " is not connected.");

        recall::PortLink link (*port, {}, stop, [] (int, int) {});
        for (std::size_t i = 0; i < controllers.size(); ++i)
        {
            if (i > 0)
                link.wait (pauseMs);
            link.send ({ (std::uint8_t) (0xb0 | (s.channel - 1)), controllers[i].first, controllers[i].second });
        }

        const std::scoped_lock lock (mutex);
        if (work.sound)
            lastSent = work.sound;
        else if (lastSent)
            for (const auto& [key, value] : work.values)
                (*lastSent)[key] = value;
        if (generation == startedAt)
        {
            level = Level::good;
            status = work.isOpening ? "The synth is there, sound sent." : "Sent.";
        }
    }
    catch (const recall::Stopped&) {}
    catch (const std::exception& e)
    {
        const std::scoped_lock lock (mutex);
        if (generation != startedAt)
            return;
        level = Level::error;
        status = fromStd (e.what());
        if (work.isOpening && settings.output == s.output && Clock::now() < giveUp)
        {
            level = Level::warning;
            status = "Waiting for the synth. " + status;
            openAt = Clock::now() + retryTime;
        }
    }
}

//==============================================================================
juce::ValueTree RandomizerEngine::getState() const
{
    const std::scoped_lock lock (mutex);
    juce::ValueTree state ("Pro800Randomizer");
    const auto set = [&state] (const char* name, const juce::var& value) { state.setProperty (name, value, nullptr); };
    set ("version", 1);
    set ("outputId", settings.output.id);
    set ("output", fromStd (settings.output.name));
    set ("inputId", settings.input.id);
    set ("input", fromStd (settings.input.name));
    set ("channel", settings.channel);
    set ("sendOnOpen", settings.sendOnOpen);
    set ("profile", profiles()[(std::size_t) settings.profile].id);
    set ("amount", settings.amount);
    juce::String locks;
    for (auto l : settings.locks)
        locks << (l ? "1" : "0");
    set ("locks", locks);
    set ("when", (int) settings.when);
    set ("autoBars", settings.autoBars);
    set ("autoVaries", settings.autoVaries);
    if (const auto* entry = current())
    {
        set ("sound", toText (entry->sound));
        set ("label", entry->label);
        set ("find", entry->find);
    }
    for (const auto& [number, find] : finds)
        state.appendChild ({ "Find", { { "number", number }, { "name", find.name }, { "sound", toText (find.sound) } } }, nullptr);
    return state;
}

void RandomizerEngine::setState (const juce::ValueTree& state)
{
    if (! state.hasType ("Pro800Randomizer"))
        return;

    Settings s;
    s.output = { (int) state["outputId"], state["output"].toString().toStdString() };
    s.input = { (int) state["inputId"], state["input"].toString().toStdString() };
    s.channel = juce::jlimit (1, 16, (int) state.getProperty ("channel", 1));
    s.sendOnOpen = state.getProperty ("sendOnOpen", true);
    for (int p = 0; p < numProfiles; ++p)
        if (state["profile"].toString() == profiles()[(std::size_t) p].id)
            s.profile = p;
    s.amount = juce::jlimit (0, 2, (int) state.getProperty ("amount", 1));
    const auto locks = state["locks"].toString();
    for (int i = 0; i < numGroups; ++i)
        s.locks[(std::size_t) i] = locks.substring (i, i + 1) == "1";
    s.when = (When) juce::jlimit (0, 2, (int) state.getProperty ("when", 0));
    s.autoBars = juce::jlimit (0, 64, (int) state.getProperty ("autoBars", 0));
    s.autoVaries = state.getProperty ("autoVaries", false);

    Finds loaded;
    for (const auto& child : state)
        if (const int number = child["number"]; child.hasType ("Find") && number >= 1 && number <= maxFinds)
            if (const auto sound = fromText (child["sound"].toString()))
                loaded[number] = { cleanName (child["name"].toString()), *sound };

    {
        const std::scoped_lock lock (mutex);
        ++generation;
        const auto sameConnection = settings.output == s.output && settings.channel == s.channel;
        settings = s;
        finds = std::move (loaded);
        deleted.reset();
        history.clear();
        position = 0;
        editing = false;
        requests.clear();
        waiting.reset();
        edits.clear();
        heard.clear();
        barsPassed = 0;
        openAt.reset();
        level = Level::idle;
        status.clear();

        if (const auto sound = fromText (state["sound"].toString()))
        {
            const auto number = (int) state.getProperty ("find", 0);
            const auto found = finds.find (number);
            history.push_back ({ *sound, state["label"].toString(), found != finds.end() && found->second.sound == *sound ? number : 0 });

            // An undo in the host can load the sound that the synth already plays.
            if (s.sendOnOpen && s.output.isSet() && ! (sameConnection && lastSent == sound))
            {
                openAt = Clock::now() + settleTime;
                giveUp = *openAt + patience;
                level = Level::busy;
                status = "Project opened, sending the sound...";
            }
        }
    }
    signal();
}
