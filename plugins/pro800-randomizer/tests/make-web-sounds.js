// Usage: node make-web-sounds.js <core.js of the web version> > WebSounds.h
// Sounds made by the web version, as reference for the C++ port. Values are in the order of the web version's list,
// which is the order of `Key` in Sound.h.
const fs = require('fs'), vm = require('vm');
const context = {}; vm.createContext(context);
vm.runInContext(fs.readFileSync(process.argv[2], 'utf8'), context);
const PH = context.PH, names = Object.keys(PH.PROFILES), groups = ['osc', 'filter', 'env', 'mod'];
const values = s => '{ ' + PH.P.map(p => s[p.key]).join(', ') + ' }';
const rows = [];
for (let seed = 1; seed <= 60; seed++) {
  const p = seed % 6, limits = PH.PROFILES[names[p]].limits || {};
  const sound = PH.newSound(seed * 7919, names[p]), other = PH.newSound(seed + 5000, names[(p + 1) % 6]);
  rows.push(`    { ${seed}, ${p}, ${values(sound)},\n      ${values(PH.newVariation(sound, 0.35, seed, { limits, locks: seed % 2 ? ['filter'] : [] }))},\n` +
    `      ${values(PH.rerollSection(sound, groups[seed % 4], names[p], seed))},\n      ${values(PH.breed(sound, other, seed, limits).sound)} }`);
}
console.log(`// Made by make-web-sounds.js from the web version. Do not edit.
#pragma once
#include "Sound.h"
struct WebSounds { std::uint32_t seed; int profile; randomizer::Sound sound, variation, reroll, child; };
inline const WebSounds webSounds[] {
${rows.join(',\n')}
};`);
