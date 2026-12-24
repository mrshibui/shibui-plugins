// SPDX-License-Identifier: GPL-3.0-only
#include "CanonEngine.h"
#include <iostream>
#include <random>
#include <string>

using namespace canon;

static int failures = 0;
static void check (bool ok, const std::string& what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
    failures += ! ok;
}

// 48 kHz at 120 bpm: a quarter note is 24000 samples. Events are written as "+60@24000" (on), "-60@..." (off) and "c1=99@...".
struct Host
{
    Engine engine;
    Settings settings;
    Transport transport { true, false, true, 120.0, 0.0 };
    int block = 512;
    long time = 0;
    bool channels = false;
    std::string heard;
    std::array<std::array<int, 128>, 16> held {};
    bool clean = true;
    struct In { long time; std::array<std::uint8_t, 3> data; };
    std::vector<In> in;

    void on (long t, int note, int velocity = 100, int channel = 0)  { in.push_back ({ t, { (std::uint8_t) (0x90 | channel), (std::uint8_t) note, (std::uint8_t) velocity } }); }
    void off (long t, int note, int channel = 0)                     { in.push_back ({ t, { (std::uint8_t) (0x80 | channel), (std::uint8_t) note, 0 } }); }
    void cc (long t, int number, int value)                          { in.push_back ({ t, { 0xb0, (std::uint8_t) number, (std::uint8_t) value } }); }
    void note (long t, int n, long length)                           { on (t, n); off (t + length, n); }

    void runTo (long end)
    {
        auto last = 0;
        const auto out = [&] (int sample, const std::uint8_t* d, int)
        {
            const auto kind = d[0] & 0xf0, channel = d[0] & 15;
            auto& h = held[(size_t) channel][d[1]];
            clean = clean && sample >= 0 && sample < block;
            if (kind == 0x90) { clean = clean && h == 0; h = 1; }
            if (kind == 0x80) h = 0;
            last = sample;
            if (! heard.empty()) heard += " ";
            if (kind == 0xb0) heard += "c" + std::to_string (d[1]) + "=" + std::to_string (d[2]);
            else heard += (kind == 0x90 ? "+" : "-") + std::to_string (d[1]);
            if (channels) heard += "/" + std::to_string (channel + 1);
            heard += "@" + std::to_string (time + sample);
        };
        const auto news = [] (Engine::News, int, int, double) {};
        while (time < end)
        {
            engine.beginBlock (settings, transport, 48000.0, block, out, news);
            for (const auto& e : in)
                if (e.time >= time && e.time < time + block)
                    engine.input (e.data.data(), 3, (int) (e.time - time), out, news);
            engine.endBlock (out);
            time += block;
            transport.beat += block * transport.bpm / (60.0 * 48000.0);
        }
    }
    bool silent() const { for (auto& c : held) for (auto k : c) if (k != 0) return false; return true; }
    void expect (const std::string& expected, const std::string& what)
    {
        check (heard == expected && clean, what);
        if (heard != expected) std::cout << "      heard    " << heard << "\n      expected " << expected << "\n";
        heard.clear();
    }
};

static Host twoVoices (double delay = 1.0, int shift = 7, bool mirror = false)
{
    Host h;
    h.settings.voices[0].on = true;
    h.settings.voices[1] = { true, delay, shift, mirror, 1.0 };
    return h;
}

int main()
{
    {
        Settings s;                                            // C major, mirrored around C3 = 60
        const auto map = [&s] (int note, int shift, bool mirror) { return mapNote (note, { true, 0, shift, mirror, 1.0 }, s); };
        check (map (60, 2, false) == 64 && map (62, 2, false) == 65 && map (71, 1, false) == 72 && map (60, -1, false) == 59, "steps stay in the scale");
        check (map (61, 7, false) == 73 && map (61, 2, false) == 65, "a note outside the scale keeps its distance");
        check (map (64, 0, true) == 57 && map (67, 0, true) == 53 && map (60, 0, true) == 60 && map (55, 0, true) == 65, "mirror in the scale");
        check (map (0, -24, false) >= 0 && map (127, 24, false) <= 127, "notes stay in the MIDI range");
        s.scale = 0;
        check (map (60, 7, false) == 67 && map (64, 0, true) == 56 && map (61, 0, true) == 59, "chromatic steps are semitones");
        auto ok = true;
        for (int scale = 0; scale < (int) scales.size(); ++scale)
            for (int key = 0; key < 12; ++key)
                for (int note = 0; note < 128; ++note)
                {
                    s.scale = scale; s.key = key;
                    const auto& sc = scales[(size_t) scale];
                    ok = ok && fromDegree (toDegree (note, key, sc), key, sc) == note;
                    const auto up = mapNote (note, { true, 0, sc.size, false, 1.0 }, s);
                    ok = ok && (up == note + 12 || note + 12 > 127);
                    for (int shift = -24; shift <= 24; ++shift)
                        for (auto mirror : { false, true })
                        {
                            const auto m = mapNote (note, { true, 0, shift, mirror, 1.0 }, s);
                            ok = ok && m >= 0 && m <= 127;
                        }
                }
        check (ok, "every note, key and scale");
    }
    {
        auto h = twoVoices();
        h.note (100, 60, 12000);
        h.runTo (60000);
        h.expect ("+60@100 -60@12100 +72@24100 -72@36100", "a voice one beat later and an octave up");
        for (int block : { 1, 64, 4096 })
        {
            auto other = twoVoices();
            other.block = block;
            other.note (100, 60, 12000);
            other.runTo (60000);
            other.expect ("+60@100 -60@12100 +72@24100 -72@36100", "the same with blocks of " + std::to_string (block));
        }
    }
    {
        auto h = twoVoices (1.0, 0);
        h.note (0, 60, 36000);                                 // the voice comes in while the melody still holds the note
        h.runTo (72000);
        h.expect ("+60@0 -60@24000 +60@24000 -60@60000", "two voices on one key: struck again, the last one lets go");
    }
    {
        auto h = twoVoices (0.0, 0);
        h.note (10, 60, 100);
        h.runTo (2000);
        h.expect ("+60@10 -60@110", "two voices at the same moment on one key are one stroke");
        h.on (3000, 62); h.off (3000, 62);
        h.runTo (6000);
        h.expect ("+62@3000 -62@3000", "a note without length does not hang");
    }
    {
        auto h = twoVoices();
        h.on (0, 60); h.on (1000, 60); h.off (2000, 60);
        h.runTo (30000);
        h.expect ("+60@0 -60@1000 +60@1000 -60@2000 +72@24000 -72@25000 +72@25000 -72@26000", "the same note twice before it ends");
        h.off (31000, 65);
        h.runTo (32000);
        h.expect ("-65@31000", "the end of an unknown note gets through");
    }
    {
        auto h = twoVoices();
        h.channels = true;
        h.settings.channelPerVoice = true;
        h.cc (0, 1, 99);
        h.note (0, 60, 12000);
        h.runTo (48000);
        h.expect ("c1=99/1@0 +60/1@0 -60/1@12000 c1=99/2@24000 +72/2@24000 -72/2@36000", "a channel per voice, and controllers come along");
    }
    {
        auto h = twoVoices();
        h.cc (0, 1, 99);
        h.runTo (48000);
        h.expect ("c1=99@0", "in one instrument controllers go through once");
        h.settings.only = 1;
        h.cc (48200, 1, 50);
        h.note (48300, 60, 100);
        h.runTo (96000);
        h.expect ("c1=50@72200 +72@72300 -72@72400", "a copy that plays only voice 2");
    }
    {
        auto h = twoVoices();
        h.note (0, 60, 30000);
        h.runTo (25600);
        h.transport.playing = false;
        h.runTo (80000);
        h.expect ("+60@0 +72@24000 -72@25600 -60@30000", "stop: the voices stop, your own note goes on");
        h.note (80500, 64, 100);
        h.runTo (120000);
        h.expect ("+64@80500 -64@80600 +76@104500 -76@104600", "the voices also follow when the host stands still");
    }
    {
        auto h = twoVoices();
        h.transport.looping = true;
        h.note (90000, 60, 5000);
        h.runTo (96256);                                       // a loop of four beats
        h.transport.beat -= 4.0;
        h.runTo (130000);
        h.expect ("+60@90000 -60@95000 +72@114000 -72@119000", "a voice carries on over the edge of a loop");
        h.note (130100, 60, 5000);
        h.runTo (140000);
        h.transport.beat += 40.0;
        h.runTo (200000);
        h.expect ("+60@130100 -60@135100", "after a jump the old voices are gone");
    }
    {
        auto h = twoVoices();
        h.note (0, 60, 12000);
        h.runTo (12288);                                       // half a beat and a bit
        h.transport.bpm = 60.0;
        h.runTo (80000);
        h.expect ("+60@0 -60@12000 +72@35712 -72@59712", "a new tempo counts from where you are");
    }
    {
        auto h = twoVoices();
        h.note (0, 60, 30000);
        h.on (31000, 64);
        h.runTo (26000);
        h.settings.voices[1].on = false;
        h.runTo (90000);
        h.expect ("+60@0 +72@24000 -72@26112 -60@30000 +64@31000", "switching a voice off ends it at once");
        h.cc (90200, 123, 0);
        h.runTo (91000);
        h.expect ("-64@90200 c123=0@90200", "All Notes Off");
    }
    {
        auto h = twoVoices();
        h.settings.channelPerVoice = true;
        h.channels = true;
        h.cc (0, 64, 127);
        h.runTo (26112);
        h.transport.playing = false;
        h.runTo (27000);
        h.expect ("c64=127/1@0 c64=127/2@24000 c64=0/2@26112", "stop lets go of the pedal of a voice");
    }
    {
        // Rough play: settings, tempo, loops and stops change at random. No note may hang or sound twice.
        std::mt19937 random (7);
        const auto pick = [&] (int n) { return (int) (random() % (unsigned) n); };
        auto ok = true;
        for (int round = 0; round < 200; ++round)
        {
            Host h;
            h.block = 1 + pick (1500);
            h.transport.looping = pick (2) == 0;
            std::array<bool, 128> down {};
            for (int i = 0; i < 300; ++i)
            {
                if (pick (10) == 0)
                {
                    h.settings.voices[0].on = pick (4) != 0;
                    for (int v = 1; v < numVoices; ++v)
                        h.settings.voices[(size_t) v] = { pick (3) != 0, pick (17) * 0.25, pick (49) - 24, pick (2) == 0, 0.1 * (1 + pick (15)) };
                    h.settings.scale = pick ((int) scales.size());
                    h.settings.key = pick (12);
                    h.settings.channelPerVoice = pick (2) == 0;
                    h.settings.only = pick (3) == 0 ? pick (4) : -1;
                    h.transport.bpm = 40.0 + pick (200);
                }
                if (pick (25) == 0) h.transport.playing = ! h.transport.playing;
                if (pick (25) == 0) h.transport.beat = pick (100);
                h.in.clear();
                for (int k = pick (4); k > 0; --k)
                {
                    const auto n = 48 + pick (24);
                    const auto t = h.time + pick (h.block);
                    if (down[(size_t) n]) h.off (t, n); else h.on (t, n);
                    down[(size_t) n] = ! down[(size_t) n];
                }
                h.runTo (h.time + 1);
            }
            h.in.clear();
            for (int n = 0; n < 128; ++n)
                if (down[(size_t) n]) h.off (h.time, n);
            h.runTo (h.time + 600000);
            ok = ok && h.clean && h.silent();
        }
        check (ok, "rough play leaves no hanging notes");
    }
    {
        auto h = twoVoices (4.0);
        h.channels = h.settings.channelPerVoice = true;
        h.cc (0, 64, 127);
        h.runTo (48000);
        h.settings.voices[1].delay = 0.5;                      // the pedal down of voice 2 is still waiting
        h.cc (50000, 64, 0);
        h.runTo (200000);
        h.expect ("c64=127/1@0 c64=0/1@50000 c64=0/2@62000", "a shorter delay does not leave the pedal down");
    }
    {
        auto h = twoVoices (0.0);
        h.channels = h.settings.channelPerVoice = true;
        h.cc (0, 64, 127);
        h.runTo (1024);
        h.settings.channelPerVoice = false;
        h.runTo (2048);
        h.expect ("c64=127/1@0 c64=127/2@0 c64=0/1@1024 c64=0/2@1024", "other channels do not leave the pedal down");
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures != 0;
}
