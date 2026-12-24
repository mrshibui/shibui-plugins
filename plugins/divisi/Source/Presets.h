// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "Divisi.h"

namespace divisi
{

struct Family
{
    const char* name;
    std::array<const char*, numSections> sections;
    std::array<Section, numSections> values;
};

// Usual orchestral ranges, as they sound. Not measured from a sample library.
inline constexpr std::array<Family, 3> families {{
    { "STRINGS", { "VIOLINS 1", "VIOLINS 2", "VIOLAS", "CELLI", "BASSES" },
      {{ { Role::part, 1, 55, 100 }, { Role::part, 2, 55, 93 }, { Role::part, 3, 48, 86 },
         { Role::part, 4, 36, 76 }, { Role::below, 5, 24, 55 } }} },
    { "WOODWINDS", { "FLUTES", "OBOES", "CLARINETS", "BASSOONS", "CONTRABSN" },
      {{ { Role::part, 1, 60, 96 }, { Role::part, 2, 58, 89 }, { Role::part, 3, 50, 86 },
         { Role::part, 4, 34, 72 }, { Role::off, 5, 22, 48 } }} },
    { "BRASS", { "TRUMPETS", "HORNS", "TROMBONES", "BASS TBN", "TUBA" },
      {{ { Role::part, 1, 54, 82 }, { Role::part, 2, 41, 77 }, { Role::part, 3, 40, 70 },
         { Role::part, 4, 34, 65 }, { Role::below, 5, 26, 58 } }} },
}};

inline Settings makeDefaults()
{
    Settings s;
    s.sections = families[0].values;
    return s;
}

} // namespace divisi
