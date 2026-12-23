/* JV-1080 Patch Editor — core: schema, validation, SysEx encode/decode.
 * No DOM, no MIDI. Runs in the browser and in Node (tests).
 *
 * Sources: Roland JV-1080 Owner's Manual, MIDI Implementation pp.149-155 (parameter address map),
 * cross-checked against the JV-1010 Owner's Manual (same address map, clean text layer).
 */
(function (root) {
  'use strict';

  const MODEL_ID = 0x6A;
  const ROLAND = 0x41;
  const DT1 = 0x12, RQ1 = 0x11;

  // ---------- value lists ----------
  const L = {
    offOn: ['OFF', 'ON'],
    keyfollowA: ['-100', '-70', '-50', '-30', '-10', '0', '+10', '+20', '+30', '+40', '+50', '+70', '+100', '+120', '+150', '+200'],
    keyfollowB: ['-100', '-70', '-50', '-40', '-30', '-20', '-10', '0', '+10', '+20', '+30', '+40', '+50', '+70', '+100'],
    ctrlDest: ['OFF', 'PCH', 'CUT', 'RES', 'LEV', 'PAN', 'MIX', 'CHO', 'REV', 'PL1', 'PL2', 'FL1', 'FL2', 'AL1', 'AL2', 'pL1', 'pL2', 'L1R', 'L2R'],
    efxCtrlSrc: ['OFF', 'SYS-CTRL1', 'SYS-CTRL2', 'MODULATION', 'BREATH', 'FOOT', 'VOLUME', 'PAN', 'EXPRESSION', 'BENDER', 'AFTERTOUCH'],
    patchCtrlSrc: ['OFF', 'SYS-CTRL1', 'SYS-CTRL2', 'MODULATION', 'BREATH', 'FOOT', 'VOLUME', 'PAN', 'EXPRESSION', 'BENDER', 'AFTERTOUCH', 'LFO1', 'LFO2', 'VELOCITY', 'KEYFOLLOW', 'PLAYMATE'],
    hfDamp: ['200 Hz', '250 Hz', '315 Hz', '400 Hz', '500 Hz', '630 Hz', '800 Hz', '1.0 kHz', '1.25 kHz', '1.6 kHz', '2.0 kHz', '2.5 kHz', '3.15 kHz', '4.0 kHz', '5.0 kHz', '6.3 kHz', '8.0 kHz', 'BYPASS'],
    reverbType: ['ROOM1', 'ROOM2', 'STAGE1', 'STAGE2', 'HALL1', 'HALL2', 'DELAY', 'PAN-DLY'],
    chorusOut: ['MIX', 'REV', 'MIX+REV'],
    efxOut: ['MIX', 'DIRECT 1', 'DIRECT 2'],
    holdPeak: ['OFF', 'HOLD', 'PEAK'],
    keyAssign: ['POLY', 'SOLO'],
    portaMode: ['NORMAL', 'LEGATO'],
    portaType: ['RATE', 'TIME'],
    portaStart: ['PITCH', 'NOTE'],
    octave: ['-3', '-2', '-1', '0', '+1', '+2', '+3'],
    stretch: ['OFF', '1', '2', '3'],
    voicePrio: ['LAST', 'LOUDEST'],
    structure: ['1', '2', '3', '4', '5', '6', '7', '8', '9', '10'],
    booster: ['0 dB', '+6 dB', '+12 dB', '+18 dB'],
    waveGroupType: ['INT', 'PCM', 'EXP'],
    waveGain: ['-6 dB', '0 dB', '+6 dB', '+12 dB'],
    fxmColor: ['1', '2', '3', '4'],
    fxmDepth: ['1', '2', '3', '4', '5', '6', '7', '8', '9', '10', '11', '12', '13', '14', '15', '16'],
    toneDelay: ['NORMAL', 'HOLD', 'PLAYMATE', 'CLOCK-SYNC', 'TAP-SYNC', 'KEY-OFF-NORMAL', 'KEY-OFF-DECAY'],
    panCtrl: ['OFF', 'CONTINUOUS', 'KEY-ON'],
    lfoWave: ['TRI', 'SIN', 'SAW', 'SQR', 'TRP', 'S&H', 'RND', 'CHS'],
    lfoOffset: ['-100', '-50', '0', '+50', '+100'],
    lfoFade: ['KEY-ON-IN', 'KEY-ON-OUT', 'KEY-OFF-IN', 'KEY-OFF-OUT'],
    lfoSync: ['OFF', 'CLOCK', 'TAP'],
    randomPitch: ['0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '10', '20', '30', '40', '50', '60', '70', '80', '90', '100', '200', '300', '400', '500', '600', '700', '800', '900', '1000', '1100', '1200'],
    filterType: ['OFF', 'LPF', 'BPF', 'HPF', 'PKG'],
    velCurve: ['1', '2', '3', '4', '5', '6', '7'],
    biasDir: ['LOWER', 'UPPER', 'LOWER&UPPER', 'ALL'],
    toneOut: ['MIX', 'EFX', 'DIRECT 1', 'DIRECT 2'],
    patchGroupType: ['USER/PRESET', 'PCM', 'EXP'],
    partOut: ['MIX', 'EFX', 'DIRECT 1', 'DIRECT 2', 'PATCH'],
    efxSource: ['PERFORM', 'PART 1', 'PART 2', 'PART 3', 'PART 4', 'PART 5', 'PART 6', 'PART 7', 'PART 8', 'PART 9', 'PART 11', 'PART 12', 'PART 13', 'PART 14', 'PART 15', 'PART 16'],
  };

  const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
  function noteName(n) { return NOTE_NAMES[n % 12] + (Math.floor(n / 12) - 1); }
  function signed(n) { return n > 0 ? '+' + n : String(n); }
  function panText(v) { return v < 64 ? 'L' + (64 - v) : v === 64 ? '0' : (v - 64) + 'R'; }

  // ---------- parameter definitions ----------
  // f: display kind. 'raw' | 'list' (uses p.list) | 'add' (p.add) | 'pan' | 'note' | 'char' | 'vsens' | 'bendDown'
  function P(off, id, name, min, max, f, extra) {
    return Object.assign({ off, id, name, min, max, f: f || 'raw', size: 1 }, extra || {});
  }
  function Lst(off, id, name, list, extra) { return P(off, id, name, 0, list.length - 1, 'list', Object.assign({ list }, extra)); }
  function Sw(off, id, name) { return Lst(off, id, name, L.offOn); }
  function Bi(off, id, name) { return P(off, id, name, 0, 126, 'add', { add: -63 }); } // -63..+63
  function Nib(off, id, name, min, max, f, extra) { return P(off, id, name, min, max, f, Object.assign({ size: 2 }, extra)); }

  function nameParams(prefix) {
    const a = [];
    for (let i = 0; i < 12; i++) a.push(P(i, 'name' + i, prefix + ' name ' + (i + 1), 32, 127, 'char', { hidden: true }));
    return a;
  }
  function efxBlock(base) { // base = offset of EFX type
    const a = [P(base, 'efxType', 'EFX type', 0, 39, 'efxType')];
    for (let i = 0; i < 12; i++) a.push(P(base + 1 + i, 'efxP' + (i + 1), 'EFX parameter ' + (i + 1), 0, 127, 'efxParam', { efxIndex: i }));
    const o = base + 13;
    a.push(Lst(o, 'efxOut', 'EFX output assign', L.efxOut));
    a.push(P(o + 1, 'efxOutLevel', 'EFX output level', 0, 127));
    a.push(P(o + 2, 'efxChorus', 'EFX chorus send', 0, 127));
    a.push(P(o + 3, 'efxReverb', 'EFX reverb send', 0, 127));
    a.push(Lst(o + 4, 'efxCtrlSrc1', 'EFX control source 1', L.efxCtrlSrc));
    a.push(Bi(o + 5, 'efxCtrlDepth1', 'EFX control depth 1'));
    a.push(Lst(o + 6, 'efxCtrlSrc2', 'EFX control source 2', L.efxCtrlSrc));
    a.push(Bi(o + 7, 'efxCtrlDepth2', 'EFX control depth 2'));
    const c = o + 8;
    a.push(P(c, 'choLevel', 'Chorus level', 0, 127));
    a.push(P(c + 1, 'choRate', 'Chorus rate', 0, 127));
    a.push(P(c + 2, 'choDepth', 'Chorus depth', 0, 127));
    a.push(P(c + 3, 'choPreDelay', 'Chorus pre-delay', 0, 127));
    a.push(P(c + 4, 'choFeedback', 'Chorus feedback', 0, 127));
    a.push(Lst(c + 5, 'choOut', 'Chorus output', L.chorusOut));
    const r = c + 6;
    a.push(Lst(r, 'revType', 'Reverb type', L.reverbType));
    a.push(P(r + 1, 'revLevel', 'Reverb level', 0, 127));
    a.push(P(r + 2, 'revTime', 'Reverb time', 0, 127));
    a.push(Lst(r + 3, 'revHFDamp', 'Reverb HF damp', L.hfDamp));
    a.push(P(r + 4, 'revFeedback', 'Delay feedback', 0, 127));
    a.push(Nib(r + 5, 'tempo', 'Default tempo', 20, 250, 'raw', { unit: ' BPM' }));
    return a;
  }

  // Patch common: 72 bytes (00 00 - 00 47)
  const PATCH_COMMON = [].concat(nameParams('Patch'), efxBlock(0x0C), [
    P(0x2E, 'level', 'Patch level', 0, 127),
    P(0x2F, 'pan', 'Patch pan', 0, 127, 'pan'),
    P(0x30, 'analogFeel', 'Analog feel', 0, 127),
    P(0x31, 'bendUp', 'Bend range up', 0, 12),
    P(0x32, 'bendDown', 'Bend range down', 0, 48, 'bendDown'),
    Lst(0x33, 'keyAssign', 'Key assign', L.keyAssign),
    Sw(0x34, 'soloLegato', 'Solo legato'),
    Sw(0x35, 'porta', 'Portamento'),
    Lst(0x36, 'portaMode', 'Portamento mode', L.portaMode),
    Lst(0x37, 'portaType', 'Portamento type', L.portaType),
    Lst(0x38, 'portaStart', 'Portamento start', L.portaStart),
    P(0x39, 'portaTime', 'Portamento time', 0, 127),
    Lst(0x3A, 'ctrlSrc2', 'Control 2 source', L.patchCtrlSrc),
    Lst(0x3B, 'ctrlSrc3', 'Control 3 source', L.patchCtrlSrc),
    Lst(0x3C, 'efxHoldPeak', 'EFX control hold/peak', L.holdPeak),
    Lst(0x3D, 'ctrl1HoldPeak', 'Control 1 hold/peak', L.holdPeak),
    Lst(0x3E, 'ctrl2HoldPeak', 'Control 2 hold/peak', L.holdPeak),
    Lst(0x3F, 'ctrl3HoldPeak', 'Control 3 hold/peak', L.holdPeak),
    Sw(0x40, 'velRangeSw', 'Velocity range switch'),
    Lst(0x41, 'octave', 'Octave shift', L.octave),
    Lst(0x42, 'stretch', 'Stretch tune', L.stretch),
    Lst(0x43, 'voicePrio', 'Voice priority', L.voicePrio),
    Lst(0x44, 'struct12', 'Structure 1&2', L.structure),
    Lst(0x45, 'boost12', 'Booster 1&2', L.booster),
    Lst(0x46, 'struct34', 'Structure 3&4', L.structure),
    Lst(0x47, 'boost34', 'Booster 3&4', L.booster),
  ]);
  const PATCH_COMMON_SIZE = 0x48;

  // Patch tone: 129 bytes (00 00 - 01 00)
  function ctrlParams() {
    const a = []; let o = 0x15;
    for (let c = 1; c <= 3; c++) for (let d = 1; d <= 4; d++) {
      a.push(Lst(o++, `c${c}dest${d}`, `Control ${c} destination ${d}`, L.ctrlDest));
      a.push(Bi(o++, `c${c}depth${d}`, `Control ${c} depth ${d}`));
    }
    return a;
  }
  function lfoParams(n, o) {
    return [
      Lst(o, `lfo${n}Wave`, `LFO${n} waveform`, L.lfoWave),
      Sw(o + 1, `lfo${n}KeySync`, `LFO${n} key sync`),
      P(o + 2, `lfo${n}Rate`, `LFO${n} rate`, 0, 127),
      Lst(o + 3, `lfo${n}Offset`, `LFO${n} offset`, L.lfoOffset),
      P(o + 4, `lfo${n}Delay`, `LFO${n} delay`, 0, 127),
      Lst(o + 5, `lfo${n}FadeMode`, `LFO${n} fade mode`, L.lfoFade),
      P(o + 6, `lfo${n}Fade`, `LFO${n} fade time`, 0, 127),
      Lst(o + 7, `lfo${n}Sync`, `LFO${n} external sync`, L.lfoSync),
    ];
  }
  const VS = (off, id, name) => P(off, id, name, 0, 125, 'vsens');
  const KB = (off, id, name) => Lst(off, id, name, L.keyfollowB);
  const PATCH_TONE = [].concat([
    Sw(0x00, 'on', 'Tone switch'),
    Lst(0x01, 'waveGroup', 'Wave group', L.waveGroupType),
    P(0x02, 'waveGroupId', 'Wave group ID', 0, 127),
    Nib(0x03, 'wave', 'Wave number', 0, 254, 'add', { add: 1, nosign: true }),
    Lst(0x05, 'waveGain', 'Wave gain', L.waveGain),
    Sw(0x06, 'fxm', 'FXM'),
    Lst(0x07, 'fxmColor', 'FXM color', L.fxmColor),
    Lst(0x08, 'fxmDepth', 'FXM depth', L.fxmDepth),
    Lst(0x09, 'delayMode', 'Tone delay mode', L.toneDelay),
    P(0x0A, 'delayTime', 'Tone delay time', 0, 127),
    P(0x0B, 'velXfade', 'Velocity cross fade', 0, 127),
    P(0x0C, 'velLo', 'Velocity range lower', 1, 127),
    P(0x0D, 'velHi', 'Velocity range upper', 1, 127),
    P(0x0E, 'keyLo', 'Key range lower', 0, 127, 'note'),
    P(0x0F, 'keyHi', 'Key range upper', 0, 127, 'note'),
    Sw(0x10, 'redamper', 'Redamper control'),
    Sw(0x11, 'volumeCtrl', 'Volume control'),
    Sw(0x12, 'hold1Ctrl', 'Hold-1 control'),
    Sw(0x13, 'benderCtrl', 'Bender control'),
    Lst(0x14, 'panCtrl', 'Pan control', L.panCtrl),
  ], ctrlParams(), lfoParams(1, 0x2D), lfoParams(2, 0x35), [
    P(0x3D, 'coarse', 'Coarse tune', 0, 96, 'add', { add: -48 }),
    P(0x3E, 'fine', 'Fine tune', 0, 100, 'add', { add: -50 }),
    Lst(0x3F, 'randomPitch', 'Random pitch depth', L.randomPitch, { unit: ' cent' }),
    Lst(0x40, 'pitchKF', 'Pitch keyfollow', L.keyfollowA),
    P(0x41, 'penvDepth', 'Pitch env depth', 0, 24, 'add', { add: -12 }),
    VS(0x42, 'penvVelSens', 'Pitch env velocity sens'),
    KB(0x43, 'penvVelT1', 'Pitch env velocity time 1'),
    KB(0x44, 'penvVelT4', 'Pitch env velocity time 4'),
    KB(0x45, 'penvTimeKF', 'Pitch env time keyfollow'),
    P(0x46, 'penvT1', 'Pitch env T1', 0, 127), P(0x47, 'penvT2', 'Pitch env T2', 0, 127),
    P(0x48, 'penvT3', 'Pitch env T3', 0, 127), P(0x49, 'penvT4', 'Pitch env T4', 0, 127),
    Bi(0x4A, 'penvL1', 'Pitch env L1'), Bi(0x4B, 'penvL2', 'Pitch env L2'),
    Bi(0x4C, 'penvL3', 'Pitch env L3'), Bi(0x4D, 'penvL4', 'Pitch env L4'),
    Bi(0x4E, 'pitchLfo1', 'Pitch LFO1 depth'), Bi(0x4F, 'pitchLfo2', 'Pitch LFO2 depth'),
    Lst(0x50, 'filterType', 'Filter type', L.filterType),
    P(0x51, 'cutoff', 'Cutoff', 0, 127),
    Lst(0x52, 'cutoffKF', 'Cutoff keyfollow', L.keyfollowA),
    P(0x53, 'resonance', 'Resonance', 0, 127),
    VS(0x54, 'resoVelSens', 'Resonance velocity sens'),
    Bi(0x55, 'fenvDepth', 'Filter env depth'),
    Lst(0x56, 'fenvVelCurve', 'Filter env velocity curve', L.velCurve),
    VS(0x57, 'fenvVelSens', 'Filter env velocity sens'),
    KB(0x58, 'fenvVelT1', 'Filter env velocity time 1'),
    KB(0x59, 'fenvVelT4', 'Filter env velocity time 4'),
    KB(0x5A, 'fenvTimeKF', 'Filter env time keyfollow'),
    P(0x5B, 'fenvT1', 'Filter env T1', 0, 127), P(0x5C, 'fenvT2', 'Filter env T2', 0, 127),
    P(0x5D, 'fenvT3', 'Filter env T3', 0, 127), P(0x5E, 'fenvT4', 'Filter env T4', 0, 127),
    P(0x5F, 'fenvL1', 'Filter env L1', 0, 127), P(0x60, 'fenvL2', 'Filter env L2', 0, 127),
    P(0x61, 'fenvL3', 'Filter env L3', 0, 127), P(0x62, 'fenvL4', 'Filter env L4', 0, 127),
    Bi(0x63, 'filterLfo1', 'Filter LFO1 depth'), Bi(0x64, 'filterLfo2', 'Filter LFO2 depth'),
    P(0x65, 'toneLevel', 'Tone level', 0, 127),
    Lst(0x66, 'biasDir', 'Bias direction', L.biasDir),
    P(0x67, 'biasPos', 'Bias position', 0, 127, 'note'),
    KB(0x68, 'biasLevel', 'Bias level'),
    Lst(0x69, 'aenvVelCurve', 'Level env velocity curve', L.velCurve),
    VS(0x6A, 'aenvVelSens', 'Level env velocity sens'),
    KB(0x6B, 'aenvVelT1', 'Level env velocity time 1'),
    KB(0x6C, 'aenvVelT4', 'Level env velocity time 4'),
    KB(0x6D, 'aenvTimeKF', 'Level env time keyfollow'),
    P(0x6E, 'aenvT1', 'Level env T1', 0, 127), P(0x6F, 'aenvT2', 'Level env T2', 0, 127),
    P(0x70, 'aenvT3', 'Level env T3', 0, 127), P(0x71, 'aenvT4', 'Level env T4', 0, 127),
    P(0x72, 'aenvL1', 'Level env L1', 0, 127), P(0x73, 'aenvL2', 'Level env L2', 0, 127),
    P(0x74, 'aenvL3', 'Level env L3', 0, 127),
    Bi(0x75, 'ampLfo1', 'Amp LFO1 depth'), Bi(0x76, 'ampLfo2', 'Amp LFO2 depth'),
    P(0x77, 'tonePan', 'Tone pan', 0, 127, 'pan'),
    KB(0x78, 'panKF', 'Pan keyfollow'),
    P(0x79, 'randomPan', 'Random pan depth', 0, 63),
    P(0x7A, 'altPan', 'Alternate pan depth', 1, 127, 'pan'),
    P(0x7B, 'panLfo1', 'Pan LFO1 depth', 0, 126, 'pan', { panShift: 1 }),
    P(0x7C, 'panLfo2', 'Pan LFO2 depth', 0, 126, 'pan', { panShift: 1 }),
    Lst(0x7D, 'toneOut', 'Output assign', L.toneOut),
    P(0x7E, 'toneOutLevel', 'Output (Mix/EFX) level', 0, 127),
    P(0x7F, 'toneChorus', 'Chorus send', 0, 127),
    P(0x80, 'toneReverb', 'Reverb send', 0, 127),
  ]);
  const PATCH_TONE_SIZE = 0x81;

  // Performance common: 64 bytes (00 00 - 00 3F)
  const PERF_COMMON = [].concat(nameParams('Performance'),
    [Lst(0x0C, 'efxSource', 'EFX source', L.efxSource)],
    efxBlock(0x0D), [Sw(0x2F, 'keyRangeSw', 'Key range switch')],
    Array.from({ length: 16 }, (_, i) => P(0x30 + i, 'reserve' + (i + 1), 'Part ' + (i + 1) + ' voice reserve', 0, 64)));
  const PERF_COMMON_SIZE = 0x40;

  // Performance part: 19 bytes (00 00 - 00 12)
  const PERF_PART = [
    Sw(0x00, 'rxSw', 'Receive switch'),
    P(0x01, 'channel', 'MIDI channel', 0, 15, 'add', { add: 1, nosign: true }),
    Lst(0x02, 'patchGroup', 'Patch group', L.patchGroupType),
    P(0x03, 'patchGroupId', 'Patch group ID', 0, 127),
    Nib(0x04, 'patchNum', 'Patch number', 0, 254, 'add', { add: 1, nosign: true }),
    P(0x06, 'level', 'Part level', 0, 127),
    P(0x07, 'pan', 'Part pan', 0, 127, 'pan'),
    P(0x08, 'coarse', 'Coarse tune', 0, 96, 'add', { add: -48 }),
    P(0x09, 'fine', 'Fine tune', 0, 100, 'add', { add: -50 }),
    Lst(0x0A, 'out', 'Output assign', L.partOut),
    P(0x0B, 'outLevel', 'Output (Mix/EFX) level', 0, 127),
    P(0x0C, 'chorus', 'Chorus send', 0, 127),
    P(0x0D, 'reverb', 'Reverb send', 0, 127),
    Sw(0x0E, 'rxPC', 'Receive program change'),
    Sw(0x0F, 'rxVolume', 'Receive volume'),
    Sw(0x10, 'rxHold', 'Receive hold-1'),
    P(0x11, 'keyLo', 'Key range lower', 0, 127, 'note'),
    P(0x12, 'keyHi', 'Key range upper', 0, 127, 'note'),
  ];
  const PERF_PART_SIZE = 0x13;

  const SCHEMA = {
    patchCommon: { params: PATCH_COMMON, size: PATCH_COMMON_SIZE },
    patchTone: { params: PATCH_TONE, size: PATCH_TONE_SIZE },
    perfCommon: { params: PERF_COMMON, size: PERF_COMMON_SIZE },
    perfPart: { params: PERF_PART, size: PERF_PART_SIZE },
  };
  for (const k in SCHEMA) {
    SCHEMA[k].byId = {};
    for (const p of SCHEMA[k].params) SCHEMA[k].byId[p.id] = p;
  }

  // ---------- EFX types (Roland "Correspondence of the EFX algorithm and Exclusive Address") ----------
  // Each entry: [label, kind, max]. Position in array = EFX parameter number - 1. null = unused.
  const EFX_KIND = {
    lvl: { max: 127 },
    db: { max: 30 },
    pan: { max: 127 },
    bal: { max: 100 },
    lvlbal: { max: 100 },
    fbk: { max: 98 },
    phase: { max: 90 },
    hf: { max: 17 },
    freq: { max: 16 },
    q: { max: 4, list: ['0.5', '1.0', '2.0', '4.0', '8.0'] },
    lowf: { max: 1, list: ['200 Hz', '400 Hz'] },
    highf: { max: 1, list: ['4 kHz', '8 kHz'] },
    amp: { max: 3, list: ['SMALL', 'BUILT-IN', '2-STACK', '3-STACK'] },
    speed: { max: 1, list: ['SLOW', 'FAST'] },
    wah: { max: 1, list: ['LPF', 'BPF'] },
    filt: { max: 2, list: ['OFF', 'LPF', 'HPF'] },
    inv: { max: 1, list: ['NORMAL', 'INVERT'] },
    fbmode: { max: 1, list: ['NORMAL', 'CROSS'] },
    post: { max: 3, list: ['0 dB', '+6 dB', '+12 dB', '+18 dB'] },
    ratio: { max: 3, list: ['1.5:1', '2:1', '4:1', '100:1'] },
    psmode: { max: 4, list: ['1', '2', '3', '4', '5'] },
    revtype: { max: 5, list: ['ROOM1', 'ROOM2', 'STAGE1', 'STAGE2', 'HALL1', 'HALL2'] },
    gatetype: { max: 3, list: ['NORMAL', 'REVERSE', 'SWEEP1', 'SWEEP2'] },
    accel: { max: 15 },
    dev: { max: 20 },
    dev2: { max: 40 },
    coarse: { max: 36 },
    fine: { max: 100 },
    gate: { max: 99 },
    // steps whose exact Hz/ms table is not reproduced here: shown as a step number
    rate: { max: 125, step: '0.05–10 Hz' },
    srate: { max: 125, step: '0.1–20 Hz' },
    manual: { max: 125, step: '100–8000 Hz' },
    pdly: { max: 125, step: '0–100 ms' },
    pdly500: { max: 126, step: '0–500 ms' },
    dly500: { max: 126, step: '0–500 ms' },
    dly1000: { max: 125, step: '200–1000 ms' },
    tcdly: { max: 120, step: '200–1000 ms' },
  };
  const e = (label, kind) => [label, kind];
  const _ = null;
  const OD = [e('Drive', 'lvl'), e('Output pan', 'pan'), e('Amp simulator', 'amp'), e('Low gain', 'db'), e('High gain', 'db'), e('Output level', 'lvl'), _, _, _, _, _, _];
  const ser = (a, b) => a.concat(b);
  const chorus3 = [e('Chorus pre-delay', 'pdly'), e('Chorus rate', 'rate'), e('Chorus depth', 'lvl')];
  const flanger4 = [e('Flanger pre-delay', 'pdly'), e('Flanger rate', 'rate'), e('Flanger depth', 'lvl'), e('Flanger feedback', 'fbk')];
  const delay3 = [e('Delay time', 'dly500'), e('Delay feedback', 'fbk'), e('Delay HF damp', 'hf')];
  const pad = (a) => { while (a.length < 12) a.push(_); return a; };
  function drv(name) { return [e(name + ' drive', 'lvl'), e(name + ' pan', 'pan')]; }
  const enh = [e('Enhancer sens', 'lvl'), e('Enhancer mix', 'lvl')];
  const EFX_TYPES = [
    ['STEREO-EQ', [e('Low freq', 'lowf'), e('Low gain', 'db'), e('High freq', 'highf'), e('High gain', 'db'), e('Peak 1 freq', 'freq'), e('Peak 1 Q', 'q'), e('Peak 1 gain', 'db'), e('Peak 2 freq', 'freq'), e('Peak 2 Q', 'q'), e('Peak 2 gain', 'db'), e('Output level', 'lvl'), _]],
    ['OVERDRIVE', OD],
    ['DISTORTION', OD],
    ['PHASER', pad([e('Manual', 'manual'), e('Rate', 'rate'), e('Depth', 'lvl'), e('Resonance', 'lvl'), e('Mix level', 'lvl'), e('Output pan', 'pan'), e('Output level', 'lvl')])],
    ['SPECTRUM', [e('Band 1 (250 Hz)', 'db'), e('Band 2 (500 Hz)', 'db'), e('Band 3 (1 kHz)', 'db'), e('Band 4 (1.25 kHz)', 'db'), e('Band 5 (2 kHz)', 'db'), e('Band 6 (3.15 kHz)', 'db'), e('Band 7 (4 kHz)', 'db'), e('Band 8 (8 kHz)', 'db'), e('Q', 'q'), e('Output pan', 'pan'), e('Output level', 'lvl'), _]],
    ['ENHANCER', pad([e('Sens', 'lvl'), e('Mix level', 'lvl'), e('Low gain', 'db'), e('High gain', 'db'), e('Output level', 'lvl')])],
    ['AUTO-WAH', pad([e('Filter type', 'wah'), e('Rate', 'rate'), e('Depth', 'lvl'), e('Sens', 'lvl'), e('Manual', 'lvl'), e('Peak', 'lvl'), e('Output level', 'lvl')])],
    ['ROTARY', pad([e('High slow rate', 'rate'), e('Low slow rate', 'rate'), e('High fast rate', 'rate'), e('Low fast rate', 'rate'), e('Speed', 'speed'), e('High acceleration', 'accel'), e('Low acceleration', 'accel'), e('High level', 'lvl'), e('Low level', 'lvl'), e('Separation', 'lvl'), e('Output level', 'lvl')])],
    ['COMPRESSOR', pad([e('Sustain', 'lvl'), e('Attack', 'lvl'), e('Output pan', 'pan'), e('Post gain', 'post'), e('Low gain', 'db'), e('High gain', 'db'), e('Output level', 'lvl')])],
    ['LIMITER', pad([e('Threshold', 'lvl'), e('Release', 'lvl'), e('Ratio', 'ratio'), e('Output pan', 'pan'), e('Post gain', 'post'), e('Low gain', 'db'), e('High gain', 'db'), e('Output level', 'lvl')])],
    ['HEXA-CHORUS', pad([e('Pre-delay', 'pdly'), e('Rate', 'rate'), e('Depth', 'lvl'), e('Pre-delay deviation', 'dev'), e('Depth deviation', 'dev2'), e('Pan deviation', 'dev'), e('Effect balance', 'bal'), e('Output level', 'lvl')])],
    ['TREMOLO-CHORUS', pad([e('Pre-delay', 'pdly'), e('Chorus rate', 'rate'), e('Chorus depth', 'lvl'), e('Tremolo rate', 'rate'), e('Tremolo separation', 'lvl'), e('Tremolo phase', 'phase'), e('Effect balance', 'bal'), e('Output level', 'lvl')])],
    ['SPACE-D', pad([e('Pre-delay', 'pdly'), e('Rate', 'rate'), e('Depth', 'lvl'), e('Phase', 'phase'), e('Low gain', 'db'), e('High gain', 'db'), e('Effect balance', 'bal'), e('Output level', 'lvl')])],
    ['STEREO-CHORUS', pad([e('Filter type', 'filt'), e('Cutoff', 'freq'), e('Pre-delay', 'pdly'), e('Rate', 'rate'), e('Depth', 'lvl'), e('Phase', 'phase'), _, e('Low gain', 'db'), e('High gain', 'db'), e('Effect balance', 'bal'), e('Output level', 'lvl')])],
    ['STEREO-FLANGER', pad([e('Filter type', 'filt'), e('Cutoff', 'freq'), e('Pre-delay', 'pdly'), e('Rate', 'rate'), e('Depth', 'lvl'), e('Phase', 'phase'), e('Feedback', 'fbk'), e('Low gain', 'db'), e('High gain', 'db'), e('Effect balance', 'bal'), e('Output level', 'lvl')])],
    ['STEP-FLANGER', pad([e('Pre-delay', 'pdly'), e('Rate', 'rate'), e('Depth', 'lvl'), e('Feedback', 'fbk'), e('Step rate', 'srate'), e('Phase', 'phase'), e('Low gain', 'db'), e('High gain', 'db'), e('Effect balance', 'bal'), e('Output level', 'lvl')])],
    ['STEREO-DELAY', pad([e('Feedback mode', 'fbmode'), e('Delay left', 'dly500'), e('Delay right', 'dly500'), e('Phase left', 'inv'), e('Phase right', 'inv'), e('Feedback', 'fbk'), e('HF damp', 'hf'), e('Low gain', 'db'), e('High gain', 'db'), e('Effect balance', 'bal'), e('Output level', 'lvl')])],
    ['MODULATION-DELAY', [e('Feedback mode', 'fbmode'), e('Delay left', 'dly500'), e('Delay right', 'dly500'), e('Feedback', 'fbk'), e('HF damp', 'hf'), e('Rate', 'rate'), e('Depth', 'lvl'), e('Phase', 'phase'), e('Low gain', 'db'), e('High gain', 'db'), e('Effect balance', 'bal'), e('Output level', 'lvl')]],
    ['TRIPLE-TAP-DELAY', [e('Delay left', 'dly1000'), e('Delay right', 'dly1000'), e('Delay center', 'dly1000'), e('Feedback', 'fbk'), e('HF damp', 'hf'), e('Left level', 'lvl'), e('Right level', 'lvl'), e('Center level', 'lvl'), e('Low gain', 'db'), e('High gain', 'db'), e('Effect balance', 'bal'), e('Output level', 'lvl')]],
    ['QUADRUPLE-TAP-DELAY', [e('Delay 1', 'dly1000'), e('Delay 2', 'dly1000'), e('Delay 3', 'dly1000'), e('Delay 4', 'dly1000'), e('Level 1', 'lvl'), e('Level 2', 'lvl'), e('Level 3', 'lvl'), e('Level 4', 'lvl'), e('Feedback', 'fbk'), e('HF damp', 'hf'), e('Effect balance', 'bal'), e('Output level', 'lvl')]],
    ['TIME-CONTROL-DELAY', pad([e('Delay time', 'tcdly'), e('Feedback', 'fbk'), e('Acceleration', 'accel'), e('HF damp', 'hf'), e('Output pan', 'pan'), e('Low gain', 'db'), e('High gain', 'db'), e('Effect balance', 'bal'), e('Output level', 'lvl')])],
    ['2VOICE-PITCH-SHIFTER', [e('Mode', 'psmode'), e('Coarse A', 'coarse'), e('Coarse B', 'coarse'), e('Fine A', 'fine'), e('Fine B', 'fine'), e('Pre-delay A', 'pdly500'), e('Pre-delay B', 'pdly500'), e('Pan A', 'pan'), e('Pan B', 'pan'), e('Level balance', 'lvlbal'), e('Effect balance', 'bal'), e('Output level', 'lvl')]],
    ['FBK-PITCH-SHIFTER', pad([e('Mode', 'psmode'), e('Coarse', 'coarse'), e('Fine', 'fine'), e('Pre-delay', 'pdly500'), e('Feedback', 'fbk'), e('Output pan', 'pan'), e('Low gain', 'db'), e('High gain', 'db'), e('Effect balance', 'bal'), e('Output level', 'lvl')])],
    ['REVERB', pad([e('Reverb type', 'revtype'), e('Pre-delay', 'pdly'), e('Reverb time', 'lvl'), e('HF damp', 'hf'), e('Low gain', 'db'), e('High gain', 'db'), e('Effect balance', 'bal'), e('Output level', 'lvl')])],
    ['GATE-REVERB', pad([e('Gate type', 'gatetype'), e('Pre-delay', 'pdly'), e('Gate time', 'gate'), e('Low gain', 'db'), e('High gain', 'db'), e('Effect balance', 'bal'), e('Output level', 'lvl')])],
    ['OVERDRIVE→CHORUS', pad(ser(drv('Overdrive'), chorus3).concat([_, e('Chorus balance', 'bal'), e('Output level', 'lvl')]))],
    ['OVERDRIVE→FLANGER', pad(ser(drv('Overdrive'), flanger4).concat([e('Flanger balance', 'bal'), e('Output level', 'lvl')]))],
    ['OVERDRIVE→DELAY', pad(ser(drv('Overdrive'), delay3).concat([e('Delay balance', 'bal'), e('Output level', 'lvl')]))],
    ['DISTORTION→CHORUS', pad(ser(drv('Distortion'), chorus3).concat([_, e('Chorus balance', 'bal'), e('Output level', 'lvl')]))],
    ['DISTORTION→FLANGER', pad(ser(drv('Distortion'), flanger4).concat([e('Flanger balance', 'bal'), e('Output level', 'lvl')]))],
    ['DISTORTION→DELAY', pad(ser(drv('Distortion'), delay3).concat([e('Delay balance', 'bal'), e('Output level', 'lvl')]))],
    ['ENHANCER→CHORUS', pad(ser(enh, chorus3).concat([_, e('Chorus balance', 'bal'), e('Output level', 'lvl')]))],
    ['ENHANCER→FLANGER', pad(ser(enh, flanger4).concat([e('Flanger balance', 'bal'), e('Output level', 'lvl')]))],
    ['ENHANCER→DELAY', pad(ser(enh, delay3).concat([_, e('Delay balance', 'bal'), e('Output level', 'lvl')]))],
    ['CHORUS→DELAY', pad(chorus3.concat([_, e('Chorus balance', 'bal')], delay3, [e('Delay balance', 'bal'), e('Output level', 'lvl')]))],
    ['FLANGER→DELAY', pad(flanger4.concat([e('Flanger balance', 'bal')], delay3, [e('Delay balance', 'bal'), e('Output level', 'lvl')]))],
    ['CHORUS→FLANGER', pad(chorus3.concat([e('Chorus balance', 'bal')], flanger4, [e('Flanger balance', 'bal'), e('Output level', 'lvl')]))],
    ['CHORUS/DELAY', pad(chorus3.concat([_, e('Chorus balance', 'bal')], delay3, [e('Delay balance', 'bal'), e('Output level', 'lvl')]))],
    ['FLANGER/DELAY', pad(flanger4.concat([e('Flanger balance', 'bal')], delay3, [e('Delay balance', 'bal'), e('Output level', 'lvl')]))],
    ['CHORUS/FLANGER', pad(chorus3.concat([e('Chorus balance', 'bal')], flanger4, [e('Flanger balance', 'bal'), e('Output level', 'lvl')]))],
  ];
  const EQ_FREQ = ['200 Hz', '250 Hz', '315 Hz', '400 Hz', '500 Hz', '630 Hz', '800 Hz', '1.0 kHz', '1.25 kHz', '1.6 kHz', '2.0 kHz', '2.5 kHz', '3.15 kHz', '4.0 kHz', '5.0 kHz', '6.3 kHz', '8.0 kHz'];

  function efxParam(type, idx) {
    const t = EFX_TYPES[type];
    if (!t) return null;
    const ent = t[1][idx];
    if (!ent) return null;
    const k = EFX_KIND[ent[1]];
    return { label: ent[0], kind: ent[1], max: k.max, list: k.list || null, step: k.step || null };
  }
  function efxFormat(type, idx, v) {
    const p = efxParam(type, idx);
    if (!p) return '—';
    v = Math.min(v, p.max);
    switch (p.kind) {
      case 'db': return signed(v - 15) + ' dB';
      case 'pan': return panText(v);
      case 'bal': return 'D' + (100 - v) + ':' + v + 'W';
      case 'lvlbal': return 'A' + (100 - v) + ':' + v + 'B';
      case 'fbk': return signed(v * 2 - 98) + '%';
      case 'phase': return (v * 2) + '°';
      case 'hf': return L.hfDamp[v];
      case 'freq': return EQ_FREQ[v];
      case 'dev2': return signed(v - 20);
      case 'coarse': return signed(v - 24) + ' st';
      case 'fine': return signed(v * 2 - 100) + ' cent';
      case 'gate': return (5 + v * 5) + ' ms';
    }
    if (p.list) return p.list[v];
    if (p.step) return 'step ' + v;
    return String(v);
  }

  // ---------- display ----------
  function format(p, v) {
    switch (p.f) {
      case 'list': return p.list[v] !== undefined ? p.list[v] + (p.unit || '') : '?' + v;
      case 'add': { const n = v + p.add; return (p.nosign ? String(n) : signed(n)); }
      case 'pan': return panText(v + (p.panShift || 0));
      case 'note': return noteName(v);
      case 'char': return String.fromCharCode(v);
      case 'vsens': return signed(v * 2 - 100) + '%';
      case 'bendDown': return v === 0 ? '0' : '-' + v;
      default: return String(v) + (p.unit || '');
    }
  }

  // ---------- data model ----------
  function readParam(bytes, p) {
    return p.size === 2 ? ((bytes[p.off] & 0x0F) << 4) | (bytes[p.off + 1] & 0x0F) : bytes[p.off];
  }
  function writeParam(bytes, p, v) {
    if (p.size === 2) { bytes[p.off] = (v >> 4) & 0x0F; bytes[p.off + 1] = v & 0x0F; }
    else bytes[p.off] = v & 0x7F;
  }
  function paramBytes(p, v) { return p.size === 2 ? [(v >> 4) & 0x0F, v & 0x0F] : [v & 0x7F]; }

  function getName(bytes) { let s = ''; for (let i = 0; i < 12; i++) s += String.fromCharCode(bytes[i]); return s; }
  function setName(bytes, name) {
    const s = cleanName(name);
    for (let i = 0; i < 12; i++) bytes[i] = s.charCodeAt(i);
  }
  function cleanName(name) {
    let s = '';
    for (const ch of String(name || '')) { const c = ch.charCodeAt(0); s += (c >= 32 && c <= 125) ? ch : '?'; if (s.length === 12) break; }
    return s.padEnd(12, ' ');
  }

  // Init patch: a plain, audible single-tone sound (tone 1 on, INT-A 001, filter off, full ranges)
  function initPatch() {
    const common = new Uint8Array(PATCH_COMMON_SIZE);
    setName(common, 'Init Patch');
    const set = (b, sch, id, v) => writeParam(b, sch.byId[id], v);
    const C = SCHEMA.patchCommon;
    set(common, C, 'efxType', 0);
    // flat stereo EQ, output level 127
    const eq = [0, 15, 1, 15, 7, 1, 15, 13, 1, 15, 127, 0];
    eq.forEach((v, i) => common[0x0D + i] = v);
    set(common, C, 'efxOut', 0); set(common, C, 'efxOutLevel', 127);
    set(common, C, 'efxCtrlDepth1', 63); set(common, C, 'efxCtrlDepth2', 63);
    set(common, C, 'choLevel', 0); set(common, C, 'choRate', 20); set(common, C, 'choDepth', 40); set(common, C, 'choPreDelay', 10);
    set(common, C, 'revType', 4); set(common, C, 'revLevel', 30); set(common, C, 'revTime', 80); set(common, C, 'revHFDamp', 17);
    set(common, C, 'tempo', 120);
    set(common, C, 'level', 127); set(common, C, 'pan', 64); set(common, C, 'bendUp', 2); set(common, C, 'bendDown', 2);
    set(common, C, 'portaTime', 30); set(common, C, 'octave', 3);
    const tones = [];
    for (let t = 0; t < 4; t++) {
      const b = new Uint8Array(PATCH_TONE_SIZE);
      const T = SCHEMA.patchTone;
      set(b, T, 'on', t === 0 ? 1 : 0);
      set(b, T, 'waveGroup', 0); set(b, T, 'waveGroupId', 1); set(b, T, 'wave', 0); set(b, T, 'waveGain', 1);
      set(b, T, 'velLo', 1); set(b, T, 'velHi', 127); set(b, T, 'keyLo', 0); set(b, T, 'keyHi', 127);
      set(b, T, 'volumeCtrl', 1); set(b, T, 'hold1Ctrl', 1); set(b, T, 'benderCtrl', 1);
      for (let c = 1; c <= 3; c++) for (let d = 1; d <= 4; d++) set(b, T, `c${c}depth${d}`, 63);
      for (const n of [1, 2]) { set(b, T, `lfo${n}Rate`, 64); set(b, T, `lfo${n}Offset`, 2); }
      set(b, T, 'coarse', 48); set(b, T, 'fine', 50); set(b, T, 'pitchKF', 12); set(b, T, 'penvDepth', 12);
      set(b, T, 'penvVelSens', 50);
      for (const id of ['penvVelT1', 'penvVelT4', 'penvTimeKF', 'fenvVelT1', 'fenvVelT4', 'fenvTimeKF', 'biasLevel', 'aenvVelT1', 'aenvVelT4', 'aenvTimeKF', 'panKF']) set(b, T, id, 7);
      for (const id of ['penvL1', 'penvL2', 'penvL3', 'penvL4', 'pitchLfo1', 'pitchLfo2', 'fenvDepth', 'filterLfo1', 'filterLfo2', 'ampLfo1', 'ampLfo2']) set(b, T, id, 63);
      set(b, T, 'filterType', 0); set(b, T, 'cutoff', 127); set(b, T, 'cutoffKF', 5);
      set(b, T, 'resoVelSens', 50); set(b, T, 'fenvVelCurve', 0); set(b, T, 'fenvVelSens', 50);
      for (const id of ['fenvL1', 'fenvL2', 'fenvL3', 'fenvL4']) set(b, T, id, 127);
      set(b, T, 'toneLevel', 127); set(b, T, 'biasDir', 3); set(b, T, 'biasPos', 64);
      set(b, T, 'aenvVelCurve', 0); set(b, T, 'aenvVelSens', 50);
      set(b, T, 'aenvT1', 0); set(b, T, 'aenvT2', 0); set(b, T, 'aenvT3', 0); set(b, T, 'aenvT4', 20);
      set(b, T, 'aenvL1', 127); set(b, T, 'aenvL2', 127); set(b, T, 'aenvL3', 127);
      set(b, T, 'tonePan', 64); set(b, T, 'altPan', 64); set(b, T, 'panLfo1', 63); set(b, T, 'panLfo2', 63);
      set(b, T, 'toneOut', 0); set(b, T, 'toneOutLevel', 127); set(b, T, 'toneChorus', 0); set(b, T, 'toneReverb', 64);
      tones.push(b);
    }
    return { common, tones };
  }

  function initPerformance() {
    const common = new Uint8Array(PERF_COMMON_SIZE);
    const ip = initPatch().common;
    // copy EFX/chorus/reverb from init patch into performance layout (perf block starts one byte later)
    for (let i = 0x0C; i <= 0x2D; i++) common[i + 1] = ip[i];
    setName(common, 'Init Perform');
    const C = SCHEMA.perfCommon;
    writeParam(common, C.byId.efxSource, 0);
    writeParam(common, C.byId.keyRangeSw, 0);
    // voice reserve: 4 per part = 64
    for (let i = 0; i < 16; i++) common[0x30 + i] = 4;
    const parts = [];
    for (let p = 0; p < 16; p++) {
      const b = new Uint8Array(PERF_PART_SIZE);
      const S = SCHEMA.perfPart.byId;
      writeParam(b, S.rxSw, 1); writeParam(b, S.channel, p);
      writeParam(b, S.patchGroup, 0); writeParam(b, S.patchGroupId, p === 9 ? 3 : 3); writeParam(b, S.patchNum, p === 9 ? 0 : p);
      writeParam(b, S.level, 100); writeParam(b, S.pan, 64); writeParam(b, S.coarse, 48); writeParam(b, S.fine, 50);
      writeParam(b, S.out, 4); writeParam(b, S.outLevel, 127); writeParam(b, S.chorus, 0); writeParam(b, S.reverb, 64);
      writeParam(b, S.rxPC, 1); writeParam(b, S.rxVolume, 1); writeParam(b, S.rxHold, 1);
      writeParam(b, S.keyLo, 0); writeParam(b, S.keyHi, 127);
      parts.push(b);
    }
    return { common, parts };
  }

  function clonePatch(p) { return { common: p.common.slice(), tones: p.tones.map(t => t.slice()) }; }
  function clonePerf(p) { return { common: p.common.slice(), parts: p.parts.map(t => t.slice()) }; }

  // ---------- validation ----------
  const WAVE_COUNT = { INT_A: 255, INT_B: 193 };
  function validateBlock(bytes, sch, label, errors, ctx) {
    if (!bytes || bytes.length !== sch.size) { errors.push(`${label}: size ${bytes ? bytes.length : 0}, expected ${sch.size}`); return; }
    const covered = new Uint8Array(sch.size);
    for (const p of sch.params) {
      for (let i = 0; i < p.size; i++) covered[p.off + i]++;
      if (p.size === 2 && (bytes[p.off] > 0x0F || bytes[p.off + 1] > 0x0F)) { errors.push(`${label}: ${p.name} nibble byte out of range`); continue; }
      const v = readParam(bytes, p);
      let max = p.max;
      if (p.f === 'efxParam' && ctx && ctx.efxType !== undefined) {
        const ep = efxParam(ctx.efxType, p.efxIndex);
        if (ep) max = ep.max;
      }
      if (v < p.min || v > max) errors.push(`${label}: ${p.name} = ${v} outside ${p.min}–${max}`);
    }
    for (let i = 0; i < sch.size; i++) if (bytes[i] > 0x7F) errors.push(`${label}: byte ${i} > 7F`);
    return covered;
  }
  function validatePatch(patch) {
    const errors = [];
    const C = SCHEMA.patchCommon, T = SCHEMA.patchTone;
    const efxType = patch.common && patch.common.length === C.size ? readParam(patch.common, C.byId.efxType) : undefined;
    validateBlock(patch.common, C, 'Common', errors, { efxType });
    if (!patch.tones || patch.tones.length !== 4) { errors.push('Patch needs 4 tones'); return errors; }
    patch.tones.forEach((t, i) => {
      const lab = 'Tone ' + (i + 1);
      validateBlock(t, T, lab, errors);
      if (t.length !== T.size) return;
      const g = readParam(t, T.byId.waveGroup), id = readParam(t, T.byId.waveGroupId), w = readParam(t, T.byId.wave);
      if (g === 0) {
        if (id === 1 && w >= WAVE_COUNT.INT_A) errors.push(`${lab}: INT-A wave ${w + 1} > 255`);
        else if (id === 2 && w >= WAVE_COUNT.INT_B) errors.push(`${lab}: INT-B wave ${w + 1} > 193`);
        else if (id !== 1 && id !== 2) errors.push(`${lab}: INT wave group ID ${id} (expected 1 or 2)`);
      }
      if (readParam(t, T.byId.velLo) > readParam(t, T.byId.velHi)) errors.push(`${lab}: velocity lower > upper`);
      if (readParam(t, T.byId.keyLo) > readParam(t, T.byId.keyHi)) errors.push(`${lab}: key lower > upper`);
    });
    return errors;
  }
  function validatePerformance(perf) {
    const errors = [];
    const C = SCHEMA.perfCommon;
    const efxType = perf.common && perf.common.length === C.size ? readParam(perf.common, C.byId.efxType) : undefined;
    validateBlock(perf.common, C, 'Common', errors, { efxType });
    if (!perf.parts || perf.parts.length !== 16) { errors.push('Performance needs 16 parts'); return errors; }
    perf.parts.forEach((p, i) => {
      validateBlock(p, SCHEMA.perfPart, 'Part ' + (i + 1), errors);
      if (p.length === PERF_PART_SIZE && readParam(p, SCHEMA.perfPart.byId.keyLo) > readParam(p, SCHEMA.perfPart.byId.keyHi)) errors.push(`Part ${i + 1}: key lower > upper`);
    });
    if (perf.common && perf.common.length === C.size) {
      let sum = 0; for (let i = 0; i < 16; i++) sum += perf.common[0x30 + i];
      if (sum > 64) errors.push(`Voice reserve total ${sum} > 64`);
    }
    return errors;
  }

  // ---------- addresses ----------
  // Roland addresses are 4 x 7-bit. lin() turns them into an integer so offsets can be added.
  function lin(a) { return ((a[0] & 0x7F) << 21) | ((a[1] & 0x7F) << 14) | ((a[2] & 0x7F) << 7) | (a[3] & 0x7F); }
  function unlin(n) { return [(n >> 21) & 0x7F, (n >> 14) & 0x7F, (n >> 7) & 0x7F, n & 0x7F]; }
  function unhex(s) { return Uint8Array.from(s.replace(/\s/g, '').match(/../g) || [], x => parseInt(x, 16)); }
  function hex(bytes) { return Array.from(bytes, b => b.toString(16).toUpperCase().padStart(2, '0')).join(' '); }

  const ADDR = {
    system: [0x00, 0x00, 0x00, 0x00],
    tempPerf: [0x01, 0x00, 0x00, 0x00],
    tempPatch: [0x03, 0x00, 0x00, 0x00],
    perfPartPatch: (part) => { // part 0..15, part 9 (=10) is rhythm
      if (part === 9) throw new Error('Part 10 is the rhythm part');
      return [0x02, part, 0x00, 0x00];
    },
    userPatch: (n) => [0x11, n, 0x00, 0x00],       // n 0..127
    userPerf: (n) => [0x10, n, 0x00, 0x00],        // n 0..31
    cardPatch: (n) => [0x21, n, 0x00, 0x00],
    cardPerf: (n) => [0x20, n, 0x00, 0x00],
  };
  const PATCH_TONE_OFFSETS = [0x10 << 7, 0x12 << 7, 0x14 << 7, 0x16 << 7];
  const PERF_PART_OFFSET = (p) => (0x10 + p) << 7;

  function describeAddress(a) {
    const [x, y] = a;
    if (x === 0x03) return 'Temporary patch';
    if (x === 0x01) return 'Temporary performance';
    if (x === 0x02) return 'Performance part ' + (y + 1) + ' patch';
    if (x === 0x11) return 'USER:' + String(y + 1).padStart(3, '0');
    if (x === 0x21) return 'CARD:' + String(y + 1).padStart(3, '0');
    if (x === 0x10) return 'USER:' + String(y + 1).padStart(2, '0');
    if (x === 0x20) return 'CARD:' + String(y + 1).padStart(2, '0');
    return hex(a);
  }

  // ---------- SysEx ----------
  function checksum(bytes) {
    let sum = 0; for (const b of bytes) sum += b;
    return (128 - (sum % 128)) % 128;
  }
  function dt1(dev, addr, data) {
    const body = [...addr, ...data];
    return [0xF0, ROLAND, dev & 0x7F, MODEL_ID, DT1, ...body, checksum(body), 0xF7];
  }
  function rq1(dev, addr, size) {
    const s = [(size >> 21) & 0x7F, (size >> 14) & 0x7F, (size >> 7) & 0x7F, size & 0x7F];
    const body = [...addr, ...s];
    return [0xF0, ROLAND, dev & 0x7F, MODEL_ID, RQ1, ...body, checksum(body), 0xF7];
  }
  function sizeBytesToInt(s) { return lin(s); }

  function encodePatch(patch, base, dev) {
    const errs = validatePatch(patch);
    if (errs.length) throw new Error('Invalid patch: ' + errs.join('; '));
    const b = lin(base);
    const msgs = [dt1(dev, unlin(b), Array.from(patch.common))];
    patch.tones.forEach((t, i) => msgs.push(dt1(dev, unlin(b + PATCH_TONE_OFFSETS[i]), Array.from(t))));
    return msgs;
  }
  function encodePerformance(perf, base, dev) {
    const errs = validatePerformance(perf);
    if (errs.length) throw new Error('Invalid performance: ' + errs.join('; '));
    const b = lin(base);
    const msgs = [dt1(dev, unlin(b), Array.from(perf.common))];
    perf.parts.forEach((p, i) => msgs.push(dt1(dev, unlin(b + PERF_PART_OFFSET(i)), Array.from(p))));
    return msgs;
  }
  // One parameter as a DT1 message. block: base address of the block (common/tone/part start)
  function paramMessage(dev, blockAddr, p, v) {
    return dt1(dev, unlin(lin(blockAddr) + p.off), paramBytes(p, v));
  }
  function patchBlockAddr(base, toneIndex) { // toneIndex -1 = common
    return toneIndex < 0 ? base : unlin(lin(base) + PATCH_TONE_OFFSETS[toneIndex]);
  }
  function perfBlockAddr(base, partIndex) {
    return partIndex < 0 ? base : unlin(lin(base) + PERF_PART_OFFSET(partIndex));
  }
  function requestPatch(dev, base) {
    const b = lin(base);
    return [rq1(dev, base, PATCH_COMMON_SIZE)].concat(PATCH_TONE_OFFSETS.map(o => rq1(dev, unlin(b + o), PATCH_TONE_SIZE)));
  }
  function requestPerformance(dev, base) {
    const b = lin(base);
    const m = [rq1(dev, base, PERF_COMMON_SIZE)];
    for (let i = 0; i < 16; i++) m.push(rq1(dev, unlin(b + PERF_PART_OFFSET(i)), PERF_PART_SIZE));
    return m;
  }

  // Split a byte stream into SysEx messages. Returns {messages, errors}
  function splitSysex(bytes) {
    const messages = [], errors = [];
    let i = 0;
    while (i < bytes.length) {
      if (bytes[i] !== 0xF0) {
        // tolerate trailing whitespace-ish junk; report anything else once
        let j = i; while (j < bytes.length && bytes[j] !== 0xF0) j++;
        errors.push(`${j - i} unexpected byte(s) at offset ${i}`);
        i = j; continue;
      }
      let j = i + 1;
      while (j < bytes.length && bytes[j] !== 0xF7) {
        if (bytes[j] & 0x80) break;
        j++;
      }
      if (j >= bytes.length || bytes[j] !== 0xF7) { errors.push(`Unterminated or damaged message at offset ${i}`); i = j; continue; }
      messages.push(bytes.slice(i, j + 1));
      i = j + 1;
    }
    return { messages, errors };
  }

  // Parse one DT1. Returns {dev, addr, data} or {error}
  function parseDT1(m) {
    if (m.length < 11) return { error: 'too short' };
    if (m[1] !== ROLAND) return { error: 'not a Roland message' };
    if (m[3] !== MODEL_ID) return { error: 'model ID ' + m[3].toString(16).toUpperCase() + 'H is not a JV-1080' };
    if (m[4] !== DT1) return { error: 'not a DT1 (data set) message' };
    const body = Array.from(m.slice(5, m.length - 2));
    if (checksum(body) !== m[m.length - 2]) return { error: 'checksum mismatch' };
    return { dev: m[2], addr: body.slice(0, 4), data: body.slice(4) };
  }

  // Decode any JV-1080 .syx (or MIDI receive buffer) into patches and performances.
  function decodeSysex(bytes) {
    const { messages, errors } = splitSysex(bytes);
    const mem = new Map();
    let dev = null, accepted = 0;
    messages.forEach((m, k) => {
      const r = parseDT1(m);
      if (r.error) { errors.push(`Message ${k + 1}: ${r.error}`); return; }
      dev = r.dev; accepted++;
      const a = lin(r.addr);
      r.data.forEach((v, i) => mem.set(a + i, v));
    });
    const has = (a, n) => { for (let i = 0; i < n; i++) if (!mem.has(a + i)) return false; return true; };
    const get = (a, n) => { const u = new Uint8Array(n); for (let i = 0; i < n; i++) u[i] = mem.get(a + i); return u; };
    const patches = [], performances = [];
    const patchBases = [ADDR.tempPatch];
    for (let p = 0; p < 16; p++) if (p !== 9) patchBases.push([0x02, p, 0, 0]);
    for (let n = 0; n < 128; n++) { patchBases.push(ADDR.userPatch(n)); patchBases.push(ADDR.cardPatch(n)); }
    for (const base of patchBases) {
      const b = lin(base);
      if (!mem.has(b)) continue;
      if (mem.has(b + PATCH_COMMON_SIZE) && mem.has(b + PATCH_COMMON_SIZE + 1)) {
        errors.push(`${describeAddress(base)}: patch common is longer than 72 bytes — this looks like a JV-2080/XP file, not a JV-1080 file`);
        continue;
      }
      const ok = has(b, PATCH_COMMON_SIZE) && PATCH_TONE_OFFSETS.every(o => has(b + o, PATCH_TONE_SIZE));
      if (!ok) { errors.push(`${describeAddress(base)}: incomplete patch (missing common or tones)`); continue; }
      const patch = { common: get(b, PATCH_COMMON_SIZE), tones: PATCH_TONE_OFFSETS.map(o => get(b + o, PATCH_TONE_SIZE)) };
      const v = validatePatch(patch);
      if (v.length) { errors.push(`${describeAddress(base)}: ${v.slice(0, 3).join('; ')}${v.length > 3 ? ' …' : ''}`); continue; }
      patches.push({ addr: base, where: describeAddress(base), name: getName(patch.common), patch });
    }
    const perfBases = [ADDR.tempPerf];
    for (let n = 0; n < 32; n++) { perfBases.push(ADDR.userPerf(n)); perfBases.push(ADDR.cardPerf(n)); }
    for (const base of perfBases) {
      const b = lin(base);
      if (!mem.has(b)) continue;
      if (mem.has(b + PERF_COMMON_SIZE)) {
        errors.push(`${describeAddress(base)}: performance common is longer than 64 bytes — this looks like a JV-2080/XP/JV-1010 file`);
        continue;
      }
      const ok = has(b, PERF_COMMON_SIZE) && Array.from({ length: 16 }, (_, i) => has(b + PERF_PART_OFFSET(i), PERF_PART_SIZE)).every(x => x);
      if (!ok) { errors.push(`${describeAddress(base)}: incomplete performance (missing common or parts)`); continue; }
      if (Array.from({ length: 16 }, (_, i) => mem.has(b + PERF_PART_OFFSET(i) + PERF_PART_SIZE)).some(x => x)) {
        errors.push(`${describeAddress(base)}: performance parts are longer than 19 bytes — not a JV-1080 file`);
        continue;
      }
      const perf = { common: get(b, PERF_COMMON_SIZE), parts: Array.from({ length: 16 }, (_, i) => get(b + PERF_PART_OFFSET(i), PERF_PART_SIZE)) };
      const v = validatePerformance(perf);
      if (v.length) { errors.push(`${describeAddress(base)}: ${v.slice(0, 3).join('; ')}${v.length > 3 ? ' …' : ''}`); continue; }
      performances.push({ addr: base, where: describeAddress(base), name: getName(perf.common), perf });
    }
    return { patches, performances, errors, messages: messages.length, accepted, dev };
  }

  function concatMessages(msgs) {
    let n = 0; for (const m of msgs) n += m.length;
    const out = new Uint8Array(n); let o = 0;
    for (const m of msgs) { out.set(m, o); o += m.length; }
    return out;
  }

  // Standard MIDI file (format 0) carrying SysEx messages with a pause between them
  function toMidiFile(msgs, pauseMs) {
    const ppq = 480, tempo = 500000; // 120 BPM: 1 tick = 1.0417 ms
    const ticks = Math.max(1, Math.round(pauseMs * 1000 / (tempo / ppq)));
    const vlq = (n) => { const a = [n & 0x7F]; while ((n >>= 7)) a.unshift((n & 0x7F) | 0x80); return a; };
    const trk = [0x00, 0xFF, 0x51, 0x03, (tempo >> 16) & 0xFF, (tempo >> 8) & 0xFF, tempo & 0xFF];
    msgs.forEach((m, i) => { trk.push(...vlq(i === 0 ? 0 : ticks), 0xF0, ...vlq(m.length - 1), ...m.slice(1)); });
    trk.push(...vlq(ticks), 0xFF, 0x2F, 0x00);
    const u32 = (n) => [(n >>> 24) & 0xFF, (n >>> 16) & 0xFF, (n >>> 8) & 0xFF, n & 0xFF];
    return new Uint8Array([0x4D, 0x54, 0x68, 0x64, ...u32(6), 0, 0, 0, 1, (ppq >> 8) & 0xFF, ppq & 0xFF,
      0x4D, 0x54, 0x72, 0x6B, ...u32(trk.length), ...trk]);
  }
  // Extract SysEx from a standard MIDI file into a flat byte stream
  function fromMidiFile(bytes) {
    const out = [];
    let i = 14;
    const rd = () => { let n = 0, b; do { b = bytes[i++]; n = (n << 7) | (b & 0x7F); } while (b & 0x80); return n; };
    while (i + 8 <= bytes.length) {
      const id = String.fromCharCode(bytes[i], bytes[i + 1], bytes[i + 2], bytes[i + 3]);
      const len = (bytes[i + 4] << 24) | (bytes[i + 5] << 16) | (bytes[i + 6] << 8) | bytes[i + 7];
      i += 8; const end = i + len;
      if (id !== 'MTrk') { i = end; continue; }
      let running = 0;
      while (i < end) {
        rd();
        let st = bytes[i];
        if (st & 0x80) i++; else st = running;
        if (st === 0xF0 || st === 0xF7) { const n = rd(); const d = bytes.slice(i, i + n); i += n; if (st === 0xF0) out.push(0xF0); out.push(...d); }
        else if (st === 0xFF) { i++; const n = rd(); i += n; }
        else { running = st; const hi = st & 0xF0; i += (hi === 0xC0 || hi === 0xD0) ? 1 : 2; }
      }
      i = end;
    }
    return new Uint8Array(out);
  }
  function isMidiFile(bytes) { return bytes.length > 14 && bytes[0] === 0x4D && bytes[1] === 0x54 && bytes[2] === 0x68 && bytes[3] === 0x64; }

  // ---------- sharing a patch in a link (#patch=1.<base64url>) ----------
  // 72 common bytes + 4 x 129 tone bytes = 588 bytes, base64url without padding. Used by the Patch Randomizer's
  // Edit button. The leading "1." is a format version.
  function b64url(bytes) {
    let bin = ''; for (const b of bytes) bin += String.fromCharCode(b);
    const b64 = typeof btoa === 'function' ? btoa(bin) : Buffer.from(bin, 'binary').toString('base64');
    return b64.replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
  }
  function unb64url(str) {
    const b64 = str.replace(/-/g, '+').replace(/_/g, '/');
    const bin = typeof atob === 'function' ? atob(b64) : Buffer.from(b64, 'base64').toString('binary');
    const out = new Uint8Array(bin.length); for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }
  function patchToShare(patch) {
    const all = new Uint8Array(PATCH_COMMON_SIZE + 4 * PATCH_TONE_SIZE);
    all.set(patch.common, 0);
    patch.tones.forEach((t, i) => all.set(t, PATCH_COMMON_SIZE + i * PATCH_TONE_SIZE));
    return '1.' + b64url(all);
  }
  // Returns {patch} or {error}
  function patchFromShare(str) {
    if (typeof str !== 'string' || !str.startsWith('1.')) return { error: 'Unknown link format' };
    let all;
    try { all = unb64url(str.slice(2)); } catch (e) { return { error: 'The link is damaged' }; }
    if (all.length !== PATCH_COMMON_SIZE + 4 * PATCH_TONE_SIZE) return { error: 'The link has the wrong length' };
    const patch = { common: all.slice(0, PATCH_COMMON_SIZE), tones: [0, 1, 2, 3].map(i => all.slice(PATCH_COMMON_SIZE + i * PATCH_TONE_SIZE, PATCH_COMMON_SIZE + (i + 1) * PATCH_TONE_SIZE)) };
    const errs = validatePatch(patch);
    if (errs.length) return { error: 'Invalid patch: ' + errs.slice(0, 2).join('; ') };
    return { patch };
  }

  const api = {
    patchToShare, patchFromShare,
    MODEL_ID, L, SCHEMA, EFX_TYPES, EFX_KIND, ADDR, PATCH_TONE_OFFSETS, PERF_PART_OFFSET,
    PATCH_COMMON_SIZE, PATCH_TONE_SIZE, PERF_COMMON_SIZE, PERF_PART_SIZE,
    noteName, format, efxParam, efxFormat, readParam, writeParam, paramBytes,
    getName, setName, cleanName, initPatch, initPerformance, clonePatch, clonePerf,
    validatePatch, validatePerformance, lin, unlin, hex, unhex, describeAddress,
    checksum, dt1, rq1, sizeBytesToInt, encodePatch, encodePerformance, paramMessage,
    patchBlockAddr, perfBlockAddr, requestPatch, requestPerformance,
    splitSysex, parseDT1, decodeSysex, concatMessages, toMidiFile, fromMidiFile, isMidiFile,
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else root.JVCore = api;
})(typeof window !== 'undefined' ? window : globalThis);
