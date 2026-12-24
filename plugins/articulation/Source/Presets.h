// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "Articulation.h"

namespace articulation
{

struct Family
{
    const char* name;
    std::array<const char*, numKeyswitches> articulations;    // in the order of their keyswitches; shorter lists end early
    std::array<int, numWays> keys;                            // legato, held, short, very short, short and soft
};

// BBC Symphony Orchestra Professional and Core have the same order; Core stops earlier for some instruments. The first
// keyswitch is C-2 (MIDI note 0). Checked with the articulation lists in the manuals and the articulation sets for
// Logic made by users, see the README.
inline constexpr std::array<Family, 4> families {{
    { "STRINGS", { "Legato", "Long", "Long CS", "Long Flautando", "Spiccato", "Staccato", "Pizzicato", "Col Legno",
                   "Tremolo", "Trill Major 2nd", "Trill Minor 2nd", "Long Sul Tasto", "Long Harmonics", "Short Harmonics",
                   "Bartok Pizzicato", "Long Marcato Attack", "Tremolo Sul Pont", "Tremolo CS", "Long Sul Pont", "Spiccato CS" },
      { 0, 1, 5, 4, 6 } },
    { "WOODWINDS", { "Legato", "Long", "Trill Major 2nd", "Trill Minor 2nd", "Staccatissimo", "Tenuto", "Marcato",
                     "Long Flutter", "Multi-tongue" },
      { 0, 1, 5, 4, -1 } },
    { "BRASS", { "Legato", "Long", "Staccatissimo", "Marcato", "Long Cuivre", "Long Sfz", "Long Flutter", "Multi-tongue" },
      { 0, 1, -1, 2, -1 } },
    // BBC SO Discover. The woodwinds and brass only have the first two there: Long and Staccatissimo.
    { "DISCOVER", { "Long", "Spiccato", "Pizzicato", "Tremolo" },
      { -1, 0, -1, 1, 2 } },
}};

} // namespace articulation
