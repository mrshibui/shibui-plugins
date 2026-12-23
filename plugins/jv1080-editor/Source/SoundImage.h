// SPDX-License-Identifier: GPL-3.0-only
// The whole sound as one row of bytes: patch common, 4 tones, performance common, 16 parts.
#pragma once

#include "Protocol.h"
#include "Schema.gen.h"

#include <array>
#include <span>

namespace jv
{

constexpr int commonSize = 0x48, toneSize = 0x81, perfCommonSize = 0x40, partSize = 0x13;
constexpr int patchSize = commonSize + 4 * toneSize;
constexpr int perfSize = perfCommonSize + 16 * partSize;
constexpr int imageSize = patchSize + perfSize;
constexpr int numBlocks = 22, firstPerfBlock = 5;
constexpr int nameSize = 12;
static_assert (sizeof (schema::initialPatch) == patchSize && sizeof (schema::initialPerformance) == perfSize);

using Image = std::array<std::uint8_t, imageSize>;

struct SoundBlock
{
    int start, size;
    std::span<const schema::Spec> specs;
};

constexpr SoundBlock blockAt (int index)
{
    if (index == 0)              return { 0, commonSize, schema::patchCommon };
    if (index < firstPerfBlock)  return { commonSize + (index - 1) * toneSize, toneSize, schema::patchTone };
    if (index == firstPerfBlock) return { patchSize, perfCommonSize, schema::perfCommon };
    return { patchSize + perfCommonSize + (index - firstPerfBlock - 1) * partSize, partSize, schema::perfPart };
}

// part: -1 for the patch of Patch mode, or 0 to 15 for the patch of that part in the performance
constexpr std::uint32_t addressOf (int block, int part)
{
    const auto patch = part < 0 ? address (3, 0, 0, 0) : address (2, (std::uint32_t) part, 0, 0);
    if (block == 0)              return patch;
    if (block < firstPerfBlock)  return patch + address (0, 0, 0x10 + 2 * (std::uint32_t) (block - 1), 0);
    if (block == firstPerfBlock) return address (1, 0, 0, 0);
    return address (1, 0, 0x10 + (std::uint32_t) (block - firstPerfBlock - 1), 0);
}

inline Image initialImage()
{
    Image image;
    std::copy (std::begin (schema::initialPatch), std::end (schema::initialPatch), image.begin());
    std::copy (std::begin (schema::initialPerformance), std::end (schema::initialPerformance), image.begin() + patchSize);
    return image;
}

inline int get (const std::uint8_t* block, const schema::Spec& s)
{
    return s.size == 2 ? ((block[s.offset] & 15) << 4) | (block[s.offset + 1] & 15) : block[s.offset];
}

inline void set (std::uint8_t* block, const schema::Spec& s, int value)
{
    if (s.size == 2)
    {
        block[s.offset] = (std::uint8_t) (value >> 4);
        block[s.offset + 1] = (std::uint8_t) (value & 15);
    }
    else
        block[s.offset] = (std::uint8_t) value;
}

// Offsets inside the blocks that limit each other
constexpr int efxTypeInPatch = 0x0c, efxTypeInPerf = 0x0d;
constexpr int toneWaveGroup = 0x01, toneWaveGroupId = 0x02, toneWave = 0x03;

// Automation and project files can ask for anything. The JV-1080 only ever gets values that it knows.
inline void makeValid (Image& image)
{
    for (int b = 0; b < numBlocks; ++b)
    {
        const auto block = blockAt (b);
        auto* bytes = image.data() + block.start;
        if (b == 0 || b == firstPerfBlock)
            for (int i = 0; i < nameSize; ++i)
                bytes[i] = std::clamp<std::uint8_t> (bytes[i], 32, 125);

        for (const auto& s : block.specs)
        {
            auto max = s.max;
            if (s.efxIndex >= 0)   // the EFX type comes before its parameters in the table
                max = schema::efxParams[bytes[b == 0 ? efxTypeInPatch : efxTypeInPerf]][s.efxIndex].max;
            set (bytes, s, std::clamp (get (bytes, s), s.min, max));
        }

        const auto keepOrder = [bytes] (int low, int high) { bytes[low] = std::min (bytes[low], bytes[high]); };
        if (block.size == toneSize)
        {
            keepOrder (0x0c, 0x0d);   // velocity range
            keepOrder (0x0e, 0x0f);   // key range
            if (bytes[toneWaveGroup] == 0)
            {
                bytes[toneWaveGroupId] = std::clamp<std::uint8_t> (bytes[toneWaveGroupId], 1, 2);
                const auto wave = (bytes[toneWave] << 4) | bytes[toneWave + 1];
                if (bytes[toneWaveGroupId] == 2 && wave > 192)   // INT-B has 193 waves
                {
                    bytes[toneWave] = 192 >> 4;
                    bytes[toneWave + 1] = 192 & 15;
                }
            }
        }
        if (block.size == partSize)
            keepOrder (0x11, 0x12);
        if (b == firstPerfBlock)
            for (int i = 0, left = 64; i < 16; ++i)   // the parts share 64 voices
            {
                bytes[0x30 + i] = (std::uint8_t) std::min<int> (bytes[0x30 + i], left);
                left -= bytes[0x30 + i];
            }
    }
}

struct Run { int block = 0, offset = 0, size = 0; };   // offset inside the block

// The next stretch of bytes that differs, from the given place on and then around. Size 0: nothing differs.
inline Run nextDifference (const Image& known, const Image& wanted, int from)
{
    int at = -1;
    for (int i = 0; i < imageSize && at < 0; ++i)
        if (const auto k = (from + i) % imageSize; known[(std::size_t) k] != wanted[(std::size_t) k])
            at = k;
    if (at < 0)
        return {};

    int b = 0;
    while (at >= blockAt (b).start + blockAt (b).size)
        ++b;
    const auto block = blockAt (b);
    const auto differs = [&] (int offset) { return known[(std::size_t) (block.start + offset)] != wanted[(std::size_t) (block.start + offset)]; };

    // A new message costs 11 bytes, so a few unchanged bytes in between may come along.
    int first = at - block.start, last = first;
    for (int i = first + 1; i < block.size && i - last <= 8; ++i)
        if (differs (i))
            last = i;

    // These belong together: the JV should not see half of a change.
    const auto together = [&] (int start, int size)
    {
        if (first < start + size && last >= start)
        {
            first = std::min (first, start);
            last = std::max (last, start + size - 1);
        }
    };
    const auto isTone = block.size == toneSize, isPart = block.size == partSize;
    if (isTone)
    {
        together (toneWaveGroup, 4);   // group and number of the wave
        together (0x0c, 2);
        together (0x0e, 2);
    }
    else if (isPart)
    {
        together (0x02, 4);            // bank and number of the patch
        together (0x11, 2);
    }
    else
    {
        const auto efxType = b == 0 ? efxTypeInPatch : efxTypeInPerf;
        together (0, nameSize);
        together (efxType + 0x20, 2);  // tempo
        if (differs (efxType))
            together (efxType, 13);    // the type decides what the 12 values mean
    }
    return { b, first, last - first + 1 };
}

} // namespace jv
