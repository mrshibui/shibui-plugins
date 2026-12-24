// SPDX-License-Identifier: GPL-3.0-only
#include "RecallEngine.h"
#include "Jv1080.h"
#include "Pro800.h"

using namespace std::chrono_literals;
using recall::SynthType;

namespace
{
    // Hosts can load a state several times in a row while a project opens.
    constexpr auto settleTime = 1500ms;
    constexpr auto retryTime  = 5s;
    constexpr auto patience   = 15min;

    juce::String synthName (SynthType t) { return t == SynthType::jv1080 ? "JV-1080" : "PRO-800"; }
    const char* synthId (SynthType t)    { return t == SynthType::jv1080 ? "jv1080" : "pro800"; }
    bool isValid (const recall::Sound& s) { return s.synth == SynthType::jv1080 ? recall::jv1080::isValid (s) : recall::pro800::isValid (s); }
}

RecallEngine::RecallEngine (std::function<void()> callback)
    : onStored (std::move (callback)), thread ([this] { run(); })
{
}

RecallEngine::~RecallEngine() { shutdown(); }

void RecallEngine::shutdown()
{
    {
        const std::scoped_lock lock (mutex);
        stop = true;
    }
    wake.notify_all();
    if (thread.joinable())
        thread.join();
}

RecallEngine::View RecallEngine::getView() const
{
    const std::scoped_lock lock (mutex);
    View v { settings, {}, {}, status, level, percent, stored.has_value(), busy };
    if (stored)
    {
        v.name = juce::String::fromUTF8 (stored->sound.name.c_str());
        v.details = synthName (stored->sound.synth) + "  " + juce::String (stored->sound.kind) + "  " + stored->time;
    }
    return v;
}

void RecallEngine::changeSettings (const std::function<void (Settings&)>& change)
{
    const std::scoped_lock lock (mutex);
    const auto before = settings;
    change (settings);
    if (settings == before)
        return;
    if (job == Job::sendOnOpen)     // the person is choosing another connection: do not send by itself any more
        job = Job::none;
    if (! busy)
    {
        status.clear();
        level = Level::idle;
    }
}

void RecallEngine::start (Job newJob)
{
    const std::scoped_lock lock (mutex);
    if (busy)
        return;
    job = newJob;
    due = Clock::now();
    wake.notify_all();
}

void RecallEngine::store() { start (Job::store); }
void RecallEngine::send()  { start (Job::send); }

void RecallEngine::setStatus (Level newLevel, juce::String text)
{
    const std::scoped_lock lock (mutex);
    level = newLevel;
    status = std::move (text);
}

void RecallEngine::run()
{
    std::unique_lock lock (mutex);
    while (! stop)
    {
        if (job == Job::none)
        {
            wake.wait (lock);
            continue;
        }
        if (Clock::now() < due)
        {
            wake.wait_until (lock, due);
            continue;
        }

        const auto current = std::exchange (job, Job::none);
        const auto settingsNow = settings;
        const auto soundNow = stored;
        const auto generationNow = generation;
        busy = true;
        percent = 0;
        level = Level::busy;
        status = current == Job::store ? "Reading the synth..." : "Sending to the synth...";
        lock.unlock();

        bool retry = false;
        try
        {
            perform (current, settingsNow, soundNow, generationNow);
        }
        catch (const recall::Stopped&) {}
        catch (const recall::NoReply& e)
        {
            retry = current == Job::sendOnOpen;
            if (retry)
                setStatus (Level::warning, "Waiting for the " + synthName (settingsNow.synth) + "... " + juce::String (e.what()));
            else
                setStatus (Level::error, e.what());
        }
        catch (const std::exception& e) { setStatus (Level::error, e.what()); }

        lock.lock();
        busy = false;
        if (retry && job == Job::none && generation == generationNow && settings == settingsNow)
        {
            if (Clock::now() < giveUp)
            {
                job = Job::sendOnOpen;
                due = Clock::now() + retryTime;
            }
            else
            {
                level = Level::error;
                status = "No reply from the " + synthName (settingsNow.synth) + ". Press Send when it is on.";
            }
        }
    }
}

void RecallEngine::perform (Job current, const Settings& s, const std::optional<Stored>& sound, std::uint32_t startedAt)
{
    if (current != Job::store && ! sound)
        throw recall::Error ("Nothing is stored yet.");
    if (current != Job::store && sound->sound.synth != s.synth)
        throw recall::Error ("The stored sound is for the " + synthName (sound->sound.synth).toStdString() + ".");
    if (! s.output.isSet())
        throw recall::Error ("Choose the port to the synth first.");
    if (! s.input.isSet() && (current == Job::store || s.synth == SynthType::pro800))
        throw recall::Error ("Choose the port from the synth first.");

    const auto findPort = [] (const std::vector<recall::Port>& available, const recall::Port& wanted)
    {
        if (! wanted.isSet())
            return recall::Port();
        if (const auto* found = recall::ports::find (available, wanted))
            return *found;
        throw recall::NoReply (wanted.name + " is not connected.");
    };
    recall::PortLink link (findPort (recall::ports::outputs(), s.output), findPort (recall::ports::inputs(), s.input), stop,
                           [this] (int done, int total)
                           {
                               const std::scoped_lock lock (mutex);
                               percent = 100 * done / total;
                           });
    const auto device = (std::uint8_t) (s.unit - 1);

    if (current == Job::store)
    {
        auto captured = s.synth == SynthType::jv1080 ? recall::jv1080::capture (link, device) : recall::pro800::capture (link);
        {
            const std::scoped_lock lock (mutex);
            if (generation != startedAt)
                return;   // the host loaded another state in the meantime: keep that
            lastSent = captured.blocks;
            stored = Stored { std::move (captured), juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M") };
            level = Level::good;
            status = "Stored. Save your project to keep it.";
        }
        onStored();
        return;
    }

    {
        // Until this is done, or when it stops halfway, no sound is known to be on the synth.
        const std::scoped_lock lock (mutex);
        lastSent.clear();
    }
    const auto outcome = s.synth == SynthType::jv1080 ? recall::jv1080::restore (link, device, sound->sound, s.input.isSet())
                                                      : recall::pro800::restore (link, sound->sound);
    const std::scoped_lock lock (mutex);
    lastSent = sound->sound.blocks;
    if (generation != startedAt)
        return;
    level = outcome.exact ? Level::good : Level::warning;
    status = outcome.message;
}

//==============================================================================
juce::ValueTree RecallEngine::getState() const
{
    const std::scoped_lock lock (mutex);
    juce::ValueTree state ("TotalRecall");
    state.setProperty ("version", 1, nullptr);
    state.setProperty ("synth", synthId (settings.synth), nullptr);
    state.setProperty ("unit", settings.unit, nullptr);
    state.setProperty ("outputId", settings.output.id, nullptr);
    state.setProperty ("output", juce::String::fromUTF8 (settings.output.name.c_str()), nullptr);
    state.setProperty ("inputId", settings.input.id, nullptr);
    state.setProperty ("input", juce::String::fromUTF8 (settings.input.name.c_str()), nullptr);
    state.setProperty ("sendOnOpen", settings.sendOnOpen, nullptr);

    if (stored)
    {
        juce::ValueTree sound ("Sound");
        sound.setProperty ("synth", synthId (stored->sound.synth), nullptr);
        sound.setProperty ("name", juce::String::fromUTF8 (stored->sound.name.c_str()), nullptr);
        sound.setProperty ("kind", juce::String (stored->sound.kind), nullptr);
        sound.setProperty ("time", stored->time, nullptr);
        for (const auto& block : stored->sound.blocks)
            sound.appendChild ({ "Block", { { "address", (int) block.address },
                                            { "data", juce::String::toHexString (block.data.data(), (int) block.data.size(), 0) } } }, nullptr);
        state.appendChild (sound, nullptr);
    }
    return state;
}

void RecallEngine::setState (const juce::ValueTree& state)
{
    if (! state.hasType ("TotalRecall"))
        return;

    const auto synthFrom = [] (const juce::ValueTree& t) { return t["synth"].toString() == "pro800" ? SynthType::pro800 : SynthType::jv1080; };
    Settings s;
    s.synth = synthFrom (state);
    s.unit = juce::jlimit (17, 32, (int) state.getProperty ("unit", 17));
    s.output = { (int) state["outputId"], state["output"].toString().toStdString() };
    s.input = { (int) state["inputId"], state["input"].toString().toStdString() };
    s.sendOnOpen = state.getProperty ("sendOnOpen", true);

    std::optional<Stored> loaded;
    if (const auto tree = state.getChildWithName ("Sound"); tree.isValid())
    {
        loaded = Stored { { synthFrom (tree), tree["name"].toString().toStdString(), tree["kind"].toString().toStdString(), {} }, tree["time"].toString() };
        for (const auto& child : tree)
        {
            juce::MemoryBlock data;
            data.loadFromHexString (child["data"].toString());
            const auto* bytes = static_cast<const std::uint8_t*> (data.getData());
            loaded->sound.blocks.push_back ({ (std::uint32_t) (int) child["address"], recall::Bytes (bytes, bytes + data.getSize()) });
        }
    }

    const std::scoped_lock lock (mutex);
    settings = s;
    ++generation;
    level = Level::idle;
    status.clear();
    job = Job::none;
    stored.reset();
    if (! loaded)
        return;
    if (! isValid (loaded->sound))
    {
        level = Level::error;
        status = "The sound stored in this project is damaged.";
        return;
    }

    stored = std::move (loaded);
    if (s.sendOnOpen && s.output.isSet() && stored->sound.synth == s.synth && stored->sound.blocks != lastSent)
    {
        job = Job::sendOnOpen;
        due = Clock::now() + settleTime;
        giveUp = due + patience;
        level = Level::busy;
        status = "Project opened, sending the sound...";
        wake.notify_all();
    }
}
