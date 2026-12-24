// SPDX-License-Identifier: GPL-3.0-only
#include "MorphEngine.h"
#include "Jv1080.h"

#include <pthread/qos.h>

using namespace std::chrono_literals;
using recall::SynthType;

namespace
{
    constexpr auto settleTime = 1500ms;   // hosts can load a state several times in a row while a project opens
    constexpr auto retryTime  = 5s;
    constexpr auto patience   = 15min;
    constexpr auto ownStep    = 20ms;     // when the host does not run the plug-in
    constexpr auto restTime   = 400ms;    // a morph that does not move for this long stands still
    constexpr auto lastWords  = 1500ms;   // the longest that closing the plug-in may take

    // The pause after a message, in ms. Roland asks for about 20 ms (JV-1010 manual); a JV-2080 was measured to take
    // 10 ms. The PRO-800 is not documented: the web version of the Randomizer uses 3 ms.
    constexpr int jvPause[] { 40, 20, 10 }, proPause[] { 10, 5, 3 };

    // The most bytes of sound in one message. A note that comes at the same moment waits 11, 14 or 19 ms.
    constexpr int jvLongest[] { 24, 32, 48 };

    const char* synthId (SynthType t) { return t == SynthType::jv1080 ? "jv1080" : "pro800"; }
    juce::String fromStd (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

    // Both kinds of sound are kept as Total Recall keeps them. For the JV-1080: always a patch, at the address of Patch mode.
    bool isValid (const recall::Sound& s)
    {
        return s.synth == SynthType::pro800 ? recall::pro800::isValid (s)
                                            : recall::jv1080::isValid (s) && s.blocks[0].data[0] == recall::jv1080::patch;
    }

    morph::jv::Patch patchOf (const recall::Sound& s)
    {
        morph::jv::Patch patch {};
        auto at = patch.begin();
        for (std::size_t i = 1; i < s.blocks.size(); ++i)
            at = std::copy (s.blocks[i].data.begin(), s.blocks[i].data.end(), at);
        return patch;
    }

    std::uint32_t patchAddress (int part)
    {
        using recall::jv1080::address;
        return part < 0 ? address (3, 0, 0, 0) : address (2, (std::uint32_t) part, 0, 0);
    }

    std::uint32_t blockAddress (int part, int block)
    {
        return patchAddress (part) + (block == 0 ? 0u : recall::jv1080::address (0, 0, 0x10 + 2 * (std::uint32_t) (block - 1), 0));
    }

    recall::Bytes bytesOf (const morph::Image& image, int start, int size)
    {
        recall::Bytes data;
        for (int i = start; i < start + size; ++i)
            data.push_back ((std::uint8_t) (image[(std::size_t) i] & 0x7f));
        return data;
    }

    recall::Sound captureJv (recall::Link& link, const MorphEngine::Settings& s)
    {
        using namespace recall::jv1080;
        const auto device = (std::uint8_t) (s.unit - 1);
        const auto wanted = s.part < 0 ? patch : performance;
        const auto mode = [&] { return read (link, device, { panelMode, 1 })[0]; };
        if (mode() != wanted)
            throw recall::Error (s.part < 0 ? "The JV-1080 is not in Patch mode. Press PATCH on the synth, or choose a part."
                                            : "The JV-1080 is not in Performance mode. Press PERFORM on the synth, or choose Patch mode.");
        recall::Sound sound { SynthType::jv1080, {}, "Patch", { { panelMode, { patch } } } };
        for (int b = 0; b < 5; ++b)
            sound.blocks.push_back ({ blockAddress (-1, b), read (link, device, { blockAddress (s.part, b), (std::uint32_t) morph::jv::blockSize (b) }) });
        if (mode() != wanted)
            throw recall::Error ("The JV-1080 changed mode while it was being read. Store again.");
        const auto& common = sound.blocks[1].data;
        sound.name = recall::trimmed ({ common.begin(), common.begin() + 12 });
        return sound;
    }
}

MorphEngine::MorphEngine (std::function<void()> callback)
    : onChanged (std::move (callback)), thread ([this] { run(); })
{
}

MorphEngine::~MorphEngine()
{
    shutdown();
    dispatch_release (semaphore);
}

void MorphEngine::shutdown()
{
    if (! thread.joinable())
        return;
    stop = true;
    wake();
    for (const auto end = Clock::now() + lastWords; ! finished && Clock::now() < end;)
        std::this_thread::sleep_for (2ms);
    abandon = true;
    thread.join();
}

//==============================================================================
void MorphEngine::moved()
{
    hasMoved = true;
    wake();
}

void MorphEngine::transport (const morph::MorphClock::Host& host, double seconds)
{
    lastBlock = juce::Time::getMillisecondCounter();
    lastBpm = host.bpm;
    lastBarLength = host.barLength;
    if (clock.advance (host, seconds))
        moved();
}

void MorphEngine::setPosition (double position)
{
    clock.hold (position);
    moved();
}

void MorphEngine::go()
{
    clock.go();
    moved();
}

//==============================================================================
MorphEngine::View MorphEngine::getView() const
{
    const std::scoped_lock lock (mutex);
    View v;
    v.settings = settings;
    v.status = status;
    v.level = level;
    v.busy = busy;
    for (std::size_t i = 0; i < 2; ++i)
        if (const auto& s = sides()[i])
        {
            v.hasSound[i] = true;
            v.names[i] = fromStd (s->name);
            v.details[i] = fromStd (s->kind);
        }
    if (plan)
    {
        v.hasPlan = true;
        v.marks = plan->marks;
        const auto amount = [] (int n, const char* one, const char* more) { return juce::String (n) + (n == 1 ? one : more); };
        v.note = amount (plan->gliding, " value glides", " values glide");
        if (! plan->marks.empty())
            v.note += ", voices change at the marks";
        else
            v.note += ", no voice has to change on the way";
        if (settings.synth == SynthType::pro800 && morph::pro::envelopeSpeedDiffers (sides()[0]->blocks[0].data, sides()[1]->blocks[0].data))
            v.note += ". Envelope speed stays as in A";
        if (settings.synth == SynthType::pro800
            && (morph::pro::hasUnison (sides()[0]->blocks[0].data) || morph::pro::hasUnison (sides()[1]->blocks[0].data)))
            v.note += ". Unison sounds different from the preset";
    }
    return v;
}

void MorphEngine::changeSettings (const std::function<void (Settings&)>& change)
{
    {
        const std::scoped_lock lock (mutex);
        const auto before = settings;
        change (settings);
        settings.unit = juce::jlimit (17, 32, settings.unit);
        settings.speed = juce::jlimit (0, 2, settings.speed);
        if (settings.part < -1 || settings.part > 15 || settings.part == 9)   // part 10 is the rhythm set
            settings.part = -1;
        if (settings == before)
            return;
        if (settings.synth != before.synth || settings.unit != before.unit || settings.part != before.part
            || settings.output != before.output || settings.input != before.input)
        {
            // Another place. Do not replace the sound there until the person asks for it or moves the morph.
            ++epoch;
            prepared = gaveUp = halfSent = false;
            prepareAt.reset();
            hasMoved = false;
            status.clear();
            level = Level::idle;
        }
        if (settings.synth != before.synth || settings.pitchGlides != before.pitchGlides)
            makePlan();
    }
    wake();
    onChanged();
}

void MorphEngine::store (int side)
{
    {
        const std::scoped_lock lock (mutex);
        if (busy)
            return;
        storeRequest = side;
        gaveUp = false;
    }
    wake();
}

void MorphEngine::send()
{
    {
        const std::scoped_lock lock (mutex);
        if (! plan)
            return;
        prepareSoon (0s);
    }
    wake();
}

void MorphEngine::swap()
{
    {
        const std::scoped_lock lock (mutex);
        ++epoch;
        std::swap (sides()[0], sides()[1]);
        makePlan();
        clock.hold (1.0 - clock.position());   // the synth goes on with the sound that it has
    }
    moved();
    onChanged();
}

void MorphEngine::makePlan()
{
    plan.reset();
    const auto& [a, b] = sides();
    if (! a || ! b)
        return;
    if (settings.synth == SynthType::jv1080)
        plan = morph::jv::makePlan (patchOf (*a), patchOf (*b), settings.pitchGlides);
    else
        plan = morph::pro::makePlan (morph::pro::controllersOf (a->blocks[0].data), morph::pro::controllersOf (b->blocks[0].data), settings.pitchGlides);
}

void MorphEngine::prepareSoon (Clock::duration delay)
{
    gaveUp = false;
    prepareAt = Clock::now() + delay;
    giveUp = *prepareAt + patience;
}

//==============================================================================
// Logic does not run a MIDI FX on a track without an instrument. The morph has to move there too.
bool MorphEngine::moveWithoutHost()
{
    const auto now = Clock::now();
    const auto hostIsSilent = juce::Time::getMillisecondCounter() - lastBlock.load() > 300;
    const auto moves = hostIsSilent && clock.isMoving();
    if (moves && ownTime && clock.advance ({ false, 0.0, 0.0, lastBarLength, lastBpm }, std::chrono::duration<double> (now - *ownTime).count()))
    {
        hasMoved = true;
        if (! clock.isMoving())
            onChanged();   // arrived
    }
    ownTime = moves ? std::optional (now) : std::nullopt;
    return hostIsSilent;
}

void MorphEngine::run()
{
    pthread_set_qos_class_self_np (QOS_CLASS_USER_INITIATED, 0);

    while (! stop)
    {
        const auto now = Clock::now();
        const auto hostIsSilent = moveWithoutHost();
        const auto rest = untilRest();

        int storeNow = -1;
        bool prepareNow = false;
        Settings s;
        std::uint32_t startedAt;
        std::optional<Clock::duration> time;
        {
            const std::scoped_lock lock (mutex);
            s = settings;
            startedAt = epoch;
            storeNow = std::exchange (storeRequest, -1);
            if (hasMoved.exchange (false) && plan && ! prepared && ! prepareAt && ! gaveUp && settings.output.isSet())
                prepareSoon (0s);
            if (storeNow < 0 && prepareAt)
            {
                if (now >= *prepareAt)
                {
                    prepareAt.reset();
                    prepareNow = plan.has_value();
                }
                else
                    time = *prepareAt - now;
            }
            if (storeNow >= 0 || prepareNow)
            {
                busy = true;
                level = Level::busy;
                status = storeNow >= 0 ? "Reading the synth..." : "Getting the synth ready...";
            }
        }

        try
        {
            if (storeNow >= 0)
                capture (storeNow, s, startedAt);
            else if (prepareNow)
                prepare (s, startedAt);
            else if (sendDifferences())
                continue;
        }
        catch (const recall::Stopped&)   { break; }
        catch (const std::exception& e) { failed (e, storeNow < 0 && dynamic_cast<const recall::NoReply*> (&e) != nullptr, startedAt); }

        if (storeNow >= 0 || prepareNow)
        {
            const std::scoped_lock lock (mutex);
            busy = false;
            continue;
        }

        if (rest)
            time = time ? std::min (*time, *rest) : *rest;
        if (clock.isMoving() && hostIsSilent)
            time = time ? std::min<Clock::duration> (*time, ownStep) : Clock::duration (ownStep);
        else if (clock.isMoving())
            time = time ? std::min<Clock::duration> (*time, 300ms) : Clock::duration (300ms);
        dispatch_semaphore_wait (semaphore, time ? dispatch_time (DISPATCH_TIME_NOW, std::max<std::int64_t> (1000000, std::chrono::nanoseconds (*time).count()))
                                                 : DISPATCH_TIME_FOREVER);
        while (dispatch_semaphore_wait (semaphore, DISPATCH_TIME_NOW) == 0) {}
    }
    leaveAudible();
    finished = true;
}

std::optional<MorphEngine::Clock::duration> MorphEngine::untilRest()
{
    const auto now = Clock::now();
    if (const auto p = clock.position(); p < lastPosition || p > lastPosition)
    {
        lastPosition = p;
        movedAt = now;
    }
    const auto left = movedAt + restTime - now;
    rests = left <= 0s;
    const std::scoped_lock lock (mutex);
    if (rests || ! prepared || ! plan || plan->at (lastPosition) == plan->at (lastPosition, false))
        return {};
    return left + 1ms;
}

// The plug-in closes. A morph can stop just when a voice is silent, or when half of a sound was sent. When the synth has
// what it should have, nothing is sent: the person may have chosen another sound on it.
void MorphEngine::leaveAudible()
{
    const std::scoped_lock lock (mutex);
    if (! plan || ! (prepared || halfSent))
        return;
    const auto image = plan->at (clock.position(), false);
    if (prepared && known == image)
        return;
    try
    {
        const auto outputs = recall::ports::outputs();
        const auto* output = recall::ports::find (outputs, settings.output);
        if (output == nullptr)
            return;
        recall::PortLink link (*output, {}, abandon, [] (int, int) {});
        if (settings.synth == SynthType::jv1080)
        {
            for (int b = 0; b < 5; ++b)
            {
                const auto from = image.begin() + morph::jv::blockStart (b);
                if (! prepared || ! std::equal (from, from + morph::jv::blockSize (b), known.begin() + morph::jv::blockStart (b)))
                    recall::jv1080::write (link, (std::uint8_t) (settings.unit - 1),
                                           { blockAddress (settings.part, b), bytesOf (image, morph::jv::blockStart (b), morph::jv::blockSize (b)) });
            }
        }
        else
            for (std::size_t cc = 0; cc < image.size(); ++cc)
                if (image[cc] >= 0 && (! prepared || known[cc] != image[cc]))
                {
                    link.send ({ (std::uint8_t) (0xb0 | channel), (std::uint8_t) cc, (std::uint8_t) image[cc] });
                    link.wait (4);
                }
    }
    catch (const std::exception&) {}   // the synth is gone, or it takes too long
}

void MorphEngine::failed (const std::exception& e, bool tryAgain, std::uint32_t startedAt)
{
    const std::scoped_lock lock (mutex);
    if (epoch != startedAt)
        return;
    prepared = false;   // the synth may have been switched off in between
    level = Level::error;
    status = fromStd (e.what());
    if (! tryAgain)
    {
        gaveUp = true;
        return;
    }
    const auto now = Clock::now();
    if (! giveUp)
        giveUp = now + patience;
    if (now < *giveUp)
    {
        level = Level::warning;
        status = "Waiting for the synth. " + status;
        prepareAt = now + retryTime;
    }
    else
        gaveUp = true;
}

std::unique_ptr<recall::PortLink> MorphEngine::open (const Settings& s, bool withInput)
{
    const auto findPort = [] (const std::vector<recall::Port>& available, const recall::Port& wanted, const char* missing)
    {
        if (! wanted.isSet())
            throw recall::Error (missing);
        if (const auto* found = recall::ports::find (available, wanted))
            return *found;
        throw recall::NoReply (wanted.name + " is not connected.");
    };
    const auto output = findPort (recall::ports::outputs(), s.output, "Choose the port to the synth first.");
    const auto input = withInput ? findPort (recall::ports::inputs(), s.input, "Choose the port from the synth first.") : recall::Port();
    return std::make_unique<recall::PortLink> (output, input, stop, [] (int, int) {});
}

void MorphEngine::capture (int side, const Settings& s, std::uint32_t startedAt)
{
    auto captured = s.synth == SynthType::jv1080 ? captureJv (*open (s, true), s) : recall::pro800::capture (*open (s, true));
    {
        const std::scoped_lock lock (mutex);
        if (epoch != startedAt)
            return;
        ++epoch;
        sides()[(std::size_t) side] = std::move (captured);
        makePlan();
        clock.hold (side);   // this is the sound that the synth plays now
        hasMoved = false;
        prepared = false;
        prepareAt.reset();
        level = Level::good;
        status = juce::String (side == 0 ? "A" : "B") + " stored. " + (plan ? "Move the slider or press Go." : side == 0 ? "Now store B." : "Now store A.");
        if (plan && s.synth == SynthType::jv1080)
        {
            const auto patch = patchOf (*sides()[(std::size_t) side]);
            known.assign (patch.begin(), patch.end());
            prepared = true;
        }
        else if (plan)
            prepareSoon (0s);
    }
    onChanged();
}

// Brings the whole sound to the synth, once. After this only the differences are sent.
void MorphEngine::prepare (const Settings& s, std::uint32_t startedAt)
{
    morph::Image image;
    recall::Sound a;
    {
        const std::scoped_lock lock (mutex);
        if (! plan)
            return;
        prepared = false;
        image = plan->at (clock.position(), false);
        a = *sides()[0];
    }

    const auto startsSending = [this, startedAt] (std::uint8_t onChannel)
    {
        const std::scoped_lock lock (mutex);
        halfSent = epoch == startedAt;
        channel = onChannel;
    };
    auto newLevel = Level::good;
    juce::String text ("Ready.");
    std::uint8_t newChannel = 0;

    if (s.synth == SynthType::jv1080)
    {
        using namespace recall::jv1080;
        const auto device = (std::uint8_t) (s.unit - 1);
        const auto link = open (s, s.input.isSet());
        const recall::Block mode { panelMode, { (std::uint8_t) (s.part < 0 ? patch : performance) } };
        if (! s.input.isSet() || read (*link, device, { panelMode, 1 }, 2) != mode.data)
        {
            write (*link, device, mode);
            link->wait (400);   // the JV loads its own patch or performance first
        }
        startsSending (0);
        for (int b = 0; b < 5; ++b)
            write (*link, device, { blockAddress (s.part, b), bytesOf (image, morph::jv::blockStart (b), morph::jv::blockSize (b)) });

        if (! s.input.isSet())
            text = "Sent. Choose a From port to have it checked.";
        else if (read (*link, device, { blockAddress (s.part, 4), morph::jv::toneSize }) != bytesOf (image, morph::jv::blockStart (4), morph::jv::toneSize))
        {
            newLevel = Level::warning;
            text = "Sent, but the JV-1080 reports a different sound. Press Send again.";
        }
    }
    else
    {
        using namespace recall::pro800;
        const auto link = open (s, true);
        const auto now = readSettings (*link);
        if ((byteAt (now, 21) & 2) == 0)
            throw recall::Error ("The PRO-800 does not listen to controllers. Set MIDI CC Mode to RX or TX & RX.");
        newChannel = receiveChannel (*link, now);
        const auto& [number, data] = a.blocks[0];
        if (readPreset (*link, number) == data)
            select (*link, now, number);   // for everything that has no controller
        else
        {
            newLevel = Level::warning;
            text = "Ready, but preset " + juce::String (presetLabel (number)) + " was changed on the synth, so this is close to A, not exact.";
        }
        link->wait (300);
        startsSending (newChannel);
        for (std::size_t cc = 0; cc < image.size(); ++cc)
            if (image[cc] >= 0)
            {
                link->send ({ (std::uint8_t) (0xb0 | newChannel), (std::uint8_t) cc, (std::uint8_t) image[cc] });
                link->wait (8);
            }
    }

    const std::scoped_lock lock (mutex);
    halfSent = false;
    if (epoch != startedAt)
    {
        if (plan && settings == s)    // the sounds changed on the way: send those
            prepareSoon (0s);
        return;
    }
    known = image;
    channel = newChannel;
    prepared = true;
    giveUp.reset();
    gaveUp = false;
    level = newLevel;
    status = text;
}

// Sends a few messages. Returns false when the synth has everything.
bool MorphEngine::sendDifferences()
{
    std::unique_ptr<recall::PortLink> link;
    for (int sent = 0; sent < 8; ++sent)   // then let other plug-ins and other work go first
    {
        Settings s;
        recall::Bytes message;
        int pause = 0;
        std::uint32_t startedAt;
        {
            const std::scoped_lock lock (mutex);
            if (! prepared || ! plan || storeRequest >= 0 || prepareAt)
                return false;
            s = settings;
            startedAt = epoch;
        }
        if (link == nullptr)
        {
            try { link = open (s, false); }
            catch (const recall::Stopped&)  { throw; }
            catch (const std::exception& e) { failed (e, true, startedAt); return false; }
        }

        std::vector<std::pair<std::size_t, int>> values;
        {
            const std::scoped_lock lock (mutex);
            if (epoch != startedAt || ! prepared || ! plan)
                return true;
            const auto p = clock.position();
            const auto stands = rests && p <= lastPosition && p >= lastPosition;
            const auto wanted = plan->guarded (known, plan->at (p, ! stands));
            if (s.synth == SynthType::jv1080)
            {
                const auto next = morph::jv::nextStretch (*plan, known, wanted, jvLongest[s.speed]);
                if (! next)
                    return false;
                const auto start = morph::jv::blockStart (next->block) + next->offset;
                message = recall::jv1080::message ((std::uint8_t) (s.unit - 1), recall::jv1080::dt1,
                                                   blockAddress (s.part, next->block) + (std::uint32_t) next->offset, bytesOf (wanted, start, next->size));
                for (int i = start; i < start + next->size; ++i)
                    values.emplace_back ((std::size_t) i, wanted[(std::size_t) i]);
                pause = (int) message.size() / 3 + 1 + jvPause[s.speed];
            }
            else
            {
                const auto cc = morph::pro::nextController (*plan, known, wanted);
                if (! cc)
                    return false;
                const auto value = wanted[(std::size_t) *cc];
                message = { (std::uint8_t) (0xb0 | channel), (std::uint8_t) *cc, (std::uint8_t) value };
                values.emplace_back ((std::size_t) *cc, value);
                pause = proPause[s.speed];
            }
        }

        try { link->send (message); }
        catch (const recall::Stopped&)  { throw; }
        catch (const std::exception& e) { failed (e, true, startedAt); return false; }

        {
            const std::scoped_lock lock (mutex);
            if (prepared)
                for (const auto& [cell, value] : values)
                    known[cell] = value;
        }
        link->wait (pause);
        moveWithoutHost();
    }
    return true;
}

//==============================================================================
juce::ValueTree MorphEngine::getState() const
{
    const std::scoped_lock lock (mutex);
    juce::ValueTree state ("Morph");
    const auto set = [&state] (const char* name, const juce::var& value) { state.setProperty (name, value, nullptr); };
    set ("version", 1);
    set ("synth", synthId (settings.synth));
    set ("unit", settings.unit);
    set ("part", settings.part);
    set ("outputId", settings.output.id);
    set ("output", fromStd (settings.output.name));
    set ("inputId", settings.input.id);
    set ("input", fromStd (settings.input.name));
    set ("speed", settings.speed);
    set ("pitchGlides", settings.pitchGlides);
    set ("sendOnOpen", settings.sendOnOpen);
    set ("followsSong", clock.followsSong.load());
    set ("bars", clock.bars.load());
    set ("smooth", clock.isSmooth());
    set ("position", clock.position());

    for (const auto& pair : sounds)
        for (std::size_t i = 0; i < 2; ++i)
            if (const auto& s = pair[i])
            {
                juce::ValueTree sound ("Sound", { { "side", i == 0 ? "A" : "B" }, { "synth", synthId (s->synth) }, { "name", fromStd (s->name) }, { "kind", fromStd (s->kind) } });
                for (const auto& block : s->blocks)
                    sound.appendChild ({ "Block", { { "address", (int) block.address },
                                                    { "data", juce::String::toHexString (block.data.data(), (int) block.data.size(), 0) } } }, nullptr);
                state.appendChild (sound, nullptr);
            }
    return state;
}

void MorphEngine::setState (const juce::ValueTree& state)
{
    if (! state.hasType ("Morph"))
        return;

    const auto synthFrom = [] (const juce::ValueTree& t) { return t["synth"].toString() == "pro800" ? SynthType::pro800 : SynthType::jv1080; };
    Settings s;
    s.synth = synthFrom (state);
    s.unit = juce::jlimit (17, 32, (int) state.getProperty ("unit", 17));
    s.part = juce::jlimit (-1, 15, (int) state.getProperty ("part", -1));
    if (s.part == 9)
        s.part = -1;
    s.output = { (int) state["outputId"], state["output"].toString().toStdString() };
    s.input = { (int) state["inputId"], state["input"].toString().toStdString() };
    s.speed = juce::jlimit (0, 2, (int) state.getProperty ("speed", 1));
    s.pitchGlides = state.getProperty ("pitchGlides", false);
    s.sendOnOpen = state.getProperty ("sendOnOpen", true);

    std::array<Sides, 2> loaded;
    auto damaged = false;
    for (const auto& tree : state)
    {
        if (! tree.hasType ("Sound"))
            continue;
        recall::Sound sound { synthFrom (tree), tree["name"].toString().toStdString(), tree["kind"].toString().toStdString(), {} };
        for (const auto& child : tree)
        {
            juce::MemoryBlock data;
            data.loadFromHexString (child["data"].toString());
            const auto* bytes = static_cast<const std::uint8_t*> (data.getData());
            sound.blocks.push_back ({ (std::uint32_t) (int) child["address"], recall::Bytes (bytes, bytes + data.getSize()) });
        }
        if (isValid (sound))
            loaded[(std::size_t) sound.synth][tree["side"].toString() == "B" ? 1 : 0] = std::move (sound);
        else
            damaged = true;
    }

    {
        const std::scoped_lock lock (mutex);
        const auto sameSounds = [&]
        {
            const auto& now = sides();
            const auto& next = loaded[(std::size_t) s.synth];
            for (std::size_t i = 0; i < 2; ++i)
                if (now[i].has_value() != next[i].has_value() || (now[i] && now[i]->blocks != next[i]->blocks))
                    return false;
            return true;
        };
        // An undo in the host loads a state too. If the synth has these sounds already, the differences are enough.
        const auto stillPrepared = prepared && settings.synth == s.synth && settings.unit == s.unit && settings.part == s.part
                                && settings.output == s.output && sameSounds();
        ++epoch;
        settings = s;
        sounds = std::move (loaded);
        clock.followsSong = state.getProperty ("followsSong", false);
        clock.bars = juce::jlimit (1, 64, (int) state.getProperty ("bars", 8));
        clock.setSmooth (state.getProperty ("smooth", true));
        const auto position = (double) state.getProperty ("position", 0.0);
        clock.hold (std::isfinite (position) ? position : 0.0);
        hasMoved = false;
        storeRequest = -1;
        makePlan();
        prepared = stillPrepared && plan.has_value();
        prepareAt.reset();
        gaveUp = false;
        level = damaged ? Level::error : Level::idle;
        status = damaged ? "A sound stored in this project is damaged." : "";
        if (plan && ! prepared && s.sendOnOpen && s.output.isSet())
        {
            prepareSoon (settleTime);
            level = Level::busy;
            status = "Project opened, sending the sound...";
        }
    }
    wake();
}
