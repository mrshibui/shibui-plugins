// SPDX-License-Identifier: GPL-3.0-only
#include "LoopGuard.h"
#include <cstdio>

static int failures = 0;
#define CHECK(expression) \
    do { if (! (expression)) { ++failures; std::printf ("FAILED line %d: %s\n", __LINE__, #expression); } } while (false)

struct Rig
{
    LoopGuard guard;
    LoopGuard::Settings settings { 480, true, false };   // 10 ms at 48 kHz

    bool send (int status, int d1, int d2, std::int64_t time, bool retriggered = false)
    {
        const std::uint8_t bytes[] { (std::uint8_t) status, (std::uint8_t) d1, (std::uint8_t) d2 };
        return guard.process (bytes, 3, time, settings, retriggered).passes();
    }
};

int main()
{
    { // a doubled note, on and off
        Rig r;
        CHECK (r.send (0x90, 60, 100, 1000));
        CHECK (! r.send (0x90, 60, 100, 1200));
        CHECK (r.send (0x80, 60, 0, 9000));
        CHECK (! r.send (0x80, 60, 0, 9200));
    }
    { // very first message at time zero, and the same sample position
        Rig r;
        CHECK (r.send (0x90, 60, 100, 0));
        CHECK (! r.send (0x90, 60, 100, 0));
    }
    { // edges of the window
        Rig r;
        CHECK (r.send (0x90, 60, 100, 0));
        CHECK (! r.send (0x90, 60, 100, 480));
        CHECK (r.send (0x90, 60, 100, 481));
    }
    { // other note, other channel
        Rig r;
        CHECK (r.send (0x90, 60, 100, 0));
        CHECK (r.send (0x90, 61, 100, 1));
        CHECK (r.send (0x91, 60, 100, 2));
    }
    { // repeats are not blocked for ever: the window starts at the last note that went through
        Rig r;
        int passed = 0;
        for (int i = 0; i < 100; ++i)
            passed += r.send (0x90, 60, 100, i * 100) ? 1 : 0;
        CHECK (passed == 20);
    }
    { // very short note whose echo arrives after its Note Off
        Rig r;
        CHECK (r.send (0x90, 60, 100, 0));
        CHECK (r.send (0x80, 60, 0, 100));
        CHECK (! r.send (0x90, 60, 100, 200));
        CHECK (! r.send (0x80, 60, 0, 300));
    }
    { // a Note Off is never blocked while the note sounds, even right after another Note Off
        Rig r;
        CHECK (r.send (0x90, 60, 100, 0));
        CHECK (r.send (0x80, 60, 0, 470));
        CHECK (r.send (0x90, 60, 100, 500));
        CHECK (r.send (0x80, 60, 0, 520));
    }
    { // two overlapping notes keep both Note Offs
        Rig r;
        CHECK (r.send (0x90, 60, 100, 0));
        CHECK (r.send (0x90, 60, 100, 5000));
        CHECK (r.send (0x80, 60, 0, 9000));
        CHECK (r.send (0x80, 60, 0, 9010));
        CHECK (! r.send (0x80, 60, 0, 9020));
    }
    { // Note On with velocity 0 is a Note Off
        Rig r;
        CHECK (r.send (0x90, 60, 100, 0));
        CHECK (r.send (0x90, 60, 0, 100));
        CHECK (! r.send (0x90, 60, 0, 200));
    }
    { // Note Off guard switched off
        Rig r;
        r.settings.guardNoteOff = false;
        CHECK (r.send (0x90, 60, 100, 0));
        CHECK (r.send (0x80, 60, 0, 100));
        CHECK (r.send (0x80, 60, 0, 150));
    }
    { // Ableton Live sends a doubled Note On as Note Off + Note On; the real note must keep its length
        Rig r;
        CHECK (r.send (0x90, 60, 100, 0));
        CHECK (! r.send (0x80, 60, 0, 240, true));
        CHECK (! r.send (0x90, 60, 100, 240));
        CHECK (r.send (0x80, 60, 0, 7000));
        CHECK (r.send (0x90, 60, 100, 9000));        // a real retrigger outside the window is left alone
        CHECK (r.send (0x80, 60, 0, 12000, true));
        CHECK (r.send (0x90, 60, 100, 12000));
        CHECK (r.send (0x80, 60, 0, 15000));
    }
    { // CC: off by default; when on, only the same value again is blocked
        Rig r;
        CHECK (r.send (0xb0, 1, 64, 0));
        CHECK (r.send (0xb0, 1, 64, 10));
        r.settings.guardCC = true;
        CHECK (! r.send (0xb0, 1, 64, 20));
        CHECK (r.send (0xb0, 1, 65, 30));
        CHECK (r.send (0xb0, 1, 64, 40));
        CHECK (r.send (0xb0, 96, 0, 50));   // data increment repeats on purpose
        CHECK (r.send (0xb0, 96, 0, 60));
        CHECK (r.send (0xb0, 123, 0, 70));  // All Notes Off always goes through
        CHECK (r.send (0xb0, 123, 0, 80));
    }
    { // pitch bend and aftertouch are left alone
        Rig r;
        CHECK (r.send (0xe0, 0, 64, 0));
        CHECK (r.send (0xe0, 0, 64, 1));
        CHECK (r.send (0xa0, 60, 64, 2));
        CHECK (r.send (0xa0, 60, 64, 3));
    }
    std::puts (failures == 0 ? "All tests passed" : "Tests failed");
    return failures == 0 ? 0 : 1;
}
