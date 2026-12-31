// SPDX-License-Identifier: AGPL-3.0-or-later
(() => {
  'use strict';
  const $ = (id) => document.getElementById(id);
  const { ranges, modes, rate } = Preview;
  const query = new URLSearchParams(location.search);
  let range = Object.hasOwn(ranges, query.get('range')) ? query.get('range') : 'smart';
  let mode = Object.hasOwn(modes, query.get('mode')) ? query.get('mode') : 'auto';
  const preferred = { smart: 150, club: 128, fast: 145, wide: 112, high: 190 };
  let isDemo = true,
    tempo = preferred[range],
    input,
    track,
    beats = [],
    first = null,
    lastMeasured = null;
  let firstFollow = null,
    comparisonCache;
  let loadedName = '',
    generation = 0,
    drawing = 0,
    pending = false;
  let windowStart = 0,
    clickOn = true,
    voice = 'click',
    lastBeat,
    wasActive;
  const player = BeatPlayer.create(updateTransport, (error) => line('playError', error));
  const selected = () => range + '-' + mode;
  const sec = (seconds) => seconds.toFixed(1) + 's';
  function stamp(t) {
    if (track.duration < 60) return sec(t);
    const s = Math.floor(t),
      pad = (n) => String(n).padStart(2, '0');
    const minute = Math.floor(s / 60);
    return (minute < 60 ? minute : Math.floor(minute / 60) + ':' + pad(minute % 60)) + ':' + pad(s % 60);
  }
  function line(id, txt) {
    if ($(id).textContent !== txt) $(id).textContent = txt;
  }
  function message(text = '', error = false) {
    $('message').classList.toggle('problem', error);
    line('message', text);
    $('shareText').hidden = true;
  }
  function advise(text = '', error = false) {
    line('advice', text);
    $('advice').classList.toggle('problem', error);
  }
  function styles(color) {
    if (!['green', 'amber', 'blue', 'pink'].includes(color)) color = 'pink';
    document.documentElement.dataset.phosphor = color;
    for (const b of $('colors').querySelectorAll('button'))
      b.setAttribute('aria-pressed', String(b.dataset.color === color));
    try {
      localStorage.setItem('beatsync-color', color);
    } catch {}
    paint();
  }
  function fill(slider) {
    slider.style.setProperty('--fill', (100 * (slider.value - slider.min)) / (slider.max - slider.min) + '%');
  }
  function group(id, records) {
    for (const [key, v] of Object.entries(records)) {
      const item = document.createElement('label');
      const radio = document.createElement('input');
      radio.name = id;
      radio.type = 'radio';
      radio.value = key;
      radio.id = 'opt-' + key;
      item.append(radio);
      if (id === 'ranges') {
        item.className = 'choice';
        const box = document.createElement('span'),
          label = document.createElement('strong'),
          span = document.createElement('span');
        box.className = 'boxmark';
        label.textContent = v.label;
        span.className = 'span';
        const unit = document.createElement('small');
        unit.textContent = 'BPM';
        span.append(v.min + '–' + v.max, unit);
        item.title = v.hint;
        item.append(box, label, span);
      } else item.append(v.label);
      radio.onchange = () => {
        if (id === 'ranges') {
          range = key;
          if (isDemo && (tempo < v.min || tempo > v.max)) tempo = preferred[key];
        } else mode = key;
        refresh();
      };
      $(id).append(item);
    }
  }
  function notes(end) {
    if (!beats.length || pending) return;
    const now = beats.findLast((b) => b.t <= end);
    if (lastBeat === now) return;
    lastBeat = now;
    const controlled = !!now?.owned,
      held = controlled && now.hold;
    const usable = controlled && !held && now.input > 0;
    const locked = usable && now.lock;
    const wrong = isDemo && usable && Math.abs(now.input - tempo) > 2;
    const r = ranges[range],
      out = isDemo && (tempo < r.min || tempo > r.max);
    const prior = lastMeasured?.t <= end ? lastMeasured : beats.findLast((b) => b.t <= end && b.owned && b.input);
    line('tempo', held && now.target ? now.target.toFixed(1) : usable ? now.input.toFixed(1) : '—');
    line(
      'state',
      wrong ? 'Check tempo' : held ? 'Holding' : locked ? 'Locked' : controlled ? 'Following' : 'Searching',
    );
    $('state').dataset.state = $('state').textContent;
    $('state').classList.toggle('warn', Boolean(wrong || out));
    line(
      'lock',
      held
        ? 'Waiting for kicks'
        : first && first.t <= end
          ? 'First lock ' + sec(first.t)
          : firstFollow && firstFollow.t <= end
            ? 'First follow ' + sec(firstFollow.t)
            : 'Listening…',
    );
    if (out)
      advise('The demo is outside this range. Widen the range or move the demo tempo back inside it.', true);
    else if (wrong) advise('The detected beat differs from the demo. Try another BPM range.', true);
    else if (held)
      advise('The beat is continuing at the last reliable tempo. Check it again when the kick returns.');
    else if (!controlled)
      advise(
        prior
          ? 'BeatSync stopped following. Try a passage with a clear kick.'
          : firstFollow
            ? 'Song only while searching. BeatSync starts following at ' + sec(firstFollow.t) + '.'
            : 'No steady beat detected. Try a song with a clearer kick or choose a different range.',
      );
    else if (!clickOn || !+$('beatLevel').value)
      advise('Beat muted. Press ' + $('click').textContent + ' to hear it again.');
    else if (!+$('songLevel').value)
      advise('Turn up Song to check the beat against the music.');
    else if (locked && !isDemo)
      advise(
        'Listen for a few bars. If the percussion slips, try a narrower range or a different tracking mode.',
      );
    else if (locked)
      advise(voice === 'click' ? 'Listen for the click on each kick.' : 'Listen for the snare between kicks.');
    else advise('The tempo is still settling. Listen for a few bars to check the timing.');
  }
  function draw() {
    drawing = 0;
    const c = $('wave'),
      w = c.clientWidth,
      h = c.clientHeight;
    if (!w || !input?.length) return;
    const d = Math.min(devicePixelRatio || 1, 3);
    c.width = Math.round(w * d);
    c.height = Math.round(h * d);
    const g = c.getContext('2d');
    g.scale(d, d);
    const style = getComputedStyle(document.documentElement);
    const ink = style.getPropertyValue('--accent').trim(),
      sample = style.getPropertyValue('--sample').trim();
    const start = windowStart,
      left = Math.round(start * rate);

    function stroke(x, y, x2, y2, color) {
      g.strokeStyle = color;
      g.beginPath();
      g.moveTo(x, y);
      g.lineTo(x2, y2);
      g.stroke();
    }
    for (let n = 0; n <= 16; ++n)
      stroke(0.5 + Math.floor((w * n) / 16), 0, 0.5 + Math.floor((w * n) / 16), h, '#282832');
    for (let k = 0; k < 5; k++)
      stroke(0, 0.5 + Math.floor(((h - 1) * k) / 4), w, 0.5 + Math.floor(((h - 1) * k) / 4), '#282832');
    const step = (4 * rate) / w;
    const peak = new Float32Array(w);
    let max = 0.03;
    for (let x = 0; x < w; x++) {
      let m = 0;
      for (
        let i = 2 * (left + Math.floor(x * step));
        i < 2 * (left + Math.floor((x + 1) * step)) && i < input.length;
        i++
      ) {
        m = Math.max(m, Math.abs(input[i]));
      }
      peak[x] = m / 32768;
      max = Math.max(peak[x], max);
    }
    g.fillStyle = sample;
    for (let x = 0; x < w; x += 2) {
      const v = Math.max(peak[x], peak[x + 1] || 0);
      const a = h * 0.41 * Math.pow(v / max, 0.65);
      if (a > 0.12) g.fillRect(x, h / 2 - a, 1.4, 2 * a);
    }
    for (let j = 0; j < beats.length; ++j) {
      const beat = beats[j];
      const t = BeatPlayer.cueTime(beats, j, voice === 'snare');
      if (t === null || t < start || t > start + 4) continue;
      const x = Math.round(((t - start) * w) / 4) + 0.5;
      g.globalAlpha = beat.hold ? 0.5 : 1;
      if (beat.hold) g.setLineDash([3, 3]);
      stroke(x, 1, x, h - 2, ink);
      g.setLineDash([]);
      g.fillStyle = ink;
      g.beginPath();
      g.moveTo(x - 4, 1);
      g.lineTo(x + 4, 1);
      g.lineTo(x, 7);
      g.fill();
      g.fillRect(x - 1.5, h - 5, 3, 4);
      g.globalAlpha = 1;
    }
    c.setAttribute(
      'aria-label',
      'Input waveform, ' +
        sec(start) +
        ' to ' +
        sec(start + 4) +
        '. ' +
        $('state').textContent +
        ' at ' +
        $('tempo').textContent +
        ' BPM.',
    );
  }
  function paint() {
    if (!drawing) drawing = requestAnimationFrame(draw);
  }
  function windowAt(t) {
    return Math.max(0, Math.min(track.duration - 4, Math.floor(t / 4) * 4));
  }
  function updateTransport(t, active, loop) {
    if (!track) return;
    if (active !== wasActive) {
      $('play').classList.toggle('playing', active);
      $('play').querySelector('span').textContent = active ? 'Pause' : 'Play';
      wasActive = active;
    }
    const start = loop?.from ?? windowAt(t);
    if (start !== windowStart) {
      windowStart = start;
      paint();
    }
    $('needle').style.left = Math.min(100, Math.max(0, (t - start) * 25)) + '%';
    $('seek').value = t;
    line('position', stamp(t) + ' / ' + stamp(track.duration));
    fill($('seek'));
    $('repeat').setAttribute('aria-pressed', String(!!loop));
    notes(t);
  }
  function jump(t) {
    const from = windowAt(t);
    player.seek(t, player.loop && { from, to: from + 4 });
  }
  function playPause() {
    if (pending || $('play').disabled || $('usb').open) return;
    line('playError', '');
    if (player.active) player.pause();
    else player.play();
  }
  function mix() {
    const music = +$('songLevel').value / 100;
    const beat = +$('beatLevel').value / 100;
    $('click').setAttribute('aria-pressed', String(clickOn && !!beat));
    const name = voice === 'click' ? 'Click' : 'Snare';
    line('click', name + (clickOn && beat ? ' on' : ' off'));
    line('beatLabel', name);
    line('marker', name);
    line(
      'cueHint',
      !clickOn || !beat
        ? 'Percussion muted. Use the ' + voice + ' button to hear it again.'
        : voice === 'click'
          ? 'The click lands on each detected beat.'
          : 'The snare lands halfway between two detected beats.',
    );
    $('play').title = 'Play or pause the track with the BeatSync ' + voice;
    $('onbeat').setAttribute('aria-pressed', String(voice === 'click'));
    $('offbeat').setAttribute('aria-pressed', String(voice === 'snare'));
    fill($('songLevel'));
    fill($('beatLevel'));
    player.mix(music, clickOn ? beat : 0, $('channels').value, voice);
    if (track && !pending) {
      lastBeat = null;
      notes(+$('seek').value);
    }
    paint();
  }
  $('onbeat').onclick = () => {
    voice = 'click';
    mix();
  };
  $('offbeat').onclick = () => {
    voice = 'snare';
    mix();
  };
  $('channels').onchange = mix;
  $('play').onclick = playPause;
  $('rewind').onclick = () => jump(0);
  $('repeat').onclick = () =>
    player.seek(player.here(), player.loop ? null : { from: windowStart, to: windowStart + 4 });
  $('click').onclick = () => {
    if (+$('beatLevel').value === 0) {
      $('beatLevel').value = 85;
      clickOn = true;
    } else clickOn = !clickOn;
    mix();
  };
  $('songLevel').oninput = mix;
  $('beatLevel').oninput = () => {
    clickOn = true;
    mix();
  };
  $('wave').onclick = (e) => {
    const rect = $('wave').getBoundingClientRect();
    player.seek(windowStart + (4 * (e.clientX - rect.left)) / rect.width);
  };
  window.addEventListener('pagehide', () => player.close());
  document.addEventListener('keydown', (e) => {
    if (
      e.code !== 'Space' ||
      e.defaultPrevented ||
      e.repeat ||
      e.ctrlKey ||
      e.metaKey ||
      e.altKey ||
      e.target.closest('button,a,summary,dialog,select,textarea,[contenteditable],input:not([type=range])')
    )
      return;
    e.preventDefault();
    playPause();
  });
  mix();
  function compare() {
    if (isDemo || !$('compare').open || !beats.length) return;
    const rows = $('comparison');
    if (comparisonCache?.input !== input || comparisonCache.mode !== mode) {
      rows.replaceChildren();
      for (const [id, v] of Object.entries(ranges)) {
        // Keep the quick comparison interactive on multi-hour sets. Every
        // choice still drives the full timeline in the player above.
        const excerpt = track.duration > 600 ? input.subarray(0, 120 * rate * 2) : input;
        const sequence =
          id === range
            ? excerpt === input
              ? beats
              : beats.filter((b) => b.t < 120)
            : Preview.run(excerpt, id, mode);
        const bpms = sequence
          .filter((b) => b.owned && !b.hold && b.input)
          .map((b) => b.input)
          .sort((a, b) => a - b);
        const lock = sequence.find((b) => b.lock);
        const row = rows.insertRow();
        const cell = row.insertCell();
        const button = document.createElement('button');
        button.type = 'button';
        button.dataset.range = id;
        button.textContent = v.min + '–' + v.max;
        button.setAttribute('aria-label', 'Use ' + v.label + ' ' + button.textContent + ' BPM');
        button.onclick = () => {
          range = id;
          refresh();
        };
        cell.append(button);
        const mid = bpms.length / 2;
        const median = bpms.length ? (bpms[Math.floor(mid)] + bpms[Math.ceil(mid) - 1]) / 2 : null;
        row.insertCell().textContent = median === null ? '—' : median.toFixed(1);
        row.insertCell().textContent = lock ? sec(lock.t) : '—';
      }
      comparisonCache = { input, mode };
    }
    for (const btn of rows.querySelectorAll('button'))
      btn.setAttribute('aria-pressed', btn.dataset.range === range);
  }
  $('compare').ontoggle = compare;
  function refresh(reposition = false) {
    message();
    const r = ranges[range],
      m = modes[mode];
    $('opt-' + range).checked = $('opt-' + mode).checked = true;
    line('modeHint', m.hint);
    line('styleName', r.label);
    line('summary', r.min + '–' + r.max + ' BPM / ' + m.label);
    $('demoBpm').value = tempo;
    fill($('demoBpm'));
    line('demoRead', tempo + ' BPM');
    if (isDemo && track?.demoTempo !== tempo) {
      input = Preview.demo(tempo);
      track = { pcm: input, rate, duration: input.length / (2 * rate), demoTempo: tempo };
    }
    const length = track.duration;
    $('demoTools').hidden = !isDemo;
    $('trackTools').hidden = isDemo;
    $('compare').hidden = isDemo;
    if (isDemo) {
      $('compare').open = false;
      comparisonCache = null;
      $('comparison').replaceChildren();
    }
    line('sourceLabel', isDemo ? 'Demo loop' : 'Local track');
    line('filename', isDemo ? 'Kick & hats' : loadedName);
    $('filename').title = $('filename').textContent;
    line(
      'clipLength',
      length > 600
        ? 'The table uses the first two minutes. The player follows the entire recording.'
        : 'The table compares the whole song.',
    );
    $('pick').querySelector('span').textContent = isDemo ? 'Open a song' : 'Change song';
    const slider = $('seek');
    slider.max = (Math.ceil(length * 100) / 100).toFixed(2);
    line('playError', '');
    lastBeat = null;
    try {
      beats = Preview.run(input, range, mode);
      first = beats.find((b) => b.lock);
      firstFollow = beats.find((b) => b.owned);
      $('firstBeat').hidden = !firstFollow;
      lastMeasured = beats.findLast((b) => b.owned && b.input > 0);
      const cue = first && first.t < (firstFollow?.t ?? 0) + 15 ? first : firstFollow;
      const start = cue ? Math.max(cue.t, Math.min(length - 4, cue.t + 1)) : 0;
      player.load(track, beats, reposition ? start : undefined);
      $('play').disabled = pending;
      paint();
      compare();
    } catch (e) {
      beats = [];
      player.pause();
      $('play').disabled = true;
      first = firstFollow = lastMeasured = null;
      $('compare').hidden = true;
      line('state', 'Unavailable');
      delete $('state').dataset.state;
      $('state').classList.add('warn');
      line('tempo', '—');
      line('lock', '');
      advise('This browser cannot run the local preview. You can still select a profile and download it.', true);
      paint();
    }
    if (pending) advise('Reading your audio locally…');
  }
  function clearTrack() {
    player.pause();
    generation++;
    pending = false;
    $('loading').hidden = true;
    isDemo = true;
    loadedName = '';
    $('file').value = '';
    $('pick').disabled = false;
  }
  async function openTrack(file) {
    if (!file) return;
    player.pause();
    const token = ++generation;
    pending = true;
    $('loading').hidden = false;
    $('loadProgress').removeAttribute('value');
    $('play').disabled = true;
    $('pick').disabled = true;
    advise('Reading your audio locally…');
    try {
      const data = await Preview.decode(file, (t, total) => {
        if (token !== generation) throw Error('File selection changed.');
        $('loadProgress').value = t / total;
        if (total > 120)
          advise(
            t < total
              ? 'Reading the recording locally… ' + Math.round((t * 100) / total) + '%'
              : 'Finding the beat across the recording…',
          );
      });
      if (token !== generation) return;
      track = data;
      input = data.pcm;
      comparisonCache = null;
      loadedName = file.name;
      $('timeInput').value = '';
      $('timeInput').placeholder = track.duration >= 3600 ? '0:00:00' : '0:00';
      isDemo = false;
      pending = false;
      refresh(true);
    } catch (e) {
      if (token === generation) advise(e.message || 'Could not read your audio file.', true);
    } finally {
      if (token === generation) {
        pending = false;
        $('loading').hidden = true;
        $('play').disabled = !beats.length;
        $('pick').disabled = false;
        $('file').value = '';
      }
    }
  }
  $('demoBpm').oninput = () => {
    tempo = Number($('demoBpm').value);
    if (!isDemo) return;
    refresh();
  };
  $('cancelRead').onclick = () => {
    generation++;
    pending = false;
    $('loading').hidden = true;
    $('pick').disabled = false;
    $('file').value = '';
    $('play').disabled = !beats.length;
    lastBeat = null;
    notes(player.here());
  };
  let scrubbing = false;
  $('seek').oninput = () => {
    const target = +$('seek').value;
    if (player.active) {
      scrubbing = true;
      player.pause();
    }
    jump(target);
  };
  $('seek').onchange = () => {
    if (scrubbing && !pending && !$('usb').open && player.here() < track.duration) player.play();
    scrubbing = false;
  };
  $('firstBeat').onclick = () => {
    if (firstFollow) jump(firstFollow.t);
  };
  $('jumpForm').onsubmit = (event) => {
    event.preventDefault();
    const raw = $('timeInput').value.trim();
    const parts = raw.split(':').map(Number);
    const target = parts.reduce((v, n) => v * 60 + n, 0);
    if (
      !/^\d+(?::\d{1,2}){0,2}(?:\.\d+)?$/.test(raw) ||
      parts.slice(1).some((n) => n >= 60) ||
      target >= track.duration
    ) {
      line('playError', 'Enter a time before ' + stamp(track.duration) + ', for example 0:10.');
      return;
    }
    line('playError', '');
    jump(target);
  };
  $('pick').onclick = () => {
    player.pause();
    $('file').click();
  };
  $('file').onchange = () => openTrack($('file').files[0]);
  $('backDemo').onclick = () => {
    clearTrack();
    refresh(true);
  };
  $('reset').onclick = () => {
    range = 'smart';
    mode = 'auto';
    tempo = 150;
    refresh(true);
  };
  $('method').onclick = () => {
    $('previewHelp').open = true;
    $('previewHelp').scrollIntoView({ block: 'center' });
    $('previewHelp').querySelector('summary').focus({ preventScroll: true });
  };
  $('download').onclick = async () => {
    const name = selected();
    try {
      const file = await Device.build(name);
      const href = URL.createObjectURL(new Blob([file], { type: 'application/octet-stream' }));
      const a = document.createElement('a');
      a.href = href;
      a.download = 'beatsync-dn2.dkm';
      a.click();
      setTimeout(() => URL.revokeObjectURL(href), 5000);
      message('Download ready · ' + name + ' · ' + file.length.toLocaleString('en-US') + ' bytes');
    } catch (e) {
      message('Could not verify the package. Reopen the complete site in a secure browser.', true);
    }
  };
  $('install').onclick = () => {
    player.close();
    Installer.show(selected(), ranges[range].label, $('summary').textContent + ' · Listen mode');
  };
  $('share').onclick = async () => {
    const url = new URL(location.href);
    url.hash = '';
    url.search = '';
    url.searchParams.set('range', range);
    url.searchParams.set('mode', mode);
    const local = location.protocol === 'file:';
    const text = local ? 'BeatSync 0.8.2 · ' + ranges[range].label + ' · ' + $('summary').textContent : url.href;
    try {
      await navigator.clipboard.writeText(text);
      message(
        local
          ? 'Profile settings copied. A public URL is available on a hosted copy.'
          : 'Profile link copied. Your audio stays local.',
      );
    } catch {
      message(local ? 'Copy these settings' : 'Copy this profile link');
      $('shareText').hidden = false;
      $('shareText').value = text;
      $('shareText').select();
    }
  };
  if (location.protocol === 'file:') {
    // The standalone file already contains its own downloads. Hosted sites
    // use a regular relative link and never request this additional file.
    if (document.querySelector('a[href="BeatSync-source.zip"]')) {
      const source = document.createElement('script');
      source.src = 'local-source.js';
      document.head.append(source);
    }
    $('share').title = 'Copy profile settings';
  } else line('share', 'Copy link');
  group('ranges', ranges);
  group('modes', modes);
  for (const b of $('colors').querySelectorAll('button')) b.onclick = () => styles(b.dataset.color);
  let color = 'pink';
  try {
    color = localStorage.getItem('beatsync-color') || color;
  } catch {}
  styles(color);
  // Direct links to a collapsed section should reveal the instructions.
  function openLinkedHelp() {
    const section = document.getElementById(location.hash.slice(1));
    if (section?.tagName === 'DETAILS') {
      section.open = true;
      section.scrollIntoView({ block: 'start' });
    }
  }
  $('installHelp').onclick = () => { $('uploadHelp').open = true; };
  window.addEventListener('hashchange', openLinkedHelp);
  new ResizeObserver(paint).observe($('plot'));
  refresh(true);
  openLinkedHelp();
})();
