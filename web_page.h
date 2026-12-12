// The page each phone opens: a synthesiser that plays the notes the board sends
#pragma once
#include <Arduino.h>
#include "nosleep_video.h"

const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Carol Player</title>
  <style>
    body { font-family: sans-serif; background: #101820; color: #fff; text-align: center; padding: 20px; }
    button { font-size: 1.2rem; font-weight: bold; color: #fff; border: none; border-radius: 10px; }
    .wide { background: #c0392b; padding: 14px 22px; margin: 10px 0; width: 100%; max-width: 340px; }
    #songTitle { font-size: 1.3rem; color: #f1c40f; margin: 10px 0; }
    #status { margin-top: 15px; color: #aaa; }
    #parts { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; max-width: 340px; margin: 10px auto; }
    #parts button { background: #2c3e50; color: #9aa7b3; padding: 14px 6px; }
    #parts button.on { background: #27ae60; color: #fff; }
    #parts .note { display: block; font-size: 1.8rem; margin-top: 6px; }
    #noSleep { position: fixed; bottom: 0; left: 0; width: 1px; height: 1px; opacity: 0.01; }
    #parts #allBtn { grid-column: 1 / 3; }
  </style>
</head>
<body>
  <h2>Carol Choir</h2>
  <div id="songTitle">Ready</div>
  <button id="enableBtn" class="wide">Tap to Enable Audio</button>
  <div>Choose one or more parts:</div>
  <div id="parts">
    <button data-part="1">Soprano<span class="note">--</span></button>
    <button data-part="2">Alto<span class="note">--</span></button>
    <button data-part="3">Tenor<span class="note">--</span></button>
    <button data-part="4">Bass<span class="note">--</span></button>
    <button id="allBtn">All Parts</button>
  </div>
  <div id="status">Connecting...</div>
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

    let audioCtx = null;
    let masterOut = null;
    const voices = new Set();  // Notes currently sounding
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
      partBtns[part - 1].querySelector('.note').innerText = text;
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
      const running = audioCtx.state === 'running';
      enableBtn.innerText = running ? "Audio Enabled ✓" : "Tap to Resume Audio";
      enableBtn.style.background = running ? "#27ae60" : "#c0392b";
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

    // Fade out the notes of one part, or of every part if none is given
    function silence(part) {
      voices.forEach(voice => {
        if (part && voice.part !== part) return;
        const now = audioCtx.currentTime;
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
      voices.delete(voice);
      // Leave the display alone if this part has already moved on to another note
      if (![...voices].some(v => v.part === voice.part)) showNote(voice.part, "--");
    }

    function playNote(part, midi, durMs) {
      if (!audioCtx || audioCtx.state !== 'running') return;
      const now = audioCtx.currentTime;
      const dur = durMs / 1000.0;
      const freq = 440 * Math.pow(2, (midi - 69) / 12);

      // Warm choir/organ blend (fundamental + soft octave)
      const osc1 = audioCtx.createOscillator();
      const osc2 = audioCtx.createOscillator();
      const gain = audioCtx.createGain();
      const octaveGain = audioCtx.createGain();

      osc1.type = 'triangle';
      osc2.type = 'sine';
      osc1.frequency.setValueAtTime(freq, now);
      osc2.frequency.setValueAtTime(freq * 2, now);
      octaveGain.gain.setValueAtTime(0.2, now);

      gain.gain.setValueAtTime(0.001, now);
      gain.gain.linearRampToValueAtTime(0.45, now + 0.04);
      gain.gain.linearRampToValueAtTime(0.4, now + Math.max(0.045, dur - 0.06));
      gain.gain.exponentialRampToValueAtTime(0.001, now + dur);

      osc1.connect(gain);
      osc2.connect(octaveGain);
      octaveGain.connect(gain);
      gain.connect(masterOut);

      const voice = { part, gain, oscs: [osc1, osc2] };
      voices.add(voice);
      osc1.onended = () => { gain.disconnect(); if (voices.has(voice)) endVoice(voice); };
      voice.oscs.forEach(osc => { osc.start(now); osc.stop(now + dur + 0.02); });

      showNote(part, NOTE_NAMES[midi % 12] + (Math.floor(midi / 12) - 1));
    }

    showParts();

    function onMessage(event) {
      const msg = JSON.parse(event.data);
      if (msg.cmd === "note" && selected.has(msg.part)) {
        playNote(msg.part, msg.midi, msg.dur);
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
      ws.onopen = () => { statusEl.innerText = "Connected to Conductor"; };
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
