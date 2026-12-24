// SPDX-License-Identifier: GPL-3.0-only
// The connection between this page and the plug-in around it, and the panel colour.
(function () {
  'use strict';
  const J = window.__JUCE__;
  const start = J.initialisationData.start[0];
  const waiting = new Map(), listeners = {};
  let next = 1;
  const send = (cmd, args) => J.backend.emitEvent('page', Object.assign({ cmd }, args || {}));
  window.JVHost = {
    start, send,
    // resolves with the plug-in's answer, or rejects with its error text
    call(cmd, args) {
      return new Promise((resolve, reject) => { const id = next++; waiting.set(id, { resolve, reject }); send(cmd, Object.assign({ id }, args || {})); });
    },
    on(type, fn) { listeners[type] = fn; },
  };
  J.backend.addEventListener('plugin', (e) => {
    if (e.type === 'reply') {
      const w = waiting.get(e.id); waiting.delete(e.id);
      if (w) { if (e.error) w.reject(new Error(e.error)); else w.resolve(e.result); }
    } else if (listeners[e.type]) listeners[e.type](e);
  });

  const root = document.documentElement, light = matchMedia('(prefers-color-scheme: light)');
  let theme = start.prefs.theme || 'dark';
  const names = { dark: 'Rack', light: 'Light', system: 'Auto' };
  function apply() {
    root.dataset.theme = theme;
    root.dataset.mode = theme === 'light' || (theme === 'system' && light.matches) ? 'light' : 'dark';
    for (const b of document.querySelectorAll('.sh-theme')) { b.querySelector('b').textContent = names[theme]; b.setAttribute('aria-label', `Panel colour: ${names[theme]}. Click to change.`); }
  }
  light.addEventListener('change', apply);
  document.addEventListener('DOMContentLoaded', apply);
  document.addEventListener('click', (e) => {
    if (e.target.closest('.sh-theme')) { theme = { dark: 'light', light: 'system', system: 'dark' }[theme]; send('prefs', { key: 'theme', value: theme }); apply(); }
    const a = e.target.closest('a[href^="https:"]');
    if (a) { e.preventDefault(); send('url', { url: a.href }); }   // in the browser, not in the plug-in window
  });
  apply();
})();
