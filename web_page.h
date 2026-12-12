// The page each phone opens: a synthesiser that plays the notes the board sends
#pragma once
#include <Arduino.h>
#include "nosleep_video.h"
#include "version.h"

const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Carol Player</title>
  <style>
    body { margin: 0; position: relative; min-height: 100vh; box-sizing: border-box; padding: 64px 20px 150px; overflow-x: hidden;
           font-family: Georgia, 'Times New Roman', serif; text-align: center; color: #fdf6e3;
           background: linear-gradient(#0b1a33, #16325c 70%, #28507f) fixed; }
    button { font: inherit; color: #fff; border: none; cursor: pointer; }
    h1 { margin: 0; font-size: 2.2rem; color: #ffd76a; text-shadow: 0 0 18px #ffb84780; }
    #songTitle { font-size: 1.3rem; font-style: italic; margin: 6px 0 14px; }
    #enableBtn { width: 100%; max-width: 340px; padding: 14px; border-radius: 30px; margin-bottom: 16px;
                 font-size: 1.2rem; font-weight: bold; background: #b3202c; border: 2px solid #ffd76a; }
    #enableBtn.on { background: #1d6b3a; }
    #status { margin-top: 14px; color: #c9d8ee; }
    #version { margin-top: 6px; font-size: .8rem; color: #c9d8ee; }

    /* Each part is a bauble: dull when off, coloured when chosen, glowing as it sings */
    #parts { display: grid; grid-template-columns: 1fr 1fr; gap: 22px 18px; width: 290px; margin: 26px auto 18px; }
    .bauble { position: relative; width: 132px; height: 132px; border-radius: 50%; font-size: 1.15rem; font-weight: bold;
              color: #c3cfdf; background: #2a4163; border: 2px solid #5d7699; transition: box-shadow .15s; }
    .bauble::before { content: ''; position: absolute; left: 50%; top: -13px; width: 26px; height: 12px; margin-left: -13px;
                      border-radius: 4px 4px 0 0; background: #d9a933; }
    .bauble .note { display: block; font-size: 1.8rem; margin-top: 4px; }
    .bauble.on { color: #fff; border-color: #ffd76a; text-shadow: 0 1px 3px #0009;
                 background: radial-gradient(circle at 28% 17%, #fffb, #fff0 15%), var(--colour); }
    .bauble.singing.on { box-shadow: 0 0 28px 8px #ffe9a8; }
    [data-part="1"] { --colour: #c22433; }
    [data-part="2"] { --colour: #1f7a43; }
    [data-part="3"] { --colour: #a86a0c; }
    [data-part="4"] { --colour: #6a3aa0; }
    #allBtn { padding: 12px 34px; border-radius: 30px; font-size: 1.1rem; font-weight: bold;
              background: #2a4163; border: 2px solid #5d7699; }
    #allBtn.on { background: #1d6b3a; border-color: #ffd76a; }

    #lights { position: absolute; top: 0; left: 0; width: 100%; height: 50px; }
    #lights .bulb { animation: twinkle 2.4s infinite alternate; }
    #scene { position: absolute; bottom: 0; left: 0; width: 100%; height: 130px; z-index: -1; overflow: visible; }
    .flake { position: fixed; top: -10px; z-index: -1; border-radius: 50%; background: #fff; opacity: .75;
             animation: fall linear infinite; }
    @keyframes twinkle { from { opacity: 1; } to { opacity: .35; } }
    @keyframes fall { to { transform: translate(40px, 105vh); } }
    @media (prefers-reduced-motion: reduce) { .flake { display: none; } #lights .bulb { animation: none; } }
    #noSleep { position: fixed; bottom: 0; left: 0; width: 1px; height: 1px; opacity: 0.01; }
  </style>
</head>
<body>
  <svg id="lights" viewBox="0 0 400 50" preserveAspectRatio="none" aria-hidden="true">
    <path d="M0 8 Q50 44 100 8 Q150 44 200 8 Q250 44 300 8 Q350 44 400 8" fill="none" stroke="#1d6b3a" stroke-width="3"/>
  </svg>
  <h1>Carol Choir</h1>
  <div id="songTitle">Ready</div>
  <button id="enableBtn">Tap to Enable Audio</button>
  <div>Choose one or more parts</div>
  <div id="parts">
    <button class="bauble" data-part="1">Soprano<span class="note">--</span></button>
    <button class="bauble" data-part="2">Alto<span class="note">--</span></button>
    <button class="bauble" data-part="3">Tenor<span class="note">--</span></button>
    <button class="bauble" data-part="4">Bass<span class="note">--</span></button>
  </div>
  <button id="allBtn">All Parts</button>
  <div id="status">Connecting...</div>
  <div id="version">Version )rawliteral" APP_VERSION R"rawliteral(</div>
  <svg id="scene" viewBox="0 0 400 130" preserveAspectRatio="xMidYMax slice" aria-hidden="true">
    <defs>
      <g id="tree">
        <path d="M-4 0h8v10h-8z" fill="#5b3a22"/>
        <path d="M0 -62 L16 -38 H8 L22 -18 H12 L28 2 H-28 L-12 -18 H-22 L-8 -38 H-16Z" fill="#17512f"/>
        <path d="M0 -62 L9 -48 Q0 -43 -9 -48Z" fill="#f4f8ff"/>
      </g>
    </defs>
    <path d="M0 80 Q90 35 200 72 T400 58 V130 H0Z" fill="#b9cde6"/>
    <use href="#tree" x="52" y="66"/>
    <use href="#tree" transform="translate(92 72) scale(.7)"/>
    <use href="#tree" x="342" y="72"/>
    <use href="#tree" transform="translate(300 78) scale(.65)"/>
    <path d="M0 98 Q110 68 220 98 T400 88 V130 H0Z" fill="#f4f8ff"/>
  </svg>
  <video id="noSleep" title="Carol Player" playsinline src=")rawliteral" NOSLEEP_VIDEO R"rawliteral("></video>

  <script>
    const NOTE_NAMES = ['C', 'C♯', 'D', 'E♭', 'E', 'F', 'F♯', 'G', 'A♭', 'A', 'B♭', 'B'];
    const ALL_PARTS = [1, 2, 3, 4];
    const statusEl = document.getElementById('status');
    const songEl = document.getElementById('songTitle');
    const enableBtn = document.getElementById('enableBtn');
    const noSleepEl = document.getElementById('noSleep');
    const allBtn = document.getElementById('allBtn');
    const partBtns = [...document.querySelectorAll('[data-part]')];

    // Decorations: a bulb every quarter loop of the wire, and falling snow
    const BULB_COLOURS = ['#ff5a5a', '#ffd76a', '#62d98b', '#6db8ff'];
    const BULB_Y = [26, 31, 26, 13];  // Just below the wire at each quarter
    document.getElementById('lights').innerHTML += Array.from({ length: 15 }, (_, i) => {
      return `<ellipse class="bulb" cx="${25 + i * 25}" cy="${BULB_Y[i % 4]}" rx="5" ry="7" fill="${BULB_COLOURS[i % 4]}" style="animation-delay:-${i * 0.7}s"/>`;
    }).join('');
    document.body.insertAdjacentHTML('beforeend', Array.from({ length: 24 }, () => {
      const size = 3 + Math.random() * 5;
      const secs = 9 + Math.random() * 10;
      return `<i class="flake" style="left:${Math.random() * 100}%;width:${size}px;height:${size}px;` +
             `animation-duration:${secs}s;animation-delay:-${Math.random() * secs}s"></i>`;
    }).join(''));

    let audioCtx = null;
    let masterOut = null;
    const voices = new Set();  // Notes sounding, or waiting for their time
    const selected = new Set(loadParts());

    // Saved parts are a convenience only: some captive-portal browsers block storage
    function loadParts() {
      try {
        const saved = JSON.parse(localStorage.getItem('parts'));
        if (Array.isArray(saved)) return saved.filter(p => ALL_PARTS.includes(p));
      } catch (e) {}
      return [1];
    }

    function saveParts() {
      try { localStorage.setItem('parts', JSON.stringify([...selected])); } catch (e) {}
    }

    function setPart(part, on) {
      if (on) {
        selected.add(part);
      } else {
        selected.delete(part);
        silence(part);
      }
    }

    function showParts() {
      partBtns.forEach(btn => btn.classList.toggle('on', selected.has(Number(btn.dataset.part))));
      allBtn.classList.toggle('on', selected.size === ALL_PARTS.length);
    }

    function showNote(part, text) {
      const btn = partBtns[part - 1];
      btn.querySelector('.note').innerText = text;
      btn.classList.toggle('singing', text !== "--");
    }

    partBtns.forEach(btn => {
      btn.onclick = () => {
        const part = Number(btn.dataset.part);
        setPart(part, !selected.has(part));
        saveParts();
        showParts();
      };
    });

    allBtn.onclick = () => {
      const on = selected.size < ALL_PARTS.length;
      ALL_PARTS.forEach(part => setPart(part, on));
      saveParts();
      showParts();
    };

    enableBtn.onclick = () => {
      if (!audioCtx) {
        audioCtx = new (window.AudioContext || window.webkitAudioContext)();
        // Master volume and limiter, so four parts together do not distort
        masterOut = audioCtx.createGain();
        masterOut.gain.value = 0.6;
        const limiter = audioCtx.createDynamicsCompressor();
        limiter.threshold.value = -6;
        limiter.ratio.value = 20;
        limiter.attack.value = 0.003;
        masterOut.connect(limiter);
        limiter.connect(audioCtx.destination);
        audioCtx.onstatechange = showAudioState;
      }
      wakeUp();
    };

    function showAudioState() {
      audioSamples = [];  // The audio clock stops while the sound is paused
      const running = audioCtx.state === 'running';
      enableBtn.innerText = running ? "Audio Enabled ✓" : "Tap to Resume Audio";
      enableBtn.classList.toggle('on', running);
    }

    // Restart the sound and the keep-awake video, either of which a phone may pause
    function wakeUp() {
      if (!audioCtx) return;
      if (audioCtx.state !== 'running') audioCtx.resume().catch(() => {});
      if (noSleepEl.paused) noSleepEl.play().catch(() => {});
      showAudioState();
    }

    // Keep the video moving by jumping back, as NoSleep.js does
    noSleepEl.ontimeupdate = () => {
      if (noSleepEl.currentTime > 0.5) noSleepEl.currentTime = Math.random() * 0.4;
    };
    noSleepEl.onended = wakeUp;
    document.addEventListener('click', wakeUp);

    // --- Keeping time with the board ---
    // Phones ask the board for its time, and use the quickest replies to work out how
    // far apart the two clocks are. Each note says what board time it should sound at.
    const PINGS_PER_SYNC = 8;
    const PING_GAP_MS = 50;
    const SYNC_EVERY_MS = 10000;
    const CLOCK_DRIFT = 0.0001;     // The most two clocks should drift apart, as a fraction
    const AUDIO_SAMPLES = 30;
    const MAX_LATE_S = 0.2;         // Skip notes later than this

    let boardClock = null;          // { offset, roundTrip, takenAt }, all in ms
    let ping = { id: 0, sentAt: 0 };
    let pingsLeft = 0;
    let pingTimer = null;
    let audioSamples = [];          // Recent gaps between the audio clock and the phone's, in seconds

    // How far out a clock reading could be by now
    function clockError(reading, now) {
      return reading.roundTrip / 2 + (now - reading.takenAt) * CLOCK_DRIFT;
    }

    // The reply is taken to have been sent halfway through the round trip
    function readClock(sentAt, receivedAt, boardTime) {
      return { offset: boardTime - (sentAt + receivedAt) / 2, roundTrip: receivedAt - sentAt, takenAt: receivedAt };
    }

    function betterClock(current, reading) {
      const now = reading.takenAt;
      return !current || clockError(reading, now) <= clockError(current, now) ? reading : current;
    }

    function sendPing() {
      if (ws.readyState !== WebSocket.OPEN) return;
      pingsLeft--;
      ping = { id: ping.id + 1, sentAt: performance.now() };
      ws.send("sync " + ping.id);
    }

    function startSync() {
      clearTimeout(pingTimer);
      pingsLeft = PINGS_PER_SYNC;
      sendPing();
    }

    function onSyncReply(msg, receivedAt) {
      if (msg.id !== ping.id) return;
      boardClock = betterClock(boardClock, readClock(ping.sentAt, receivedAt, msg.time));
      if (pingsLeft > 0) pingTimer = setTimeout(sendPing, PING_GAP_MS);
    }

    // The audio clock moves in small steps, so the largest recent gap is the most accurate
    function sampleAudioClock() {
      if (!audioCtx || audioCtx.state !== 'running') return;
      audioSamples.push(audioCtx.currentTime - performance.now() / 1000);
      if (audioSamples.length > AUDIO_SAMPLES) audioSamples.shift();
    }

    function boardToAudioTime(boardTime) {
      return (boardTime - boardClock.offset) / 1000 + Math.max(...audioSamples);
    }

    setInterval(startSync, SYNC_EVERY_MS);
    setInterval(sampleAudioClock, 100);

    // Stop the notes of one part, or of every part if none is given, including any
    // still waiting for their time
    function silence(part) {
      voices.forEach(voice => {
        if (part && voice.part !== part) return;
        const now = audioCtx.currentTime;
        if (voice.startAt > now) {
          voice.gain.disconnect();
          voice.oscs.forEach(osc => osc.stop());
          endVoice(voice);
          return;
        }
        const level = voice.gain.gain;
        const current = level.value;
        level.cancelScheduledValues(now);
        level.setValueAtTime(current, now);
        level.linearRampToValueAtTime(0, now + 0.05);
        voice.oscs.forEach(osc => osc.stop(now + 0.06));
        endVoice(voice);
      });
    }

    function endVoice(voice) {
      clearTimeout(voice.showTimer);
      voices.delete(voice);
      // Leave the display alone if this part has already moved on to another note
      if (![...voices].some(v => v.part === voice.part && v.shown)) showNote(voice.part, "--");
    }

    function playNote(part, midi, durMs, boardTime) {
      if (!audioCtx || audioCtx.state !== 'running' || !boardClock) return;
      sampleAudioClock();
      const now = audioCtx.currentTime;
      const due = boardToAudioTime(boardTime);
      if (now - due > MAX_LATE_S) return;
      const start = Math.max(now, due);
      const dur = durMs / 1000.0;
      const freq = 440 * Math.pow(2, (midi - 69) / 12);

      // Warm choir/organ blend (fundamental + soft octave)
      const osc1 = audioCtx.createOscillator();
      const osc2 = audioCtx.createOscillator();
      const gain = audioCtx.createGain();
      const octaveGain = audioCtx.createGain();

      osc1.type = 'triangle';
      osc2.type = 'sine';
      osc1.frequency.setValueAtTime(freq, start);
      osc2.frequency.setValueAtTime(freq * 2, start);
      octaveGain.gain.setValueAtTime(0.2, start);

      gain.gain.setValueAtTime(0.001, start);
      gain.gain.linearRampToValueAtTime(0.45, start + 0.04);
      gain.gain.linearRampToValueAtTime(0.4, start + Math.max(0.045, dur - 0.06));
      gain.gain.exponentialRampToValueAtTime(0.001, start + dur);

      osc1.connect(gain);
      osc2.connect(octaveGain);
      octaveGain.connect(gain);
      gain.connect(masterOut);

      const voice = { part, gain, startAt: start, shown: false, oscs: [osc1, osc2] };
      voices.add(voice);
      osc1.onended = () => { gain.disconnect(); if (voices.has(voice)) endVoice(voice); };
      voice.oscs.forEach(osc => { osc.start(start); osc.stop(start + dur + 0.02); });

      voice.showTimer = setTimeout(() => {
        voice.shown = true;
        showNote(part, NOTE_NAMES[midi % 12] + (Math.floor(midi / 12) - 1));
      }, (start - now) * 1000);
    }

    showParts();

    function onMessage(event) {
      const receivedAt = performance.now();
      const msg = JSON.parse(event.data);
      if (msg.cmd === "sync") {
        onSyncReply(msg, receivedAt);
      } else if (msg.cmd === "note" && selected.has(msg.part)) {
        playNote(msg.part, msg.midi, msg.dur, msg.at);
      } else if (msg.cmd === "song") {
        songEl.innerText = msg.title;
        statusEl.innerText = "Connected to Conductor";
      } else if (msg.cmd === "stop") {
        silence();
        statusEl.innerText = "Stopped";
      }
    }

    let ws = null;
    let retryTimer = null;
    let hiddenAt = 0;

    function connect() {
      clearTimeout(retryTimer);
      if (ws) {
        ws.onopen = ws.onclose = ws.onmessage = null;
        ws.close();
      }
      ws = new WebSocket(`ws://${location.hostname}/ws`);
      ws.onopen = () => {
        statusEl.innerText = "Connected to Conductor";
        boardClock = null;  // The board may have restarted, or the phone may have slept
        startSync();
      };
      ws.onclose = () => {
        silence();
        statusEl.innerText = "Reconnecting...";
        retryTimer = setTimeout(connect, 2000);
      };
      ws.onmessage = onMessage;
    }

    document.addEventListener('visibilitychange', () => {
      if (document.hidden) {
        hiddenAt = Date.now();
        return;
      }
      wakeUp();
      // After a sleep the old connection can look open but be dead
      if (ws.readyState !== WebSocket.OPEN || Date.now() - hiddenAt > 3000) connect();
    });

    connect();
  </script>
</body>
</html>
)rawliteral";
