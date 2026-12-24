// SPDX-License-Identifier: GPL-3.0-only
// Sounds for the tests: patches and presets with random, but possible, values.
#pragma once

#include "JvMorph.h"
#include "ProMorph.h"

#include <random>

namespace sounds
{

// tones: one bit for each tone that is on
inline morph::jv::Patch jvPatch (unsigned seed, int tones, int structure12 = 0, int structure34 = 0)
{
    std::mt19937 random (seed);
    const auto upTo = [&random] (int max) { return (std::uint8_t) (random() % (unsigned) (max + 1)); };
    morph::jv::Patch p {};
    for (int i = 0; i < 12; ++i)
        p[(std::size_t) i] = (std::uint8_t) ('A' + upTo (25));
    for (int i = 12; i < morph::jv::commonSize; ++i)
        p[(std::size_t) i] = upTo (1);
    p[morph::jv::efxType] = upTo (39);
    for (int i : { 13, 14, 15, 26, 27, 28, 33, 34, 35, 36, 37, 40, 41, 43, 46, 47, 48, 57 })
        p[(std::size_t) i] = (std::uint8_t) (1 + upTo (126));
    for (int i : { 0x1e, 0x20 })
        p[(std::size_t) i] = upTo (126);
    p[morph::jv::reverbType] = upTo (7);
    p[morph::jv::tempo] = 7;
    p[morph::jv::tempo + 1] = upTo (15);
    p[morph::jv::structure] = (std::uint8_t) structure12;
    p[morph::jv::structure + 2] = (std::uint8_t) structure34;

    for (int t = 0; t < 4; ++t)
    {
        auto* tone = p.data() + morph::jv::toneStart (t);
        for (int o = 0; o < morph::jv::toneSize; ++o)
            tone[o] = upTo (126);
        for (int o : { 0x01, 0x05, 0x06, 0x07, 0x09, 0x10, 0x11, 0x12, 0x13, 0x14, 0x2d, 0x2e, 0x30, 0x32, 0x34, 0x35, 0x36, 0x38, 0x3a, 0x3c, 0x50, 0x56, 0x66, 0x69, 0x7d })
            tone[o] = upTo (2);
        for (int o : { 0x03, 0x04, 0x08, 0x40, 0x43, 0x44, 0x45, 0x52, 0x58, 0x59, 0x5a, 0x68, 0x6b, 0x6c, 0x6d, 0x78 })
            tone[o] = upTo (14);
        for (int o = 0x15; o < 0x2d; o += 2)
            tone[o] = upTo (18);
        tone[0x3d] = (std::uint8_t) (36 + upTo (24));
        tone[0x3e] = upTo (100);
        tone[0x0c] = 1;
        tone[0x0d] = 127;
        tone[0x0e] = 0;
        tone[0x0f] = 127;
        tone[morph::jv::toneOn] = (tones >> t & 1) != 0 ? 1 : 0;
        tone[morph::jv::toneLevel] = (std::uint8_t) (90 + upTo (37));
    }
    return p;
}

inline recall::Bytes proPreset (const char* name, unsigned seed)
{
    using namespace recall::pro800;
    std::mt19937 random (seed);
    recall::Bytes data (198, 0);
    for (std::size_t i = 1; i < data.size(); ++i)
        if (i % 8 != 0)
            setByteAt (data, i, i >= 63 && i <= 86 ? random() % 2 : (unsigned) random() & 0xff);
    setByteAt (data, 5, 111);
    for (std::size_t i = 172; i < 190; ++i)
        if (i % 8 != 0)
            setByteAt (data, i, *name != 0 ? (unsigned) *name++ : 0u);
    return data;
}

} // namespace sounds
