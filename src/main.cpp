// Companion da scrivania per la Cheap Yellow Display (ESP32-2432S028R)
// Una faccina che cambia umore in base a quello che fa il tuo PC.

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include <time.h>
#include "config.h"

// ---------------------------------------------------------------
//  Hardware
// ---------------------------------------------------------------
TFT_eSPI tft;
TFT_eSprite face(&tft);   // zona della faccia, 320x200
TFT_eSprite bar(&tft);    // barra in basso, 320x40
SPIClass touchSpi(VSPI);
XPT2046_Touchscreen ts(TOUCH_CS, TOUCH_IRQ);
WebServer server(80);

const int SCREEN_W = 320;
const int FACE_H = 200;
const int BAR_H = 40;
bool spritesOk = false;

// ---------------------------------------------------------------
//  Stato
// ---------------------------------------------------------------
enum Mood { M_OFFLINE, M_CALM, M_SLEEP, M_WORK, M_HOT, M_PANIC, M_THIRSTY, M_NIGHT, M_HAPPY };
const char *MOOD_LABEL[] = {
  "PC non trovato", "Tranquillo", "Dorme", "Al lavoro", "Che caldo...",
  "PANICO!", "Ho sete", "E' tardi, a letto", "Evviva!"
};

struct Stats {
  float gpuTemp = -1;
  float gpuLoad = -1;
  float cpuLoad = -1;
  uint32_t at = 0;
  bool any = false;
} stats;

uint32_t lowLoadSince = 0;
uint32_t nextWaterAt = 0;
uint16_t waterToday = 0;
int waterDay = -1;
uint32_t happyUntil = 0;
String happyText = "";
bool infoView = false;
uint32_t infoUntil = 0;
int ldrRaw = 0;
uint32_t lastTouch = 0;

// ---------------------------------------------------------------
//  Utilita'
// ---------------------------------------------------------------
void setLed(bool r, bool g, bool b) {
  // il LED della CYD si accende con LOW
  digitalWrite(LED_R, r ? LOW : HIGH);
  digitalWrite(LED_G, g ? LOW : HIGH);
  digitalWrite(LED_B, b ? LOW : HIGH);
}

void setBacklight(uint8_t value) { ledcWrite(0, value); }

bool localTimeNow(struct tm &t) { return getLocalTime(&t, 0); }

bool isNightHour() {
  struct tm t;
  if (!localTimeNow(t)) return false;
  return t.tm_hour >= NIGHT_FROM_HOUR && t.tm_hour < NIGHT_TO_HOUR;
}

bool pcOnline(uint32_t now) { return stats.any && (now - stats.at) < STATS_TIMEOUT_MS; }

void showHappy(const String &text, uint32_t seconds) {
  happyText = text;
  happyUntil = millis() + seconds * 1000UL;
  if (happyUntil == 0) happyUntil = 1;
}

// Il chip del touch risponde al massimo 4095: un valore piu' alto vuol dire che
// non risponde nessuno (succede nel simulatore Wokwi), quindi non e' un dito.
bool fingerDown() {
  if (!ts.touched()) return false;
  TS_Point p = ts.getPoint();
  return p.x <= 4095 && p.y <= 4095;
}

void resetWater() { nextWaterAt = millis() + WATER_INTERVAL_MIN * 60UL * 1000UL; }

// ---------------------------------------------------------------
//  Umore
// ---------------------------------------------------------------
Mood computeMood(uint32_t now) {
  if (happyUntil && (int32_t)(happyUntil - now) > 0) return M_HAPPY;
  bool online = pcOnline(now);
  bool night = (ldrRaw > LDR_DARK) || isNightHour();

  if (online && stats.gpuTemp >= TEMP_PANIC) return M_PANIC;
  if (online && stats.gpuTemp >= TEMP_HOT) return M_HOT;
  if (!night && (int32_t)(now - nextWaterAt) >= 0) return M_THIRSTY;
  if (online && stats.gpuLoad >= LOAD_WORK) return M_WORK;
  if (night) return M_NIGHT;
  if (!online) return M_OFFLINE;
  if (lowLoadSince && now - lowLoadSince > IDLE_SECONDS_TO_SLEEP * 1000UL) return M_SLEEP;
  return M_CALM;
}

// Gli sprite sono a 8 bit (3 rosso, 3 verde, 2 blu): i colori vengono arrotondati,
// quindi due tinte troppo vicine diventano uguali.
uint16_t bgFor(Mood m, uint32_t t) {
  switch (m) {
    case M_CALM:    return tft.color565(18, 32, 64);
    case M_SLEEP:   return tft.color565(0, 0, 64);
    case M_NIGHT:   return tft.color565(40, 0, 64);
    case M_WORK:    return tft.color565(0, 40, 150);
    case M_HOT:     return tft.color565(220, 110, 0);
    case M_PANIC:   return ((t / 250) % 2) ? tft.color565(200, 0, 0) : tft.color565(120, 0, 0);
    case M_THIRSTY: return tft.color565(0, 90, 110);
    case M_HAPPY:   return tft.color565(20, 120, 50);
    default:        return tft.color565(80, 80, 80);
  }
}

void applyLights(Mood m, uint32_t t) {
  bool blink = (t / 400) % 2;
  switch (m) {
    case M_PANIC:   setLed(blink, false, false); break;
    case M_HOT:     setLed(true, false, false); break;
    case M_WORK:    setLed(false, false, true); break;
    case M_THIRSTY: setLed(false, blink, blink); break;
    case M_HAPPY:   setLed(false, true, false); break;
    default:        setLed(false, false, false); break;
  }
  setBacklight(m == M_NIGHT || m == M_SLEEP ? 40 : 255);
}

// ---------------------------------------------------------------
//  Disegno della faccia
// ---------------------------------------------------------------
const uint16_t WHITE = TFT_WHITE;
const uint16_t BLACK = TFT_BLACK;

void eye(int cx, int cy, int w, int h, int px, int py, int pupilR) {
  int r = min(w, h) / 2 - 2;
  if (r < 2) r = 2;
  face.fillRoundRect(cx - w / 2, cy - h / 2, w, h, r, WHITE);
  if (pupilR > 0) face.fillCircle(cx + px, cy + py, pupilR, BLACK);
}

void eyeClosed(int cx, int cy, int w) { face.fillRoundRect(cx - w / 2, cy - 4, w, 8, 4, WHITE); }

void eyeHappy(int cx, int cy, uint16_t bg) {
  // occhio a "^"
  face.fillCircle(cx, cy + 12, 28, WHITE);
  face.fillCircle(cx, cy + 24, 28, bg);
}

void mouthSmile(int cx, int cy, int r, uint16_t bg) {
  face.fillCircle(cx, cy, r, WHITE);
  face.fillCircle(cx, cy - r / 3, r, bg);
}

void mouthFrown(int cx, int cy, int r, uint16_t bg) {
  face.fillCircle(cx, cy + r, r, WHITE);
  face.fillCircle(cx, cy + r + r / 3, r, bg);
}

void mouthFlat(int cx, int cy, int w) { face.fillRoundRect(cx - w / 2, cy - 3, w, 6, 3, WHITE); }

void mouthO(int cx, int cy, int r, uint16_t bg) {
  face.fillCircle(cx, cy, r, WHITE);
  if (r > 6) face.fillCircle(cx, cy, r - 5, bg);
}

void mouthWavy(int cx, int cy, int w) {
  int step = 10;
  for (int x = -w / 2; x < w / 2; x += step) {
    int y1 = ((x / step) % 2 == 0) ? -6 : 6;
    int y2 = -y1;
    for (int k = -2; k <= 2; k++) face.drawLine(cx + x, cy + y1 + k, cx + x + step, cy + y2 + k, WHITE);
  }
}

void brow(int x1, int y1, int x2, int y2) {
  for (int k = 0; k < 5; k++) face.drawLine(x1, y1 + k, x2, y2 + k, WHITE);
}

void sweat(int x, int y) {
  uint16_t c = tft.color565(120, 200, 255);
  face.fillCircle(x, y, 7, c);
  face.fillTriangle(x - 7, y - 1, x + 7, y - 1, x, y - 16, c);
}

void zzz(uint32_t t) {
  face.setTextColor(WHITE);
  face.setTextDatum(MC_DATUM);
  for (int i = 0; i < 3; i++) {
    int phase = (t / 30 + i * 40) % 120;
    int x = 250 + phase / 3;
    int y = 90 - phase / 2;
    face.drawString(i == 1 ? "Z" : "z", x, y, phase > 60 ? 4 : 2);
  }
}

void glass(int x, int y) {
  uint16_t water = tft.color565(120, 200, 255);
  face.drawRect(x, y, 36, 50, WHITE);
  face.drawRect(x + 1, y, 34, 49, WHITE);
  face.fillRect(x + 3, y + 18, 30, 29, water);
}

void caption(const String &line1, const String &line2) {
  face.setTextColor(WHITE);
  face.setTextDatum(MC_DATUM);
  // se la scritta grande non ci sta, usa il carattere piccolo
  int font1 = face.textWidth(line1, 4) > SCREEN_W - 10 ? 2 : 4;
  if (line1.length()) face.drawString(line1, SCREEN_W / 2, 168, font1);
  if (line2.length()) face.drawString(line2, SCREEN_W / 2, 188, 2);
}

void drawFace(Mood m, uint32_t t) {
  uint16_t bg = bgFor(m, t);
  face.fillSprite(bg);

  int sx = 0, sy = 0;
  if (m == M_PANIC) { sx = random(-5, 6); sy = random(-4, 5); }
  const int ex1 = 105 + sx, ex2 = 215 + sx, ey = 75 + sy;
  bool blink = (t % 4200) < 140;
  float a = t / 1400.0f;
  int px = (int)(sinf(a) * 8);
  int py = (int)(cosf(a * 0.7f) * 5);

  switch (m) {
    case M_SLEEP:
    case M_NIGHT:
      eyeClosed(ex1, ey + 10, 56);
      eyeClosed(ex2, ey + 10, 56);
      mouthO(160 + sx, 135, 10 + (int)(sinf(t / 600.0f) * 3), bg);
      zzz(t);
      if (m == M_NIGHT) caption("", "E' tardi... domani si continua");
      break;

    case M_CALM:
      if (blink) { eyeClosed(ex1, ey, 56); eyeClosed(ex2, ey, 56); }
      else { eye(ex1, ey, 56, 64, px, py, 12); eye(ex2, ey, 56, 64, px, py, 12); }
      mouthSmile(160, 125, 30, bg);
      break;

    case M_WORK: {
      int scan = (int)(sinf(t / 250.0f) * 12);
      eye(ex1, ey + 5, 62, 40, scan, 8, 11);
      eye(ex2, ey + 5, 62, 40, scan, 8, 11);
      brow(ex1 - 32, ey - 32, ex1 + 28, ey - 24);
      brow(ex2 - 28, ey - 24, ex2 + 32, ey - 32);
      mouthFlat(160, 130, 50);
      char buf[32];
      snprintf(buf, sizeof(buf), "GPU al %d%%", (int)stats.gpuLoad);
      caption(buf, "");
      break;
    }

    case M_HOT: {
      eye(ex1, ey + 8, 56, 30, px / 2, 4, 9);
      eye(ex2, ey + 8, 56, 30, px / 2, 4, 9);
      mouthO(160, 130, 14 + (int)(sinf(t / 150.0f) * 4), bg);
      sweat(ex2 + 48, 35 + (t / 15) % 90);
      sweat(ex1 - 48, 35 + (t / 15 + 45) % 90);
      char buf[32];
      snprintf(buf, sizeof(buf), "%d gradi, che caldo", (int)stats.gpuTemp);
      caption(buf, "");
      break;
    }

    case M_PANIC: {
      eye(ex1, ey, 70, 70, 0, 0, 6);
      eye(ex2, ey, 70, 70, 0, 0, 6);
      mouthWavy(160 + sx, 135 + sy, 80);
      sweat(ex2 + 52, 30 + (t / 8) % 100);
      sweat(ex1 - 52, 30 + (t / 8 + 50) % 100);
      char buf[32];
      snprintf(buf, sizeof(buf), "%d GRADI!!", (int)stats.gpuTemp);
      caption(buf, "Spegni qualcosa!");
      break;
    }

    case M_THIRSTY:
      eye(ex1 - 10, ey, 56, 64, 10, -12, 12);
      eye(ex2 - 10, ey, 56, 64, 10, -12, 12);
      mouthO(150, 125, 9, bg);
      glass(262, 40 + (int)(sinf(t / 300.0f) * 4));
      caption("Bevi un bicchiere d'acqua", "Toccami quando hai bevuto");
      break;

    case M_HAPPY:
      eyeHappy(ex1, ey, bg);
      eyeHappy(ex2, ey, bg);
      mouthSmile(160, 118, 32, bg);
      caption(happyText, "");
      break;

    case M_OFFLINE:
    default: {
      int look = (int)(sinf(t / 900.0f) * 14);
      eye(ex1, ey, 56, 64, look, 0, 12);
      eye(ex2, ey, 56, 64, look, 0, 12);
      mouthFrown(160, 115, 22, bg);
      caption("Dov'e' il PC?", "Avvia companion_pc sul computer");
      break;
    }
  }
  face.pushSprite(0, 0);
}

void drawInfo(uint32_t now) {
  face.fillSprite(tft.color565(20, 20, 20));
  face.setTextColor(WHITE);
  face.setTextDatum(TL_DATUM);
  int y = 8;
  auto line = [&](const String &s) { face.drawString(s, 10, y, 2); y += 20; };

  line("Companion da scrivania");
  line("IP: " + WiFi.localIP().toString() + "  (" DEVICE_NAME ".local)");
  line("WiFi: " + WiFi.SSID() + "  segnale " + String(WiFi.RSSI()) + " dBm");
  struct tm t;
  if (localTimeNow(t)) {
    char buf[32];
    strftime(buf, sizeof(buf), "%d/%m %H:%M", &t);
    line(String("Ora: ") + buf);
  } else {
    line("Ora: non ancora sincronizzata");
  }
  line("Luce stanza (LDR): " + String(ldrRaw) + "  buio sopra " + String(LDR_DARK));
  line("Bicchieri d'acqua oggi: " + String(waterToday));
  if (stats.any) line("Ultimo dato dal PC: " + String((now - stats.at) / 1000) + " s fa");
  else line("Ultimo dato dal PC: mai");
  line("Tocca per tornare alla faccia");
  face.pushSprite(0, 0);
}

void drawBar(Mood m, uint32_t now) {
  bar.fillSprite(BLACK);
  bar.setTextColor(WHITE);
  bar.setTextDatum(ML_DATUM);
  if (pcOnline(now)) {
    // un valore negativo vuol dire "sensore non letto"
    auto val = [](float v) { return v < 0 ? String("--") : String((int)v); };
    bar.drawString("GPU " + val(stats.gpuTemp) + " C  " + val(stats.gpuLoad) + "%   CPU " + val(stats.cpuLoad) + "%",
                   8, BAR_H / 2, 2);
  } else {
    bar.drawString("PC: nessun dato", 8, BAR_H / 2, 2);
  }
  bar.setTextDatum(MR_DATUM);
  bar.setTextColor(tft.color565(255, 210, 0));
  bar.drawString(MOOD_LABEL[m], SCREEN_W - 8, BAR_H / 2, 2);
  bar.pushSprite(0, FACE_H);
}

// ---------------------------------------------------------------
//  Schermate senza sprite (avvio, configurazione WiFi)
// ---------------------------------------------------------------
void bootScreen(const String &l1, const String &l2, const String &l3) {
  tft.fillScreen(tft.color565(18, 32, 64));
  tft.setTextColor(WHITE);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(l1, SCREEN_W / 2, 80, 4);
  tft.drawString(l2, SCREEN_W / 2, 130, 2);
  tft.drawString(l3, SCREEN_W / 2, 155, 2);
}

// ---------------------------------------------------------------
//  Server HTTP: il PC manda i dati qui
// ---------------------------------------------------------------
void handleStats() {
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"ok\":false,\"errore\":\"JSON non valido\"}");
    return;
  }
  stats.gpuTemp = doc["gpu_temp"] | -1.0f;
  stats.gpuLoad = doc["gpu_load"] | -1.0f;
  stats.cpuLoad = doc["cpu_load"] | -1.0f;
  stats.at = millis();
  stats.any = true;
  if (stats.gpuLoad >= 0 && stats.gpuLoad < LOAD_IDLE) {
    if (!lowLoadSince) lowLoadSince = stats.at;
  } else {
    lowLoadSince = 0;
  }
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleEvent() {
  // {"text":"Nuovo follower!","seconds":6}
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"ok\":false,\"errore\":\"JSON non valido\"}");
    return;
  }
  String text = doc["text"] | "Evviva!";
  uint32_t seconds = doc["seconds"] | 6;
  if (seconds > 120) seconds = 120;
  showHappy(text, seconds);
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleStatus() {
  uint32_t now = millis();
  JsonDocument doc;
  doc["umore"] = MOOD_LABEL[computeMood(now)];
  doc["gpu_temp"] = stats.gpuTemp;
  doc["gpu_load"] = stats.gpuLoad;
  doc["cpu_load"] = stats.cpuLoad;
  doc["pc_online"] = pcOnline(now);
  doc["luce"] = ldrRaw;
  doc["acqua_oggi"] = waterToday;
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

// ---------------------------------------------------------------
//  Setup e loop
// ---------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  pinMode(LED_R, OUTPUT);
  pinMode(LED_G, OUTPUT);
  pinMode(LED_B, OUTPUT);
  setLed(false, false, false);

  tft.init();
  tft.setRotation(1);   // orizzontale
  ledcSetup(0, 5000, 8);
  ledcAttachPin(BACKLIGHT_PIN, 0);
  setBacklight(255);

  touchSpi.begin(TOUCH_CLK, TOUCH_MISO, TOUCH_MOSI, TOUCH_CS);
  ts.begin(touchSpi);
  ts.setRotation(1);

  analogSetPinAttenuation(LDR_PIN, ADC_0db);

  face.setColorDepth(8);
  bar.setColorDepth(8);
  spritesOk = face.createSprite(SCREEN_W, FACE_H) != nullptr && bar.createSprite(SCREEN_W, BAR_H) != nullptr;

#ifdef WOKWI_SIM
  // Nel simulatore Wokwi c'e' solo la rete aperta Wokwi-GUEST
  bootScreen("Simulatore", "Mi collego a Wokwi-GUEST...", "");
  WiFi.begin("Wokwi-GUEST", "", 6);
  while (WiFi.status() != WL_CONNECTED) delay(100);
#else
  // Tieni premuto lo schermo all'accensione per dimenticare il WiFi
  WiFiManager wm;
  if (ts.touched()) {
    bootScreen("Reset WiFi", "Dimentico la rete salvata...", "");
    wm.resetSettings();
    delay(1500);
  }

  bootScreen("Ciao!", "Mi collego al WiFi...", "");
  wm.setAPCallback([](WiFiManager *) {
    bootScreen("Configurami", "Dal telefono collegati al WiFi", AP_NAME " e scegli la tua rete");
  });
  wm.setConnectTimeout(20);
  if (!wm.autoConnect(AP_NAME)) {
    bootScreen("WiFi non riuscito", "Riavvio tra 5 secondi", "");
    delay(5000);
    ESP.restart();
  }
#endif

  MDNS.begin(DEVICE_NAME);
  MDNS.addService("http", "tcp", 80);
  configTzTime(TIMEZONE, "pool.ntp.org", "time.google.com");

  server.on("/stats", HTTP_POST, handleStats);
  server.on("/event", HTTP_POST, handleEvent);
  server.on("/", HTTP_GET, handleStatus);
  server.begin();

  bootScreen("Pronto!", WiFi.localIP().toString(), DEVICE_NAME ".local");
  delay(2000);
  resetWater();

  if (!spritesOk) bootScreen("Memoria piena", "Non riesco a creare la grafica", "");
}

void loop() {
  server.handleClient();
  uint32_t now = millis();

  // Luce della stanza, media di qualche lettura ogni mezzo secondo
  static uint32_t lastLdr = 0;
  if (now - lastLdr > 500) {
    lastLdr = now;
    long sum = 0;
    for (int i = 0; i < 8; i++) sum += analogRead(LDR_PIN);
    ldrRaw = sum / 8;
#ifdef WOKWI_SIM
    ldrRaw = 0;   // nel simulatore il sensore di luce non c'e': stanza sempre illuminata
#endif
  }

  // Reset del conteggio acqua a mezzanotte
  struct tm t;
  if (localTimeNow(t) && t.tm_mday != waterDay) {
    waterDay = t.tm_mday;
    waterToday = 0;
  }

  Mood m = computeMood(now);

  // Tocco: conta solo quando il dito si appoggia, non finche' resta giu'
  bool finger = fingerDown();
  bool newTouch = finger && now - lastTouch > 300;
  if (finger) lastTouch = now;
  if (newTouch) {
    if (m == M_THIRSTY) {
      waterToday++;
      resetWater();
      showHappy("Grande! " + String(waterToday) + " oggi", 4);
    } else {
      infoView = !infoView;
      infoUntil = now + 15000;
    }
  }
  if (infoView && (int32_t)(now - infoUntil) > 0) infoView = false;

  // Disegno a circa 25 fotogrammi al secondo
  static uint32_t lastFrame = 0;
  if (spritesOk && now - lastFrame > 40) {
    lastFrame = now;
    applyLights(m, now);
    if (infoView) drawInfo(now);
    else drawFace(m, now);
    drawBar(m, now);
  }
}
