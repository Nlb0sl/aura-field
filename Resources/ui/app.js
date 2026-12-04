(function () {
  'use strict';

  const canvas = document.getElementById('fluid-canvas');
  const fluid = new window.AuraFluidEngine(canvas);

  window.addEventListener('resize', () => fluid.resize());

  const els = {
    vortexLayer: document.getElementById('vortex-layer'),
    chordName: document.getElementById('chord-name'),
    chordSource: document.getElementById('chord-source'),
    spotsCount: document.getElementById('spots-count'),
    pocketBadge: document.getElementById('pocket-badge'),
    autoTargetBtn: document.getElementById('auto-target-btn'),
    textureHint: document.getElementById('texture-hint'),
    genreSelect: document.getElementById('genre-select'),
    scanBtn: document.getElementById('scan-btn'),
    scanWrap: document.getElementById('scan-progress-wrap'),
    scanBar: document.getElementById('scan-progress-bar'),
    vstList: document.getElementById('vst-list'),
    hostedName: document.getElementById('hosted-name'),
    autoFillToggle: document.getElementById('autofill-toggle'),
    autoFillLabel: document.getElementById('autofill-label'),
    openEditorBtn: document.getElementById('open-editor-btn'),
    mixSlider: document.getElementById('mix-slider'),
    mixVal: document.getElementById('mix-val'),
    duckingSlider: document.getElementById('ducking-slider'),
    duckingVal: document.getElementById('ducking-val'),
    sensSlider: document.getElementById('sens-slider'),
    sensVal: document.getElementById('sens-val'),
    demoBadge: document.getElementById('demo-badge')
  };

  let isJuceMode = false;
  let nativeFns = {};
  let demoLoadedSynth = '';
  let demoAutoFill = false;
  let demoTargetZone = 0; // 0 = Auto, 1..4 = zone + 1
  let lastVortexSig = '';

  const DEMO_CHORDS = ['Cm7', 'Abmaj7', 'Fm9', 'G7sus4'];
  const DEMO_SYNTHS = [
    { id: 'demo-vital', name: 'Vital', manufacturer: 'Matt Tytel', format: 'VST3', tags: ['Synth', 'Pad', 'Bass'] },
    { id: 'demo-diva', name: 'Diva', manufacturer: 'u-he', format: 'VST3', tags: ['Synth', 'Pad', 'Keys'] },
    { id: 'demo-pigments', name: 'Pigments', manufacturer: 'Arturia', format: 'AU', tags: ['Atmosphere', 'Pad', 'Arp'] },
    { id: 'demo-serum', name: 'Serum', manufacturer: 'Xfer Records', format: 'VST3', tags: ['Synth', 'Bass', 'Lead'] }
  ];

  async function initJuceBridge() {
    if (!window.__JUCE__ || !window.__JUCE__.backend) {
      els.demoBadge.classList.add('visible');
      return;
    }

    try {
      const juce = await import('./juce/index.js');
      nativeFns = {
        uiReady: juce.getNativeFunction('uiReady'),
        scanPlugins: juce.getNativeFunction('scanPlugins'),
        loadPlugin: juce.getNativeFunction('loadPlugin'),
        unloadPlugin: juce.getNativeFunction('unloadPlugin'),
        openPluginEditor: juce.getNativeFunction('openPluginEditor'),
        setParam: juce.getNativeFunction('setParam')
      };
      isJuceMode = true;

      window.__JUCE__.backend.addEventListener('auraFrame', (payload) => {
        applyFrame(payload);
      });

      const initialState = await nativeFns.uiReady();
      if (initialState) applyFrame(initialState);
    } catch (err) {
      console.warn('JUCE bridge unavailable, running standalone demo mode:', err);
      els.demoBadge.classList.add('visible');
    }
  }

  function renderVortexNodes(pockets) {
    const sig = pockets.map((p) => `${p.zone}:${p.isPrimary ? 1 : 0}`).join('|');
    if (sig !== lastVortexSig) {
      lastVortexSig = sig;
      els.vortexLayer.innerHTML = pockets.map((p) => `
        <div class="vortex-node ${p.isPrimary ? 'primary' : ''}" data-zone="${p.zone}" title="Click to target ${escapeHtml(p.zoneName)}">
          <div class="vortex-orbit outer"></div>
          <div class="vortex-orbit inner"></div>
          <div class="vortex-core"></div>
          <div class="vortex-chip">
            <span class="vortex-chip-role">${p.isPrimary ? 'TARGET' : 'SPOT'}</span>
            <span class="vortex-chip-name">${escapeHtml(p.zoneName)}</span>
            <span class="vortex-chip-gap" data-gap-zone="${p.zone}">0%</span>
          </div>
        </div>
      `).join('');
    }

    pockets.forEach((p) => {
      const node = els.vortexLayer.querySelector(`.vortex-node[data-zone="${p.zone}"]`);
      if (!node) return;
      node.style.left = `${(p.x * 100).toFixed(2)}%`;
      node.style.top = `${(p.y * 100).toFixed(2)}%`;
      const gapEl = node.querySelector(`[data-gap-zone="${p.zone}"]`);
      if (gapEl) gapEl.textContent = `${Math.round((p.deficit || 0) * 100)}%`;
    });
  }

  function applyFrame(frame) {
    fluid.updateAudioState(frame);

    const pockets = Array.isArray(frame.missingPockets) && frame.missingPockets.length
      ? frame.missingPockets
      : (frame.missingPocket ? [{ ...frame.missingPocket, isPrimary: true }] : []);

    renderVortexNodes(pockets);
    els.spotsCount.textContent = String(pockets.length);

    if (frame.missingPocket) {
      const p = frame.missingPocket;
      els.pocketBadge.textContent = `${p.zoneName} · ${Math.round((p.deficit || 0) * 100)}%`;
    }

    const activePrimaryZone = frame.missingPocket ? frame.missingPocket.zone : -1;
    const deficits = Array.isArray(frame.bandDeficit) ? frame.bandDeficit : [0, 0, 0, 0];

    document.querySelectorAll('.zone-row').forEach((row) => {
      const z = Number(row.dataset.zone);
      const isDeficient = pockets.some((p) => p.zone === z);
      row.classList.toggle('deficient', isDeficient);
      row.classList.toggle('primary', z === activePrimaryZone);
      const gapNode = document.getElementById(`gap-${z}`);
      if (gapNode) {
        const pct = Math.round((deficits[z] || 0) * 100);
        gapNode.textContent = pct >= 20 ? `-${pct}%` : '';
      }
    });

    if (Array.isArray(frame.bandEnergy)) {
      frame.bandEnergy.forEach((val, idx) => {
        const bar = document.getElementById(`bar-${idx}`);
        if (bar) bar.style.width = `${Math.min(100, Math.max(4, val * 100)).toFixed(1)}%`;
      });
    }

    if (frame.chord) {
      els.chordName.textContent = frame.chord.name || '---';
      els.chordSource.textContent = frame.chord.midiSidechain ? 'MIDI SC' : 'AUDIO';
    }

    els.textureHint.textContent = frame.needsSustain ? 'SUSTAIN' : 'TRANSIENT';

    if (frame.params) {
      if (document.activeElement !== els.genreSelect) els.genreSelect.value = String(frame.params.genre ?? 0);
      setAutoFillUi(Boolean(frame.params.autoFill));
      const isAutoTarget = (frame.params.targetZone ?? 0) === 0;
      els.autoTargetBtn.classList.toggle('active', isAutoTarget);
      els.autoTargetBtn.textContent = isAutoTarget ? 'AUTO' : 'PINNED';

      if (document.activeElement !== els.mixSlider) {
        els.mixSlider.value = frame.params.mix ?? 0.38;
        els.mixVal.textContent = `${Math.round(els.mixSlider.value * 100)}%`;
      }
      if (document.activeElement !== els.duckingSlider) {
        els.duckingSlider.value = frame.params.ducking ?? 0.65;
        els.duckingVal.textContent = `${Math.round(els.duckingSlider.value * 100)}%`;
      }
      if (document.activeElement !== els.sensSlider) {
        els.sensSlider.value = frame.params.sensitivity ?? 1.0;
        els.sensVal.textContent = `${Number(els.sensSlider.value).toFixed(1)}x`;
      }
    }

    if (frame.host) {
      const scanning = Boolean(frame.host.scanning);
      els.scanWrap.classList.toggle('hidden', !scanning);
      els.scanBar.style.width = `${Math.round((frame.host.scanProgress || 0) * 100)}%`;
      els.scanBtn.disabled = scanning;
      els.scanBtn.textContent = scanning ? 'Scanning...' : 'Scan VST3 / AU';

      els.hostedName.textContent = frame.host.loaded ? frame.host.loadedName : 'Standby';
      els.openEditorBtn.disabled = !frame.host.loaded;

      renderRecommendations(frame.host.recommendations || [], frame.host.loadedName || '');
    }
  }

  function renderRecommendations(items, loadedName) {
    if (!items.length) {
      els.vstList.innerHTML = '<div class="vst-empty">Click "Scan VST3 / AU" to index installed instruments.</div>';
      return;
    }

    const html = items.map((item) => {
      const active = loadedName && item.name === loadedName ? 'active' : '';
      const tagLine = (item.tags || []).slice(0, 3).join(' · ');
      return `
        <button class="vst-item ${active}" data-id="${escapeHtml(item.id)}" data-name="${escapeHtml(item.name)}" type="button">
          <div class="vst-item-top">
            <span class="vst-name">${escapeHtml(item.name)}</span>
            <span class="vst-fmt">${escapeHtml(item.format)}</span>
          </div>
          <span class="vst-tags">${escapeHtml(tagLine)}</span>
        </button>
      `;
    }).join('');

    if (els.vstList.dataset.lastHtml !== html) {
      els.vstList.innerHTML = html;
      els.vstList.dataset.lastHtml = html;
    }
  }

  function setAutoFillUi(on) {
    els.autoFillToggle.setAttribute('aria-pressed', on ? 'true' : 'false');
    els.autoFillLabel.textContent = on ? 'AUTO-FILL ON' : 'AUTO-FILL OFF';
  }

  function sendParam(id, val) {
    if (isJuceMode && nativeFns.setParam) {
      nativeFns.setParam(id, val);
    }
  }

  function selectZone(zoneIdx) {
    const nextVal = zoneIdx + 1;
    if (isJuceMode) {
      sendParam('targetZone', demoTargetZone === nextVal ? 0 : nextVal);
    } else {
      demoTargetZone = demoTargetZone === nextVal ? 0 : nextVal;
    }
  }

  els.vortexLayer.addEventListener('click', (e) => {
    const node = e.target.closest('.vortex-node');
    if (node) selectZone(Number(node.dataset.zone));
  });

  document.querySelectorAll('.zone-row').forEach((row) => {
    row.addEventListener('click', () => selectZone(Number(row.dataset.zone)));
  });

  els.autoTargetBtn.addEventListener('click', () => {
    if (isJuceMode) sendParam('targetZone', 0);
    else demoTargetZone = 0;
  });

  els.vstList.addEventListener('click', async (e) => {
    const card = e.target.closest('.vst-item');
    if (!card) return;
    const id = card.dataset.id;
    const name = card.dataset.name;
    if (isJuceMode && nativeFns.loadPlugin) {
      els.hostedName.textContent = `Loading ${name}...`;
      await nativeFns.loadPlugin(id);
    } else {
      demoLoadedSynth = name;
      demoAutoFill = true;
    }
  });

  els.scanBtn.addEventListener('click', () => {
    if (isJuceMode && nativeFns.scanPlugins) nativeFns.scanPlugins();
  });

  els.openEditorBtn.addEventListener('click', () => {
    if (isJuceMode && nativeFns.openPluginEditor) nativeFns.openPluginEditor();
  });

  els.autoFillToggle.addEventListener('click', () => {
    const next = els.autoFillToggle.getAttribute('aria-pressed') !== 'true';
    setAutoFillUi(next);
    if (isJuceMode) sendParam('autoFill', next ? 1 : 0);
    else demoAutoFill = next;
  });

  els.genreSelect.addEventListener('change', () => sendParam('genre', Number(els.genreSelect.value)));

  els.mixSlider.addEventListener('input', () => {
    els.mixVal.textContent = `${Math.round(els.mixSlider.value * 100)}%`;
    sendParam('mix', Number(els.mixSlider.value));
  });

  els.duckingSlider.addEventListener('input', () => {
    els.duckingVal.textContent = `${Math.round(els.duckingSlider.value * 100)}%`;
    sendParam('ducking', Number(els.duckingSlider.value));
  });

  els.sensSlider.addEventListener('input', () => {
    els.sensVal.textContent = `${Number(els.sensSlider.value).toFixed(1)}x`;
    sendParam('sensitivity', Number(els.sensSlider.value));
  });

  function escapeHtml(str) {
    return String(str).replace(/[&<>"']/g, (ch) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[ch]));
  }

  // Standalone Demo Simulation featuring multiple simultaneous spots
  let t = 0;
  function tick() {
    t += 0.016;
    if (!isJuceMode) {
      const zoneMeta = [
        { zone: 0, zoneName: 'Sub Foundation', freqRange: '20 - 80 Hz', x: 0.21, y: 0.56 },
        { zone: 1, zoneName: 'Warmth & Body', freqRange: '150 - 500 Hz', x: 0.41, y: 0.46 },
        { zone: 2, zoneName: 'Presence & Lead', freqRange: '1k - 4k Hz', x: 0.62, y: 0.38 },
        { zone: 3, zoneName: 'Air & Shimmer', freqRange: '6k - 16k Hz', x: 0.80, y: 0.30 }
      ];

      const sub = 0.62 + Math.sin(t * 2.4) * 0.18;
      const warmth = 0.24 + Math.sin(t * 1.1) * 0.06;
      const presence = 0.58 + Math.cos(t * 1.9) * 0.14;
      const air = 0.32 + Math.sin(t * 0.9) * 0.08;

      const rawEnergies = [sub, warmth, presence, air];
      const targets = [0.76, 0.64, 0.64, 0.66];
      const deficits = rawEnergies.map((e, i) => Math.max(0, Math.min(1, (targets[i] - e) / targets[i])));

      // If Auto-Fill is active, reduce the targeted pocket deficit smoothly
      const autoIdx = deficits.indexOf(Math.max(...deficits));
      const targetIdx = demoTargetZone > 0 ? demoTargetZone - 1 : autoIdx;
      if (demoAutoFill) {
        rawEnergies[targetIdx] = Math.min(targets[targetIdx] * 0.88, rawEnergies[targetIdx] + 0.32);
        deficits[targetIdx] = Math.max(0.12, deficits[targetIdx] * 0.35);
      }

      const activeSpots = zoneMeta
        .map((m, i) => ({
          ...m,
          x: m.x + Math.sin(t * (0.4 + i * 0.1)) * 0.015,
          y: m.y + Math.cos(t * (0.35 + i * 0.1)) * 0.015,
          deficit: deficits[i],
          isPrimary: i === targetIdx
        }))
        .filter((s) => s.deficit >= 0.20 || s.isPrimary)
        .sort((a, b) => b.deficit - a.deficit);

      const primarySpot = activeSpots.find((s) => s.isPrimary) || activeSpots[0];
      const chordIdx = Math.floor(t / 3.4) % DEMO_CHORDS.length;

      applyFrame({
        rms: 0.40 + Math.sin(t * 2.8) * 0.14,
        needsSustain: true,
        bandEnergy: rawEnergies,
        bandDeficit: deficits,
        missingPocket: primarySpot,
        missingPockets: activeSpots,
        chord: { name: DEMO_CHORDS[chordIdx], midiSidechain: false },
        params: {
          genre: Number(els.genreSelect.value),
          autoFill: demoAutoFill,
          mix: Number(els.mixSlider.value),
          ducking: Number(els.duckingSlider.value),
          sensitivity: Number(els.sensSlider.value),
          targetZone: demoTargetZone
        },
        host: {
          scanning: false,
          scanProgress: 1,
          loaded: Boolean(demoLoadedSynth),
          loadedName: demoLoadedSynth,
          recommendations: DEMO_SYNTHS
        }
      });
    }

    fluid.step(0.016);
    requestAnimationFrame(tick);
  }

  initJuceBridge();
  requestAnimationFrame(tick);
})();
