// SPDX-License-Identifier: GPL-3.0-only
// The music stand: where Dirigent puts its arc, and where the other plug-ins read it.
//
// A host may load every plug-in in a process of its own, so variables can't be shared. This is a small file in /tmp
// that every plug-in maps into its memory. A sandboxed host sees the same /tmp, where its own folders and named
// shared memory would differ or be refused.
//
// Only the whole arc is shared, not the tension of this moment. Every plug-in finds its own place in the song, so
// it does not matter when it reads, and a bounce is the same as the playback.
//
// Not for the audio thread.
#pragma once

#include "Arc.h"

#include <atomic>
#include <bit>
#include <chrono>
#include <string>

#if ! defined (_WIN32)
 #include <fcntl.h>
 #include <sys/file.h>
 #include <sys/mman.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

namespace conductor
{

static constexpr int numGroups = 4;   // A to D, so that several songs can be open at once

// What a conductor says: an arc, or "play as you are" when it has put down its baton.
struct Score
{
    bool conducting = true;
    Arc arc;
    bool operator== (const Score&) const noexcept = default;
};

class Stand
{
public:
    static constexpr std::uint64_t timeoutMs = 3000;   // without a sign of life for this long, someone has left

    explicit Stand (std::string folderToUse = defaultFolder()) : folder (std::move (folderToUse)) {}
    ~Stand() { close(); }
    Stand (const Stand&) = delete;
    Stand& operator= (const Stand&) = delete;

    static std::string defaultFolder()
    {
       #if defined (_WIN32)
        return {};
       #else
        return "/tmp/nl.shibui.conductor-" + std::to_string (::getuid());
       #endif
    }

    // Opens the file, or opens it again when the system has cleaned up /tmp. Call it before every round of the calls
    // below. It never waits: false can also mean that another plug-in is just opening it.
    bool open()
    {
       #if defined (_WIN32)
        return false;
       #else
        const auto path = folder + "/stand-1";     // another layout gets another number
        struct stat info {};
        if (shared != nullptr)
        {
            if (::lstat (path.c_str(), &info) == 0 && info.st_ino == inode && info.st_dev == device)
                return true;
            close();
        }

        // Everyone can write in /tmp, so only trust a folder that is really ours.
        ::mkdir (folder.c_str(), 0700);
        if (::lstat (folder.c_str(), &info) != 0 || ! S_ISDIR (info.st_mode) || info.st_uid != ::getuid() || (info.st_mode & 022) != 0)
            return false;
        const auto file = ::open (path.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (file < 0)
            return false;
        if (::flock (file, LOCK_EX | LOCK_NB) == 0 && ::fstat (file, &info) == 0 && S_ISREG (info.st_mode) && fill (file, info.st_size))
            if (auto* memory = ::mmap (nullptr, sizeof (Shared), PROT_READ | PROT_WRITE, MAP_SHARED, file, 0); memory != MAP_FAILED)
            {
                shared = static_cast<Shared*> (memory);
                inode = info.st_ino;
                device = info.st_dev;
            }
        ::flock (file, LOCK_UN);   // the mapping would keep the lock alive after close()
        ::close (file);
        return shared != nullptr;
       #endif
    }

    void close() noexcept
    {
       #if ! defined (_WIN32)
        if (shared != nullptr)
            ::munmap (shared, sizeof (Shared));
       #endif
        shared = nullptr;
    }

    // The conductor of a group, several times per second. False when another conductor has the group.
    bool conduct (int group, std::uint64_t id, const Score& score, std::uint64_t now) noexcept
    {
        if (shared == nullptr)
            return false;
        auto& desk = shared->desks[(std::size_t) group];
        auto owner = desk.owner.load();
        if (owner != id && ((owner != 0 && isFresh (desk.seen, now)) || ! desk.owner.compare_exchange_strong (owner, id)))
            return false;

        const auto words = encode (score);
        Words current;
        if (! readWords (desk, current) || current != words)
        {
            // Odd while the arc is being written. A conductor that crashed halfway leaves an odd number behind.
            const auto writing = (desk.version.load() + 1) | 1u;
            desk.version.store (writing);
            for (std::size_t i = 0; i < words.size(); ++i)
                desk.words[i].store (words[i]);
            desk.version.store (writing + 1);
        }
        desk.seen.store (now);
        return true;
    }

    void stopConducting (int group, std::uint64_t id) noexcept
    {
        if (shared == nullptr)
            return;
        auto& desk = shared->desks[(std::size_t) group];
        if (desk.owner.load() == id)
        {
            desk.seen.store (0);
            desk.owner.compare_exchange_strong (id, 0);
        }
    }

    // False when nobody conducts this group now.
    bool read (int group, std::uint64_t now, Score& score) const noexcept
    {
        if (shared == nullptr)
            return false;
        const auto& desk = shared->desks[(std::size_t) group];
        Words words;
        return desk.owner.load() != 0 && isFresh (desk.seen, now) && readWords (desk, words) && decode (words, score);
    }

    // A plug-in that follows says so, for the counter in Dirigent. Group -1 leaves.
    void follow (int group, std::uint64_t id, std::uint64_t now) noexcept
    {
        if (shared == nullptr)
            return;
        auto& chairs = shared->chairs;
        if (chair < 0 || chairs[(std::size_t) chair].owner.load() != id)
        {
            chair = -1;
            for (std::size_t i = 0; group >= 0 && chair < 0 && i < chairs.size(); ++i)
                if (auto owner = chairs[i].owner.load(); owner == 0 || ! isFresh (chairs[i].seen, now))
                    if (chairs[i].owner.compare_exchange_strong (owner, id))
                        chair = (int) i;
        }
        if (chair < 0)
            return;
        auto& mine = chairs[(std::size_t) chair];
        mine.group.store ((std::uint32_t) std::max (0, group));
        mine.seen.store (group < 0 ? 0 : now);
        if (group < 0)
        {
            mine.owner.compare_exchange_strong (id, 0);
            chair = -1;
        }
    }

    int countFollowers (int group, std::uint64_t now) const noexcept
    {
        auto count = 0;
        if (shared != nullptr)
            for (const auto& c : shared->chairs)
                count += c.owner.load() != 0 && isFresh (c.seen, now) && c.group.load() == (std::uint32_t) group;
        return count;
    }

    static std::uint64_t currentTime() noexcept
    {
        using namespace std::chrono;
        return (std::uint64_t) duration_cast<milliseconds> (system_clock::now().time_since_epoch()).count();
    }

private:
    using Word = std::atomic<std::uint32_t>;
    using LongWord = std::atomic<std::uint64_t>;
    static_assert (Word::is_always_lock_free && LongWord::is_always_lock_free);   // or it would not work between processes
    static constexpr std::size_t numWords = 2 + 2 * Arc::maxPoints;
    using Words = std::array<std::uint32_t, numWords>;

    struct Desk
    {
        LongWord owner, seen;
        Word version;
        std::array<Word, numWords> words;
    };
    struct Chair
    {
        LongWord owner, seen;
        Word group;
    };
    struct Shared   // a file full of zeros is a valid start
    {
        std::array<Desk, numGroups> desks;
        std::array<Chair, 256> chairs;
    };

    static bool isFresh (const LongWord& seen, std::uint64_t now) noexcept
    {
        const auto then = seen.load();
        return (then > now ? then - now : now - then) < timeoutMs;
    }

    static std::uint32_t checksum (const Words& words) noexcept
    {
        std::uint32_t sum = 2166136261u;
        for (std::size_t i = 1; i < words.size(); ++i)
            sum = (sum ^ words[i]) * 16777619u;
        return sum;
    }

    static Words encode (const Score& score) noexcept
    {
        Words words {};
        words[1] = (std::uint32_t) score.arc.getNumPoints() | (score.conducting ? 256u : 0u);
        for (int i = 0; i < score.arc.getNumPoints(); ++i)
        {
            words[(std::size_t) (2 + 2 * i)] = std::bit_cast<std::uint32_t> (score.arc[i].beat);
            words[(std::size_t) (3 + 2 * i)] = std::bit_cast<std::uint32_t> (score.arc[i].tension);
        }
        words[0] = checksum (words);
        return words;
    }

    static bool decode (const Words& words, Score& score) noexcept
    {
        std::array<Point, Arc::maxPoints> points;
        for (std::size_t i = 0; i < points.size(); ++i)
            points[i] = { std::bit_cast<float> (words[2 + 2 * i]), std::bit_cast<float> (words[3 + 2 * i]) };
        Score found { (words[1] & 256u) != 0, {} };
        if (words[0] != checksum (words) || ! found.arc.set (points.data(), (int) (words[1] & 255u)))
            return false;
        score = found;
        return true;
    }

    // False when the arc is being written right now. The next round will do.
    static bool readWords (const Desk& desk, Words& words) noexcept
    {
        const auto before = desk.version.load();
        for (std::size_t i = 0; i < words.size(); ++i)
            words[i] = desk.words[i].load();
        return (before & 1u) == 0 && desk.version.load() == before;
    }

   #if ! defined (_WIN32)
    // Really writes the zeros: a file with holes would crash the host when the disk is full.
    static bool fill (int file, off_t size) noexcept
    {
        static constexpr std::array<char, 1024> zeros {};
        while (size < (off_t) sizeof (Shared))
        {
            const auto written = ::pwrite (file, zeros.data(), std::min (zeros.size(), sizeof (Shared) - (std::size_t) size), size);
            if (written <= 0)
                return false;
            size += written;
        }
        return true;
    }
    ino_t inode = 0;
    dev_t device = 0;
   #endif

    std::string folder;
    Shared* shared = nullptr;
    int chair = -1;
};

} // namespace conductor
