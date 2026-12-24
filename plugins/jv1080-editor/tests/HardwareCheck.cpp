// SPDX-License-Identifier: GPL-3.0-only
// For a real JV-1080, run by hand. It only writes the temporary memory, never a stored sound, and plays no notes.
// Usage: jv1080_editor_hardware ports
//        jv1080_editor_hardware backup|compare|restore <port> <file> [unit]
//        jv1080_editor_hardware watch <port> <seconds> [unit]        shows how the level of the patch moves
//        jv1080_editor_hardware test|performance <port> <backup file> [unit]     changes the temporary sound; run restore afterwards
#include "SyncEngine.h"

#include <CoreFoundation/CoreFoundation.h>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>

using namespace std::chrono_literals;
using Memory = std::map<std::uint32_t, jv::Bytes>;

static int failures = 0;
static bool check (bool ok, const std::string& what)
{
    std::cout << (ok ? "ok      " : "FAILED  ") << what << std::endl;
    failures += ok ? 0 : 1;
    return ok;
}

static bool waitFor (std::chrono::milliseconds time, const std::function<bool()>& done)
{
    for (const auto end = std::chrono::steady_clock::now() + time; std::chrono::steady_clock::now() < end;)
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.01, false);
        if (done()) return true;
    }
    return done();
}

static std::string text (std::uint32_t a)
{
    std::ostringstream s;
    for (int shift = 21; shift >= 0; shift -= 7)
        s << std::hex << std::setw (2) << std::setfill ('0') << ((a >> shift) & 0x7f) << (shift > 0 ? " " : "");
    return s.str();
}

struct Jv
{
    Jv (const jv::Port& port, int unit) : device ((std::uint8_t) (unit - 1)), link (get (jv::ports::outputs(), port), get (jv::ports::inputs(), port), stop, [] (int, int) {}) {}
    static jv::Port get (const std::vector<jv::Port>& list, const jv::Port& wanted)
    {
        if (const auto* found = jv::ports::find (list, wanted)) return *found;
        throw jv::Error ("not connected: " + wanted.name);
    }
    jv::Bytes read (std::uint32_t at, std::uint32_t size) { return jv::read (link, device, at, size); }
    void write (std::uint32_t at, const jv::Bytes& b)
    {
        if (at >= jv::address (0x10, 0, 0, 0))
            throw jv::Error ("refused: stored memory");
        jv::sendAndWait (link, jv::message (device, jv::dt1, at, b));
    }
    std::uint8_t device;
    std::atomic<bool> stop { false };
    jv::PortLink link;
};

// Everything temporary: the performance, the patches and rhythm set of its parts, and the patch of Patch mode.
static std::vector<std::pair<std::uint32_t, std::uint32_t>> places()
{
    std::vector<std::pair<std::uint32_t, std::uint32_t>> list { { 0, 6 } };   // mode, and the numbers of performance and patch
    for (int b = jv::firstPerfBlock; b < jv::numBlocks; ++b)
        list.push_back ({ jv::addressOf (b, -1), (std::uint32_t) jv::blockAt (b).size });
    for (int part = -1; part < 16; ++part)
    {
        if (part == 9)
        {
            list.push_back ({ jv::address (2, 9, 0, 0), 12 });
            for (std::uint32_t key = 35; key <= 98; ++key)
                list.push_back ({ jv::address (2, 9, key, 0), 0x3a });
            continue;
        }
        for (int b = 0; b < jv::firstPerfBlock; ++b)
            list.push_back ({ jv::addressOf (b, part), (std::uint32_t) jv::blockAt (b).size });
    }
    return list;
}

static Memory readAll (Jv& synth)
{
    Memory m;
    for (const auto& [at, size] : places())
    {
        try { m[at] = synth.read (at, size); }
        catch (const jv::NoReply&)
        {
            if (at == 0) throw;
            std::cout << "        no answer for " << text (at) << std::endl;
        }
    }
    return m;
}

static Memory load (const std::string& file)
{
    std::ifstream in (file);
    Memory m;
    for (std::string line; std::getline (in, line);)
    {
        std::istringstream s (line);
        std::uint32_t at = 0;
        s >> std::hex >> at;
        for (int b; s >> b;) m[at].push_back ((std::uint8_t) b);
    }
    if (m.size() < 10) throw jv::Error ("no backup in " + file);
    return m;
}

static int compare (const Memory& a, const Memory& b)
{
    int different = 0;
    for (const auto& [at, bytes] : a)
        if (const auto other = b.find (at); other == b.end() || other->second != bytes)
        {
            ++different;
            std::cout << "        different: " << text (at);
            if (other != b.end())
                for (std::size_t i = 0; i < bytes.size(); ++i)
                    if (bytes[i] != other->second[i])
                        std::cout << "  +" << i << ": " << (int) bytes[i] << " -> " << (int) other->second[i];
            std::cout << std::endl;
        }
    return different;
}

static jv::Image imageOf (const Memory& m, int part)
{
    auto image = jv::initialImage();
    for (int b = 0; b < jv::numBlocks; ++b)
        if (const auto found = m.find (jv::addressOf (b, part)); found != m.end())
            std::copy (found->second.begin(), found->second.end(), image.begin() + jv::blockAt (b).start);
    return image;
}

static bool samePatch (const jv::Image& a, const jv::Image& b) { return std::equal (a.begin(), a.begin() + jv::patchSize, b.begin()); }
static std::string name (const jv::Bytes& b) { return { b.begin(), b.begin() + jv::nameSize }; }

struct Plugin   // the engine with a sound, as in the processor
{
    explicit Plugin (const jv::Port& port, int unit, int part = -1) : engine ([this] { const std::scoped_lock lock (mutex); return image; })
    {
        settings.output = settings.input = port;
        settings.unit = unit;
        settings.part = part;
        settings.sendOnOpen = false;
        engine.load (settings, [] {});
    }
    void set (int offset, int value) { { const std::scoped_lock lock (mutex); image[(std::size_t) offset] = (std::uint8_t) value; } engine.wake(); }
    void take (const jv::Image& i, bool onSynth) { engine.change ([&] { const std::scoped_lock lock (mutex); image = i; }, onSynth, onSynth); }

    jv::Settings settings;
    std::mutex mutex;
    jv::Image image = jv::initialImage();
    jv::SyncEngine engine;
};

static void test (const jv::Port& port, int unit, const Memory& before)
{
    const auto readPatch = [&] (int part) { Jv synth (port, unit); Memory m; for (int b = 0; b < jv::firstPerfBlock; ++b) m[jv::addressOf (b, part)] = synth.read (jv::addressOf (b, part), (std::uint32_t) jv::blockAt (b).size); return imageOf (m, part); };
    const auto mode = before.at (0)[0];
    const int part = mode == jv::patchMode ? -1 : 0;
    std::cout << "        " << (part < 0 ? "Patch mode" : "Performance mode, part 1") << std::endl;
    const auto original = imageOf (before, part);

    for (const auto& [at, bytes] : before)   // what the plug-in would change in a real sound by itself
        if (at == jv::addressOf (0, part))
        {
            auto valid = original;
            jv::makeValid (valid);
            check (std::equal (valid.begin(), valid.begin() + jv::patchSize, original.begin()), "the plug-in keeps this patch exactly");
        }

    Plugin plugin (port, unit, part);
    plugin.take (original, true);
    waitFor (500ms, [] { return false; });
    check (samePatch (readPatch (part), original), "reading changes nothing on the JV");

    // Fast automation, then the JV must have the last values
    constexpr int cutoff = jv::commonSize + 0x51, resonance = cutoff + 2;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 3000; ++i)
    {
        plugin.set (cutoff, i % 128);
        plugin.set (resonance, (i / 3) % 128);
        plugin.set (cutoff + jv::toneSize, 127 - i % 128);
        std::this_thread::sleep_for (1ms);
    }
    plugin.set (cutoff, 11); plugin.set (resonance, 22); plugin.set (cutoff + jv::toneSize, 33);
    waitFor (400ms, [] { return false; });
    auto wanted = original;
    wanted[cutoff] = 11; wanted[resonance] = 22; wanted[cutoff + jv::toneSize] = 33;
    std::cout << "        " << std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now() - start).count() << " ms of automation" << std::endl;
    check (samePatch (readPatch (part), wanted), "after fast automation the JV has the last values, and nothing else changed");

    // Every EFX type with its lowest and highest values, sent as differences while Live is on
    bool allTypes = true;
    for (int type = 0; type < 40; ++type)
        for (const bool high : { false, true })
        {
            auto image = wanted;
            image[jv::efxTypeInPatch] = (std::uint8_t) type;
            for (int i = 0; i < 12; ++i)
                image[(std::size_t) (jv::efxTypeInPatch + 1 + i)] = (std::uint8_t) (high ? jv::schema::efxParams[type][i].max : 0);
            plugin.take (image, false);
            waitFor (150ms, [] { return false; });
            Jv synth (port, unit);
            const auto common = synth.read (jv::addressOf (0, part), jv::commonSize);
            if (! std::equal (common.begin(), common.end(), image.begin()))
            {
                allTypes = false;
                std::cout << "        EFX type " << type + 1 << (high ? " high:" : " low:");
                for (std::size_t i = 0; i < common.size(); ++i)
                    if (common[i] != image[i]) std::cout << "  +" << i << ": sent " << (int) image[i] << ", has " << (int) common[i];
                std::cout << std::endl;
            }
        }
    check (allTypes, "all 40 EFX types arrive exactly");

    // Every control at its lowest and highest value: does the table of the plug-in match the real synth?
    for (const bool high : { false, true })
    {
        auto image = wanted;
        for (int b = 0; b < jv::firstPerfBlock; ++b)
            for (const auto& s : jv::blockAt (b).specs)
                if (s.efxIndex < 0)
                    jv::set (image.data() + jv::blockAt (b).start, s, high ? s.max : s.min);
        jv::makeValid (image);
        plugin.take (image, false);
        std::string message, error;
        std::atomic<bool> done { false };
        plugin.engine.sendAll (false, false, [&] (std::string m, std::string e) { message = m; error = e; done = true; });
        waitFor (15s, [&] { return done.load(); });
        const auto has = readPatch (part);
        for (int i = 0; i < jv::patchSize; ++i)
            if (has[(std::size_t) i] != image[(std::size_t) i])
                std::cout << "        byte " << i << ": sent " << (int) image[(std::size_t) i] << ", has " << (int) has[(std::size_t) i] << std::endl;
        check (message == "Sent and checked." && samePatch (has, image), high ? "highest values: sent and checked" : "lowest values: sent and checked");
        std::cout << "        " << message << std::endl;
        if (! error.empty()) std::cout << "        " << error << std::endl;
    }
}

// A project with one copy for the performance and copies for parts 1 and 5, opened while the JV is in Patch mode
static void testPerformance (const jv::Port& port, int unit, const Memory& before)
{
    auto wanted = imageOf (before, -1);
    // The performance as it was, with another name
    const std::string title = "Plugin check";
    std::copy (title.begin(), title.end(), wanted.begin() + jv::patchSize);
    auto first = imageOf (before, 0), fifth = imageOf (before, 4);
    first[jv::commonSize + 0x51] ^= 1;
    fifth[jv::commonSize + 0x51] ^= 1;
    jv::makeValid (wanted); jv::makeValid (first); jv::makeValid (fifth);

    Plugin partOne (port, unit), partFive (port, unit), performance (port, unit);
    const auto open = [] (Plugin& p, int part, const jv::Image& image)
    {
        p.settings.part = part;
        p.settings.performance = true;
        p.settings.sendOnOpen = true;
        p.engine.load (p.settings, [&] { const std::scoped_lock lock (p.mutex); p.image = image; });
    };
    auto onlyPatch = [] (jv::Image i) { const auto initial = jv::initialImage(); std::copy (initial.begin() + jv::patchSize, initial.end(), i.begin() + jv::patchSize); return i; };
    auto onlyPerformance = wanted;
    const auto initial = jv::initialImage();
    std::copy (initial.begin(), initial.begin() + jv::patchSize, onlyPerformance.begin());
    open (partOne, 0, onlyPatch (first));
    open (partFive, 4, onlyPatch (fifth));
    open (performance, -1, onlyPerformance);
    const auto sent = [] (Plugin& p) { return p.engine.getStatus().text == "Sent and checked."; };
    bool a = false, b = false, c = false;
    check (waitFor (20s, [&] { a |= sent (partOne); b |= sent (partFive); c |= sent (performance); return a && b && c; }), "three copies: sent and checked");
    for (auto* p : { &performance, &partOne, &partFive }) std::cout << "        " << p->engine.getStatus().text << std::endl;
    waitFor (1s, [] { return false; });

    Jv synth (port, unit);
    check (synth.read (jv::panelMode, 1)[0] == jv::performanceMode, "the JV is in Performance mode");
    const auto same = [&] (const jv::Image& image, int part, int from, int to)
    {
        bool ok = true;
        for (int block = from; block < to; ++block)
        {
            const auto place = jv::blockAt (block);
            const auto has = synth.read (jv::addressOf (block, part), (std::uint32_t) place.size);
            for (int i = 0; i < place.size; ++i)
                if (has[(std::size_t) i] != image[(std::size_t) (place.start + i)])
                {
                    ok = false;
                    std::cout << "        block " << block << " +" << i << ": sent " << (int) image[(std::size_t) (place.start + i)] << ", has " << (int) has[(std::size_t) i] << std::endl;
                }
        }
        return ok;
    };
    check (same (wanted, -1, jv::firstPerfBlock, jv::numBlocks), "the performance is exact");
    check (same (first, 0, 0, jv::firstPerfBlock), "the patch of part 1 is exact");
    check (same (fifth, 4, 0, jv::firstPerfBlock), "the patch of part 5 is exact");
}

int main (int argc, char* argv[])
{
    const std::vector<std::string> args (argv + 1, argv + argc);
    jv::ports::initialise();
    try
    {
        if (args.empty() || args[0] == "ports")
        {
            for (const auto& p : jv::ports::outputs()) std::cout << "to    \"" << p.name << "\" " << p.id << std::endl;
            for (const auto& p : jv::ports::inputs())  std::cout << "from  \"" << p.name << "\" " << p.id << std::endl;
            return 0;
        }
        if (args.size() < 3) throw jv::Error ("port and file are needed");
        const auto unit = args.size() > 3 ? std::stoi (args[3]) : 17;
        jv::Port port;
        port.name = args[1];
        const auto connected = [&] (const std::vector<jv::Port>& list) { return std::any_of (list.begin(), list.end(), [&] (const auto& p) { return p.name == port.name; }); };
        if (! connected (jv::ports::outputs()) || ! connected (jv::ports::inputs())) throw jv::Error ("no such port: " + port.name);

        if (args[0] == "backup")
        {
            if (std::ifstream (args[2]).good()) throw jv::Error ("the file exists already");
            Jv synth (port, unit);
            const auto m = readAll (synth);
            std::ofstream out (args[2]);
            for (const auto& [at, bytes] : m)
            {
                out << std::hex << at;
                for (auto b : bytes) out << ' ' << (int) b;
                out << '\n';
            }
            out.close();
            const auto& system = m.at (0);
            std::cout << (system[0] == jv::patchMode ? "Patch mode" : "Performance mode") << ", patch \"" << name (m.at (jv::addressOf (0, -1)))
                      << "\", performance \"" << name (m.at (jv::addressOf (jv::firstPerfBlock, -1))) << "\", " << m.size() << " of " << places().size() << " blocks" << std::endl;
            check (load (args[2]) == m, "backup written");
        }
        else if (args[0] == "compare")
        {
            const auto before = load (args[2]);
            Jv synth (port, unit);
            check (compare (before, readAll (synth)) == 0, "the JV has exactly what is in the backup");
        }
        else if (args[0] == "restore")
        {
            const auto before = load (args[2]);
            Jv synth (port, unit);
            if (synth.read (jv::panelMode, 1)[0] != before.at (0)[0])
            {
                synth.write (jv::panelMode, { before.at (0)[0] });
                waitFor (1s, [] { return false; });
            }
            for (int round = 0; round < 3; ++round)   // only what differs; sending a performance can load patches again
            {
                const auto now = readAll (synth);
                int sent = 0;
                for (const auto& [at, bytes] : before)
                    if (at != 0 && now.contains (at) && now.at (at) != bytes) { synth.write (at, bytes); ++sent; }
                std::cout << "        " << sent << " blocks sent" << std::endl;
                if (sent == 0) break;
                waitFor (600ms, [] { return false; });
            }
            check (compare (before, readAll (synth)) == 0, "the JV has exactly what is in the backup");
        }
        else if (args[0] == "watch")
        {
            Jv synth (port, unit);
            const auto start = std::chrono::steady_clock::now();
            for (int last = -1; std::chrono::steady_clock::now() - start < std::chrono::seconds (std::stoi (args[2]));)
                if (const int level = synth.read (jv::addressOf (0, -1) + 0x2e, 1)[0]; level != last)
                {
                    last = level;
                    std::cout << std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now() - start).count() << ":" << level << " " << std::flush;
                }
            std::cout << std::endl;
        }
        else if (args[0] == "performance")
            testPerformance (port, unit, load (args[2]));
        else if (args[0] == "test")
            test (port, unit, load (args[2]));
        else
            throw jv::Error ("unknown command");
    }
    catch (const std::exception& e) { std::cout << "FAILED  " << e.what() << std::endl; return 1; }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures;
}
