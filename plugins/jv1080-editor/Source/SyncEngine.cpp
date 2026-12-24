// SPDX-License-Identifier: GPL-3.0-only
#include "SyncEngine.h"

#include <map>
#include <utility>

using namespace std::chrono_literals;

namespace jv
{

namespace
{
    // Hosts can load a state several times in a row while a project opens.
    constexpr auto settleTime = 1500ms;
    constexpr auto partDelay  = 2500ms;   // the performance goes first: receiving it makes the JV load its own patches
    constexpr auto retryTime  = 5s;
    constexpr auto patience   = 15min;

    // Performances that still have to be sent, for each port, in all copies of the plug-in in this process.
    struct WaitingPerformances
    {
        std::mutex mutex;
        std::map<std::string, int> count;
        void add (const std::string& port, int n) { const std::scoped_lock lock (mutex); count[port] += n; }
        bool any (const std::string& port)        { const std::scoped_lock lock (mutex); return count[port] > 0; }
    };
    WaitingPerformances& waitingPerformances() { static WaitingPerformances w; return w; }

    bool samePatch (const Image& a, const Image& b)       { return std::equal (a.begin(), a.begin() + patchSize, b.begin()); }
    bool samePerformance (const Image& a, const Image& b) { return std::equal (a.begin() + patchSize, a.end(), b.begin() + patchSize); }
}

SyncEngine::SyncEngine (std::function<Image()> image)
    : currentImage (std::move (image)), known (initialImage()), semaphore (dispatch_semaphore_create (0)), thread ([this] { run(); })
{
}

SyncEngine::~SyncEngine()
{
    shutdown();
   #if ! __has_feature (objc_arc)
    dispatch_release (semaphore);
   #endif
}

void SyncEngine::shutdown()
{
    stop = true;
    wake();
    if (thread.joinable())
        thread.join();
    const std::scoped_lock lock (mutex);
    cancelOpening();
}

//==============================================================================
Settings SyncEngine::getSettings() const
{
    const std::scoped_lock lock (mutex);
    return settings;
}

SyncEngine::Status SyncEngine::getStatus() const
{
    const std::scoped_lock lock (mutex);
    return Clock::now() < statusEnds ? status : Status();
}

void SyncEngine::setStatus (Level level, std::string text)
{
    const std::scoped_lock lock (mutex);
    status = { level, std::move (text), 0 };
    statusEnds = level == Level::good ? Clock::now() + 6s : Clock::time_point::max();
}

void SyncEngine::cancelOpening()
{
    if (opening && ! opening->performancePort.empty())
        waitingPerformances().add (opening->performancePort, -1);
    opening.reset();
}

void SyncEngine::changeSettings (const std::function<void (Settings&)>& edit)
{
    {
        const std::scoped_lock lock (mutex);
        const auto before = settings;
        edit (settings);
        settings.unit = std::clamp (settings.unit, 17, 32);
        if (settings.part < -1 || settings.part > 15 || settings.part == 9)   // part 10 is the rhythm set
            settings.part = -1;
        if (settings == before)
            return;
        if (before.output != settings.output || before.input != settings.input || before.unit != settings.unit || before.part != settings.part)
        {
            // Another place: assume that it has this sound, until Send or Get. Do not replace anything by itself.
            cancelOpening();
            known = currentImage();
            complete = false;
            status = {};
            retryLive = {};
        }
    }
    wake();
}

void SyncEngine::change (const std::function<void()>& apply, bool patchOnSynth, bool perfOnSynth)
{
    {
        const std::scoped_lock lock (mutex);
        apply();
        const auto image = currentImage();
        if (patchOnSynth) std::copy (image.begin(), image.begin() + patchSize, known.begin());
        if (perfOnSynth)  std::copy (image.begin() + patchSize, image.end(), known.begin() + patchSize);
        if (patchOnSynth || perfOnSynth)
        {
            cancelOpening();
            complete = true;
        }
    }
    wake();
}

SyncEngine::Plan SyncEngine::planFor (const Settings& s, const Image& image) const
{
    const auto isPerformance = s.performance || s.part >= 0;
    const auto initial = initialImage();
    return { (s.part >= 0 || ! isPerformance) && ! samePatch (image, initial), isPerformance && ! samePerformance (image, initial), true, true };
}

void SyncEngine::load (const Settings& newSettings, const std::function<void()>& apply)
{
    {
        const std::scoped_lock lock (mutex);
        const auto old = std::exchange (settings, newSettings);
        const auto samePlace = old.output == settings.output && old.unit == settings.unit && old.part == settings.part;
        apply();
        const auto image = currentImage();
        const auto wasOpening = opening.has_value();
        cancelOpening();

        // An undo in the host loads a state too. If the JV has the whole sound already, the differences are enough.
        if (! (samePlace && complete && ! wasOpening))
        {
            status = {};
            known = image;
            complete = false;
            if (const auto plan = planFor (settings, image); settings.sendOnOpen && settings.output.isSet() && (plan.patch || plan.performance))
            {
                const auto due = Clock::now() + settleTime + (plan.performance ? 0ms : settings.part >= 0 ? partDelay : 0ms);
                opening = Opening { due, due + patience, plan.performance ? settings.output.name : std::string() };
                if (plan.performance)
                    waitingPerformances().add (opening->performancePort, 1);
                status = { Level::busy, "Project opened, sending the sound", 0 };
                statusEnds = Clock::time_point::max();
            }
        }
    }
    wake();
}

//==============================================================================
void SyncEngine::addJob (std::function<void()> job)
{
    {
        const std::scoped_lock lock (mutex);
        jobs.push_back (std::move (job));
    }
    wake();
}

void SyncEngine::run()
{
    while (! stop)
    {
        try
        {
            sendWhenOpened();
            sendDifferences();
        }
        catch (const Stopped&) { return; }

        std::function<void()> job;
        dispatch_time_t until = DISPATCH_TIME_FOREVER;
        {
            const std::scoped_lock lock (mutex);
            if (! jobs.empty())
            {
                job = std::move (jobs.front());
                jobs.pop_front();
            }
            else
            {
                auto next = Clock::time_point::max();
                if (opening)
                    next = opening->due;
                else if (retryLive > Clock::now())
                    next = retryLive;
                if (next != Clock::time_point::max())
                    until = dispatch_time (DISPATCH_TIME_NOW, std::max<std::int64_t> (1000000, std::chrono::nanoseconds (next - Clock::now()).count()));
            }
        }
        if (job)
        {
            try { job(); }
            catch (const Stopped&) { return; }
            continue;
        }
        dispatch_semaphore_wait (semaphore, until);
        while (dispatch_semaphore_wait (semaphore, DISPATCH_TIME_NOW) == 0) {}   // many controls may have moved
    }
}

std::unique_ptr<PortLink> SyncEngine::open (const Settings& s, bool withInput)
{
    const auto findPort = [] (const std::vector<Port>& available, const Port& wanted, const char* missing)
    {
        if (! wanted.isSet())
            throw Error (missing);
        if (const auto* found = ports::find (available, wanted))
            return *found;
        throw NoReply (wanted.name + " is not connected.");
    };
    const auto output = findPort (ports::outputs(), s.output, "Choose the port to the JV-1080 first.");
    const auto input = withInput ? findPort (ports::inputs(), s.input, "Choose the port from the JV-1080 first.") : Port();
    return std::make_unique<PortLink> (output, input, stop, [this] (int done, int total)
    {
        const std::scoped_lock lock (mutex);
        status.percent = 100 * done / total;
    });
}

void SyncEngine::sendDifferences()
{
    std::unique_ptr<PortLink> link;
    for (int sent = 0; sent < 8; ++sent)   // then let other copies of the plug-in and other work go first
    {
        Settings s;
        Run run;
        Bytes data;
        {
            const std::scoped_lock lock (mutex);
            if (opening || ! settings.live || ! settings.output.isSet() || Clock::now() < retryLive)
                return;
            s = settings;
            const auto image = currentImage();
            run = nextDifference (known, image, cursor);
            if (run.size == 0)
                return;
            const auto start = blockAt (run.block).start + run.offset;
            data.assign (image.begin() + start, image.begin() + start + run.size);
        }

        try
        {
            if (link == nullptr)
                link = open (s, false);
            {
                const std::scoped_lock lock (mutex);
                if (settings != s)
                    continue;
                const auto start = blockAt (run.block).start + run.offset;
                std::copy (data.begin(), data.end(), known.begin() + start);
                cursor = (start + run.size) % imageSize;
            }
            sendAndWait (*link, message ((std::uint8_t) (s.unit - 1), dt1, addressOf (run.block, s.part) + (std::uint32_t) run.offset, data));
        }
        catch (const Stopped&) { throw; }
        catch (const std::exception& e)
        {
            setStatus (Level::warning, e.what());
            const std::scoped_lock lock (mutex);
            for (auto& b : data)   // not received: any other value makes it differ again
                b ^= 0x7f;
            std::copy (data.begin(), data.end(), known.begin() + blockAt (run.block).start + run.offset);
            retryLive = Clock::now() + 2s;
            return;
        }

        const std::scoped_lock lock (mutex);
        if (retryLive != Clock::time_point())
        {
            retryLive = {};
            status = {};
        }
    }
    link.reset();
    std::this_thread::sleep_for (1ms);
    wake();
}

std::string SyncEngine::send (const Plan& plan, const Settings& s)
{
    const auto device = (std::uint8_t) (s.unit - 1);
    const auto hasInput = s.input.isSet();
    const auto link = open (s, hasInput);
    auto answers = hasInput;

    const auto mode = (std::uint8_t) (plan.performance || s.part >= 0 ? performanceMode : patchMode);
    if (plan.switchMode)
    {
        std::optional<std::uint8_t> now;
        if (hasInput)
        {
            try { now = jv::read (*link, device, panelMode, 1, plan.opening ? 2 : 1)[0]; }
            catch (const NoReply&)
            {
                if (plan.opening)
                    throw;
                answers = false;
            }
        }
        // Changing the mode makes the JV load its own patches again, so only do that when it is needed. When nobody can
        // tell, a single part leaves the mode alone: other tracks may have sent the other parts.
        if (now ? *now != mode : ! (plan.opening && s.part >= 0 && ! plan.performance))
        {
            sendAndWait (*link, message (device, dt1, panelMode, { mode }));
            link->wait (400);
        }
    }

    std::vector<int> blocks;
    if (plan.performance)
        for (int b = firstPerfBlock; b < numBlocks; ++b)
            blocks.push_back (b);
    if (plan.patch)
        for (int b = 0; b < firstPerfBlock; ++b)
            blocks.push_back (b);

    Bytes firstData, lastData;
    for (std::size_t i = 0; i < blocks.size(); ++i)
    {
        if (blocks[i] == 0 && i > 0)
            link->wait (400);   // the JV loads the patches of the parts first
        const auto block = blockAt (blocks[i]);
        Bytes data;
        {
            const std::scoped_lock lock (mutex);
            if (settings.output != s.output || settings.part != s.part)
                throw Error ("The connection changed. Nothing more was sent.");
            const auto image = currentImage();
            data.assign (image.begin() + block.start, image.begin() + block.start + block.size);
            std::copy (data.begin(), data.end(), known.begin() + block.start);
        }
        sendAndWait (*link, message (device, dt1, addressOf (blocks[i], s.part), data));
        link->progress ((int) i + 1, (int) blocks.size());
        if (i == 0) firstData = data;
        lastData = data;
    }
    {
        const std::scoped_lock lock (mutex);
        complete = true;
    }

    if (! hasInput)
        return "Sent. Choose a From JV port to have it checked.";
    if (! answers)
        return "Sent, but the JV-1080 does not answer. Check the cable from its MIDI OUT.";
    if (jv::read (*link, device, addressOf (blocks.front(), s.part), (std::uint32_t) firstData.size()) != firstData
        || jv::read (*link, device, addressOf (blocks.back(), s.part), (std::uint32_t) lastData.size()) != lastData)
        throw Error ("Sent, but the JV-1080 reports a different sound. Send it again.");
    return "Sent and checked.";
}

void SyncEngine::sendWhenOpened()
{
    Settings s;
    Plan plan;
    Clock::time_point due;
    {
        const std::scoped_lock lock (mutex);
        if (! opening || Clock::now() < opening->due)
            return;
        s = settings;
        plan = planFor (s, currentImage());
        due = opening->due;
        if (! plan.performance && s.part >= 0 && waitingPerformances().any (s.output.name))
        {
            opening->due = Clock::now() + 500ms;
            return;
        }
    }

    const auto finish = [&] (Level level, std::string text, bool again)
    {
        {
            const std::scoped_lock lock (mutex);
            if (! opening || opening->due != due)
                return;                         // the host loaded another state, or someone pressed Get
            if (again && Clock::now() < opening->giveUp)
                opening->due = Clock::now() + retryTime;
            else
                cancelOpening();
        }
        setStatus (level, std::move (text));
    };

    try
    {
        if (plan.patch || plan.performance)
            finish (Level::good, send (plan, s), false);
        else
            finish (Level::idle, {}, false);
    }
    catch (const Stopped&) { throw; }
    catch (const NoReply& e)        { finish (Level::warning, std::string ("Waiting for the JV-1080. ") + e.what(), true); }
    catch (const std::exception& e) { finish (Level::error, e.what(), false); }
}

//==============================================================================
void SyncEngine::sendAll (bool performance, bool switchMode, Done whenDone)
{
    addJob ([this, performance, switchMode, done = std::move (whenDone)]
    {
        auto s = getSettings();
        const Plan plan { ! performance || s.part >= 0, performance, switchMode, false };
        {
            const std::scoped_lock lock (mutex);
            cancelOpening();
        }
        setStatus (Level::busy, "Sending");
        try
        {
            const auto text = send (plan, s);
            setStatus (Level::good, text);
            done (text, {});
        }
        catch (const Stopped&) { throw; }
        catch (const std::exception& e)
        {
            setStatus (Level::error, e.what());
            done ({}, e.what());
        }
    });
}

void SyncEngine::read (std::vector<BlockRequest> list, ReadDone whenDone)
{
    addJob ([this, requests = std::move (list), done = std::move (whenDone)]
    {
        const auto s = getSettings();
        setStatus (Level::busy, "Reading");
        try
        {
            const auto link = open (s, true);
            std::vector<Bytes> result;
            for (const auto& r : requests)
            {
                result.push_back (jv::read (*link, (std::uint8_t) (s.unit - 1), r.address, r.size));
                link->progress ((int) result.size(), (int) requests.size());
            }
            setStatus (Level::idle, {});
            done (std::move (result), {});
        }
        catch (const Stopped&) { throw; }
        catch (const std::exception& e)
        {
            setStatus (Level::error, e.what());
            done ({}, e.what());
        }
    });
}

void SyncEngine::write (std::vector<Bytes> list, Done whenDone)
{
    addJob ([this, messages = std::move (list), done = std::move (whenDone)]
    {
        setStatus (Level::busy, "Writing");
        try
        {
            const auto link = open (getSettings(), false);
            for (std::size_t i = 0; i < messages.size(); ++i)
            {
                sendAndWait (*link, messages[i]);
                link->progress ((int) i + 1, (int) messages.size());
            }
            setStatus (Level::good, "Written.");
            done ("Written.", {});
        }
        catch (const Stopped&) { throw; }
        catch (const std::exception& e)
        {
            setStatus (Level::error, e.what());
            done ({}, e.what());
        }
    });
}

void SyncEngine::play (const Bytes& shortMessage)
{
    try { ports::sendNow (getSettings().output, shortMessage); }
    catch (const std::exception& e) { setStatus (Level::warning, e.what()); }
}

} // namespace jv
