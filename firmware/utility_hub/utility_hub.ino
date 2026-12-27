// =====================================================================
//  NexHome UTILITY HUB  (ESP32 #2)
//  Water pump (ultrasonic), fan, 2 LEDs (LDR), DS3231 RTC
// =====================================================================
#include <WiFi.h>
#include <Wire.h>
#include <RTClib.h>
#include "time.h"
#include <Firebase_ESP_Client.h>
#include <addons/TokenHelper.h>
#include <addons/RTDBHelper.h>

// ======================= CONFIGURATION ==============================
// Recommended: copy config.example.h to config.h in this folder and fill it in.
// config.h is git-ignored, so your real credentials never reach GitHub.
// If config.h does not exist, the placeholder values below are used.
#if __has_include("config.h")
  #include "config.h"
#endif
#ifndef WIFI_SSID
  #define WIFI_SSID     "YOUR_WIFI_NAME"
#endif
#ifndef WIFI_PASS
  #define WIFI_PASS     "YOUR_WIFI_PASSWORD"
#endif
#ifndef API_KEY
  #define API_KEY       "YOUR_FIREBASE_WEB_API_KEY"
#endif
#ifndef DATABASE_URL
  #define DATABASE_URL  "https://YOUR-PROJECT-default-rtdb.REGION.firebasedatabase.app/"
#endif
#ifndef USER_EMAIL
  #define USER_EMAIL    "device@example.com"
#endif
#ifndef USER_PASSWORD
  #define USER_PASSWORD     "DEVICE_PASSWORD"
#endif

const char *UTILITY_STATUS_PATH  = "/devices/utilityHub/status";
const char *UTILITY_CONTROL_PATH = "/devices/utilityHub/controls";
// Fan Auto uses the DHT22 reading that the Security Hub publishes here.
const char *SECURITY_TEMP_PATH   = "/devices/securityHub/sensors/temp";

// ---- Relay polarity: most 1/2/4-channel relay boards are ACTIVE LOW ----
// If the fan/pump behaves backwards (ON when it should be OFF), flip these.
#define FAN_RELAY_ACTIVE_LOW   true
#define PUMP_RELAY_ACTIVE_LOW  true

// ---- LCD backpack pin map: 0 = standard (most common), 1 = alternate.
// If lcd_test.ino shows your text on "MAP B", set this to 1.
#define LCD_PIN_MAP 0

// Sri Lanka UTC+05:30
const char *NTP_SERVER = "pool.ntp.org";
const long GMT_OFFSET_SEC = 19800;
const int DAYLIGHT_OFFSET_SEC = 0;

// ======================= PINS =======================================
const int TRIG_PIN       = 5;
const int ECHO_PIN       = 18;
const int PUMP_RELAY_PIN = 4;
const int FAN_RELAY_PIN  = 16;
const int LED1_PIN       = 25;
const int LED2_PIN       = 26;
const int LDR_PIN        = 34;

// ======================= SETTINGS ===================================
const float SOUND_SPEED = 0.034f;
const int TANK_FULL_DISTANCE_CM  = 5;
const int TANK_EMPTY_DISTANCE_CM = 25;
const int DARK_THRESHOLD = 1000;
const unsigned long STATUS_INTERVAL_MS = 2000;

// Fan Auto: ON at/above FAN_AUTO_ON_C, OFF at/below FAN_AUTO_OFF_C.
// Lower these to test (e.g. 28 / 26) if your room never reaches 32 C.
const float FAN_AUTO_ON_C  = 32.0f;
const float FAN_AUTO_OFF_C = 30.0f;
const unsigned long REMOTE_TEMP_INTERVAL_MS = 5000;
const unsigned long REMOTE_TEMP_MAX_AGE_MS  = 30000;   // temp older than this is ignored

// =====================================================================

class I2cLcd {
public:
  void begin(TwoWire *w, uint8_t a) { wire = w; addr = a; init(); }

  void print(uint8_t row, String text) {
    if (!wire) return;
    if (text.length() > 16) text = text.substring(0, 16);
    while (text.length() < 16) text += ' ';

    bool early = (initCount < 3 && millis() - lastInit > 1500UL);   // re-init a few times right after boot
    if (!ok || early || millis() - lastInit > 60000UL) {
      if (!ok && millis() - lastInit < 2000UL) return;   // don't hammer a dead bus
      init();
      if (!ok) return;
    }
    if (text == cache[row & 1]) return;
    cache[row & 1] = text;
    send(row ? 0xC0 : 0x80, false);
    for (uint8_t i = 0; i < 16; i++) send((uint8_t)text[i], true);
  }

private:
  TwoWire *wire = nullptr;
  uint8_t addr = 0x27;
  bool ok = false;
  unsigned long lastInit = 0;
  uint8_t initCount = 0;
  String cache[2];

#if LCD_PIN_MAP == 0
  // Standard PCF8574 backpack: RS=P0, RW=P1, EN=P2, BL=P3, D4-D7=P4-P7
  static const uint8_t RS = 0x01, EN = 0x04, BL = 0x08, SHIFT = 4;
#else
  // Alternate backpack: D4-D7=P0-P3, RS=P4, RW=P5, EN=P6, BL=P7
  static const uint8_t RS = 0x10, EN = 0x40, BL = 0x80, SHIFT = 0;
#endif

  void wr(uint8_t d) {
    wire->beginTransmission(addr);
    wire->write(d | BL);
    if (wire->endTransmission() != 0) ok = false;
  }
  void pulse(uint8_t d) {
    wr(d | EN);  delayMicroseconds(2);
    wr((uint8_t)(d & ~EN)); delayMicroseconds(60);
  }
  void write4(uint8_t nib, bool rs) { pulse(((nib & 0x0F) << SHIFT) | (rs ? RS : 0)); }
  void send(uint8_t v, bool rs) { write4(v >> 4, rs); write4(v & 0x0F, rs); }

  void init() {
    lastInit = millis();
    initCount++;
    ok = true;
    cache[0] = cache[1] = "";
    delay(50);
    wr(0); delay(10);
    write4(0x03, false); delay(5);
    write4(0x03, false); delay(5);
    write4(0x03, false); delayMicroseconds(200);
    write4(0x02, false); delayMicroseconds(200);   // 4-bit mode
    send(0x28, false);                              // 2 lines, 5x8 font
    send(0x0C, false);                              // display on, cursor off
    send(0x01, false); delay(3);                    // clear
    send(0x06, false);                              // entry mode
  }
};

uint8_t findLcdAddr(TwoWire &w) {
  // PCF8574 = 0x20-0x27, PCF8574A = 0x38-0x3F (0x27 and 0x3F are the common ones)
  const uint8_t candidates[] = {0x27, 0x3F, 0x26, 0x25, 0x24, 0x23, 0x22, 0x21, 0x20,
                                0x3E, 0x3D, 0x3C, 0x3B, 0x3A, 0x39, 0x38};
  for (uint8_t a : candidates) {
    w.beginTransmission(a);
    if (w.endTransmission() == 0) return a;
  }
  return 0;
}

void scanBus(TwoWire &w, const char *name) {
  Serial.printf("I2C scan on %s:", name);
  bool any = false;
  for (uint8_t a = 1; a < 127; a++) {
    w.beginTransmission(a);
    if (w.endTransmission() == 0) { Serial.printf(" 0x%02X", a); any = true; }
  }
  Serial.println(any ? "" : " (nothing found - check SDA/SCL wiring)");
}

// ======================= OBJECTS / STATE ============================
FirebaseData streamData;
FirebaseData sensorData;
FirebaseData tempData;
FirebaseAuth auth;
FirebaseConfig config;
RTC_DS3231 rtc;
bool rtcOk = false;
I2cLcd lcd;
unsigned long lcdTimer = 0;

float distanceCm = 0.0f;
bool  distanceValid = false;
int   ldrValue = 0;
String rtcTime = "--:--:--";

bool pumpOn = false, fanOn = false, led1On = false, led2On = false;
bool pumpAuto = true, lightAuto = true, fanAuto = false;

// Last manual request for each output (applied when its Auto mode is switched off)
bool pumpCmd = false, fanCmd = false, led1Cmd = false, led2Cmd = false;

float remoteTempC = NAN;
bool  remoteTempValid = false;
unsigned long remoteTempStamp = 0;
unsigned long previousRemoteTempMillis = 0;
unsigned long previousStatusMillis = 0;

bool fbBegun = false, cloudStarted = false, ntpDone = false;
unsigned long lastCloudTry = 0;

// ======================= OUTPUT CONTROL =============================
void setPump(bool state) {
  digitalWrite(PUMP_RELAY_PIN, (state != PUMP_RELAY_ACTIVE_LOW) ? HIGH : LOW);
  if (pumpOn != state) Serial.printf("Pump output: %s\n", state ? "ON" : "OFF");
  pumpOn = state;
}

void setFan(bool state) {
  digitalWrite(FAN_RELAY_PIN, (state != FAN_RELAY_ACTIVE_LOW) ? HIGH : LOW);
  if (fanOn != state) Serial.printf("Fan output: %s\n", state ? "ON" : "OFF");
  fanOn = state;
}

void setLed1(bool state) { digitalWrite(LED1_PIN, state ? HIGH : LOW); led1On = state; }
void setLed2(bool state) { digitalWrite(LED2_PIN, state ? HIGH : LOW); led2On = state; }

void applyPumpCommand(bool requestedState) {
  if (pumpAuto) { Serial.println("Manual pump ignored: Pump Auto is ON"); return; }
  if (requestedState && distanceValid && distanceCm <= TANK_FULL_DISTANCE_CM) {
    setPump(false);
    Serial.println("Manual pump ON blocked: tank is full");
    return;
  }
  setPump(requestedState);
}

void applyFanCommand(bool requestedState) {
  if (fanAuto) { Serial.println("Manual fan ignored: Fan Auto is ON"); return; }
  setFan(requestedState);
}

void applyLed1Command(bool s) {
  if (lightAuto) { Serial.println("LED1 ignored: Light Auto is ON"); return; }
  setLed1(s);
}

void applyLed2Command(bool s) {
  if (lightAuto) { Serial.println("LED2 ignored: Light Auto is ON"); return; }
  setLed2(s);
}

// ======================= FIREBASE CONTROLS ==========================
// One place that handles a control key, whether it arrived inside a JSON
// object or as a single value. Accepts true/false AND 1/0.
void setControl(const String &key, bool v) {
  if (key == "pumpAuto") {
    pumpAuto = v;
    Serial.printf("Pump Auto: %s\n", v ? "ON" : "OFF");
    if (!v) applyPumpCommand(pumpCmd);
  } else if (key == "lightAuto") {
    lightAuto = v;
    Serial.printf("Light Auto: %s\n", v ? "ON" : "OFF");
    if (!v) { applyLed1Command(led1Cmd); applyLed2Command(led2Cmd); }
  } else if (key == "fanAuto") {
    fanAuto = v;
    Serial.printf("Fan Auto: %s\n", v ? "ON" : "OFF");
    if (!v) applyFanCommand(fanCmd);
  } else if (key == "fan")  { fanCmd  = v; applyFanCommand(v); }
  else if (key == "pump")   { pumpCmd = v; applyPumpCommand(v); }
  else if (key == "led1")   { led1Cmd = v; applyLed1Command(v); }
  else if (key == "led2")   { led2Cmd = v; applyLed2Command(v); }
}

bool jsonBool(FirebaseJsonData &r) {
  if (r.type == "boolean") return r.boolValue;
  return r.intValue != 0;
}

void processControlJson(FirebaseJson *json) {
  // Modes first, then outputs, so one atomic update works immediately.
  const char *keys[] = {"pumpAuto", "lightAuto", "fanAuto", "fan", "pump", "led1", "led2"};
  FirebaseJsonData r;
  for (const char *k : keys) {
    if (json->get(r, k)) setControl(k, jsonBool(r));
  }
}

void streamCallback(FirebaseStream data) {
  String path = data.dataPath();
  String type = data.dataType();
  Serial.printf("Firebase event: %s | type: %s\n", path.c_str(), type.c_str());

  if ((path == "/" || path.length() == 0) && type == "json") {
    processControlJson(data.to<FirebaseJson *>());
    return;
  }
  if (path.length() < 2) return;
  String key = path.substring(1);

  if (type == "boolean")      setControl(key, data.boolData());
  else if (type == "int")     setControl(key, data.intData() != 0);
}

void streamTimeoutCallback(bool timeout) {
  if (timeout) Serial.println("Firebase stream timeout; reconnecting automatically");
  if (!streamData.httpConnected())
    Serial.printf("Stream HTTP error %d: %s\n", streamData.httpCode(), streamData.errorReason().c_str());
}

// ======================= TIME =======================================
void syncRtcWithNtp() {
  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER);
  struct tm timeInfo;
  if (getLocalTime(&timeInfo, 5000)) {
    if (rtcOk) {
      rtc.adjust(DateTime(timeInfo.tm_year + 1900, timeInfo.tm_mon + 1, timeInfo.tm_mday,
                          timeInfo.tm_hour, timeInfo.tm_min, timeInfo.tm_sec));
    }
    ntpDone = true;
    Serial.println("RTC synchronised with NTP");
  } else {
    Serial.println("NTP unavailable; using existing RTC time");
  }
}

// ======================= SENSORS + AUTOMATION =======================
void readSensors() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 30000);
  if (duration > 0) {
    distanceCm = duration * SOUND_SPEED / 2.0f;
    distanceValid = true;
  } else {
    distanceValid = false;   // no echo: don't pretend the tank is full
  }

  ldrValue = analogRead(LDR_PIN);

  if (rtcOk) {
    DateTime now = rtc.now();
    char buffer[9];
    snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d", now.hour(), now.minute(), now.second());
    rtcTime = buffer;
  }
}

void fetchRemoteTemperature() {
  if (!cloudStarted || !Firebase.ready()) return;
  if (millis() - previousRemoteTempMillis < REMOTE_TEMP_INTERVAL_MS) return;
  previousRemoteTempMillis = millis();

  if (Firebase.RTDB.getFloat(&tempData, SECURITY_TEMP_PATH)) {
    float v = tempData.floatData();
    if (v > 1.0f && v < 80.0f) {          // 0 means the security hub's DHT failed
      remoteTempC = v;
      remoteTempValid = true;
      remoteTempStamp = millis();
    }
  } else {
    Serial.println("Remote temp read failed: " + tempData.errorReason());
  }
  if (remoteTempValid && millis() - remoteTempStamp > REMOTE_TEMP_MAX_AGE_MS) remoteTempValid = false;
}

void runLocalAutomation() {
  // Pump safety always wins, including manual mode.
  if (distanceValid && distanceCm <= TANK_FULL_DISTANCE_CM && pumpOn) {
    setPump(false);
    Serial.println("Safety override: tank full, pump forced OFF");
  }

  if (pumpAuto && distanceValid) {
    if (distanceCm >= TANK_EMPTY_DISTANCE_CM && !pumpOn) setPump(true);
    else if (distanceCm <= TANK_FULL_DISTANCE_CM && pumpOn) setPump(false);
  }

  if (lightAuto) {
    bool dark = ldrValue > DARK_THRESHOLD;
    if (led1On != dark) setLed1(dark);
    if (led2On != dark) setLed2(dark);
  }

  if (fanAuto) {
    if (!remoteTempValid) {
      // No fresh temperature: keep the fan as it is (print once in a while via status line)
    } else if (remoteTempC >= FAN_AUTO_ON_C && !fanOn) {
      setFan(true);
    } else if (remoteTempC <= FAN_AUTO_OFF_C && fanOn) {
      setFan(false);
    }
  }
}

void uploadStatus() {
  if (!cloudStarted || !Firebase.ready()) return;

  FirebaseJson json;
  json.set("distance", distanceValid ? distanceCm : -1.0f);
  json.set("ldr", ldrValue);
  json.set("time", rtcTime);
  json.set("pumpState", pumpOn);
  json.set("fanState", fanOn);
  json.set("led1State", led1On);
  json.set("led2State", led2On);
  json.set("pumpMode", pumpAuto);
  json.set("lightMode", lightAuto);
  json.set("fanMode", fanAuto);
  json.set("fanTemp", remoteTempValid ? remoteTempC : -1.0f);
  json.set("rssi", WiFi.RSSI());
  json.set("uptime", (int)(millis() / 1000));

  if (!Firebase.RTDB.setJSON(&sensorData, UTILITY_STATUS_PATH, &json))
    Serial.println("Status upload error: " + sensorData.errorReason());
}

// ======================= CLOUD START (retries until it works) =======
void tryStartCloud() {
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.println("Wi-Fi retry...");
    return;
  }
  if (!ntpDone) syncRtcWithNtp();

  if (!fbBegun) {
    config.api_key = API_KEY;
    config.database_url = DATABASE_URL;
    auth.user.email = USER_EMAIL;
    auth.user.password = USER_PASSWORD;
    config.token_status_callback = tokenStatusCallback;
    Firebase.begin(&config, &auth);
    Firebase.reconnectWiFi(true);
    fbBegun = true;
  }

  unsigned long t0 = millis();
  while (!Firebase.ready() && millis() - t0 < 10000) delay(100);
  if (!Firebase.ready()) {
    Serial.println("Firebase not ready. Verify the device email/password in Authentication.");
    return;
  }

  if (!Firebase.RTDB.beginStream(&streamData, UTILITY_CONTROL_PATH)) {
    Serial.println("Stream begin error: " + streamData.errorReason());
    return;
  }
  Firebase.RTDB.setStreamCallback(&streamData, streamCallback, streamTimeoutCallback);
  cloudStarted = true;
  Serial.println("Cloud connected - listening on " + String(UTILITY_CONTROL_PATH));
}

// ======================= LCD ========================================
int tankPercent() {
  if (!distanceValid) return -1;
  float p = (TANK_EMPTY_DISTANCE_CM - distanceCm) * 100.0f / (TANK_EMPTY_DISTANCE_CM - TANK_FULL_DISTANCE_CM);
  if (p < 0) p = 0;
  if (p > 100) p = 100;
  return (int)(p + 0.5f);
}

// Rotates through 5 screens, 3 seconds each. Only changed lines are written.
void updateLcd() {
  if (millis() - lcdTimer < 250) return;
  lcdTimer = millis();

  unsigned long frame = (millis() / 3000) % 5;
  if (frame == 0) {
    int pct = tankPercent();
    lcd.print(0, "Tank: " + (pct < 0 ? String("--") : String(pct) + "%"));
    lcd.print(1, "Pump:" + String(pumpOn ? "ON " : "OFF") + " " + String(pumpAuto ? "AUTO" : "MANUAL"));
  } else if (frame == 1) {
    lcd.print(0, "Dist:" + (distanceValid ? String(distanceCm, 1) + "cm" : String("NO ECHO")));
    lcd.print(1, "Time: " + rtcTime);
  } else if (frame == 2) {
    lcd.print(0, "Fan:" + String(fanOn ? "ON " : "OFF") + " " + String(fanAuto ? "AUTO" : "MANUAL"));
    String tempStr = "--";
    if (remoteTempValid) {
      tempStr = String(remoteTempC, 1);
      tempStr += (char)223;   // degree symbol on the LCD
      tempStr += "C";
    }
    lcd.print(1, "Temp:" + tempStr);
  } else if (frame == 3) {
    lcd.print(0, "Light:" + String(led1On ? "ON " : "OFF") + " " + String(lightAuto ? "AUTO" : "MANUAL"));
    lcd.print(1, "LDR:" + String(ldrValue) + (ldrValue > DARK_THRESHOLD ? " DARK" : " BRIGHT"));
  } else {
    lcd.print(0, "WiFi:" + (WiFi.status() == WL_CONNECTED ? String(WiFi.RSSI()) + "dBm" : String("OFFLINE")));
    lcd.print(1, "Cloud:" + String(cloudStarted ? "OK" : "CONNECTING"));
  }
}

// ======================= SETUP ======================================
void setup() {
  Serial.begin(115200);

  // Preset relay levels BEFORE pinMode so relays don't click on at boot.
  digitalWrite(PUMP_RELAY_PIN, PUMP_RELAY_ACTIVE_LOW ? HIGH : LOW);
  digitalWrite(FAN_RELAY_PIN,  FAN_RELAY_ACTIVE_LOW  ? HIGH : LOW);
  pinMode(PUMP_RELAY_PIN, OUTPUT);
  pinMode(FAN_RELAY_PIN, OUTPUT);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(LDR_PIN, INPUT);
  pinMode(LED1_PIN, OUTPUT);
  pinMode(LED2_PIN, OUTPUT);

  setPump(false);
  setFan(false);
  setLed1(false);
  setLed2(false);

  Wire.begin(21, 22);
  scanBus(Wire, "Wire (SDA21/SCL22)");
  uint8_t lcdAddr = findLcdAddr(Wire);
  if (!lcdAddr) { Serial.println("LCD NOT FOUND - using 0x27"); lcdAddr = 0x27; }
  lcd.begin(&Wire, lcdAddr);
  lcd.print(0, "UTILITY HUB");
  lcd.print(1, "Starting...");
  rtcOk = rtc.begin();
  if (!rtcOk) Serial.println("RTC module not found");

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  lcd.print(1, "Connecting WiFi");
  Serial.print("Connecting to Wi-Fi");
  unsigned long wifiStart = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - wifiStart < 20000) {
    delay(500);
    Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWi-Fi connected: " + WiFi.localIP().toString());
    tryStartCloud();
  } else {
    Serial.println("\nWi-Fi failed. Local automation stays active; will keep retrying.");
  }
  Serial.println("Utility Hub ready");
}

// ======================= LOOP =======================================
void loop() {
  if (!cloudStarted && millis() - lastCloudTry > 15000) {
    lastCloudTry = millis();
    tryStartCloud();
  }

  fetchRemoteTemperature();
  updateLcd();

  if (millis() - previousStatusMillis >= STATUS_INTERVAL_MS) {
    previousStatusMillis = millis();

    readSensors();
    runLocalAutomation();
    uploadStatus();

    Serial.printf(
      "Dist %.1f cm%s | LDR %d | Pump %s (%s) | Fan %s (%s, temp %s%.1f) | LEDs %s/%s (%s)\n",
      distanceCm, distanceValid ? "" : " (NO ECHO)", ldrValue,
      pumpOn ? "ON" : "OFF", pumpAuto ? "AUTO" : "MANUAL",
      fanOn ? "ON" : "OFF", fanAuto ? "AUTO" : "MANUAL",
      remoteTempValid ? "" : "NONE ", remoteTempValid ? remoteTempC : 0.0f,
      led1On ? "ON" : "OFF", led2On ? "ON" : "OFF", lightAuto ? "AUTO" : "MANUAL");
  }

  delay(5);
}