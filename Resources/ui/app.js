(function () {
  'use strict';

  const canvas = document.getElementById('fluid-canvas');
  const fluid = new window.AuraFluidEngine(canvas);

  window.addEventListener('resize', () => fluid.resize());

  const els = {
    vortexMarker: document.getElementById('vortex-marker'),
    vortexTitle: document.getElementById('vortex-title'),
    vortexFreq: document.getElementById('vortex-freq'),
    chordName: document.getElementById('chord-name'),
    chordSource: document.getElementById('chord-source'),
    pocketBadge: document.getElementById('pocket-badge'),
    pocketDeficit: document.getElementById('pocket-deficit'),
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

  const DEMO_CHORDS = ['Cm7', 'Abmaj7', 'Fm9', 'G7'];
  const DEMO_SYNTHS = [
    { id: 'demo-vital', name: 'Vital', manufacturer: 'Matt Tytel', format: 'VST3', tags: ['Synth', 'Pad', 'Bass'] },
    { id: 'demo-diva', name: 'Diva', manufacturer: 'u-he', format: 'VST3', tags: ['Synth', 'Pad', 'Keys'] },
    { id: 'demo-serum', name: 'Serum', manufacturer: 'Xfer Records', format: 'VST3', tags: ['Synth', 'Bass', 'Lead'] },
    { id: 'demo-pigments', name: 'Pigments', manufacturer: 'Arturia', format: 'AU', tags: ['Synth', 'Atmosphere', 'Pad'] }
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

  function applyFrame(frame) {
    fluid.updateAudioState(frame);

    if (frame.missingPocket) {
      const p = frame.missingPocket;
      els.vortexMarker.style.left = `${(p.x * 100).toFixed(1)}%`;
      els.vortexMarker.style.top = `${(p.y * 100).toFixed(1)}%`;
      els.vortexTitle.textContent = p.zoneName;
      els.vortexFreq.textContent = p.freqRange;
      els.pocketBadge.textContent = p.zoneName;
      els.pocketDeficit.textContent = `${Math.round((p.deficit || 0) * 100)}% GAP`;

      document.querySelectorAll('.zone-meter').forEach((node) => {
        const z = Number(node.dataset.zone);
        node.classList.toggle('missing', z === p.zone);
      });
    }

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

    els.textureHint.textContent = frame.needsSustain ? 'SUSTAIN NEEDED' : 'TRANSIENT NEEDED';

    if (frame.params) {
      if (document.activeElement !== els.genreSelect) els.genreSelect.value = String(frame.params.genre ?? 0);
      setAutoFillUi(Boolean(frame.params.autoFill));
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

      els.hostedName.textContent = frame.host.loaded ? frame.host.loadedName : 'No Synth Loaded';
      els.openEditorBtn.disabled = !frame.host.loaded;

      renderRecommendations(frame.host.recommendations || [], frame.host.loadedName || '');
    }
  }

  function renderRecommendations(items, loadedName) {
    if (!items.length) {
      els.vstList.innerHTML = '<div class="vst-empty">Click "Scan VST3 / AU" to discover your installed synths.</div>';
      return;
    }

    const html = items.map((item) => {
      const active = loadedName && item.name === loadedName ? 'active' : '';
      const tagLine = (item.tags || []).slice(0, 3).join(' · ');
      return `
        <button class="vst-card ${active}" data-id="${escapeHtml(item.id)}" data-name="${escapeHtml(item.name)}">
          <span class="vst-name">${escapeHtml(item.name)}</span>
          <span class="vst-sub">${escapeHtml(item.format)} · ${escapeHtml(tagLine)}</span>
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

  // Event wiring
  els.vstList.addEventListener('click', async (e) => {
    const card = e.target.closest('.vst-card');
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

  // Render loop (+ standalone demo simulation when outside JUCE)
  let t = 0;
  function tick() {
    t += 0.016;
    if (!isJuceMode) {
      const sub = 0.65 + Math.sin(t * 2.8) * 0.22;
      const warmth = demoAutoFill ? 0.56 + Math.sin(t * 1.4) * 0.08 : 0.22 + Math.sin(t * 1.1) * 0.06;
      const presence = 0.58 + Math.cos(t * 2.1) * 0.16;
      const air = 0.48 + Math.sin(t * 3.4) * 0.14;
      const chordIdx = Math.floor(t / 3.2) % DEMO_CHORDS.length;

      applyFrame({
        rms: 0.42 + Math.sin(t * 3.0) * 0.15,
        needsSustain: true,
        bandEnergy: [sub, warmth, presence, air],
        missingPocket: {
          zone: 1,
          zoneName: 'Warmth & Body',
          freqRange: '150 - 500 Hz',
          deficit: demoAutoFill ? 0.18 : 0.64,
          x: 0.42 + Math.sin(t * 0.5) * 0.03,
          y: 0.52 + Math.cos(t * 0.4) * 0.02
        },
        chord: { name: DEMO_CHORDS[chordIdx], midiSidechain: false },
        params: {
          genre: Number(els.genreSelect.value),
          autoFill: demoAutoFill,
          mix: Number(els.mixSlider.value),
          ducking: Number(els.duckingSlider.value),
          sensitivity: Number(els.sensSlider.value)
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
