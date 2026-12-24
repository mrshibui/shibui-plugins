// SPDX-License-Identifier: GPL-3.0-only
#include "SoundImage.h"

#include <iostream>
#include <random>

static int failures = 0;
static void check (bool ok, const char* what)
{
    if (! ok) { ++failures; std::cout << "FAILED  " << what << std::endl; }
}

int main()
{
    using namespace jv;

    // Every byte of every block belongs to exactly one control, except the names.
    for (int b = 0; b < numBlocks; ++b)
    {
        const auto block = blockAt (b);
        std::vector<int> used ((std::size_t) block.size);
        for (const auto& s : block.specs)
            for (int i = 0; i < s.size; ++i)
                ++used[(std::size_t) (s.offset + i)];
        for (int i = 0; i < block.size; ++i)
            check (used[(std::size_t) i] == ((b == 0 || b == firstPerfBlock) && i < nameSize ? 0 : 1), "each byte has one control");
        check (b == 0 || block.start == blockAt (b - 1).start + blockAt (b - 1).size, "blocks follow each other");
    }
    check (blockAt (numBlocks - 1).start + partSize == imageSize, "image size");

    // Roland's own addresses
    check (addressOf (0, -1) == address (3, 0, 0, 0) && addressOf (4, -1) == address (3, 0, 0x16, 0), "Patch mode");
    check (addressOf (0, 1) == address (2, 1, 0, 0) && addressOf (2, 15) == address (2, 15, 0x12, 0), "patches of parts");
    check (addressOf (5, 3) == address (1, 0, 0, 0) && addressOf (21, 3) == address (1, 0, 0x1f, 0), "performance");
    // Example from the manual: tone 1 to 4 addresses and a checksum of 7-bit sums
    check (message (0x10, dt1, address (3, 0, 0x10, 0x51), { 0x40 }) == Bytes ({ 0xf0, 0x41, 0x10, 0x6a, 0x12, 3, 0, 0x10, 0x51, 0x40, 0x5c, 0xf7 }), "message");

    auto valid = initialImage();
    makeValid (valid);
    check (valid == initialImage(), "initial sound is valid");

    std::mt19937 random (1);
    for (int round = 0; round < 3000; ++round)
    {
        Image wild;
        for (auto& v : wild) v = (std::uint8_t) (random() & 0xff);
        makeValid (wild);
        auto again = wild;
        makeValid (again);
        check (again == wild, "valid stays valid");
        for (int b = 0; b < numBlocks; ++b)
            for (const auto& s : blockAt (b).specs)
            {
                const auto v = get (wild.data() + blockAt (b).start, s);
                check (v >= s.min && v <= s.max, "in range");
            }
        for (auto v : wild) check (v < 0x80, "7 bits");

        // Sending the differences one by one always ends with the same sound.
        auto known = initialImage();
        auto wanted = round % 2 == 0 ? wild : known;
        if (round % 2 == 1)
            for (int i = 0; i < 5; ++i)
                wanted[random() % imageSize] ^= 1;
        int cursor = (int) (random() % imageSize), messages = 0;
        for (;; ++messages)
        {
            const auto run = nextDifference (known, wanted, cursor);
            if (run.size == 0 || messages > 500) break;
            check (run.offset >= 0 && run.offset + run.size <= blockAt (run.block).size, "message stays in its block");
            const auto start = blockAt (run.block).start + run.offset;
            std::copy (wanted.begin() + start, wanted.begin() + start + run.size, known.begin() + start);
            cursor = (start + run.size) % imageSize;
        }
        check (known == wanted, "differences are complete");
        check (messages <= (round % 2 == 0 ? 60 : 5), "few messages");
    }

    auto known = initialImage(), wanted = known;
    wanted[commonSize + 0x51] = 5;
    auto run = nextDifference (known, wanted, 700);
    check (run.block == 1 && run.offset == 0x51 && run.size == 1, "one control is one byte");
    wanted = known;
    wanted[commonSize + toneWave + 1] = 5;
    run = nextDifference (known, wanted, 0);
    check (run.block == 1 && run.offset == 1 && run.size == 4, "a wave goes with its group");
    wanted = known;
    wanted[efxTypeInPatch] = 4;
    run = nextDifference (known, wanted, 0);
    check (run.offset == efxTypeInPatch && run.size == 13, "an EFX type goes with its values");

    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures == 0 ? 0 : 1;
}
