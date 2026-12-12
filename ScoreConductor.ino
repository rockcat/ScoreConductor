#include <WiFi.h>
#include <DNSServer.h>
#include <ESPAsyncWebServer.h>
#include <TFT_eSPI.h>
#include "carols.h"
#include "nosleep_video.h"
#include "battery.h"
#include "connectivity_checks.h"
extern "C" {
  #include "qrcode.h"
}
// T-Display-S3 Pins
#define BTN_MODE 0    // Left button: short = next carol, long = toggle QR
#define BTN_PLAY 14   // Right button: Play / Stop
#define TFT_BL   38
#define PIN_POWER_ON 15  // Must be high for the screen to work on battery

#define QR_XPOS 6
#define QR_WIFI_COLOUR TFT_NAVY    // QR colours must be dark, so phones can scan them
#define QR_APP_COLOUR  TFT_MAROON
#define TEXT_XPOS 168
#define BATTERY_YPOS 102

#define QR_APP_SHOW_MS 20000  // Show the app QR code for this long after a phone joins
#define LOOP_GAP_MS 1500  // Pause before a carol repeats
#define MAX_PHONES 10     // The most the ESP32 Wi-Fi network allows


const char* ssid = "Christmas Songs";
const char* password = "carols123";

TFT_eSPI tft = TFT_eSPI();
DNSServer dnsServer;
AsyncWebServer server(80);
AsyncWebSocket ws("/ws");

int currentCarol = 0;

// UI & Playback State
bool showUrlQR = false;     // false = Wi-Fi QR, true = http://192.168.4.1 QR
bool isPlaying = false;
unsigned long playStartTime = 0;
int nextNoteIndex = 0;
volatile bool phoneJoined = false;  // Set by network events, as below
bool qrAutoSwitched = false;        // App QR code is showing because a phone joined
unsigned long qrSwitchedAt = 0;
volatile bool screenDirty = false;  // Set by network events; loop() does the drawing
int batteryMv = 0;
unsigned long lastBatteryCheck = 0;

// Button Debounce & Long-Press Tracking
bool lastPlayBtn = HIGH;
bool lastModeBtn = HIGH;
unsigned long modePressStart = 0;
bool modeLongHandled = false;

// Mobile Browser Synth Client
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

void drawQR(int xOffset, int yOffset, int scale, const char* payload, uint16_t colour) {
  QRCode qrcode;
  uint8_t qrcodeData[qrcode_getBufferSize(3)];
  qrcode_initText(&qrcode, qrcodeData, 3, ECC_LOW, payload);
  int totalSize = (qrcode.size + 2) * scale;

  tft.fillRect(xOffset - scale, yOffset - scale, totalSize, totalSize, TFT_WHITE);
  for (uint8_t y = 0; y < qrcode.size; y++) {
    for (uint8_t x = 0; x < qrcode.size; x++) {
      if (qrcode_getModule(&qrcode, x, y)) {
        tft.fillRect(xOffset + x * scale, yOffset + y * scale, scale, scale, colour);
      }
    }
  }
}

// Time at which the last note of a carol finishes
uint32_t carolLengthMs(const Carol& carol) {
  uint32_t end = 0;
  for (int i = 0; i < carol.count; i++) {
    end = max(end, carol.notes[i].startMs + carol.notes[i].durMs);
  }
  return end;
}

void broadcastSongTitle() {
  char buf[64];
  snprintf(buf, sizeof(buf), "{\"cmd\":\"song\",\"title\":\"%s\"}", playlist[currentCarol].title);
  ws.textAll(buf);
}

// Draws only its own row, so it can refresh without redrawing the screen
void drawBattery() {
  char level[12];
  uint16_t colour = TFT_GREEN;
  if (batteryMv > BATTERY_USB_MV) {
    strcpy(level, "USB power");
  } else {
    int percent = batteryPercent(batteryMv);
    snprintf(level, sizeof(level), "%d%%", percent);
    if (percent <= 10) colour = TFT_RED;
    else if (percent <= 25) colour = TFT_ORANGE;
  }
  tft.setTextSize(1);
  tft.setTextColor(colour, TFT_BLACK);
  tft.setCursor(TEXT_XPOS, BATTERY_YPOS);
  tft.printf("Battery: %-9s", level);  // Padded to overwrite the previous text
}

void updateScreen() {
  tft.fillScreen(TFT_BLACK);
  // Left Half: Song Selector & Status (x: 0..158)
  tft.setTextSize(1);

  // top button
  tft.setTextColor(isPlaying ? TFT_GREEN : TFT_RED, TFT_BLACK);
  tft.setCursor(TEXT_XPOS, 6);
  tft.println(isPlaying ? "PLAYING     STOP =>" : 
                          "READY       PLAY =>");


  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.setCursor(TEXT_XPOS, 22);
  tft.setTextSize(strlen(playlist[currentCarol].title) > 12 ? 1 : 2);  // Shrink long titles to fit
  tft.println(playlist[currentCarol].title);

  tft.setTextSize(1);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setCursor(TEXT_XPOS, 48);
  tft.printf("WiFi: %s", ssid);
  tft.setCursor(TEXT_XPOS, 61);
  tft.printf("Pass: %s", password);
  
  tft.setTextSize(2);
  tft.setTextColor(TFT_ORANGE, TFT_BLACK);
  tft.setCursor(TEXT_XPOS, 80);
  tft.printf("%d Phones", ws.count());

  drawBattery();

  tft.setTextSize(1);

  tft.setTextColor(TFT_WHITE, showUrlQR ? QR_APP_COLOUR : QR_WIFI_COLOUR);  // Match the QR code
  tft.setCursor(TEXT_XPOS, 115);
  tft.println(showUrlQR ? "QR: 2. App" : "QR: 1. Join WiFi");
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.setCursor(TEXT_XPOS, 130);
  tft.println("Long Press: Switch QR");
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.setCursor(TEXT_XPOS, 145);
  tft.printf("Carol %d/%d NEXT SONG =>", currentCarol + 1, numCarols);



  // Right Half: QR Code (29x29 at scale 5 = 145x145px)
  if (showUrlQR) {
    drawQR(QR_XPOS, 12, 5, "http://192.168.4.1", QR_APP_COLOUR);
  } else {
    char wifiPayload[80];
    snprintf(wifiPayload, sizeof(wifiPayload), "WIFI:T:WPA;S:%s;P:%s;;", ssid, password);
    drawQR(QR_XPOS, 12, 5, wifiPayload, QR_WIFI_COLOUR);
  }
}

void onWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len) {
  if (type == WS_EVT_CONNECT) {
    char buf[64];
    snprintf(buf, sizeof(buf), "{\"cmd\":\"song\",\"title\":\"%s\"}", playlist[currentCarol].title);
      client->text(buf);
    screenDirty = true;
  } else if (type == WS_EVT_DISCONNECT) {
    screenDirty = true;
  }
}

void sendPage(AsyncWebServerRequest *request) {
  if (isAppleCheck(request)) {
    request->send(200, "text/html", APPLE_SUCCESS);
  } else {
    request->send(200, "text/html", index_html);
  }
}

// Show the app QR code for a while after a phone joins, then go back to the Wi-Fi one
void updateAutoQR() {
  if (phoneJoined) {
    phoneJoined = false;
    if (!showUrlQR || qrAutoSwitched) {
      screenDirty = !showUrlQR || screenDirty;
      showUrlQR = true;
      qrAutoSwitched = true;
      qrSwitchedAt = millis();
    }
  } else if (qrAutoSwitched && millis() - qrSwitchedAt > QR_APP_SHOW_MS) {
    qrAutoSwitched = false;
    showUrlQR = false;
    screenDirty = true;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(BTN_MODE, INPUT_PULLUP);
  pinMode(BTN_PLAY, INPUT_PULLUP);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);

  tft.init();
  tft.setRotation(1);
  WiFi.onEvent([](arduino_event_id_t event) { phoneJoined = true; }, ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED);
  WiFi.softAP(ssid, password, 1, 0, MAX_PHONES);
  dnsServer.start(53, "*", WiFi.softAPIP());
  ws.onEvent(onWsEvent);
  server.addHandler(&ws);
  addConnectivityChecks(server);
  server.on("/", HTTP_GET, sendPage);
  server.onNotFound([](AsyncWebServerRequest *request) {
    if (isAppleCheck(request)) sendPage(request);
    else request->send(404);
  });
  server.begin();
  batteryMv = readBatteryMv();
  updateScreen();
}

void loop() {
  dnsServer.processNextRequest();
  ws.cleanupClients(MAX_PHONES);
  updateAutoQR();

  if (screenDirty) {
    screenDirty = false;
    updateScreen();
  }
  if (millis() - lastBatteryCheck > BATTERY_CHECK_MS) {
    lastBatteryCheck = millis();
    batteryMv = readBatteryMv();
    drawBattery();
  }

  // Handle Button 0 (Left): Short press = Next Carol, Long press = Toggle QR
  bool modeBtn = digitalRead(BTN_MODE);
  if (lastModeBtn == HIGH && modeBtn == LOW) {
    modePressStart = millis();
    modeLongHandled = false;
  } else if (modeBtn == LOW && !modeLongHandled && (millis() - modePressStart > 600)) {
    showUrlQR = !showUrlQR;
    qrAutoSwitched = false;  // Stay on the code chosen by hand
    modeLongHandled = true;
    updateScreen();
  } else if (lastModeBtn == LOW && modeBtn == HIGH) {
    if (!modeLongHandled && (millis() - modePressStart > 40)) {
      ws.textAll("{\"cmd\":\"stop\"}");  // Silence the old carol's notes
      currentCarol = (currentCarol + 1) % numCarols;
      // If already playing, carry on with the new carol from its start
      playStartTime = millis();
      nextNoteIndex = 0;
      broadcastSongTitle();
      updateScreen();
    }
  }
  lastModeBtn = modeBtn;
  // Handle Button 14 (Right): Play / Stop
  bool playBtn = digitalRead(BTN_PLAY);
  if (lastPlayBtn == HIGH && playBtn == LOW) {
    delay(40);
    isPlaying = !isPlaying;
    if (isPlaying) {
      playStartTime = millis();
      nextNoteIndex = 0;
      broadcastSongTitle();
    } else {
      ws.textAll("{\"cmd\":\"stop\"}");
    } 
    updateScreen();
  }
  lastPlayBtn = playBtn;
  // Note Playback Scheduler
  if (isPlaying) {
    unsigned long elapsed = millis() - playStartTime;
    const NoteEvent* activeNotes = playlist[currentCarol].notes;
    int totalNotes = playlist[currentCarol].count;
    while (nextNoteIndex < totalNotes && activeNotes[nextNoteIndex].startMs <= elapsed) {
      const NoteEvent &n = activeNotes[nextNoteIndex];
      char buf[64];
      snprintf(buf, sizeof(buf), "{\"cmd\":\"note\",\"part\":%d,\"midi\":%d,\"dur\":%d}", n.part, n.midiNote, n.durMs);
      ws.textAll(buf);
      nextNoteIndex++;
    }
    // Loop the carol, after a short pause, until Stop is pressed
    if (nextNoteIndex >= totalNotes && elapsed > carolLengthMs(playlist[currentCarol]) + LOOP_GAP_MS) {
      playStartTime = millis();
      nextNoteIndex = 0;
    }
  }
}


