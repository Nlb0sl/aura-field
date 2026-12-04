(function () {
  'use strict';

  const id = (name) => document.getElementById(name);
  const setText = (element, value) => {
    if (element.textContent !== value) element.textContent = value;
  };
  const setPressed = (element, pressed) => {
    const value = String(pressed);
    if (element.getAttribute('aria-pressed') !== value) element.setAttribute('aria-pressed', value);
  };
  const clamp = (value) => Math.max(0, Math.min(1, Number(value) || 0));
  const settleMs = 320;
  const fadeMs = 900;
  const bands = [
    { name: 'Sub', title: 'Sub foundation', range: '20–80 Hz', shape: [0, .1, .96, .1, 0] },
    { name: 'Warmth', title: 'Warmth & body', range: '150–500 Hz', shape: [.36, .58, .90, .58, .36] },
    { name: 'Presence', title: 'Presence & lead', range: '1–4 kHz', shape: [.24, .50, .92, .50, .24] },
    { name: 'Air', title: 'Air & shimmer', range: '6–16 kHz', shape: [.40, .64, .70, .64, .40] }
  ];
  const profiles = [
    [.78, .62, .65, .68], [.70, .68, .72, .62], [.58, .74, .76, .56],
    [.64, .76, .52, .40], [.74, .72, .60, .66]
  ];
  const chords = ['Cm7', 'Abmaj7', 'Fm9', 'G7sus4'];

  const genre = id('genre');
  const sensitivity = id('sensitivity');
  const linkGroup = id('link-group');
  const follow = id('follow');
  const demoToggle = id('demo-toggle');
  const markerLayer = id('markers');
  const paint = window.createSoundField(id('field-canvas'), document.querySelector('.fallback'));
  const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)');
  const backend = window.__JUCE__?.backend;
  const demo = !backend;
  const grid = () => bands.map(() => new Float32Array(5));
  const height = grid();
  const accents = { valley: grid(), peak: grid() };
  let frame = {};
  let pinned = null;
  let followed = null;
  let tracks = [];
  let paused = false;
  let lastRequest = null;
  let lastRows = '';
  let demoTime = 0;

  function label(text, className) {
    const span = document.createElement('span');
    span.className = className;
    span.textContent = text;
    return span;
  }

  const bandButtons = bands.map((band, index) => {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'band';
    button.append(label(band.name, 'band-name'), label(band.range, 'band-range'));
    button.addEventListener('click', () => {
      pinned = bestTrack(tracks.filter((track) => track.band === index))
        ?? { band: index, lane: null };
    });
    id('bands').append(button);
    return button;
  });

  function applyFrame(next) {
    frame = next;
    if (next.params) {
      if (document.activeElement !== genre) genre.value = String(next.params.genre);
      if (document.activeElement !== sensitivity) sensitivity.value = next.params.sensitivity;
      if (document.activeElement !== linkGroup) linkGroup.value = String(next.params.linkGroup ?? 0);
    }
  }

  function regionFromRun(band, kind, start, end, amounts, differences) {
    const spread = amounts.slice(start, end + 1);
    const weight = spread.reduce((total, amount) => total + amount, 0);
    const centre = spread.reduce((total, amount, i) => total + (start + i) * amount, 0) / weight;
    const impact = Math.max(...differences.slice(start, end + 1));
    return { band, kind, start, end, lane: centre, amount: Math.max(...spread), impact };
  }

  function findRegions() {
    const regions = [];
    bands.forEach((band, index) => {
      const row = frame.spatialEnergy[index];
      const targets = band.shape.map((weight) => weight * frame.bandReference[index]);
      const valleyDepth = targets.map((target, lane) => target - row[lane]);
      const peakHeight = targets.map((target, lane) => row[lane] - Math.max(.14, target));
      const valleys = targets.map((target, lane) => target >= .14 ? clamp(valleyDepth[lane] / target) : 0);
      const peaks = targets.map((target, lane) => row[lane] >= .60 && peakHeight[lane] >= .17
        ? peakHeight[lane] / Math.max(.14, target) : 0);
      for (const [kind, amounts, differences, threshold] of [
        ['valley', valleys, valleyDepth, .42], ['peak', peaks, peakHeight, .30]
      ]) {
        let start = -1;
        for (let lane = 0; lane <= 5; lane++) {
          if (lane < 5 && amounts[lane] >= threshold) {
            if (start < 0) start = lane;
          } else if (start >= 0) {
            regions.push(regionFromRun(index, kind, start, lane - 1, amounts, differences));
            start = -1;
          }
        }
      }
    });
    return regions;
  }

  function updateTracks(regions, now) {
    const previous = new Set(tracks);
    const matches = [];
    regions.forEach((region) => {
      tracks.forEach((track) => {
        if (region.band !== track.band || region.kind !== track.kind) return;
        const overlap = Math.min(region.end, track.end) - Math.max(region.start, track.start) + 1;
        if (overlap > 0) matches.push({ track, region, score: overlap - Math.abs(track.lane - region.lane) * .3 });
      });
    });
    matches.sort((a, b) => b.score - a.score);
    const unused = new Set(regions);
    matches.forEach(({ track, region }) => {
      if (!unused.has(region) || !previous.has(track)) return;
      // A return after the fade starts a fresh dwell period.
      if (now - track.lastSeen >= fadeMs) {
        track.firstSeen = now;
        track.established = false;
      } else if (!track.established && now - track.lastSeen > 120) {
        track.firstSeen = now;
      }
      track.start = region.start;
      track.end = region.end;
      track.lane += (region.lane - track.lane) * .35;
      track.amount = region.amount;
      track.impact = region.impact;
      track.lastSeen = now;
      track.established ||= now - track.firstSeen >= settleMs;
      track.present = true;
      previous.delete(track);
      unused.delete(region);
    });
    previous.forEach((track) => { track.present = false; });
    unused.forEach((region) => {
      tracks.push({ ...region, firstSeen: now, lastSeen: now, established: false, present: true });
    });
    tracks = tracks.filter((track) => {
      if (track === pinned || track.present || now - track.lastSeen < fadeMs) return true;
      if (track.marker === document.activeElement) bandButtons[track.band].focus();
      track.marker?.remove();
      return false;
    });
  }

  function bestTrack(list) {
    let best = null;
    list.forEach((track) => {
      if (track.established && track.present && (!best || track.impact > best.impact)) best = track;
    });
    return best;
  }

  function location(track) {
    if (track.lane === null) return '';
    if (track.end - track.start >= 3) return '左右全体';
    if (track.lane < 1.55) return '左';
    if (track.lane > 2.45) return '右';
    return '中央';
  }

  function renderMarkers(now, active, silent) {
    Object.values(accents).forEach((grid) => grid.forEach((row) => row.fill(0)));
    const current = tracks.filter((track) => track.established && track.present);
    tracks.forEach((track) => {
      track.supplanted = !track.present && (track.supplanted || current.some((other) =>
        other.kind !== track.kind && other.band === track.band && other.start <= track.end && other.end >= track.start));
      const opacity = track.present ? 1 : track.supplanted || reducedMotion.matches ? 0 : clamp(1 - (now - track.lastSeen) / fadeMs);
      const visible = !silent && track.established && opacity > 0;
      if (!track.marker && !visible) return;
      if (!track.marker) {
        const marker = document.createElement('button');
        marker.type = 'button';
        marker.className = 'terrain-marker';
        marker.dataset.kind = track.kind;
        marker.style.left = (track.band + .5) * 25 + '%';
        track.marker = marker;
        marker.addEventListener('click', () => { pinned = track; });
        markerLayer.append(marker);
      }
      const marker = track.marker;
      if (!visible && marker === document.activeElement) bandButtons[track.band].focus();
      marker.hidden = !visible;
      if (!visible) return;
      const mask = accents[track.kind][track.band];
      for (let lane = track.start; lane <= track.end; lane++) mask[lane] = Math.max(mask[lane], opacity);
      marker.style.top = ((track.lane + .5) * 20).toFixed(1) + '%';
      marker.style.opacity = String(opacity);
      marker.dataset.fading = String(!track.present);
      marker.tabIndex = track.present ? 0 : -1;
      marker.setAttribute('aria-label', bands[track.band].title + '、' + location(track)
        + 'の' + (track.kind === 'valley' ? 'Valley' : 'Peak'));
      setText(marker, track.kind === 'valley' ? '−' : '+');
      setPressed(marker, track === active);
    });
  }

  function renderReadout(track, silent, now) {
    const band = bands[track?.band];
    const place = track ? location(track) : '';
    const range = band ? [band.range, place].filter(Boolean).join(' · ') : 'マスター入力';
    const present = Boolean(track?.established && track.present);
    const valley = track?.kind === 'valley';
    const settled = track?.lastSeen && (track.supplanted || now - track.lastSeen >= fadeMs);
    id('gap-readout').dataset.kind = silent || settled ? '' : track?.kind ?? '';
    const heading = id('detail-title');
    const headingLanguage = !silent && band ? 'en' : 'ja';
    if (heading.lang !== headingLanguage) heading.lang = headingLanguage;
    setText(heading, silent ? '入力待ち' : band?.title ?? '目立つ谷や峰はありません');
    setText(id('detail-range'), silent ? 'マスター入力' : range);
    setText(id('deficit'), !silent && present ? (valley ? '−' : '+') + Math.round(track.amount * 100) + '%' : '—');
    setText(id('detail-kind'), silent ? '音声を待っています' : present
      ? (valley ? 'Valley · 基準より少ない' : 'Peak · 基準より多い')
      : settled ? (valley ? 'いまは埋まっています' : 'いまは落ち着いています')
      : '解析中');

  }

  function selectedRegion(track) {
    if (!track) return null;
    return { band: track.band, firstLane: track.start ?? 0, lastLane: track.end ?? 4 };
  }

  function renderTrackRows(items, showShares) {
    const list = id('overlap-tracks');
    list.hidden = items.length === 0;
    const rows = items.map((item) => ({
      name: item.name,
      colour: /^#[0-9a-f]{6}$/i.test(item.colour) ? item.colour : '',
      share: showShares ? Math.round(clamp(item.share) * 100) + '%' : ''
    }));
    const key = JSON.stringify(rows);
    if (key === lastRows) return;
    lastRows = key;
    list.replaceChildren(...rows.map((track) => {
      const row = document.createElement('li');
      row.className = 'track-row';
      if (track.colour) row.style.setProperty('--track-colour', track.colour);
      const dot = label('', 'track-colour');
      dot.setAttribute('aria-hidden', 'true');
      const name = label(track.name, 'track-name');
      name.title = track.name;
      row.append(dot, name);
      if (track.share) {
        const bar = label('', 'track-level');
        bar.setAttribute('aria-hidden', 'true');
        row.style.setProperty('--track-share', track.share);
        row.append(label(track.share, 'track-share'), bar);
      }
      return row;
    }));
  }

  const overlapNotes = {
    noSenders: '各トラックに Aura Field Sender を挿し、マスターと同じグループに設定してください。',
    stopped: 'DAWを再生すると、同じ時刻のセンダーを照合します。',
    noClock: 'DAWから再生位置を取得できませんでした。',
    waiting: '再生位置が揃ったセンダーのデータを待っています。',
    quiet: 'この領域で鳴っているセンダーはありません。',
    separate: '複数のトラックがこの領域を使っていますが、同じ区画・時刻での重なりはありません。',
    single: 'この領域で鳴っているのは1本です。',
    overlap: '重なった区画・時刻のエネルギーを、寄与の大きい順に表示しています。'
  };

  function renderOverlap(track) {
    const group = Number(linkGroup.value);
    const region = selectedRegion(track);
    const key = region ? [region.band, region.firstLane, region.lastLane].join(':') : '';
    const request = group + '/' + key;
    if (backend && request !== lastRequest) {
      lastRequest = request;
      backend.emitEvent('auraOverlapRegion', region ?? {});
    }
    setText(id('source'), demo ? 'デモ信号' : 'マスター入力');

    const heading = id('tracks-title');
    const note = id('tracks-note');
    const count = id('link-count');
    const candidate = demo ? (region && demoOverlap(region, key, group)) : frame.overlap;
    const report = region && candidate?.key === key && candidate.group === group ? candidate : null;
    setText(heading, report?.status === 'single' ? 'この領域のトラック' : '重なっているトラック');
    setText(note, report ? overlapNotes[report.status] ?? overlapNotes.waiting
      : region ? overlapNotes.waiting : '地形図で場所を選ぶと、その領域で同時に鳴るトラックが表示されます。');
    count.hidden = !report || !report.connected;
    if (!count.hidden) setText(count, report.synced + '/' + report.connected + ' 同期');
    renderTrackRows(report?.tracks ?? [], report?.status === 'overlap');
  }

  function render(now) {
    const silent = clamp(frame.rms) < .002 || !frame.spatialEnergy || !frame.bandReference;
    updateTracks(silent ? [] : findRegions(), now);
    const best = bestTrack(tracks);
    if (!followed?.present || !followed.established || (best && best.impact > followed.impact + .06)) followed = best;
    const active = pinned ?? followed;
    setPressed(follow, !pinned);
    id('idle').hidden = !silent;
    setText(id('chord'), !silent && frame.chord?.confidence >= .20 ? frame.chord.name : '—');
    setText(id('sensitivity-value'), Number(sensitivity.value).toFixed(2) + '×');
    bandButtons.forEach((button, index) => setPressed(button, !silent && active?.band === index));
    renderMarkers(now, active, silent);
    renderReadout(active, silent, now);
    renderOverlap(active);
    height.forEach((row, band) => {
      row.forEach((value, lane) => {
        const target = silent ? 0 : clamp(frame.spatialEnergy[band][lane]);
        row[lane] += (target - value) * (reducedMotion.matches ? 1 : .24);
      });
    });
    paint(height, accents);
  }

  follow.addEventListener('click', () => { pinned = null; });
  demoToggle.addEventListener('click', () => {
    paused = !paused;
    setPressed(demoToggle, paused);
    setText(demoToggle, paused ? 'デモを再開' : 'デモを一時停止');
  });
  genre.addEventListener('change', () => backend?.emitEvent('auraSetParameter', { id: 'genre', value: Number(genre.value) }));
  sensitivity.addEventListener('input', () => backend?.emitEvent('auraSetParameter', { id: 'sensitivity', value: Number(sensitivity.value) }));
  linkGroup.addEventListener('change', () => backend?.emitEvent('auraSetParameter', { id: 'linkGroup', value: Number(linkGroup.value) }));

  function demoOverlap(region, key, group) {
    const response = { key, group, status: 'noSenders', connected: 0, synced: 0, tracks: [] };
    if (group !== 0) return response;
    const pair = region.band === 3 && region.lastLane >= 3 ? ['Shaker', 'Air Pad']
      : region.band === 1 && region.firstLane <= 2 && region.lastLane >= 2 ? ['Bass', 'Keys'] : null;
    const phase = demoTime % 14;
    response.connected = response.synced = 2;
    response.status = !pair ? 'quiet' : phase < 7 ? 'overlap' : phase < 10.5 ? 'single' : 'separate';
    if (response.status === 'overlap' || response.status === 'single') {
      response.tracks = pair.slice(0, response.status === 'single' ? 1 : 2).map((name, index) => ({
        name: 'デモ · ' + name, colour: index === 0 ? '#5B789A' : '#A2684D', share: index === 0 ? .62 : .38
      }));
    }
    return response;
  }

  function simulate(time) {
    demoTime = time;
    const phrase = (1 - Math.cos(time * .74)) * .5;
    const fill = clamp((phrase - .22) / .50);
    const energy = [
      [.035, .16, .91, .20, .04],
      [.08, .10, .83, .13 + fill * .47, .08 + fill * .36],
      [.16, .34, .67 - fill * .25, .48, .31],
      [.10 + fill * .13, .22, .50, .61 + fill * .17, .77]
    ];
    const sensitivityScale = Math.sqrt(Number(sensitivity.value));
    frame = {
      rms: .55,
      spatialEnergy: energy.map((row) => row.map((value) => clamp(value * sensitivityScale))),
      bandReference: profiles[Number(genre.value)],
      chord: { name: chords[Math.floor(time / 4) % chords.length], confidence: 1 }
    };
  }

  if (demo) {
    demoToggle.hidden = false;
  } else {
    backend.addEventListener('auraFrame', applyFrame);
    backend.emitEvent('auraUiReady', {});
  }

  let last = 0;
  let time = 0;
  function tick(now) {
    if (now - last >= 32) {
      if (!paused && !reducedMotion.matches) time += Math.min(64, now - last) / 1000;
      if (demo) simulate(time);
      render(now);
      last = now;
    }
    requestAnimationFrame(tick);
  }
  requestAnimationFrame(tick);
})();
