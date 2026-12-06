/*
  ESP32 Azan Clock — ESP32-S3 + SH1106 1.3" OLED + DFPlayer Mini + volume knob + button
  Open-source project from the MacroLab DIY YouTube channel.

  What it does:
  - Gets today's prayer times from the free Aladhan API (aladhan.com) over WiFi.
  - Shows the next prayer and a live countdown on the OLED.
  - Plays an azan MP3 from the microSD card at each prayer time.
  - Prayer times are updated every 6 hours (and right after midnight).
    If an update fails it retries every hour (every minute if there are no times at all).
    The last good times are saved in flash, so the clock still works if WiFi drops.
  - Up to 8 azan files on the SD card (/mp3/0001.mp3 ... 0008.mp3): one is picked at
    random each time (never the same one twice in a row).
  - Optional: Fajr silent (screen only) and/or Dhuhr silent on weekdays (see SETTINGS).
  - All times are shown in 12-hour AM/PM format. Screen dims at night.
  - Volume knob with noise filtering (trimmed-mean reading + dead-band).
  - Short press = mute / unmute (saved). When muted every azan is screen only.
  - Long press 3 s = play the NEXT azan now (test). Long press again = stop.
  - Error messages on screen (WiFi / times / sound / SD), DFPlayer + OLED auto re-connect.

  Wiring:  OLED SDA=GPIO8  SCL=GPIO9  VCC=3V3  GND
           DFPlayer RX <- GPIO17 (through a 1k resistor)   DFPlayer TX -> GPIO18
           DFPlayer VCC = 5V, GND = GND, speaker on SPK1 / SPK2
           Pot (10k) wiper = GPIO1, outer legs = 3V3 and GND
           Button between GPIO2 and GND (internal pull-up)

  Libraries (Arduino Library Manager): U8g2, DFRobotDFPlayerMini, ArduinoJson (v7)
  Board: ESP32S3 Dev Module (esp32 by Espressif)

  License: MIT — free to use, change and share.
*/

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <DFRobotDFPlayerMini.h>
#include <Preferences.h>
#include <time.h>

// ================= SETTINGS =================
// 1) Your WiFi (2.4 GHz). Do NOT share your real password if you post your code.
const char* WIFI_NAME = "YOUR_WIFI";
const char* WIFI_PASS = "YOUR_PASSWORD";

// 2) Your location, in English, exactly as aladhan.com understands it.
//    Use %20 for spaces, e.g. "New%20York".  Example: CITY "London", COUNTRY "United%20Kingdom"
const char* CITY      = "YOUR_CITY";
const char* COUNTRY   = "YOUR_COUNTRY";

// 3) Calculation method (Aladhan "method" number). Pick the one used in your country:
//    1 Karachi, 2 ISNA (North America), 3 Muslim World League, 4 Umm Al-Qura (Makkah),
//    5 Egypt, 8 Gulf Region, 9 Kuwait, 10 Qatar, 11 Singapore, 12 France, 13 Turkey ...
//    Full list: see "method" on aladhan.com (Prayer Times API docs)
const int   METHOD    = 3;

// 4) Your time zone: hours from UTC (e.g. 3 for UTC+3, 1 for UTC+1, -5 for UTC-5)
//    and daylight saving (1 = add one hour in summer if your country uses DST, else 0).
const long  UTC_OFFSET_HOURS = 0;
const int   DST_HOURS        = 0;

const int  POT_PIN        = 1;
const int  MAX_VOL        = 25;         // DFPlayer max is 30
const bool POT_INVERT     = false;

const int  NUM_AZAN_FILES = 8;          // /mp3/0001.mp3 ... /mp3/0008.mp3
const bool FAJR_SILENT    = false;      // true = Fajr shows on screen only (no sound)
const bool DHUHR_SILENT_WEEKDAYS = false; // true = Dhuhr screen only on weekdays, sound on the weekend
const int  WEEKEND_DAY_1  = 5;          // weekend days for the option above:
const int  WEEKEND_DAY_2  = 6;          // 0=Sun 1=Mon 2=Tue 3=Wed 4=Thu 5=Fri 6=Sat
const unsigned long SILENT_SCREEN_MS = 5UL * 60UL * 1000UL;   // silent azan screen: 5 min

const unsigned long UPDATE_EVERY_MS = 6UL * 3600UL * 1000UL;  // normal update: 6 hours
const unsigned long RETRY_EVERY_MS  = 1UL * 3600UL * 1000UL;  // after a failed update: 1 hour

const int           BTN_PIN = 2;
const unsigned long LONG_MS = 3000;

const bool NIGHT_DIM      = true;       // dim the screen at night
const int  DIM_FROM_MIN   = 22 * 60;    // 22:00
const int  DIM_UNTIL_BEFORE_FAJR = 30;  // bright again 30 min before Fajr

const unsigned long AZAN_SCREEN_MAX = 6UL * 60UL * 1000UL;  // safety limit if "finished" event is missed
// ============================================

U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
HardwareSerial dfSerial(1);
DFRobotDFPlayerMini player;
Preferences prefs;

const char* NAMES[5] = {"Fajr", "Dhuhr", "Asr", "Maghrib", "Isha"};
int  prayerMin[5] = {0, 0, 0, 0, 0};
bool played[5]    = {false, false, false, false, false};

bool haveTimes  = false;    // we have some times (fresh or saved)
bool timesFresh = false;    // times are for today's date
long dayKey     = -1;       // year*1000 + day-of-year currently tracked
int  lastHttp   = 0;        // last API result code (200 = ok)
unsigned long lastFetchTry = 0;
unsigned long fetchWait = 0;  // time to wait after lastFetchTry
bool fetchNow = true;         // fetch as soon as WiFi is up (start-up / new day)

bool dfOK = false;
const char* soundErr = "not found";   // why sound is not OK
unsigned long lastDfCheck = 0;

bool oledOK = false;
unsigned long lastOledCheck = 0;

bool muted = false;
int  baseVolume = 0;
float potSmooth = 0;
unsigned long lastPotRead = 0, volShownUntil = 0;

int  azanIdx = -1;          // prayer currently playing (-1 = none)
bool azanPreview = false;   // true = started by long press
unsigned long azanStarted = 0;
unsigned long azanLimit = 0;  // how long the azan screen may stay
bool azanSilent = false;      // screen only, no sound
const char* silentWhy = "";
int lastTrack = 0;

bool btnDown = false, longDone = false, lastRaw = HIGH;
unsigned long lastChange = 0, btnT = 0;

volatile int wifiReason = 0;
unsigned long lastWifiTry = 0;

char toastA[24] = "", toastB[24] = "";
unsigned long toastUntil = 0;
unsigned long wakeUntil = 0;
unsigned long lastDraw = 0;
bool dimmed = false;

// ---------------- helpers ----------------
int toMin(const char* s) {
  int h = -1, m = -1;
  if (!s || sscanf(s, "%d:%d", &h, &m) != 2) return -1;
  if (h < 0 || h > 23 || m < 0 || m > 59) return -1;
  return h * 60 + m;
}

// minutes since midnight -> "4:52 AM"
void fmt12(int minutes, char* out, size_t n) {
  int h = minutes / 60, m = minutes % 60;
  const char* ap = (h < 12) ? "AM" : "PM";
  h %= 12; if (h == 0) h = 12;
  snprintf(out, n, "%d:%02d %s", h, m, ap);
}

void toast(const char* a, const char* b, unsigned long ms) {
  strncpy(toastA, a, sizeof(toastA) - 1); toastA[sizeof(toastA) - 1] = 0;
  strncpy(toastB, b, sizeof(toastB) - 1); toastB[sizeof(toastB) - 1] = 0;
  toastUntil = millis() + ms;
  wakeUntil = millis() + 10000;
}

void showMsg(const char* a, const char* b) {
  if (!oledOK) return;
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_ncenB14_tr);
  u8g2.drawStr(0, 30, a);
  u8g2.setFont(u8g2_font_6x12_tr);
  u8g2.drawStr(0, 55, b);
  u8g2.sendBuffer();
}

// ---------------- OLED check ----------------
bool oledPresent() {
  Wire.beginTransmission(0x3C);
  return Wire.endTransmission() == 0;
}

void checkOled(bool force) {
  if (!force && millis() - lastOledCheck < 5000) return;
  lastOledCheck = millis();
  bool now = oledPresent();
  if (now && !oledOK) {
    u8g2.begin();                      // (re)initialise after plug-in
    dimmed = false;
    Serial.println("OLED OK");
  } else if (!now && oledOK) {
    Serial.println("OLED NOT FOUND - check SDA 8 / SCL 9 / VCC / GND");
  }
  oledOK = now;
}

// ---------------- WiFi ----------------
void onWifiEvent(arduino_event_id_t event, arduino_event_info_t info) {
  if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    wifiReason = info.wifi_sta_disconnected.reason;
    Serial.print("WiFi disconnected, reason: "); Serial.println((int)wifiReason);
  } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
    wifiReason = 0;
    Serial.println("WiFi connected");
  }
}

const char* wifiProblem() {
  switch (wifiReason) {
    case 0:   return "connecting...";
    case 201: return "network not found";
    case 2: case 15: case 202: case 204: return "wrong password?";
    case 203: return "cannot join network";
    default:  return "check router";
  }
}

void drawWifiIcon(int x, int y, bool ok) {
  u8g2.drawDisc(x, y, 1);
  u8g2.drawCircle(x, y, 4,  U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  u8g2.drawCircle(x, y, 7,  U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  u8g2.drawCircle(x, y, 10, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  if (!ok) u8g2.drawLine(x - 10, y - 10, x + 10, y + 1);
}

// ---------------- prayer times ----------------
void saveTimes(long key) {
  prefs.putLong("tkey", key);
  prefs.putBytes("tmin", prayerMin, sizeof(prayerMin));
}

// loads saved times; returns the day key they belong to (-1 if none)
long loadTimes() {
  long key = prefs.getLong("tkey", -1);
  if (key < 0) return -1;
  int tmp[5];
  if (prefs.getBytes("tmin", tmp, sizeof(tmp)) != sizeof(tmp)) return -1;
  for (int i = 0; i < 5; i++) if (tmp[i] < 0 || tmp[i] >= 1440) return -1;
  memcpy(prayerMin, tmp, sizeof(tmp));
  return key;
}

bool fetchTimes(const struct tm& t) {
  char url[200];
  snprintf(url, sizeof(url),
           "https://api.aladhan.com/v1/timingsByCity/%02d-%02d-%04d?city=%s&country=%s&method=%d",
           t.tm_mday, t.tm_mon + 1, t.tm_year + 1900, CITY, COUNTRY, METHOD);

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  http.setConnectTimeout(8000);
  http.setTimeout(8000);
  bool ok = false;
  int code = -1;
  if (http.begin(client, url)) {
    code = http.GET();
    if (code == 200) {
      JsonDocument filter;
      filter["data"]["timings"] = true;
      JsonDocument doc;
      DeserializationError e = deserializeJson(doc, http.getString(), DeserializationOption::Filter(filter));
      JsonObject tim = doc["data"]["timings"];
      int v[5] = {
        toMin(tim["Fajr"]), toMin(tim["Dhuhr"]), toMin(tim["Asr"]),
        toMin(tim["Maghrib"]), toMin(tim["Isha"])
      };
      bool valid = !e;
      for (int i = 0; i < 5 && valid; i++) {
        if (v[i] < 0) valid = false;
        if (i > 0 && v[i] <= v[i - 1]) valid = false;   // must be in order
      }
      if (valid) { memcpy(prayerMin, v, sizeof(v)); ok = true; }
      else code = 900;                                  // our code: bad data
    }
    http.end();
  }
  lastHttp = code;
  Serial.print("Fetch "); Serial.print(url); Serial.print(" -> "); Serial.println(code);
  return ok;
}

// index of the next prayer and seconds left until it
int nextPrayer(long nowS, long& remS) {
  for (int i = 0; i < 5; i++) {
    long ps = prayerMin[i] * 60L;
    if (ps > nowS) { remS = ps - nowS; return i; }
  }
  remS = prayerMin[0] * 60L + 86400L - nowS;   // tomorrow's Fajr (today's time as estimate)
  return 0;
}

// ---------------- sound ----------------
void applyVolume() {
  if (dfOK) player.volume(muted ? 0 : baseVolume);
}

bool startPlayer(bool doReset) {
  if (!player.begin(dfSerial, true, doReset)) return false;
  player.setTimeOut(500);
  delay(200);
  // begin() without reset always says "OK", so ask the module something to be sure
  if (!doReset && player.readVolume() < 0) return false;
  applyVolume();
  return true;
}

void stopAzan() {
  if (dfOK && !azanSilent) player.stop();
  azanIdx = -1;
  azanPreview = false;
  azanSilent = false;
}

// random file 1..NUM_AZAN_FILES, never the same as last time
int pickTrack() {
  if (NUM_AZAN_FILES <= 1) return 1;
  int tr;
  do { tr = 1 + (int)(esp_random() % NUM_AZAN_FILES); } while (tr == lastTrack);
  lastTrack = tr;
  return tr;
}

// returns why this scheduled azan is silent, or nullptr if it plays with sound
// wday: 0=Sun 1=Mon ... 5=Fri 6=Sat
const char* silentReason(int idx, int wday) {
  if (idx == 0 && FAJR_SILENT) return "Silent: sleep time";
  if (idx == 1 && DHUHR_SILENT_WEEKDAYS && wday != WEEKEND_DAY_1 && wday != WEEKEND_DAY_2) return "Silent: weekday";
  return nullptr;
}

// why = reason to stay silent (nullptr = play sound)
void playAzan(int idx, bool preview, const char* why) {
  azanIdx = idx;
  azanPreview = preview;
  azanStarted = millis();
  wakeUntil = millis() + 10000;
  azanSilent = (why != nullptr) || muted;
  silentWhy = why ? why : (muted ? "MUTED - no sound" : "");

  Serial.print(preview ? "AZAN (next, by button): " : "AZAN: ");
  Serial.print(NAMES[idx]);

  if (azanSilent) {
    Serial.print("  [silent: "); Serial.print(silentWhy); Serial.println("]");
    azanLimit = preview ? 10000 : SILENT_SCREEN_MS;
    return;
  }
  if (dfOK) {
    applyVolume();
    int tr = pickTrack();
    player.playMp3Folder(tr);
    Serial.print("  file "); Serial.println(tr);
    azanLimit = AZAN_SCREEN_MAX;            // closes earlier when the "finished" event comes
  } else {
    Serial.println("  [sound module error]");
    azanLimit = preview ? 10000 : SILENT_SCREEN_MS;
  }
}

// reads events from the DFPlayer (finished, SD card removed, errors)
void handlePlayer() {
  if (!dfOK || !player.available()) return;
  uint8_t type = player.readType();
  int value = player.read();
  switch (type) {
    case DFPlayerPlayFinished:
      Serial.println("Azan finished");
      soundErr = "";                                   // it played, so SD + file are fine
      if (azanIdx >= 0 && !azanSilent) { azanIdx = -1; azanPreview = false; }
      break;
    case DFPlayerCardRemoved:
      soundErr = "SD card removed";
      Serial.println("SD card removed");
      toast("Sound error", "SD card removed", 4000);
      break;
    case DFPlayerCardInserted:
    case DFPlayerCardOnline:
      soundErr = "";
      Serial.println("SD card OK");
      break;
    case DFPlayerError:
      Serial.print("DFPlayer error: "); Serial.println(value);
      if (value == FileMismatch || value == FileIndexOut) soundErr = "azan file missing";
      else if (value == Busy) soundErr = "SD card not found";
      else break;
      // azan could not play: keep its name on screen 10 s more with the error, then close
      if (azanIdx >= 0 && !azanSilent) azanLimit = millis() - azanStarted + 10000;
      break;
    default: break;
  }
}

// every 30 s: reconnect DFPlayer if it was lost, or check it still answers
void checkPlayer() {
  if (millis() - lastDfCheck < 30000) return;
  lastDfCheck = millis();
  if (azanIdx >= 0) return;                 // do not disturb while playing
  if (!dfOK) {
    if (startPlayer(false)) {
      dfOK = true; soundErr = "";
      Serial.println("DFPlayer reconnected");
    }
  } else if (player.readVolume() < 0) {
    dfOK = false; soundErr = "no answer";
    Serial.println("DFPlayer not answering - check wires/5V");
  }
}

// ---------------- knob ----------------
// 24 readings, drop the 4 lowest and 4 highest (speaker noise spikes), average the rest
int readPot() {
  int r[24];
  for (int i = 0; i < 24; i++) r[i] = analogRead(POT_PIN);
  for (int i = 1; i < 24; i++) {            // small insertion sort
    int k = r[i], j = i - 1;
    while (j >= 0 && r[j] > k) { r[j + 1] = r[j]; j--; }
    r[j + 1] = k;
  }
  long sum = 0;
  for (int i = 4; i < 20; i++) sum += r[i];
  int v = sum / 16;
  return POT_INVERT ? 4095 - v : v;
}

int potToVolume(float x) {
  float step = 4095.0f / MAX_VOL;
  int v = (int)(x / step + 0.5f);
  return constrain(v, 0, MAX_VOL);
}

void handlePot() {
  unsigned long now = millis();
  if (now - lastPotRead < 25) return;
  lastPotRead = now;
  bool playing = (azanIdx >= 0 && !azanSilent);        // speaker on = more electrical noise
  potSmooth += (readPot() - potSmooth) * (playing ? 0.12f : 0.15f);
  int cand = potToVolume(potSmooth);
  float step = 4095.0f / MAX_VOL;
  float band = playing ? 1.6f : 1.2f;                  // dead-band always, bigger while playing
  static int stableCount = 0;
  if (cand != baseVolume && fabsf(potSmooth - baseVolume * step) > step * band) stableCount++;
  else stableCount = 0;
  if (stableCount >= (playing ? 6 : 4)) {              // must stay changed ~0.1 s (0.15 s while playing)
    stableCount = 0;
    baseVolume = cand;
    applyVolume();
    volShownUntil = now + 1500;
    wakeUntil = now + 10000;
    Serial.print("VOLUME: "); Serial.println(baseVolume);
  }
}

void drawVolumeOverlay() {
  if (millis() >= volShownUntil) return;
  char b[24];
  snprintf(b, sizeof(b), muted ? "Volume %d  MUTE" : "Volume %d", baseVolume);
  u8g2.setDrawColor(0); u8g2.drawBox(6, 14, 116, 38);
  u8g2.setDrawColor(1); u8g2.drawFrame(6, 14, 116, 38);
  u8g2.setFont(u8g2_font_6x12_tr);
  u8g2.drawStr(12, 28, b);
  u8g2.drawFrame(12, 34, 104, 12);
  u8g2.drawBox(12, 34, 104 * baseVolume / MAX_VOL, 12);
}

// ---------------- button ----------------
void toggleMute() {
  muted = !muted;
  prefs.putBool("muted", muted);
  applyVolume();
  Serial.print("BUTTON: muted = "); Serial.println(muted ? "YES" : "NO");
  char b[24];
  snprintf(b, sizeof(b), "volume %d", muted ? 0 : baseVolume);
  toast(muted ? "Muted" : "Sound ON", b, 1200);
}

// long press: stop the azan if it is playing, otherwise play the NEXT azan now
void longPress() {
  if (azanIdx >= 0) {
    Serial.println("BUTTON long: stop");
    stopAzan();
    toast("Azan stopped", "", 1000);
    return;
  }
  struct tm t;
  if (!haveTimes || !getLocalTime(&t, 50)) {
    toast("No times yet", "wait for WiFi", 2000);
    return;
  }
  long rem;
  int idx = nextPrayer(t.tm_hour * 3600L + t.tm_min * 60L + t.tm_sec, rem);
  playAzan(idx, true, nullptr);              // button = always with sound (unless muted)
}

void handleButton() {
  bool raw = digitalRead(BTN_PIN);
  unsigned long now = millis();
  if (raw != lastRaw) { lastRaw = raw; lastChange = now; }
  if (now - lastChange < 30) return;

  bool down = (raw == LOW);
  if (down && !btnDown) {
    btnDown = true; btnT = now; longDone = false;
    wakeUntil = now + 10000;
  } else if (!down && btnDown) {
    btnDown = false;
    if (!longDone) toggleMute();
  }
  if (btnDown && !longDone && now - btnT >= LONG_MS) {
    longDone = true;
    longPress();
  }
}

// ---------------- screen ----------------
// rotates warnings on the bottom line; returns nullptr when all is fine
const char* currentWarning(bool wifiOk) {
  static char w[24];
  const char* list[4]; int n = 0;
  if (!dfOK || soundErr[0]) list[n++] = "sound";
  if (muted)                list[n++] = "muted";
  if (!wifiOk)               list[n++] = "wifi";
  if (!timesFresh)           list[n++] = "times";
  if (n == 0) return nullptr;
  // show the normal line for 3 s, then each warning for 3 s
  int slot = (millis() / 3000) % (n + 1);
  if (slot == 0) return nullptr;
  const char* k = list[slot - 1];
  if (k[0] == 'm') snprintf(w, sizeof(w), "Sound OFF (muted)");
  else if (k[0] == 's') snprintf(w, sizeof(w), "! Sound: %s", dfOK ? soundErr : (soundErr[0] ? soundErr : "error"));
  else if (k[0] == 'w') snprintf(w, sizeof(w), "! WiFi: %s", wifiProblem());
  else if (lastHttp == 900) snprintf(w, sizeof(w), "! Times: bad data");
  else snprintf(w, sizeof(w), "! Old times (%d)", lastHttp);
  return w;
}

void setDim(bool on) {
  if (on == dimmed) return;
  dimmed = on;
  u8g2.setContrast(on ? 1 : 255);
}

void drawToast() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_ncenB14_tr);
  u8g2.drawStr(0, 30, toastA);
  u8g2.setFont(u8g2_font_6x12_tr);
  u8g2.drawStr(0, 55, toastB);
  u8g2.sendBuffer();
}

void render(const struct tm& t) {
  if (!oledOK) return;
  long nowS = t.tm_hour * 3600L + t.tm_min * 60L + t.tm_sec;
  bool wifiOk = (WiFi.status() == WL_CONNECTED);

  if (NIGHT_DIM) {
    int nowM = t.tm_hour * 60 + t.tm_min;
    bool night = nowM >= DIM_FROM_MIN || nowM < prayerMin[0] - DIM_UNTIL_BEFORE_FAJR;
    setDim(night && millis() > wakeUntil && azanIdx < 0);
  }

  if (millis() < toastUntil) { drawToast(); return; }

  if (azanIdx >= 0) {                                   // azan screen
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_6x12_tr);
    char top[24], hm[12];
    fmt12(prayerMin[azanIdx], hm, sizeof(hm));
    snprintf(top, sizeof(top), "%s %s", azanPreview ? "Next azan" : "Azan time", hm);
    u8g2.drawStr(0, 12, top);
    u8g2.setFont(u8g2_font_ncenB18_tr);
    u8g2.drawStr(0, 44, NAMES[azanIdx]);
    u8g2.setFont(u8g2_font_6x12_tr);
    if (azanSilent) u8g2.drawStr(0, 62, silentWhy);
    else if (!dfOK || soundErr[0]) {
      char e[28]; snprintf(e, sizeof(e), "! %s", soundErr[0] ? soundErr : "Sound error");
      u8g2.drawStr(0, 62, e);
    }
    else if (azanPreview) u8g2.drawStr(0, 62, "hold 3s to stop");
    drawVolumeOverlay();
    u8g2.sendBuffer();
    return;
  }

  long rem;
  int idx = nextPrayer(nowS, rem);
  char cd[16], bottom[32];
  snprintf(cd, sizeof(cd), "%02ld:%02ld:%02ld", rem / 3600, (rem % 3600) / 60, rem % 60);
  const char* warn = currentWarning(wifiOk);
  if (warn) snprintf(bottom, sizeof(bottom), "%s", warn);
  else {
    char a[12], b[12];
    fmt12(prayerMin[idx], a, sizeof(a));
    fmt12(t.tm_hour * 60 + t.tm_min, b, sizeof(b));
    snprintf(bottom, sizeof(bottom), "%s  now %s", a, b);
    if (strlen(bottom) > 21) snprintf(bottom, sizeof(bottom), "%s now %s", a, b);  // fit 128 px
  }

  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_ncenB14_tr);
  u8g2.drawStr(0, 16, NAMES[idx]);
  drawWifiIcon(116, 11, wifiOk);
  u8g2.setFont(u8g2_font_logisoso20_tn);
  u8g2.drawStr(0, 46, cd);
  u8g2.setFont(u8g2_font_6x12_tr);
  u8g2.drawStr(0, 62, bottom);
  drawVolumeOverlay();
  u8g2.sendBuffer();
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  delay(500);
  pinMode(BTN_PIN, INPUT_PULLUP);
  analogReadResolution(12);
  potSmooth = readPot();
  baseVolume = potToVolume(potSmooth);

  prefs.begin("azan", false);
  muted = prefs.getBool("muted", false);

  Wire.setPins(8, 9);
  Wire.begin();
  checkOled(true);
  if (oledOK) u8g2.begin();
  showMsg("Azan Clock", "starting...");

  dfSerial.begin(9600, SERIAL_8N1, 18, 17);   // RX=18, TX=17
  delay(1500);
  if (startPlayer(true)) { dfOK = true; soundErr = ""; Serial.println("DFPlayer OK"); }
  else { Serial.println("DFPlayer FAILED - check 5V/GND, TX/RX, SD card"); showMsg("Sound error", "check DFPlayer/SD"); delay(2500); }
  lastDfCheck = millis();

  showMsg("WiFi...", "connecting");
  WiFi.mode(WIFI_STA);
  WiFi.onEvent(onWifiEvent);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_NAME, WIFI_PASS);
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) delay(300);
  if (WiFi.status() == WL_CONNECTED) { showMsg("WiFi OK", "connected"); delay(800); }
  else { showMsg("No WiFi", wifiProblem()); delay(3000); }

  configTime(UTC_OFFSET_HOURS * 3600L, DST_HOURS * 3600, "pool.ntp.org", "time.google.com");
  showMsg("Time sync", "please wait");
}

void loop() {
  handleButton();
  handlePot();
  handlePlayer();
  checkPlayer();
  checkOled(false);

  if (WiFi.status() != WL_CONNECTED && millis() - lastWifiTry > 30000) {
    lastWifiTry = millis();
    WiFi.reconnect();
  }

  if (millis() - lastDraw < 200) { delay(5); return; }
  lastDraw = millis();

  struct tm t;
  if (!getLocalTime(&t, 10) || t.tm_year < 120) {
    if (WiFi.status() != WL_CONNECTED) showMsg("No WiFi", wifiProblem());
    else                               showMsg("Time sync", "waiting...");
    return;
  }

  // ---- new day (also first run): reset azans, load saved times, ask for new ones ----
  long key = (t.tm_year + 1900) * 1000L + t.tm_yday;
  if (key != dayKey) {
    dayKey = key;
    for (int i = 0; i < 5; i++) played[i] = false;
    timesFresh = false;
    fetchNow = true;                      // get the new day's times right away
    long saved = loadTimes();
    if (saved >= 0) { haveTimes = true; timesFresh = (saved == key); }
    // prayers already more than 2 min in the past today will not play
    long nowS = t.tm_hour * 3600L + t.tm_min * 60L + t.tm_sec;
    if (haveTimes) for (int i = 0; i < 5; i++) if (nowS >= prayerMin[i] * 60L + 120) played[i] = true;
    Serial.print("New day "); Serial.print(key); Serial.println(timesFresh ? " (saved times are today's)" : "");
  }

  // ---- update times: every 6 h; after a failure every 1 h (every 1 min if no times at all) ----
  if (WiFi.status() == WL_CONNECTED && azanIdx < 0 &&
      (fetchNow || millis() - lastFetchTry >= fetchWait)) {
    fetchNow = false;
    lastFetchTry = millis();
    if (oledOK && !haveTimes) showMsg("Prayer", "getting times...");
    if (fetchTimes(t)) {
      haveTimes = true; timesFresh = true;
      saveTimes(dayKey);
      fetchWait = UPDATE_EVERY_MS;
      long nowS = t.tm_hour * 3600L + t.tm_min * 60L + t.tm_sec;
      for (int i = 0; i < 5; i++) if (nowS >= prayerMin[i] * 60L + 120) played[i] = true;
      Serial.println("Times updated, next update in 6 h");
    } else {
      fetchWait = haveTimes ? RETRY_EVERY_MS : 60000UL;
      Serial.println(haveTimes ? "Update failed, retry in 1 h" : "No times, retry in 1 min");
    }
  }

  if (!haveTimes) {
    if (WiFi.status() != WL_CONNECTED) showMsg("No WiFi", wifiProblem());
    else {
      char b[24]; snprintf(b, sizeof(b), "error %d, retrying", lastHttp);
      showMsg("No times", b);
    }
    return;
  }

  // ---- azan at prayer time (2-minute window) ----
  long nowS = t.tm_hour * 3600L + t.tm_min * 60L + t.tm_sec;
  for (int i = 0; i < 5; i++) {
    long ps = prayerMin[i] * 60L;
    if (!played[i] && nowS >= ps && nowS < ps + 120) {
      played[i] = true;
      if (azanIdx >= 0) stopAzan();
      playAzan(i, false, silentReason(i, t.tm_wday));
    }
  }
  if (azanIdx >= 0 && millis() - azanStarted > azanLimit) { azanIdx = -1; azanPreview = false; azanSilent = false; }

  render(t);
}
