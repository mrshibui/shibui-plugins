// SPDX-License-Identifier: GPL-3.0-only
// The window of the plug-in: the interface of jv1080edit.shibui.nl 2.6.0. The plug-in keeps the sound and does all MIDI;
// this page shows the sound and reports changes. Needs core.js (JVCore), data.js (JVData) and bridge.js (JVHost).
(function () {
  'use strict';
  const C = window.JVCore, D = window.JVData, H = window.JVHost;
  const $ = (id) => document.getElementById(id);

  // ---------- small helpers ----------
  function h(tag, attrs, ...kids) {
    const el = document.createElement(tag);
    if (attrs) for (const [k, v] of Object.entries(attrs)) {
      if (v === undefined || v === null || v === false) continue;
      if (k === 'class') el.className = v;
      else if (k === 'text') el.textContent = v;
      else if (k.startsWith('on')) el.addEventListener(k.slice(2), v);
      else if (k === 'value') el.value = v;
      else el.setAttribute(k, v === true ? '' : v);
    }
    for (const kid of kids.flat()) if (kid !== null && kid !== undefined && kid !== false) el.append(kid.nodeType ? kid : document.createTextNode(kid));
    return el;
  }
  const store = {   // settings for every copy of the plug-in
    get(k, d) { return k in H.start.prefs ? H.start.prefs[k] : d; },
    set(k, v) { H.start.prefs[k] = v; H.send('prefs', { key: k, value: v }); },
  };
  const pad = (n, w) => String(n).padStart(w, '0');
  let toastTimer = null;
  function toast(msg, isErr) {
    const t = $('toast');
    t.textContent = msg; t.className = 'toast' + (isErr ? ' err' : ''); t.hidden = false;
    clearTimeout(toastTimer); toastTimer = setTimeout(() => { t.hidden = true; }, isErr ? 9000 : 3500);
  }

  const BOARDS = { 1: 'Pop', 2: 'Orchestral', 3: 'Piano', 4: 'Vintage Synth', 5: 'World', 6: 'Dance', 7: 'Super Sound Set', 8: 'Keyboards of the 60s & 70s', 9: 'Session', 10: 'Bass & Drum', 11: 'Techno', 12: 'Hip-Hop', 13: 'Vocal', 14: 'World Collection Asia', 15: 'Special FX', 16: 'Orchestral II', 17: 'Country', 18: 'Latin', 19: 'House' };
  const PT = C.SCHEMA.patchTone.byId, PC = C.SCHEMA.patchCommon.byId, PF = C.SCHEMA.perfCommon.byId, PP = C.SCHEMA.perfPart.byId;

  // ---------- state ----------
  const S = {
    mode: 'patch',
    patch: C.initPatch(),
    perf: C.initPerformance(),
    patchTarget: { addr: C.ADDR.tempPatch, label: 'Temporary patch', part: null },
    perfTarget: { addr: C.ADDR.tempPerf, label: 'Temporary performance' },
    source: { patch: 'New patch', perf: 'New performance' },
    hist: { patch: { undo: [], redo: [] }, perf: { undo: [], redo: [] } },
    pending: { patch: null, perf: null },
    section: { patch: 'common', perf: 'parts' },
    dirty: { patch: false, perf: false },
    lib: null,           // { fileName, items: [{kind, addr, where, name, data, modified}] }
    libSel: { patch: -1, perf: -1 },
    settings: {
      boards: store.get('boards', [2, 5, 6, 11]),
      autoMode: store.get('autoMode', true),
      pause: store.get('pause', 40),
    },
  };

  // ---------- data access ----------
  function schemaOf(ref) {
    if (ref.kind === 'patch') return ref.block === 'tone' ? C.SCHEMA.patchTone : C.SCHEMA.patchCommon;
    return ref.block === 'part' ? C.SCHEMA.perfPart : C.SCHEMA.perfCommon;
  }
  function bytesOf(ref) {
    if (ref.kind === 'patch') return ref.block === 'tone' ? S.patch.tones[ref.idx] : S.patch.common;
    return ref.block === 'part' ? S.perf.parts[ref.idx] : S.perf.common;
  }
  const get = (ref, p) => C.readParam(bytesOf(ref), p);
  const snapshot = (kind) => kind === 'patch' ? C.clonePatch(S.patch) : C.clonePerf(S.perf);
  function data(kind) { return kind === 'patch' ? S.patch : S.perf; }
  function blocksOf(kind, d) {
    d = d || data(kind);
    if (kind === 'patch') return [{ ref: { kind, block: 'common' }, bytes: d.common }].concat(d.tones.map((t, i) => ({ ref: { kind, block: 'tone', idx: i }, bytes: t })));
    return [{ ref: { kind, block: 'common' }, bytes: d.common }].concat(d.parts.map((t, i) => ({ ref: { kind, block: 'part', idx: i }, bytes: t })));
  }

  // ---------- editing & history ----------
  function begin(kind) { if (!S.pending[kind]) S.pending[kind] = snapshot(kind); }
  let lastCommit = { key: null, time: 0 };
  function record(kind, key) {
    const snap = S.pending[kind];
    S.pending[kind] = null;
    if (!snap) return;
    const now = blocksOf(kind), was = blocksOf(kind, snap);
    if (now.every((b, i) => b.bytes.every((v, j) => v === was[i].bytes[j]))) return;
    const hs = S.hist[kind];
    // repeated small steps on the same control (arrow keys) become one undo step
    const t = Date.now();
    const merge = key && lastCommit.key === kind + key && t - lastCommit.time < 1200 && hs.undo.length;
    lastCommit = { key: key ? kind + key : null, time: t };
    if (merge) { hs.redo.length = 0; updateUndo(); return; }
    hs.undo.push(snap); if (hs.undo.length > 200) hs.undo.shift();
    hs.redo.length = 0;
    updateUndo();
  }
  function commit(kind, key) { flush(true, true); H.send('commit'); record(kind, key); }
  function markChanged(kind) {
    S.dirty[kind] = true;
    const i = S.libSel[kind];
    if (S.lib && i >= 0) {
      const it = S.lib.items[i];
      it.data = snapshot(kind); it.modified = true; it.name = C.getName(data(kind).common);
      renderLibrary();
    }
    updateHeader();
  }

  function setParam(ref, p, v, opts) {
    opts = opts || {};
    const bytes = bytesOf(ref);
    v = Math.max(p.min, Math.min(p.max, v | 0));
    if (ref.kind === 'perf' && ref.block === 'common' && /^reserve\d+$/.test(p.id)) {
      let others = 0; for (let k = 0; k < 16; k++) if (0x30 + k !== p.off) others += bytes[0x30 + k];
      if (others + v > 64) { v = Math.max(0, 64 - others); toast(`Voice reserve limited to ${v}: all parts together may reserve at most 64 voices.`); }
    }
    if (C.readParam(bytes, p) === v) { scheduleRefresh(); return; }
    if (!opts.noHistory) begin(ref.kind);
    C.writeParam(bytes, p, v);
    sendParam(ref, p, v);
    // dependent fix-ups
    if (p.id === 'efxType') afterEfxType(ref);
    if (ref.block === 'tone' && (p.id === 'velLo' || p.id === 'velHi' || p.id === 'keyLo' || p.id === 'keyHi')) keepOrder(ref, p);
    if (ref.block === 'part' && (p.id === 'keyLo' || p.id === 'keyHi')) keepOrder(ref, p);
    if (ref.block === 'tone' && p.id === 'waveGroupId') clampWave(ref);
    if (!opts.noHistory && opts.commit) commit(ref.kind);
    markChanged(ref.kind);
    if (opts.rebuild) render(); else scheduleRefresh();
  }
  function keepOrder(ref, p) {
    const sch = schemaOf(ref).byId;
    const pairs = [['velLo', 'velHi'], ['keyLo', 'keyHi']];
    for (const [lo, hi] of pairs) {
      if (p.id !== lo && p.id !== hi) continue;
      const a = get(ref, sch[lo]), b = get(ref, sch[hi]);
      if (a > b) { const other = p.id === lo ? sch[hi] : sch[lo]; C.writeParam(bytesOf(ref), other, get(ref, p)); sendParam(ref, other, get(ref, p)); }
    }
  }
  function clampWave(ref) {
    const g = get(ref, PT.waveGroup), id = get(ref, PT.waveGroupId), w = get(ref, PT.wave);
    if (g === 0) {
      const max = id === 2 ? 192 : 254;
      if (w > max) { C.writeParam(bytesOf(ref), PT.wave, max); sendParam(ref, PT.wave, max); }
    }
  }
  function efxBase(ref) { return ref.kind === 'patch' ? PC.efxType : PF.efxType; }
  function afterEfxType(ref) {
    const sch = schemaOf(ref).byId;
    const type = get(ref, sch.efxType);
    for (let i = 0; i < 12; i++) {
      const p = sch['efxP' + (i + 1)];
      const ep = C.efxParam(type, i);
      const v = !ep ? 0 : efxDefault(ep);
      C.writeParam(bytesOf(ref), p, v);
      sendParam(ref, p, v);
    }
    render();
  }
  // neutral starting values when the EFX type changes (the old type's values mean something else)
  function efxDefault(ep) {
    if (/Output level/.test(ep.label)) return 127;
    const d = { db: 15, bal: 50, lvlbal: 50, pan: 64, fbk: 49, phase: 0, hf: 17, freq: 7, q: 1, dev: 0, dev2: 20, coarse: 24, fine: 50, gate: 40, accel: 8, revtype: 4, lvl: 64 }[ep.kind];
    if (d !== undefined) return Math.min(d, ep.max);
    if (ep.list) return 0;
    return Math.min(40, ep.max); // rates and times
  }
  function setName(kind, name) {
    const d = data(kind);
    begin(kind);
    C.setName(d.common, name);
    flush(true, false);
    markChanged(kind);
    updateHeader();
  }

  // Replace a whole patch/performance. The plug-in sends only what differs.
  function applyData(kind, next, opts) {
    flush(true, false);
    if (kind === 'patch') S.patch = next; else S.perf = next;
    flush(!opts || opts.send !== false, false);
    render();
  }
  function undo(kind, redo) {
    commit(kind);
    const hs = S.hist[kind];
    const from = redo ? hs.redo : hs.undo, to = redo ? hs.undo : hs.redo;
    if (!from.length) return;
    to.push(snapshot(kind));
    applyData(kind, from.pop());
    markChanged(kind);
    updateUndo();
  }
  function loadInto(kind, d, sourceLabel, opts) {
    commit(kind);
    S.hist[kind].undo.push(snapshot(kind)); S.hist[kind].redo.length = 0;
    S.source[kind] = sourceLabel;
    applyData(kind, kind === 'patch' ? C.clonePatch(d) : C.clonePerf(d), { send: !!(opts && opts.send) });
    S.dirty[kind] = false;
    updateUndo(); updateHeader();
  }

  // ---------- the plug-in's copy of the sound ----------
  // One row of bytes: patch common, 4 tones, performance common, 16 parts.
  const LAYOUT = [];
  (function () {
    let o = 0;
    const add = (kind, block, idx, size) => { LAYOUT.push({ kind, block, idx, size, start: o }); o += size; };
    add('patch', 'common', undefined, C.PATCH_COMMON_SIZE);
    for (let i = 0; i < 4; i++) add('patch', 'tone', i, C.PATCH_TONE_SIZE);
    add('perf', 'common', undefined, C.PERF_COMMON_SIZE);
    for (let i = 0; i < 16; i++) add('perf', 'part', i, C.PERF_PART_SIZE);
  })();
  const mirror = C.unhex(H.start.image);          // what the plug-in has, as far as this page knows
  const editedAt = new Uint32Array(mirror.length); // number of the report in which this page last changed a byte
  let reports = 0, flushQueued = false;
  function sendParam() {
    if (flushQueued) return;
    flushQueued = true; queueMicrotask(() => { if (flushQueued) flush(true, true); });
  }
  // Report what changed here. send: the JV-1080 does not have it yet. gesture: the user is moving a control.
  function flush(send, gesture) {
    flushQueued = false;
    const d = [];
    for (const b of LAYOUT) bytesOf(b).forEach((v, i) => { if (mirror[b.start + i] !== v) { mirror[b.start + i] = v; d.push(b.start + i, v); } });
    if (!d.length) return;
    reports++;
    for (let i = 0; i < d.length; i += 2) editedAt[d[i]] = reports;
    H.send('edit', { d, send, gesture, report: reports });
  }
  // Changes that came from the host: automation, undo in the host, another project.
  function receive(e) {
    flush(true, false);
    let rebuild = false;
    for (let i = 0; i < e.d.length; i += 2) {
      const o = e.d[i];
      if (editedAt[o] > e.ack) continue;          // changed here in the meantime: that is newer
      mirror[o] = e.d[i + 1];
      const b = LAYOUT.find(x => o < x.start + x.size), k = o - b.start;
      bytesOf(b)[k] = e.d[i + 1];
      if (b.block === 'common') rebuild = rebuild || k === C.SCHEMA[b.kind + 'Common'].byId.efxType.off || (b.kind === 'patch' && (k === PC.ctrlSrc2.off || k === PC.ctrlSrc3.off));
      if (b.block === 'tone') rebuild = rebuild || k === PT.waveGroup.off || k === PT.waveGroupId.off;
    }
    if (rebuild) render(); else scheduleRefresh();
  }

  // ---------- MIDI, through the plug-in ----------
  const M = { out: null, inp: null, ports: H.start.ports, want: H.start.settings, status: {}, busy: false, notes: new Set() };
  function unit() { const u = parseInt($('unit').value, 10); return isNaN(u) ? 17 : Math.min(32, Math.max(17, u)); }
  function dev() { return unit() - 1; }
  function liveOK() { return !!M.out && $('live').checked; }
  function setting(change) { Object.assign(M.want, change); H.send('settings', change); }
  function setTarget(part) {
    flush(true, false);
    S.patchTarget = part === null ? { addr: C.ADDR.tempPatch, label: 'Temporary patch', part } : { addr: C.ADDR.perfPartPatch(part), label: `Part ${part + 1} patch`, part };
    setting({ part: part === null ? -1 : part });
  }
  function midiStatus(text, state) {
    $('midiText').textContent = text;
    $('midiStatus').title = text;
    $('led').className = 'led' + (state === 'on' ? ' on' : '');
    $('midiText').style.color = state === 'err' ? 'var(--warn)' : '';
  }
  function showStatus() {
    const s = M.status;
    if (s.text) midiStatus(s.text + (s.level === 'busy' && s.percent ? ` ${s.percent}%` : ''), s.level === 'error' || s.level === 'warning' ? 'err' : 'on');
    else if (M.out && M.inp) midiStatus('Connected', 'on');
    else if (M.out) midiStatus('Sending only — choose “From JV” to use Get', 'on');
    else midiStatus(M.want.outName ? 'Not connected' : 'Choose the port to the JV-1080', '');
  }
  const findPort = (list, id, name) => list.find(p => id && p.id === id) || list.find(p => name && p.name === name) || null;
  function fillPorts() {
    const fill = (sel, ports, id, name) => {
      const found = findPort(ports, id, name);
      sel.replaceChildren(h('option', { value: '', text: '— none —' }));
      for (const p of ports) sel.append(h('option', { value: p.id, text: p.name }));
      if (!found && name) sel.append(h('option', { value: 'gone', text: name + ' (not connected)' }));
      sel.value = found ? String(found.id) : name ? 'gone' : '';
      return found;
    };
    M.out = fill($('midiOut'), M.ports.outputs, M.want.outId, M.want.outName);
    M.inp = fill($('midiIn'), M.ports.inputs, M.want.inId, M.want.inName);
    showStatus(); updateButtons();
  }
  function choosePorts() {
    const pick = (sel, ports) => ports.find(p => String(p.id) === sel.value) || null;
    const change = { chosen: true };
    if ($('midiOut').value !== 'gone') { const p = pick($('midiOut'), M.ports.outputs); change.outId = p ? p.id : 0; change.outName = p ? p.name : ''; if (p) store.set('outName', p.name); }
    if ($('midiIn').value !== 'gone') { const p = pick($('midiIn'), M.ports.inputs); change.inId = p ? p.id : 0; change.inName = p ? p.name : ''; if (p) store.set('inName', p.name); }
    setting(change);
    fillPorts(); render();
  }
  // Settings from the project, or from another project that the host loaded
  function applySettings(s) {
    M.want = s;
    $('unit').value = s.unit; $('live').checked = s.live; $('onOpen').checked = s.sendOnOpen;
    S.patchTarget = s.part < 0 ? { addr: C.ADDR.tempPatch, label: 'Temporary patch', part: null } : { addr: C.ADDR.perfPartPatch(s.part), label: `Part ${s.part + 1} patch`, part: s.part };
    fillPorts();
  }
  function midiInit() {
    applySettings(M.want);
    if (!M.want.chosen) {   // a new copy of the plug-in: suggest the ports that were used last
      const out = findPort(M.ports.outputs, 0, store.get('outName', '')), inp = findPort(M.ports.inputs, 0, store.get('inName', ''));
      if (out) { setting({ chosen: true, outId: out.id, outName: out.name, inId: inp ? inp.id : 0, inName: inp ? inp.name : '', unit: store.get('unit', 17) }); applySettings(M.want); }
    }
    H.on('image', receive);
    H.on('ports', (e) => { M.ports = e; fillPorts(); });
    H.on('status', (e) => { M.status = e; showStatus(); });
    H.on('settings', (e) => { applySettings(e.settings); render(); });
  }
  // The plug-in reads the blocks, with retries, and checks the checksums. Here they become messages again for decodeSysex.
  async function request(msgs) {
    if (M.busy) throw new Error('Still waiting for the previous reply.');
    M.busy = true;
    try {
      const got = await H.call('read', { blocks: msgs.map(m => ({ address: C.lin(m.slice(5, 9)), size: C.lin(m.slice(9, 13)) })) });
      return C.decodeSysex(C.concatMessages(msgs.map((m, i) => C.dt1(dev(), m.slice(5, 9), C.unhex(got[i])))));
    } finally { M.busy = false; }
  }
  function play(bytes) { if (M.out) H.send('play', { bytes }); }
  function noteOn(n) { const ch = parseInt($('kbdCh').value, 10) || 0; play([0x90 | ch, n, parseInt($('kbdVel').value, 10)]); }
  function noteOff(n) { const ch = parseInt($('kbdCh').value, 10) || 0; play([0x80 | ch, n, 64]); }
  function panic() { for (let ch = 0; ch < 16; ch++) { play([0xB0 | ch, 123, 0]); play([0xB0 | ch, 120, 0]); } document.querySelectorAll('.kbd .down').forEach(k => k.classList.remove('down')); }

  // ---------- JV actions ----------
  async function sendAll() {
    if (!M.out) { toast('Choose the MIDI port to the JV-1080 first.', true); return; }
    const errs = S.mode === 'patch' ? C.validatePatch(S.patch) : C.validatePerformance(S.perf);
    if (errs.length) { toast(errs.slice(0, 2).join('; '), true); return; }
    flush(true, false);
    try { toast(await H.call('sendAll', { performance: S.mode === 'perf', switchMode: S.settings.autoMode })); }
    catch (e) { toast(e.message, true); }
  }
  async function getCurrent() {
    try {
      if (S.mode === 'patch') {
        const r = await request(C.requestPatch(dev(), S.patchTarget.addr), 5);
        const p = r.patches[0];
        if (!p) throw new Error('The reply was incomplete: ' + (r.errors[0] || 'no patch data'));
        loadInto('patch', p.patch, 'Read from the JV-1080 (' + S.patchTarget.label.toLowerCase() + ')');
        unlinkLibrary('patch');
        toast(`Read “${p.name.trim()}”.`);
      } else {
        const r = await request(C.requestPerformance(dev(), S.perfTarget.addr), 17);
        const p = r.performances[0];
        if (!p) throw new Error('The reply was incomplete: ' + (r.errors[0] || 'no performance data'));
        loadInto('perf', p.perf, 'Read from the JV-1080 (temporary performance)');
        unlinkLibrary('perf');
        toast(`Read “${p.name.trim()}”.`);
      }
    } catch (e) { toast(e.message, true); }
  }
  async function getUser(slot) {
    try {
      if (S.mode === 'patch') {
        const r = await request(C.requestPatch(dev(), C.ADDR.userPatch(slot)), 5);
        const p = r.patches[0]; if (!p) throw new Error('The reply was incomplete: ' + (r.errors[0] || 'no patch data'));
        loadInto('patch', p.patch, `Read from USER:${pad(slot + 1, 3)}`, { send: true });
        unlinkLibrary('patch');
        toast(`Read USER:${pad(slot + 1, 3)} “${p.name.trim()}”.${liveOK() ? ' It is now in the temporary patch.' : ''}`);
      } else {
        const r = await request(C.requestPerformance(dev(), C.ADDR.userPerf(slot)), 17);
        const p = r.performances[0]; if (!p) throw new Error('The reply was incomplete: ' + (r.errors[0] || 'no performance data'));
        loadInto('perf', p.perf, `Read from USER:${pad(slot + 1, 2)}`, { send: true });
        unlinkLibrary('perf');
        toast(`Read USER:${pad(slot + 1, 2)} “${p.name.trim()}”.`);
      }
    } catch (e) { toast(e.message, true); }
  }
  async function writeUser(slot) {
    const kind = S.mode, where = `USER:${pad(slot + 1, kind === 'patch' ? 3 : 2)}`;
    try {
      const msgs = kind === 'patch' ? C.encodePatch(S.patch, C.ADDR.userPatch(slot), dev()) : C.encodePerformance(S.perf, C.ADDR.userPerf(slot), dev());
      await H.call('write', { messages: msgs.map(m => C.hex(m)) });
      S.dirty[kind] = false; updateHeader();
      toast(`Written to ${where}.`);
    } catch (e) { toast(e.message, true); }
  }
  async function editPartPatch(part) {
    try {
      const addr = C.ADDR.perfPartPatch(part);
      const r = await request(C.requestPatch(dev(), addr), 5);
      const p = r.patches[0]; if (!p) throw new Error('The reply was incomplete: ' + (r.errors[0] || 'no patch data'));
      setTarget(part);
      loadInto('patch', p.patch, `Read from part ${part + 1} of the temporary performance`);
      unlinkLibrary('patch');
      setMode('patch');
      toast(`Editing part ${part + 1}'s patch. Changes go to the performance, not to patch mode.`);
    } catch (e) { toast(e.message, true); }
  }
  function backToTempPatch() {
    setTarget(null);
    render(); updateHeader();
  }

  // ---------- files ----------
  // false when the person cancels
  function download(bytes, name) { return H.call('save', { name, data: C.hex(bytes) }); }
  function fileSafe(s) { return s.trim().replace(/[^\w\- ]+/g, '').replace(/\s+/g, '_') || 'jv1080'; }
  async function openFile(file) {
    if (file.size > 4 * 1024 * 1024) { toast('That file is larger than 4 MB. A JV-1080 file is at most a few hundred kB.', true); return; }
    let bytes = new Uint8Array(await file.arrayBuffer());
    if (C.isMidiFile(bytes)) bytes = C.fromMidiFile(bytes);
    const r = C.decodeSysex(bytes);
    const items = r.patches.map(p => ({ kind: 'patch', addr: p.addr, where: p.where, name: p.name, data: p.patch, modified: false }))
      .concat(r.performances.map(p => ({ kind: 'perf', addr: p.addr, where: p.where, name: p.name, data: p.perf, modified: false })));
    if (!items.length) {
      toast(`No JV-1080 patches or performances found in ${file.name}. ${r.errors.slice(0, 2).join(' ')}`, true);
      return;
    }
    S.lib = { fileName: file.name, items, errors: r.errors };
    S.libSel = { patch: -1, perf: -1 };
    const first = items.findIndex(i => i.kind === S.mode);
    openLibItem(first >= 0 ? first : 0);
    renderLibrary();
    const np = r.patches.length, nf = r.performances.length;
    toast(`Opened ${file.name}: ${np} patch${np === 1 ? '' : 'es'}, ${nf} performance${nf === 1 ? '' : 's'}.` + (r.errors.length ? ` ${r.errors.length} part(s) skipped — see the list.` : ''), r.errors.length > 0);
  }
  function openLibItem(i) {
    const it = S.lib.items[i];
    if (it.kind !== S.mode) setMode(it.kind, true);
    S.libSel[it.kind] = -1;
    loadInto(it.kind, it.data, `${S.lib.fileName} · ${it.where}`, { send: true });
    S.libSel[it.kind] = i;
    S.dirty[it.kind] = it.modified;
    renderLibrary(); updateHeader();
  }
  function unlinkLibrary(kind) { S.libSel[kind] = -1; renderLibrary(); }
  function addToLibrary() {
    if (!S.lib) S.lib = { fileName: 'new file', items: [], errors: [] };
    const kind = S.mode;
    const used = new Set(S.lib.items.filter(i => i.kind === kind).map(i => C.hex(i.addr)));
    let slot = 0; const max = kind === 'patch' ? 128 : 32;
    while (slot < max && used.has(C.hex(kind === 'patch' ? C.ADDR.userPatch(slot) : C.ADDR.userPerf(slot)))) slot++;
    if (slot >= max) { toast('All USER positions in this file are taken.', true); return; }
    const addr = kind === 'patch' ? C.ADDR.userPatch(slot) : C.ADDR.userPerf(slot);
    S.lib.items.push({ kind, addr, where: C.describeAddress(addr), name: C.getName(data(kind).common), data: snapshot(kind), modified: true });
    S.libSel[kind] = S.lib.items.length - 1;
    renderLibrary();
    toast(`Added as ${C.describeAddress(addr)} in the file list. Save the file to keep it.`);
  }
  function removeFromLibrary() {
    const i = S.libSel[S.mode]; if (i < 0) return;
    const it = S.lib.items.splice(i, 1)[0];
    S.libSel = { patch: -1, perf: -1 };
    renderLibrary();
    toast(`Removed ${it.where} “${it.name.trim()}” from the file list.`);
  }
  function libraryMessages() {
    const out = [];
    for (const it of S.lib.items) {
      if (it.kind === 'patch') out.push(...C.encodePatch(it.data, it.addr, dev()));
      else out.push(...C.encodePerformance(it.data, it.addr, dev()));
    }
    return out;
  }
  async function saveFile(scope, dest, fmt, name) {
    try {
      let msgs;
      if (scope === 'file') msgs = libraryMessages();
      else msgs = S.mode === 'patch' ? C.encodePatch(S.patch, dest, dev()) : C.encodePerformance(S.perf, dest, dev());
      // re-read what we wrote: the file must decode to exactly what is in the editor
      const bytes = C.concatMessages(msgs);
      const check = C.decodeSysex(bytes);
      if (check.errors.length) throw new Error('Self-check failed: ' + check.errors[0]);
      const saved = await (fmt === 'mid' ? download(C.toMidiFile(msgs, S.settings.pause), name + '.mid') : download(bytes, name + '.syx'));
      if (!saved) return;
      name = saved.replace(/\.[^.]*$/, '');
      if (scope === 'file') { S.lib.items.forEach(i => { i.modified = false; }); S.lib.fileName = name + '.' + fmt; renderLibrary(); }
      S.dirty[S.mode] = false; updateHeader();
      toast(`Saved ${name}.${fmt} (${msgs.length} messages).`);
    } catch (e) { toast(e.message, true); }
  }

  // ---------- dialogs ----------
  function dialog(title, body, buttons) {
    const d = $('dlg');
    d.className = '';
    d.replaceChildren(h('h2', { text: title }), ...body, h('div', { class: 'buttons' }, ...buttons.map(b => h('button', { class: 'btn' + (b.cls ? ' ' + (b.cls === 'warn' ? 'warnbtn' : b.cls) : ''), text: b.text, onclick: () => { if (b.action && b.action() === false) return; d.close(); } }))));
    d.showModal();
    const f = d.querySelector('select, input'); if (f) f.focus();
    return d;
  }
  function slotSelect(kind, selected) {
    const sel = h('select', { id: 'slotSel' });
    const n = kind === 'patch' ? 128 : 32;
    for (let i = 0; i < n; i++) sel.append(h('option', { value: i, text: kind === 'patch' ? `USER:${pad(i + 1, 3)}` : `USER:${pad(i + 1, 2)}` }));
    sel.value = selected || 0;
    return sel;
  }
  function currentUserSlot() {
    const i = S.libSel[S.mode];
    if (S.lib && i >= 0) { const a = S.lib.items[i].addr; if (a[0] === 0x11 || a[0] === 0x10) return a[1]; }
    return 0;
  }
  function writeDialog() {
    const kind = S.mode, sel = slotSelect(kind, currentUserSlot());
    const what = kind === 'patch' ? 'patch' : 'performance';
    dialog(`Write ${what} to the JV-1080`, [
      h('p', { text: `This stores “${C.getName(data(kind).common).trim()}” in a USER memory and replaces the ${what} that is there now. It cannot be undone on the JV.` }),
      h('p', { text: 'Back up first if you are unsure: Utility › Bulk dump on the JV, recorded with your SysEx manager.' }),
      h('div', { class: 'row' }, h('label', { for: 'slotSel', text: 'Write to' }), sel),
    ], [
      { text: 'Cancel' },
      { text: 'Write', cls: 'warn', action: () => writeUser(parseInt(sel.value, 10)) },
    ]);
  }
  function getUserDialog() {
    const kind = S.mode, sel = slotSelect(kind, 0);
    dialog(kind === 'patch' ? 'Read a USER patch' : 'Read a USER performance', [
      h('p', { text: kind === 'patch' ? 'The patch opens in the editor and is sent to the temporary patch so you can hear it. The stored patch is not changed.' : 'The performance opens in the editor and is sent to the temporary performance. The stored performance is not changed.' }),
      h('div', { class: 'row' }, h('label', { for: 'slotSel', text: 'Read' }), sel),
    ], [{ text: 'Cancel' }, { text: 'Read', cls: 'primary', action: () => { getUser(parseInt(sel.value, 10)); } }]);
  }
  function saveDialog() {
    const kind = S.mode, what = kind === 'patch' ? 'patch' : 'performance';
    const dest = h('select', { id: 'destSel' },
      h('option', { value: 'temp', text: kind === 'patch' ? 'Temporary patch (plays, stores nothing)' : 'Temporary performance (plays, stores nothing)' }));
    const n = kind === 'patch' ? 128 : 32;
    for (let i = 0; i < n; i++) dest.append(h('option', { value: i, text: kind === 'patch' ? `USER:${pad(i + 1, 3)} (replaces it)` : `USER:${pad(i + 1, 2)} (replaces it)` }));
    const slot = currentUserSlot(); dest.value = S.lib && S.libSel[kind] >= 0 ? String(slot) : 'temp';
    const fmt = h('select', { id: 'fmtSel' }, h('option', { value: 'syx', text: '.syx (SysEx manager)' }), h('option', { value: 'mid', text: `.mid (Logic, Ableton; ${S.settings.pause} ms between messages)` }));
    const name = h('input', { id: 'nameSel', value: fileSafe(C.getName(data(kind).common)), maxlength: 60 });
    const body = [];
    let scope = null;
    if (S.lib && S.lib.items.length) {
      scope = h('select', { id: 'scopeSel', onchange: () => { dest.disabled = scope.value === 'file'; name.value = scope.value === 'file' ? fileSafe(S.lib.fileName.replace(/\.(syx|midi?)$/i, '')) : fileSafe(C.getName(data(kind).common)); } },
        h('option', { value: 'one', text: `Only this ${what}` }),
        h('option', { value: 'file', text: `The whole file list (${S.lib.items.length} items, with your changes)` }));
      body.push(h('div', { class: 'row' }, h('label', { for: 'scopeSel', text: 'Save' }), scope));
    }
    body.push(h('div', { class: 'row' }, h('label', { for: 'destSel', text: 'Address in the file' }), dest));
    body.push(h('div', { class: 'row' }, h('label', { for: 'fmtSel', text: 'Format' }), fmt));
    body.push(h('div', { class: 'row' }, h('label', { for: 'nameSel', text: 'File name' }), name));
    body.push(h('p', { class: 'note', text: 'A file for a USER address replaces that memory when you send it to the JV. Back up your USER memories first.' }));
    dialog('Save file', body, [{ text: 'Cancel' }, {
      text: 'Save', cls: 'primary', action: () => {
        const sc = scope ? scope.value : 'one';
        const a = dest.value === 'temp' ? (kind === 'patch' ? C.ADDR.tempPatch : C.ADDR.tempPerf) : (kind === 'patch' ? C.ADDR.userPatch(+dest.value) : C.ADDR.userPerf(+dest.value));
        saveFile(sc, a, fmt.value, fileSafe(name.value));
      },
    }]);
  }
  function settingsDialog() {
    const rows = [0, 1, 2, 3].map(i => {
      const s = h('select', { id: 'board' + i }, h('option', { value: 0, text: 'empty' }));
      for (const [n, nm] of Object.entries(BOARDS)) s.append(h('option', { value: n, text: `SR-JV80-${pad(n, 2)} ${nm}` }));
      s.value = S.settings.boards[i] || 0;
      return h('div', { class: 'row' }, h('label', { for: 'board' + i, text: `Expansion slot ${String.fromCharCode(65 + i)}` }), s);
    });
    const auto = h('input', { type: 'checkbox', id: 'autoSel', checked: S.settings.autoMode });
    const pause = h('input', { type: 'number', id: 'pauseSel', min: 10, max: 500, value: S.settings.pause });
    dialog('Settings', [
      h('p', { text: 'Installed boards are listed first when you pick an EXP wave or patch.' }), ...rows,
      h('div', { class: 'row' }, h('label', { class: 'toggle' }, auto, 'Switch the JV to Patch or Performance mode when you press Send to JV')),
      h('div', { class: 'row' }, h('label', { for: 'pauseSel', text: 'Pause between messages in .mid files (ms)' }), pause),
    ], [{ text: 'Cancel' }, {
      text: 'Save settings', cls: 'primary', action: () => {
        S.settings.boards = [0, 1, 2, 3].map(i => parseInt($('board' + i).value, 10));
        S.settings.autoMode = auto.checked;
        S.settings.pause = Math.max(10, Math.min(500, parseInt(pause.value, 10) || 40));
        store.set('boards', S.settings.boards); store.set('autoMode', S.settings.autoMode); store.set('pause', S.settings.pause);
        render();
      },
    }]);
  }
  function helpDialog() {
    const d = $('dlg');
    d.className = 'help';
    const li = (t) => h('li', { text: t });
    d.replaceChildren(
      h('h2', { text: 'How the editor works' }),
      h('h3', { text: 'Connect' }),
      h('ul', {},
        li('The plug-in talks to the MIDI port itself, so it does not matter which track it is on. Notes from your track still go through the External Instrument.'),
        li('To JV: the port wired to the JV-1080\'s MIDI IN. From JV: the port wired to its MIDI OUT (needed for Get).'),
        li('Unit: System › MIDI › Unit number on the JV (factory setting 17).'),
        li('Live on: every change is sent at once to the sound you are editing, also changes by automation. If you switch Live off and on again, what changed in between is sent then.'),
        li('On open: when the project opens, the plug-in sends the sound back to the JV-1080.')),
      h('h3', { text: 'In your project' }),
      h('ul', {},
        li('The sound is saved in the project. Every control of the patch can be automated. Performance settings are saved, but cannot be automated.'),
        li('Use one copy of the plug-in for each part: choose Performance, then Edit patch in the row of that part. Automation then goes to that part.')),
      h('h3', { text: 'Edit a patch' }),
      h('ul', {},
        li('Get reads the patch the JV is playing. Send to JV puts the editor\'s patch in the JV\'s temporary memory (and switches the JV to Patch mode; you can turn that off in Settings).'),
        li('The grid shows the four tones side by side, like PALETTE on the JV. A dimmed column is a tone that is switched off.'),
        li('Nothing is stored on the JV until you press Write user. Writing replaces that USER memory.'),
        li('Undo and Redo work for every change, also after Get or Open.')),
      h('h3', { text: 'Edit a performance' }),
      h('ul', {},
        li('Parts shows all 16 parts. Part 10 is the rhythm part.'),
        li('Edit patch (in a part row) reads that part\'s patch from the JV and opens it in the patch editor. Changes then go to that part, not to Patch mode. Write to USER stores it as a normal patch.')),
      h('h3', { text: 'Files' }),
      h('ul', {},
        li('Open file reads .syx and .mid files: single patches, banks, favourites files from the Patch Randomizer and JV bulk dumps. Only valid JV-1080 data is accepted; JV-2080/XP files are refused.'),
        li('The file list on the left: click an entry to edit it. Changes are kept in the list (marked ●) until you save.'),
        li('Save writes this patch, or the whole list, to a .syx or .mid file. The file list stays until you close the project.'),
        li('Back up your USER memories before you send a file with USER addresses or write to USER.')),
      h('h3', { text: 'What has been checked' }),
      h('p', { text: 'The file format and messages are tested against Roland\'s examples and an independent implementation. The plug-in has been tested with a simulated JV-1080, not yet with a real one; check the first sessions by ear.' }),
      h('div', { class: 'buttons' }, h('button', { class: 'btn', text: 'Settings…', onclick: () => { d.close(); settingsDialog(); } }), h('button', { class: 'btn primary', text: 'Close', onclick: () => d.close() })));
    d.showModal();
  }

  // ---------- rendering: controls ----------
  let binds = [];
  let refreshQueued = false;
  function scheduleRefresh() { if (refreshQueued) return; refreshQueued = true; requestAnimationFrame(() => { refreshQueued = false; refresh(); }); }
  function refresh() {
    for (const b of binds) b.update();
    updateHeader();
  }
  function fmtFor(ref, p, v) {
    if (p.f === 'efxParam') return C.efxFormat(get(ref, efxBase(ref)), p.efxIndex, v);
    return C.format(p, v);
  }
  function rangeCtl(ref, p, opts) {
    opts = opts || {};
    const max = opts.max !== undefined ? opts.max : p.max;
    const inp = h('input', { type: 'range', min: p.min, max, step: 1, 'aria-label': opts.label || p.name + (ref.idx !== undefined && ref.block === 'tone' ? ' tone ' + (ref.idx + 1) : '') });
    const out = h('output');
    inp.addEventListener('pointerdown', () => begin(ref.kind));
    inp.addEventListener('keydown', () => begin(ref.kind));
    inp.addEventListener('input', () => setParam(ref, p, parseInt(inp.value, 10)));
    inp.addEventListener('change', () => commit(ref.kind, ctlKey(ref, p)));
    inp.addEventListener('dblclick', () => { const def = defaultOf(ref, p); if (def !== null) { begin(ref.kind); setParam(ref, p, def); commit(ref.kind); } });
    inp.title = `${p.name}. Double-click for the default.`;
    binds.push({ update() {
      const v = get(ref, p); if (document.activeElement !== inp || inp.value != v) inp.value = v;
      out.value = fmtFor(ref, p, v); inp.setAttribute('aria-valuetext', out.value);
      inp.style.setProperty('--p', ((Math.min(v, max) - p.min) / ((max - p.min) || 1) * 100).toFixed(1) + '%');
    } });
    return [inp, out];
  }
  function ctlKey(ref, p) { return `${ref.block}${ref.idx === undefined ? '' : ref.idx}.${p.id}`; }
  function defaultOf(ref, p) {
    const init = ref.kind === 'patch' ? C.initPatch() : C.initPerformance();
    const b = ref.block === 'tone' ? init.tones[0] : ref.block === 'part' ? init.parts[0] : init.common;
    if (p.f === 'efxParam') return null;
    return C.readParam(b, p);
  }
  function selectCtl(ref, p, options, opts) {
    opts = opts || {};
    const sel = h('select', { 'aria-label': opts.label || p.name + (ref.block === 'tone' ? ' tone ' + (ref.idx + 1) : ''), title: p.name });
    const opt = options || p.list.map((t, i) => [i, t + (p.unit || '')]);
    for (const [v, t] of opt) sel.append(h('option', { value: v, text: t }));
    sel.addEventListener('change', () => { begin(ref.kind); setParam(ref, p, parseInt(sel.value, 10), opts.rebuild ? { rebuild: true } : {}); commit(ref.kind); });
    binds.push({ update() { const v = String(get(ref, p)); if (![...sel.options].some(o => o.value === v)) sel.append(h('option', { value: v, text: '? ' + v })); sel.value = v; } });
    return sel;
  }
  function checkCtl(ref, p, label) {
    const cb = h('input', { type: 'checkbox', 'aria-label': label || p.name });
    cb.addEventListener('change', () => { begin(ref.kind); setParam(ref, p, cb.checked ? 1 : 0); commit(ref.kind); });
    binds.push({ update() { cb.checked = get(ref, p) === 1; } });
    return cb;
  }
  function ctl(ref, p) {
    if (p.f === 'list') {
      if (p.list.length === 2 && p.list[0] === 'OFF') return [h('label', { class: 'toggle' }, checkCtl(ref, p), h('span', { class: 'note', text: '' }))];
      return [selectCtl(ref, p)];
    }
    if (p.f === 'note') {
      const opts = []; for (let n = p.min; n <= p.max; n++) opts.push([n, C.noteName(n)]);
      return [selectCtl(ref, p, opts)];
    }
    return rangeCtl(ref, p);
  }

  // ---------- rendering: palette ----------
  function toneRefs() { return [0, 1, 2, 3].map(i => ({ kind: 'patch', block: 'tone', idx: i })); }
  // Each group of parameters is a 1U rack device: ears with screws, a handle, the controls and a vent grille.
  let unitNo = 0;
  // the chrome every module shares: left ear (screws, unit number, handle), content, vent, right ear
  function shell(label, cls) {
    const inner = h('div', { class: 'mod-in' });
    const mod = h('section', { class: 'mod' + (cls ? ' ' + cls : ''), 'aria-label': label },
      h('div', { class: 'ear l', 'aria-hidden': 'true' }, h('i', { class: 'scr' }), h('span', { class: 'uno' }), h('i', { class: 'grip' }), h('i', { class: 'scr' })),
      inner,
      h('div', { class: 'vent', 'aria-hidden': 'true' }),
      h('div', { class: 'ear r', 'aria-hidden': 'true' }, h('i', { class: 'scr' }), h('i', { class: 'grip' }), h('i', { class: 'scr' })));
    return { mod, inner };
  }
  function renumber() { document.querySelectorAll('main.rack .mod:not([hidden]) .uno').forEach((u, i) => { u.textContent = 'U' + pad(i + 1, 2); }); }
  function palette(single) { const w = h('div', { class: 'mods' + (single ? ' single' : '') }); w._single = single; w._cur = null; return w; }
  function group(w, title) {
    unitNo++;
    const body = h('div', { class: 'palette' + (w._single ? ' single' : '') });
    const count = h('span', { class: 'mod-count' });
    const { mod, inner } = shell(title);
    inner.append(h('h2', { class: 'mod-h' }, h('i', { class: 'led on' }), h('span', { text: title }), count), body);
    w.appendChild(mod); w._cur = body; w._count = count; w._rows = 0;
    return body;
  }
  function cur(w) { if (!w._cur) group(w, ''); return w._cur; }
  function row(w, label, refs, p, maker) {
    const grid = cur(w);
    w._rows++; w._count.textContent = String(w._rows).padStart(2, '0');
    grid.append(h('div', { class: 'rl', text: label || p.name }));
    for (const ref of refs) {
      const cell = h('div', { class: 'cell' }, ...(maker ? maker(ref) : ctl(ref, p)));
      if (ref.block === 'tone') binds.push({ update() { cell.classList.toggle('off', get(ref, PT.on) === 0); } });
      grid.append(cell);
    }
  }
  function toneHeader(w) {
    const grid = h('div', { class: 'palette tonebar' });
    const { mod, inner } = shell('Tones', 'm-tones');
    inner.append(grid);
    w.appendChild(mod);
    grid.append(h('div', { class: 'head label', text: 'Tone' }));
    for (const ref of toneRefs()) {
      const copy = h('select', { 'aria-label': `Copy tone ${ref.idx + 1}`, title: `Copy tone ${ref.idx + 1} to another tone`, class: 'copy' },
        h('option', { value: '', text: 'Copy to…' }),
        ...[0, 1, 2, 3].filter(i => i !== ref.idx).map(i => h('option', { value: i, text: 'Tone ' + (i + 1) })));
      copy.addEventListener('change', () => {
        const to = parseInt(copy.value, 10); copy.value = '';
        if (isNaN(to)) return;
        begin('patch');
        const next = C.clonePatch(S.patch); next.tones[to] = S.patch.tones[ref.idx].slice();
        applyData('patch', next); commit('patch'); markChanged('patch');
        toast(`Tone ${ref.idx + 1} copied to tone ${to + 1}.`);
      });
      grid.append(h('div', { class: 'head' }, h('label', { class: 'toggle tonehead' }, checkCtl(ref, PT.on, `Tone ${ref.idx + 1} on`), 'Tone ' + (ref.idx + 1)), copy));
    }
  }
  function rows(grid, refs, ids, sch) { for (const id of ids) row(grid, null, refs, sch.byId[id]); }

  function envGraph(ref, kind) {
    const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
    svg.setAttribute('class', 'env'); svg.setAttribute('viewBox', '0 0 100 40'); svg.setAttribute('preserveAspectRatio', 'none');
    svg.setAttribute('role', 'img');
    const pre = kind === 'pitch' ? 'penv' : kind === 'filter' ? 'fenv' : 'aenv';
    const base = document.createElementNS(svg.namespaceURI, 'line');
    const pl = document.createElementNS(svg.namespaceURI, 'polyline');
    svg.append(base, pl);
    binds.push({
      update() {
        const T = [1, 2, 3, 4].map(i => get(ref, PT[pre + 'T' + i]));
        const lv = (i) => kind === 'amp' && i === 4 ? 0 : get(ref, PT[pre + 'L' + i]);
        const bip = kind === 'pitch';
        const y = (v) => bip ? 20 - (v - 63) / 63 * 16 : 36 - v / 127 * 32;
        const total = T[0] + T[1] + T[2] + T[3] + 60 || 1;
        const sx = 100 / total;
        let x = 0; const pts = [[0, bip ? 63 : 0]];
        x += T[0]; pts.push([x, lv(1)]); x += T[1]; pts.push([x, lv(2)]); x += T[2]; pts.push([x, lv(3)]); x += 60; pts.push([x, lv(3)]); x += T[3]; pts.push([x, lv(4)]);
        pl.setAttribute('points', pts.map(([a, b]) => `${(a * sx).toFixed(2)},${y(b).toFixed(2)}`).join(' '));
        const by = bip ? 20 : 36;
        base.setAttribute('x1', 0); base.setAttribute('x2', 100); base.setAttribute('y1', by); base.setAttribute('y2', by);
        svg.setAttribute('aria-label', `${kind} envelope tone ${ref.idx + 1}: times ${T.join(', ')}`);
      },
    });
    return svg;
  }
  function envRow(grid, kind) {
    const wrap = h('div', { class: 'envs' });
    for (const ref of toneRefs()) wrap.append(envGraph(ref, kind));
    cur(grid).append(h('div', { class: 'rl', text: 'Shape' }), wrap);
  }

  function waveCell(ref) {
    const cell = [];
    const grp = h('select', { 'aria-label': `Wave group tone ${ref.idx + 1}`, title: 'Wave group' });
    const groups = [['0:1', 'INT-A'], ['0:2', 'INT-B']];
    const inst = S.settings.boards.filter(Boolean);
    for (const n of inst) groups.push([`2:${n}`, `EXP ${pad(n, 2)} ${BOARDS[n]}`]);
    for (const n of Object.keys(BOARDS)) if (!inst.includes(+n)) groups.push([`2:${n}`, `EXP ${pad(n, 2)} ${BOARDS[n]} (not installed)`]);
    for (const [v, t] of groups) grp.append(h('option', { value: v, text: t }));
    grp.addEventListener('change', () => {
      const [t, id] = grp.value.split(':').map(Number);
      begin('patch');
      setParam(ref, PT.waveGroup, t, { noHistory: true });
      setParam(ref, PT.waveGroupId, id, { noHistory: true });
      clampWave(ref);
      commit('patch'); render();
    });
    const g = get(ref, PT.waveGroup), id = get(ref, PT.waveGroupId);
    const key = `${g}:${id}`;
    if (![...grp.options].some(o => o.value === key)) grp.append(h('option', { value: key, text: `${C.L.waveGroupType[g] || g} group ${id}` }));
    grp.value = key;
    cell.push(grp);
    return cell;
  }
  function waveNumCell(ref) {
    const g = get(ref, PT.waveGroup), id = get(ref, PT.waveGroupId);
    if (g === 0 && (id === 1 || id === 2)) {
      const names = id === 1 ? D.INT_A : D.INT_B;
      return [selectCtl(ref, PT.wave, names.map((n, i) => [i, `${pad(i + 1, 3)} ${n}`]), { label: `Wave tone ${ref.idx + 1}` })];
    }
    const inp = h('input', { type: 'number', min: 1, max: 255, 'aria-label': `Wave number tone ${ref.idx + 1}`, title: 'Wave number on the board (1–255). The JV ignores numbers above the board\'s last wave.', style: 'width:72px' });
    inp.addEventListener('change', () => { begin('patch'); setParam(ref, PT.wave, Math.max(0, Math.min(254, (parseInt(inp.value, 10) || 1) - 1))); commit('patch'); });
    binds.push({ update() { if (document.activeElement !== inp) inp.value = get(ref, PT.wave) + 1; } });
    return [inp, h('span', { class: 'note', text: 'number' })];
  }

  const PATCH_SECTIONS = [['common', 'Common'], ['wave', 'Wave'], ['pitch', 'Pitch'], ['filter', 'Filter (TVF)'], ['amp', 'Amp (TVA)'], ['lfo', 'LFO'], ['control', 'Control'], ['effects', 'Effects']];
  const PERF_SECTIONS = [['parts', 'Parts'], ['common', 'Common'], ['effects', 'Effects']];

  function renderPatchSection(sec) {
    const C1 = [{ kind: 'patch', block: 'common' }];
    const T = toneRefs();
    const sch = C.SCHEMA.patchTone, csch = C.SCHEMA.patchCommon;
    if (sec === 'common') {
      const g = palette(true);
      group(g, 'Patch'); rows(g, C1, ['level', 'pan', 'analogFeel', 'octave', 'stretch', 'keyAssign', 'soloLegato', 'voicePrio', 'velRangeSw'], csch);
      group(g, 'Bender'); rows(g, C1, ['bendUp', 'bendDown'], csch);
      group(g, 'Portamento'); rows(g, C1, ['porta', 'portaMode', 'portaType', 'portaStart', 'portaTime'], csch);
      group(g, 'Structure (how tones 1&2 and 3&4 are combined)'); rows(g, C1, ['struct12', 'boost12', 'struct34', 'boost34'], csch);
      group(g, 'Controllers'); rows(g, C1, ['ctrlSrc2', 'ctrlSrc3', 'ctrl1HoldPeak', 'ctrl2HoldPeak', 'ctrl3HoldPeak', 'efxHoldPeak'], csch);
      return g;
    }
    if (sec === 'effects') return effectsSection(C1[0]);
    const g = palette(false);
    toneHeader(g);
    if (sec === 'wave') {
      group(g, 'Wave');
      row(g, 'Wave group', T, null, waveCell);
      row(g, 'Wave', T, null, waveNumCell);
      rows(g, T, ['waveGain', 'fxm', 'fxmColor', 'fxmDepth'], sch);
      group(g, 'Tone delay'); rows(g, T, ['delayMode', 'delayTime'], sch);
      group(g, 'Ranges'); rows(g, T, ['keyLo', 'keyHi', 'velLo', 'velHi', 'velXfade'], sch);
      group(g, 'Receive'); rows(g, T, ['volumeCtrl', 'hold1Ctrl', 'benderCtrl', 'redamper', 'panCtrl'], sch);
    } else if (sec === 'pitch') {
      group(g, 'Pitch'); rows(g, T, ['coarse', 'fine', 'randomPitch', 'pitchKF'], sch);
      group(g, 'Pitch envelope'); envRow(g, 'pitch');
      rows(g, T, ['penvDepth', 'penvT1', 'penvT2', 'penvT3', 'penvT4', 'penvL1', 'penvL2', 'penvL3', 'penvL4', 'penvVelSens', 'penvVelT1', 'penvVelT4', 'penvTimeKF'], sch);
      group(g, 'Modulation'); rows(g, T, ['pitchLfo1', 'pitchLfo2'], sch);
    } else if (sec === 'filter') {
      group(g, 'Filter'); rows(g, T, ['filterType', 'cutoff', 'resonance', 'cutoffKF', 'resoVelSens'], sch);
      group(g, 'Filter envelope'); envRow(g, 'filter');
      rows(g, T, ['fenvDepth', 'fenvT1', 'fenvT2', 'fenvT3', 'fenvT4', 'fenvL1', 'fenvL2', 'fenvL3', 'fenvL4', 'fenvVelCurve', 'fenvVelSens', 'fenvVelT1', 'fenvVelT4', 'fenvTimeKF'], sch);
      group(g, 'Modulation'); rows(g, T, ['filterLfo1', 'filterLfo2'], sch);
    } else if (sec === 'amp') {
      group(g, 'Level'); rows(g, T, ['toneLevel', 'biasDir', 'biasPos', 'biasLevel'], sch);
      group(g, 'Amp envelope'); envRow(g, 'amp');
      rows(g, T, ['aenvT1', 'aenvT2', 'aenvT3', 'aenvT4', 'aenvL1', 'aenvL2', 'aenvL3', 'aenvVelCurve', 'aenvVelSens', 'aenvVelT1', 'aenvVelT4', 'aenvTimeKF'], sch);
      group(g, 'Modulation'); rows(g, T, ['ampLfo1', 'ampLfo2'], sch);
      group(g, 'Pan'); rows(g, T, ['tonePan', 'panKF', 'randomPan', 'altPan', 'panLfo1', 'panLfo2'], sch);
      group(g, 'Output'); rows(g, T, ['toneOut', 'toneOutLevel', 'toneChorus', 'toneReverb'], sch);
    } else if (sec === 'lfo') {
      for (const n of [1, 2]) { group(g, 'LFO ' + n); rows(g, T, [`lfo${n}Wave`, `lfo${n}Rate`, `lfo${n}Offset`, `lfo${n}KeySync`, `lfo${n}Delay`, `lfo${n}FadeMode`, `lfo${n}Fade`, `lfo${n}Sync`], sch); }
    } else if (sec === 'control') {
      const src = ['Modulation (fixed)', C.L.patchCtrlSrc[get(C1[0], PC.ctrlSrc2)], C.L.patchCtrlSrc[get(C1[0], PC.ctrlSrc3)]];
      for (let c = 1; c <= 3; c++) {
        group(g, `Control ${c} — source: ${src[c - 1]}` + (c > 1 ? ' (set in Common)' : ''));
        for (let d = 1; d <= 4; d++) { row(g, `Destination ${d}`, T, sch.byId[`c${c}dest${d}`]); row(g, `Depth ${d}`, T, sch.byId[`c${c}depth${d}`]); }
      }
    }
    return g;
  }

  function effectsSection(ref) {
    const sch = schemaOf(ref).byId;
    const g = palette(true);
    if (ref.kind === 'perf') { group(g, 'Source'); row(g, 'EFX settings from', [ref], sch.efxSource); }
    group(g, 'Multi-effect (EFX)');
    const types = C.EFX_TYPES.map((t, i) => [i, `${pad(i + 1, 2)} ${t[0]}`]);
    row(g, 'EFX type', [ref], sch.efxType, (r) => [selectCtl(r, sch.efxType, types, { rebuild: true })]);
    const type = get(ref, sch.efxType);
    for (let i = 0; i < 12; i++) {
      const ep = C.efxParam(type, i);
      if (!ep) continue;
      const p = sch['efxP' + (i + 1)];
      row(g, ep.label, [ref], p, (r) => {
        if (ep.list) return [selectCtl(r, p, ep.list.map((t, k) => [k, t]), { label: ep.label })];
        const [inp, out] = rangeCtl(r, p, { max: ep.max, label: ep.label });
        if (ep.step) inp.title = `${ep.label}: ${ep.step} in ${ep.max + 1} steps`;
        return [inp, out];
      });
    }
    rows(g, [ref], ['efxOut', 'efxOutLevel', 'efxChorus', 'efxReverb', 'efxCtrlSrc1', 'efxCtrlDepth1', 'efxCtrlSrc2', 'efxCtrlDepth2'], schemaOf(ref));
    group(g, 'Chorus'); rows(g, [ref], ['choLevel', 'choRate', 'choDepth', 'choPreDelay', 'choFeedback', 'choOut'], schemaOf(ref));
    group(g, 'Reverb'); rows(g, [ref], ['revType', 'revLevel', 'revTime', 'revHFDamp', 'revFeedback'], schemaOf(ref));
    group(g, 'Tempo'); rows(g, [ref], ['tempo'], schemaOf(ref));
    return g;
  }

  // ---------- performance parts ----------
  const PATCH_BANKS = [['0:1', 'USER'], ['0:2', 'CARD'], ['0:3', 'PR-A'], ['0:4', 'PR-B'], ['0:5', 'PR-C'], ['0:6', 'PR-D (GM)']];
  function bankName(key) { const b = PATCH_BANKS.find(x => x[0] === key); return b ? b[1].split(' ')[0] : null; }
  function patchNameFor(ref) {
    const g = get(ref, PP.patchGroup), id = get(ref, PP.patchGroupId), n = get(ref, PP.patchNum);
    if (ref.idx === 9) return '';
    const bank = g === 0 ? bankName(`0:${id}`) : null;
    if (bank === 'USER' && S.lib) {
      const it = S.lib.items.find(i => i.kind === 'patch' && i.addr[0] === 0x11 && i.addr[1] === n);
      if (it) return it.name.trim() + ' (file)';
      return '';
    }
    if (bank && D.PATCHES[bank]) return D.PATCHES[bank][n] || '';
    return '';
  }
  function renderParts() {
    const wrap = h('div', { class: 'parts-wrap' });
    const t = h('table', { class: 'parts' });
    const heads = ['Part', 'On', 'Ch', 'Bank', 'Number', 'Patch', '', 'Level', 'Pan', 'Coarse', 'Fine', 'Output', 'Out lvl', 'Chorus', 'Reverb', 'Key low', 'Key high', 'Voices', 'Rx PC', 'Rx vol', 'Rx hold'];
    t.append(h('thead', {}, h('tr', {}, ...heads.map(x => x ? h('th', { scope: 'col', text: x }) : h('th', { scope: 'col' }, h('span', { class: 'vh', text: 'Edit patch' }))))));
    const tb = h('tbody');
    const cref = { kind: 'perf', block: 'common' };
    for (let i = 0; i < 16; i++) {
      const ref = { kind: 'perf', block: 'part', idx: i };
      const tr = h('tr');
      binds.push({ update() { tr.classList.toggle('muted', get(ref, PP.rxSw) === 0); } });
      const num = (p, add, w) => {
        const inp = h('input', { type: 'number', min: p.min + add, max: p.max + add, 'aria-label': `${p.name} part ${i + 1}`, title: p.name, style: w ? `width:${w}px` : null });
        inp.addEventListener('change', () => { begin('perf'); setParam(ref, p, (parseInt(inp.value, 10) || 0) - add); commit('perf'); });
        binds.push({ update() { if (document.activeElement !== inp) inp.value = get(ref, p) + add; } });
        return inp;
      };
      const bank = h('select', { 'aria-label': `Bank part ${i + 1}` });
      const opts = PATCH_BANKS.slice();
      for (const n of S.settings.boards.filter(Boolean)) opts.push([`2:${n}`, `EXP ${pad(n, 2)} ${BOARDS[n]}`]);
      for (const [v, tx] of opts) bank.append(h('option', { value: v, text: tx }));
      bank.addEventListener('change', () => { const [g, id] = bank.value.split(':').map(Number); begin('perf'); setParam(ref, PP.patchGroup, g, { noHistory: true }); setParam(ref, PP.patchGroupId, id, { noHistory: true }); if (g === 0 && get(ref, PP.patchNum) > 127) setParam(ref, PP.patchNum, 0, { noHistory: true }); commit('perf'); render(); });
      binds.push({ update() { const k = `${get(ref, PP.patchGroup)}:${get(ref, PP.patchGroupId)}`; if (![...bank.options].some(o => o.value === k)) bank.append(h('option', { value: k, text: `group ${k}` })); bank.value = k; } });
      const pname = h('span', { class: 'pname' });
      binds.push({ update() { pname.textContent = patchNameFor(ref); } });
      const notes = []; for (let n = 0; n < 128; n++) notes.push([n, C.noteName(n)]);
      const noteSel = (p) => { const s = selectCtl(ref, p, notes, { label: `${p.name} part ${i + 1}` }); return s; };
      const edit = i === 9 ? h('span', { class: 'note', text: 'rhythm' }) :
        h('button', { class: 'btn small', text: 'Edit patch', title: `Read part ${i + 1}'s patch from the JV and edit it`, onclick: () => editPartPatch(i), disabled: !(M.out && M.inp) });
      tr.append(
        h('th', { scope: 'row', text: String(i + 1) + (i === 9 ? ' R' : '') }),
        h('td', {}, checkCtl(ref, PP.rxSw, `Part ${i + 1} on`)),
        h('td', {}, selectCtl(ref, PP.channel, Array.from({ length: 16 }, (_, c) => [c, String(c + 1)]), { label: `Channel part ${i + 1}` })),
        h('td', {}, bank),
        h('td', {}, num(PP.patchNum, 1, 64)),
        h('td', {}, pname),
        h('td', {}, edit),
        h('td', {}, num(PP.level, 0)),
        h('td', {}, num(PP.pan, -64)),
        h('td', {}, num(PP.coarse, -48)),
        h('td', {}, num(PP.fine, -50)),
        h('td', {}, selectCtl(ref, PP.out, null, { label: `Output part ${i + 1}` })),
        h('td', {}, num(PP.outLevel, 0)),
        h('td', {}, num(PP.chorus, 0)),
        h('td', {}, num(PP.reverb, 0)),
        h('td', {}, noteSel(PP.keyLo)),
        h('td', {}, noteSel(PP.keyHi)),
        h('td', {}, reserveInput(cref, i)),
        h('td', {}, checkCtl(ref, PP.rxPC, `Receive program change part ${i + 1}`)),
        h('td', {}, checkCtl(ref, PP.rxVolume, `Receive volume part ${i + 1}`)),
        h('td', {}, checkCtl(ref, PP.rxHold, `Receive hold part ${i + 1}`)));
      tb.append(tr);
    }
    t.append(tb);
    wrap.append(t);
    const total = h('p', { class: 'ptotal' });
    binds.push({ update() { let s = 0; for (let k = 0; k < 16; k++) s += S.perf.common[0x30 + k]; total.textContent = `Voice reserve: ${s} of 64 voices reserved.` + (s > 64 ? ' Too many — lower a part.' : ''); total.style.color = s > 64 ? 'var(--red)' : ''; } });
    const w = palette(true);
    const body = group(w, 'Parts');
    body.className = 'parts-body';
    w._count.textContent = '16';
    body.append(total, wrap);
    return w;
  }
  function reserveInput(cref, i) {
    const p = PF['reserve' + (i + 1)];
    const inp = h('input', { type: 'number', min: 0, max: 64, 'aria-label': `Voice reserve part ${i + 1}`, title: 'Voices kept free for this part. All parts together: at most 64.' });
    inp.addEventListener('change', () => { begin('perf'); setParam(cref, p, parseInt(inp.value, 10) || 0); commit('perf'); });
    binds.push({ update() { if (document.activeElement !== inp) inp.value = get(cref, p); } });
    return inp;
  }
  function renderPerfSection(sec) {
    const cref = { kind: 'perf', block: 'common' };
    if (sec === 'parts') return renderParts();
    if (sec === 'effects') return effectsSection(cref);
    const g = palette(true);
    group(g, 'Performance'); rows(g, [cref], ['keyRangeSw', 'tempo'], C.SCHEMA.perfCommon);
    group(g, 'Voice reserve');
    for (let i = 1; i <= 16; i++) row(g, 'Part ' + i, [cref], PF['reserve' + i]);
    return g;
  }

  // ---------- main render ----------
  function render() {
    binds = []; unitNo = 0;
    const ed = $('editor');
    const kind = S.mode;
    const secs = kind === 'patch' ? PATCH_SECTIONS : PERF_SECTIONS;
    const nav = h('div', { class: 'sections seg', role: 'tablist', 'aria-label': 'Sections' }, h('span', { class: 'lbl', 'aria-hidden': 'true', text: 'Section' }));
    for (const [id, label] of secs) {
      nav.append(h('button', { class: 'sw', role: 'tab', 'aria-selected': String(S.section[kind] === id), tabindex: S.section[kind] === id ? '0' : '-1', id: 'tab-' + id, 'aria-controls': 'panel', onclick: () => { S.section[kind] = id; render(); $('tab-' + id).focus(); } }, h('i', { class: 'led' }), label));
    }
    nav.addEventListener('keydown', (e) => {
      if (e.key !== 'ArrowRight' && e.key !== 'ArrowLeft') return;
      const ids = secs.map(s => s[0]); let i = ids.indexOf(S.section[kind]);
      i = (i + (e.key === 'ArrowRight' ? 1 : ids.length - 1)) % ids.length;
      S.section[kind] = ids[i]; render(); $('tab-' + ids[i]).focus();
    });
    const tgt = h('p', { class: 'target' });
    if (kind === 'patch') {
      tgt.append('Changes go to: ', h('b', { text: S.patchTarget.label }), liveOK() ? ' (live)' : ' (not sent — Live is off or no MIDI port)', ' · ', S.source.patch);
      if (S.patchTarget.part !== null) tgt.append(' ', h('button', { class: 'btn small', text: 'Edit the temporary patch instead', onclick: backToTempPatch }));
    } else {
      tgt.append('Changes go to: ', h('b', { text: S.perfTarget.label }), liveOK() ? ' (live)' : ' (not sent — Live is off or no MIDI port)', ' · ', S.source.perf);
    }
    const panel = h('div', { id: 'panel', role: 'tabpanel', 'aria-labelledby': 'tab-' + S.section[kind] });
    panel.append(kind === 'patch' ? renderPatchSection(S.section.patch) : renderPerfSection(S.section.perf));
    $('sectionBar').replaceChildren(nav);
    const st = shell('Status', 'm-status');
    st.inner.append(tgt);
    ed.replaceChildren(st.mod, panel);
    refresh();
    renumber();
    updateButtons();
  }

  function updateHeader() {
    const kind = S.mode, d = data(kind);
    const name = C.getName(d.common);
    const inp = $('nameInput');
    if (document.activeElement !== inp) inp.value = name.replace(/\s+$/, '');
    // short, JV-style top line so it fits the display
    $('lcdWhere').textContent = kind === 'patch'
      ? (S.patchTarget.part === null ? 'TEMP PATCH' : `PART ${S.patchTarget.part + 1} PATCH`)
      : 'TEMP PERFORM';
    $('lcdWhere').title = kind === 'patch' ? S.patchTarget.label : S.perfTarget.label;
    $('lcdDirty').textContent = S.dirty[kind] ? 'EDITED' : '';
    const unsaved = S.dirty.patch || S.dirty.perf || !!(S.lib && S.lib.items.some(i => i.modified));
    $('ledSave').classList.toggle('on', unsaved);
    renderToneLeds();
    renderStats();
    keep();
  }
  // status tiles at the top right, like the counters of a rack dashboard
  function renderStats() {
    const box = $('stats'); if (!box) return;
    const tile = (label, value, cls, title) => h('div', { class: 'stat' + (cls ? ' ' + cls : ''), title }, h('span', { class: 'stat-l', text: label }), h('span', { class: 'stat-v', text: value }));
    let tiles;
    if (S.mode === 'patch') {
      const on = S.patch.tones.filter(t => C.readParam(t, PT.on)).length;
      const efx = C.readParam(S.patch.common, PC.efxType);
      tiles = [tile('Tones', `${on}/4`, on ? 'teal' : 'red', 'Tones switched on'),
        tile('EFX', pad(efx + 1, 2), 'white', C.EFX_TYPES[efx][0]),
        tile('Level', pad(C.readParam(S.patch.common, PC.level), 3), 'orange', 'Patch level'),
        tile('Unit', String(unit()), 'blue', 'Unit number (device ID)')];
    } else {
      const on = S.perf.parts.filter(p => C.readParam(p, PP.rxSw)).length;
      let res = 0; for (let k = 0; k < 16; k++) res += S.perf.common[0x30 + k];
      const efx = C.readParam(S.perf.common, PF.efxType);
      tiles = [tile('Parts', pad(on, 2), on ? 'teal' : 'red', 'Parts that receive MIDI'),
        tile('EFX', pad(efx + 1, 2), 'white', C.EFX_TYPES[efx][0]),
        tile('Voices', pad(res, 2), res > 64 ? 'red' : 'orange', 'Voices reserved (of 64)'),
        tile('Unit', String(unit()), 'blue', 'Unit number (device ID)')];
    }
    box.replaceChildren(...tiles);
  }
  // tone switches under the LCD, like the JV's TONE SWITCH buttons
  function renderToneLeds() {
    const box = $('toneLeds');
    if (S.mode !== 'patch') {
      let on = 0; for (const p of S.perf.parts) if (C.readParam(p, PP.rxSw)) on++;
      box.dataset.mode = 'perf';
      box.replaceChildren(h('span', { class: 'tsel hint', text: `${on} of 16 parts receive MIDI` }));
      return;
    }
    if (box.dataset.mode !== 'patch' || box.children.length !== 4) {
      box.dataset.mode = 'patch';
      box.replaceChildren(...[0, 1, 2, 3].map(i => h('button', { type: 'button', class: 'tsel', title: `Switch tone ${i + 1} on or off`, onclick: () => {
        const ref = { kind: 'patch', block: 'tone', idx: i };
        begin('patch'); setParam(ref, PT.on, get(ref, PT.on) ? 0 : 1); commit('patch');
      } }, h('i', { class: 'led' }), i === 0 ? 'Tone 1' : String(i + 1))));
    }
    [...box.children].forEach((b, i) => b.setAttribute('aria-pressed', String(C.readParam(S.patch.tones[i], PT.on) === 1)));
  }
  function updateUndo() {
    $('undoBtn').disabled = !S.hist[S.mode].undo.length;
    $('redoBtn').disabled = !S.hist[S.mode].redo.length;
  }
  function updateButtons() {
    const out = !!M.out, both = !!(M.out && M.inp);
    $('sendBtn').disabled = !out; $('writeBtn').disabled = !out;
    $('getBtn').disabled = !both; $('getUserBtn').disabled = !both;
    $('getBtn').title = both ? 'Read the sound the JV-1080 is playing now' : 'Choose both MIDI ports to read from the JV';
    updateUndo();
  }
  function setMode(kind, quiet) {
    if (S.mode === kind) return;
    commit(S.mode);
    S.mode = kind;
    setting({ performance: kind === 'perf' });
    $('modePatch').setAttribute('aria-pressed', String(kind === 'patch'));
    $('modePerf').setAttribute('aria-pressed', String(kind === 'perf'));
    if (!quiet) renderLibrary();
    render(); updateHeader();
  }

  function renderLibrary() {
    const lib = $('library'); keep();
    if (!S.lib) { lib.hidden = true; lib.replaceChildren(); renumber(); return; }
    lib.hidden = false;
    const list = (kind, title) => {
      const items = S.lib.items.map((it, i) => [it, i]).filter(([it]) => it.kind === kind);
      if (!items.length) return [];
      const ul = h('ul');
      for (const [it, i] of items) {
        ul.append(h('li', {}, h('button', { 'aria-current': String(S.libSel[kind] === i && S.mode === kind), onclick: () => openLibItem(i), title: `${it.where} ${it.name.trim()}` },
          h('span', { class: 'slot', text: it.where.replace('Temporary ', 'Temp ').replace('Performance part ', 'Part ') }), h('span', { class: 'pn', text: it.name.trim() || '(no name)' }), it.modified ? h('span', { class: 'chg', text: '●', 'aria-label': 'changed' }) : null)));
      }
      return [h('h2', { class: 'mod-h' }, h('i', { class: 'led on' }), h('span', { text: title }), h('span', { class: 'mod-count', text: String(items.length).padStart(2, '0') })), ul];
    };
    const errs = S.lib.errors && S.lib.errors.length ? h('details', {}, h('summary', { text: `${S.lib.errors.length} item(s) skipped` }), h('ul', { class: 'problems' }, ...S.lib.errors.slice(0, 30).map(e => h('li', { text: e })))) : null;
    const sh = shell('File list');
    lib.replaceChildren(...sh.mod.childNodes);
    sh.inner.append(
      h('div', { class: 'file', text: S.lib.fileName }),
      ...list('patch', 'Patches'), ...list('perf', 'Performances'), errs || '',
      h('div', { class: 'libactions' },
        h('button', { class: 'btn small', text: 'Add current', title: 'Add what is in the editor to this file list', onclick: addToLibrary }),
        h('button', { class: 'btn small', text: 'Remove', title: 'Remove the selected entry from the file list', onclick: removeFromLibrary, disabled: S.libSel[S.mode] < 0 }),
        h('button', { class: 'btn small', text: 'Close list', title: 'Close the file list (save it first to keep changes)', onclick: () => {
          const close = () => { S.lib = null; S.libSel = { patch: -1, perf: -1 }; renderLibrary(); };
          if (!S.lib.items.some(i => i.modified)) { close(); return; }
          dialog('Close the file list?', [h('p', { text: 'It has changes that are not saved to a file.' })], [{ text: 'Cancel' }, { text: 'Close list', cls: 'warn', action: close }]);
        } })));
    renumber();
  }

  // ---------- keyboard ----------
  let octave = 4;
  function buildKeys() {
    const kbd = $('kbd'); kbd.replaceChildren();
    const start = octave * 12; // octave 4 → MIDI 48 = C3; two octaves C3–C5
    const whites = [], blacks = [];
    for (let n = start; n < start + 25; n++) { const pc = n % 12; ([1, 3, 6, 8, 10].includes(pc) ? blacks : whites).push(n); }
    const wW = 100 / whites.length;
    whites.forEach(n => {
      const k = h('div', { class: 'w' + (n % 12 === 0 ? ' c' : ''), 'data-n': n, title: C.noteName(n) });
      if (n % 12 === 0) k.append(h('span', { text: C.noteName(n) }));
      kbd.append(k);
    });
    blacks.forEach(n => {
      const wi = whites.findIndex(w => w > n);
      kbd.append(h('div', { class: 'b', 'data-n': n, title: C.noteName(n), style: `left:calc(${wi * wW}% - ${wW * 0.3}%);width:${wW * 0.6}%` }));
    });
  }
  function setupKeys() {
    const kbd = $('kbd');
    let downKey = null, pointerDown = false;
    const press = (el) => { el = el && el.closest('[data-n]'); if (!el || el === downKey) return; release(); downKey = el; el.classList.add('down'); noteOn(+el.dataset.n); };
    const release = () => { if (downKey) { downKey.classList.remove('down'); noteOff(+downKey.dataset.n); downKey = null; } };
    kbd.addEventListener('pointerdown', (e) => { pointerDown = true; kbd.setPointerCapture(e.pointerId); press(document.elementFromPoint(e.clientX, e.clientY)); });
    kbd.addEventListener('pointermove', (e) => { if (pointerDown) press(document.elementFromPoint(e.clientX, e.clientY)); });
    const up = () => { pointerDown = false; release(); };
    kbd.addEventListener('pointerup', up); kbd.addEventListener('pointercancel', up);
    $('octDown').onclick = () => { octave = Math.max(1, octave - 1); buildKeys(); };
    $('octUp').onclick = () => { octave = Math.min(8, octave + 1); buildKeys(); };
    $('panic').onclick = panic;
    const ch = $('kbdCh');
    for (let c = 0; c < 16; c++) ch.append(h('option', { value: c, text: String(c + 1) }));
    ch.value = store.get('channel', 0);
    ch.onchange = () => store.set('channel', +ch.value);
    $('kbdVel').oninput = () => { $('kbdVelOut').value = $('kbdVel').value; };
    buildKeys();
  }

  // ---------- the window closed and opened again ----------
  // The page starts anew each time. The plug-in keeps this part in memory; the sound itself is in the project.
  let keepTimer = null;
  function keep() {
    clearTimeout(keepTimer);
    keepTimer = setTimeout(() => H.send('session', { session: JSON.stringify({
      mode: S.mode, section: S.section, source: S.source, dirty: S.dirty, libSel: S.libSel,
      lib: S.lib && { fileName: S.lib.fileName, errors: S.lib.errors, items: S.lib.items.map(i => Object.assign({}, i, { data: blocksOf(i.kind, i.data).map(b => C.hex(b.bytes)) })) },
    }) }), 400);
  }
  function restore() {
    for (const b of LAYOUT) bytesOf(b).set(mirror.subarray(b.start, b.start + b.size));
    S.mode = H.start.settings.performance ? 'perf' : 'patch';
    if (!H.start.session) { S.source.patch = H.start.isNew ? 'New patch' : 'From the project'; S.source.perf = H.start.isNew ? 'New performance' : 'From the project'; return; }
    const s = JSON.parse(H.start.session);
    Object.assign(S, { mode: s.mode, section: s.section, source: s.source, dirty: s.dirty, libSel: s.libSel });
    if (s.lib) S.lib = Object.assign(s.lib, { items: s.lib.items.map(i => { const b = i.data.map(C.unhex); return Object.assign(i, { data: i.kind === 'patch' ? { common: b[0], tones: b.slice(1) } : { common: b[0], parts: b.slice(1) } }); }) });
  }

  // read-only view for automated tests (no effect on the editor)
  const arr = (u) => Array.from(u);
  window.__jvEditorTest = Object.freeze({
    patch: () => ({ common: arr(S.patch.common), tones: S.patch.tones.map(arr) }),
    perf: () => ({ common: arr(S.perf.common), parts: S.perf.parts.map(arr) }),
    idle: () => !M.busy,
    target: () => ({ patch: C.hex(S.patchTarget.addr), perf: C.hex(S.perfTarget.addr) }),
    dirty: () => ({ patch: S.dirty.patch, perf: S.dirty.perf }),
    history: () => ({ patch: S.hist.patch.undo.length, perf: S.hist.perf.undo.length }),
    lib: () => S.lib ? S.lib.items.map(i => ({ kind: i.kind, where: i.where, name: i.name, modified: i.modified })) : null,
  });

  // ---------- wiring ----------
  function init() {
    restore();
    $('unit').onchange = () => { $('unit').value = unit(); store.set('unit', unit()); setting({ unit: unit() }); updateHeader(); };
    $('live').onchange = () => { setting({ live: $('live').checked }); render(); };
    $('onOpen').onchange = () => setting({ sendOnOpen: $('onOpen').checked });
    $('modePatch').setAttribute('aria-pressed', String(S.mode === 'patch'));
    $('modePerf').setAttribute('aria-pressed', String(S.mode === 'perf'));
    $('midiOut').onchange = choosePorts;
    $('midiIn').onchange = choosePorts;
    $('modePatch').onclick = () => setMode('patch');
    $('modePerf').onclick = () => setMode('perf');
    $('nameInput').addEventListener('focus', () => begin(S.mode));
    $('nameInput').addEventListener('input', (e) => setName(S.mode, e.target.value));
    $('nameInput').addEventListener('change', () => commit(S.mode));
    $('sendBtn').onclick = sendAll;
    $('getBtn').onclick = getCurrent;
    $('getUserBtn').onclick = getUserDialog;
    $('writeBtn').onclick = writeDialog;
    $('newBtn').onclick = () => {
      if (S.mode === 'patch') loadInto('patch', C.initPatch(), 'New patch', { send: true });
      else loadInto('perf', C.initPerformance(), 'New performance', { send: true });
      unlinkLibrary(S.mode);
      toast('Started a new ' + (S.mode === 'patch' ? 'patch' : 'performance') + '. Undo brings the previous one back.');
    };
    $('openBtn').onclick = () => $('fileInput').click();
    $('fileInput').onchange = (e) => { const f = e.target.files[0]; e.target.value = ''; if (f) openFile(f); };
    $('saveBtn').onclick = saveDialog;
    $('undoBtn').onclick = () => undo(S.mode, false);
    $('redoBtn').onclick = () => undo(S.mode, true);
    $('helpBtn').onclick = helpDialog;
    document.addEventListener('keydown', (e) => {
      if (e.key === 'F1') { e.preventDefault(); helpDialog(); return; }
      const t = e.target;
      if ((e.metaKey || e.ctrlKey) && e.key.toLowerCase() === 'z' && !(t.tagName === 'INPUT' && (t.type === 'text' || !t.type || t.type === 'number'))) {
        e.preventDefault(); undo(S.mode, e.shiftKey);
      }
    });
    document.addEventListener('dragover', (e) => e.preventDefault());
    document.addEventListener('drop', (e) => { e.preventDefault(); const f = e.dataTransfer.files[0]; if (f) openFile(f); });
    setupKeys();
    midiInit();
    render();
    renderLibrary();
    H.send('ready');
  }
  init();
})();
