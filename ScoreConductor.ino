#include <WiFi.h>
#include <DNSServer.h>
#include <ESPAsyncWebServer.h>
#include <TFT_eSPI.h>
#include "carols.h"
#include "version.h"
#include "web_page.h"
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
#define VERSION_XPOS 283  // Same row as the battery level

#define QR_APP_SHOW_MS 20000  // Show the app QR code for this long after a phone joins
#define LOOP_GAP_MS 1500  // Pause before a carol repeats
#define NOTE_LEAD_MS 250  // Send notes this early, so every phone has them before they are due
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
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.setCursor(VERSION_XPOS, BATTERY_YPOS);
  tft.print("v" APP_VERSION);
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

// A phone sends "sync <id>" to ask for the board's time. Network code calls this, so a
// busy loop() does not delay the reply.
void answerSync(AsyncWebSocketClient *client, const AwsFrameInfo *frame, const uint8_t *data, size_t len) {
  char text[20];
  if (!frame->final || frame->index != 0 || frame->len != len || len >= sizeof(text)) return;
  memcpy(text, data, len);
  text[len] = '\0';
  unsigned long id;
  if (sscanf(text, "sync %lu", &id) != 1) return;
  char buf[64];
  snprintf(buf, sizeof(buf), "{\"cmd\":\"sync\",\"id\":%lu,\"time\":%lu}", id, millis());
  client->text(buf);
}

void onWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len) {
  if (type == WS_EVT_CONNECT) {
    char buf[64];
    snprintf(buf, sizeof(buf), "{\"cmd\":\"song\",\"title\":\"%s\"}", playlist[currentCarol].title);
      client->text(buf);
    screenDirty = true;
  } else if (type == WS_EVT_DISCONNECT) {
    screenDirty = true;
  } else if (type == WS_EVT_DATA) {
    answerSync(client, (AwsFrameInfo*)arg, data, len);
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
      char buf[96];
      snprintf(buf, sizeof(buf), "{\"cmd\":\"note\",\"part\":%d,\"midi\":%d,\"dur\":%d,\"at\":%lu}",
               n.part, n.midiNote, n.durMs, playStartTime + n.startMs + NOTE_LEAD_MS);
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


