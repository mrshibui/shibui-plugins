// SPDX-License-Identifier: GPL-3.0-only
#include "SimulatedSynths.h"

#include <cstdio>
#include <deque>

using namespace recall;

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

template <typename E, typename F>
static bool throws (F f)
{
    try { f(); } catch (const E&) { return true; } catch (...) {}
    return false;
}

struct DirectLink final : Link
{
    explicit DirectLink (SimulatedSynth* s) : synth (s) {}

    void send (const Bytes& m) override
    {
        ++sent;
        if (synth != nullptr)
            for (auto& r : synth->receive (m))
                inbox.push_back (std::move (r));
    }
    bool receiveSysEx (Bytes& m, int timeout) override
    {
        if (inbox.empty()) { time += timeout; return false; }
        m = std::move (inbox.front());
        inbox.pop_front();
        return true;
    }
    void clearInput() override { inbox.clear(); }
    void wait (int ms) override { time += ms; }
    void progress (int d, int t) override { CHECK (d <= t); }

    SimulatedSynth* synth;
    std::deque<Bytes> inbox;
    int sent = 0, time = 0;
};

static void testJv()
{
    // The example in the owner's manual: reverb type DELAY in the temporary performance.
    CHECK ((jv1080::message (0x10, jv1080::dt1, jv1080::address (1, 0, 0, 0x28), { 6 })
            == Bytes { 0xf0, 0x41, 0x10, 0x6a, 0x12, 1, 0, 0, 0x28, 6, 0x51, 0xf7 }));

    for (const auto mode : { jv1080::patch, jv1080::performance })
    {
        SimulatedJv synth (mode);
        const auto original = synth.memory;
        DirectLink link (&synth);
        const auto sound = jv1080::capture (link, 0x10);
        CHECK (synth.memory == original && synth.writes == 0);
        CHECK (jv1080::isValid (sound));
        CHECK (sound.name == (mode == jv1080::patch ? "Warm Pad" : "Film Score"));
        CHECK (sound.blocks.size() == (mode == jv1080::patch ? 6u : 1u + 17u + 75u + 65u));
        std::printf ("JV-1080 %s: %d messages, about %.1f s to send\n", sound.kind.c_str(), (int) sound.blocks.size(),
                     [&] { DirectLink l (&synth); jv1080::restore (l, 0x10, sound, true); return l.time / 1000.0; }());

        // Another synth state, in the other mode, gets the whole sound back.
        SimulatedJv other (mode == jv1080::patch ? jv1080::performance : jv1080::patch, 99);
        DirectLink otherLink (&other);
        CHECK (jv1080::restore (otherLink, 0x10, sound, true).exact);
        for (const auto& b : sound.blocks)
            for (std::size_t i = 0; i < b.data.size(); ++i)
                if (other.memory[b.address + (std::uint32_t) i] != b.data[i]) { CHECK (! "restored byte differs"); break; }
        CHECK (other.forbidden == 0 && other.damaged == 0);

        // Without an input port it still sends.
        SimulatedJv blind (mode, 5);
        DirectLink blindLink (&blind);
        jv1080::restore (blindLink, 0x10, sound, false);
        CHECK (blind.memory[sound.blocks.back().address] == sound.blocks.back().data[0]);

        // A synth that ignores the data is noticed.
        SimulatedJv deaf (mode, 7);
        deaf.ignoreWrites = true;
        DirectLink deafLink (&deaf);
        CHECK (! jv1080::restore (deafLink, 0x10, sound, true).exact);
    }
    {
        SimulatedJv synth (jv1080::patch);
        synth.splitReplies = true;
        DirectLink link (&synth);
        const auto sound = jv1080::capture (link, 0x10);
        CHECK (sound.blocks[2].data[128] == synth.memory[sound.blocks[2].address + 128]);

        for (auto broken : { sound, sound, sound })   // changed data is refused before anything is sent
        {
            static int variant = 0;
            if (variant == 0) broken.blocks[1].address = jv1080::address (0x11, 0, 0, 0);
            if (variant == 1) broken.blocks[1].data[3] = 0xf7;
            if (variant == 2) broken.blocks.pop_back();
            ++variant;
            DirectLink l (&synth);
            CHECK (throws<Error> ([&] { jv1080::restore (l, 0x10, broken, true); }));
            CHECK (l.sent == 0);
        }
    }
    {
        SimulatedJv synth (jv1080::generalMidi);
        DirectLink link (&synth), wrongUnit (&synth), nobody (nullptr);
        CHECK (throws<Error> ([&] { jv1080::capture (link, 0x10); }));
        CHECK (throws<NoReply> ([&] { jv1080::capture (wrongUnit, 0x11); }));
        CHECK (throws<NoReply> ([&] { jv1080::capture (nobody, 0x10); }));
    }
}

// Two dumps from a real PRO-800, published in github.com/samstaton/pro800.
static const Bytes basicPatch {   // A00, format 109
    0x01,0x25,0x16,0x61,0x00,0x6D,0x00,0x7A,0x16,0x00,0x1D,0x4C,0x54,0x00,0x7B,0x00,0x5F,0x02,0x6F,0x26,0x00,0x00,0x66,0x15,0x0F,0x00,0x04,0x6F,0x0E,0x00,0x00,0x00,
    0x00,0x00,0x00,0x3B,0x00,0x00,0x00,0x00,0x03,0x7F,0x7F,0x00,0x00,0x00,0x00,0x00,0x11,0x00,0x00,0x00,0x00,0x2B,0x00 };

static void testPro()
{
    CHECK (pro800::byteAt (basicPatch, 1) == 0xa5);   // storage code A5 16 61 00
    CHECK (pro800::byteAt (basicPatch, 5) == 109);
    CHECK (pro800::wordAt (basicPatch, 41) == 0xffff); // amp sustain at maximum, across the top-bit byte
    CHECK (pro800::presetLabel (0) == "A00" && pro800::presetLabel (143) == "B43" && pro800::presetLabel (399) == "D99");

    SimulatedPro synth;
    synth.channel = 5;
    for (const auto n : { 7u, 143u, 399u })
        synth.presets[n] = SimulatedPro::preset (n == 143 ? "Brass Stab 16chr" : "Other", n);
    synth.select (143);
    const auto memory = synth.presets;
    const auto settings = synth.settings;

    DirectLink link (&synth);
    const auto sound = pro800::capture (link);
    CHECK (sound.name == "Brass Stab 16chr" && sound.kind == "Preset B43" && pro800::isValid (sound));
    CHECK (synth.settings == settings);

    // Unchanged preset: selected again, exactly.
    for (const auto from : { 7u, 399u, 143u })
    {
        synth.select (from);
        synth.requestsToLose = 2;
        const auto outcome = pro800::restore (link, sound);
        CHECK (outcome.exact && synth.loaded == 143 && synth.controllers.empty());
        CHECK (synth.settings == settings);
    }

    // Changed preset: close copy through CC, on the right channel, with preset memory untouched.
    synth.presets[143] = SimulatedPro::preset ("Overwritten", 1234);
    const auto changed = synth.presets;
    synth.select (7);
    const auto outcome = pro800::restore (link, sound);
    CHECK (! outcome.exact && synth.loaded == 143 && synth.presets == changed);
    const auto& data = sound.blocks[0].data;
    CHECK (synth.controllers.size() == 63);   // every documented CC except master tune and volume
    CHECK (synth.controllers[15] == (int) (pro800::wordAt (data, 22) >> 9));
    CHECK (synth.controllers[37] == (int) (pro800::wordAt (data, 163) >> 9));
    CHECK (synth.controllers[42] == (int) (pro800::wordAt (data, 196) >> 9));
    CHECK (synth.controllers[62] == (pro800::byteAt (data, 79) != 0 ? 64 : 0));   // envelope speeds, not reversed
    CHECK (synth.controllers[72] == (pro800::byteAt (data, 170) != 0 ? 64 : 0));
    CHECK (! synth.controllers.contains (7));
    for (const auto& [bits, value] : { std::pair (0x00, 0), { 0x08, 33 }, { 0x10, 66 }, { 0x18, 0 }, { 0x20, 99 }, { 0x40, 0 } })   // LFO target
    {
        auto other = data;
        pro800::setByteAt (other, 76, (unsigned) bits);
        for (const auto& [cc, sent] : pro800::asControllers (other))
            CHECK (cc != 59 || sent == value);
    }

    // Emptied preset: the values are still sent.
    synth.presets.erase (143);
    CHECK (! pro800::restore (link, sound).exact && synth.controllers[15] == (int) (pro800::wordAt (data, 22) >> 9));

    synth.presets = memory;
    synth.select (20);
    CHECK (throws<Error> ([&] { pro800::capture (link); }));   // empty preset
    DirectLink nobody (nullptr);
    CHECK (throws<NoReply> ([&] { pro800::restore (nobody, sound); }));

    // A real PRO-800 pads many presets with zeros. The padding is kept, so that an unchanged preset is still recognised.
    auto padded = SimulatedPro::preset ("Nasal Bass", 57);
    pro800::setByteAt (padded, 5, 109);
    padded.resize (210, 0);
    synth.presets[57] = padded;
    synth.select (57);
    const auto paddedSound = pro800::capture (link);
    CHECK (paddedSound.name == "Nasal Bass" && paddedSound.blocks[0].data == padded);
    synth.select (7);
    CHECK (pro800::restore (link, paddedSound).exact && synth.loaded == 57);
    CHECK (! pro800::isPresetData (Bytes (padded.begin(), padded.begin() + 100)) && ! pro800::isPresetData (Bytes (300, 109)));

    auto broken = sound;
    broken.blocks[0].address = 510;
    DirectLink unused (&synth);
    CHECK (throws<Error> ([&] { pro800::restore (unused, broken); }) && unused.sent == 0);
    CHECK (synth.forbidden == 0);
}

int main()
{
    testJv();
    testPro();
    std::printf (failures == 0 ? "PASS\n" : "%d checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
