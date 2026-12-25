// =====================================================================
//  NexHome SECURITY HUB  (ESP32 #1)  -- LCD FIX + UTILITY SCREENS
//  Door RFID + servo, 2x LCD, flame/gas/PIR alarms, DHT22, INA219, rain
//  LCD1 (Wire  SDA21/SCL22): safety + env + power + UTILITY HUB details
//  LCD2 (Wire2 SDA17/SCL15): door / RFID status
// =====================================================================
#include <WiFi.h>
#include <Wire.h>
#include <DHT.h>
#include <Adafruit_INA219.h>
#include <SPI.h>
#include <MFRC522.h>
#include <ESP32Servo.h>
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
#ifndef USER_PASS
  #define USER_PASS     "DEVICE_PASSWORD"
#endif

const char *SECURITY_SENSOR_PATH     = "/devices/securityHub/sensors";
const char *SECURITY_CONTROL_PATH    = "/devices/securityHub/controls";
const char *SECURITY_ACCESS_LOG_PATH = "/devices/securityHub/accessLog";
const char *UTILITY_STATUS_PATH      = "/devices/utilityHub/status";   // written by the Utility Hub

// ---- Hardware behaviour switches ----
#define BUZZER_PASSIVE     false
#define BUZZER_ACTIVE_LOW  false
#define FLAME_ACTIVE_LOW   true
#define MQ2_ACTIVE_LOW     true
#define RAIN_ACTIVE_LOW    true
// LCD pin map is now switchable at runtime: type 'm' in Serial Monitor.
#define LCD_ALT_MAP_DEFAULT false

// Tank calibration (same numbers as the Utility Hub)
#define TANK_FULL_CM   5.0f
#define TANK_EMPTY_CM  25.0f

// ======================= PINS =======================================
#define SERVO_PIN          16
#define FLAME_PIN          34
#define MQ2_PIN            33
#define FLAME_BUZZER_PIN   2
#define FIRE_LED_PIN       27
#define DHTPIN             4
#define DHTTYPE            DHT22
#define PIR_PIN            26
#define MOTION_BUZZER_PIN  14
#define MOTION_LED_PIN     5
#define SS_PIN             13
#define RST_PIN            25
#define I2C2_SDA           17
#define I2C2_SCL           15
#define RAIN_PIN           32

// ======================= TIMING =====================================
const unsigned long MQ2_WARMUP_MS        = 30000;
const unsigned long FIREBASE_INTERVAL_MS = 2000;
const unsigned long UTILITY_INTERVAL_MS  = 3000;
const unsigned long UNLOCK_TIMEOUT_MS    = 10000;
const unsigned long DOOR_OPEN_GRACE_MS   = 2000;
const unsigned long RFID_MESSAGE_MS      = 3000;

// ======================= RFID CARDS =================================
// Replace with your own card UIDs (shown in the Serial Monitor as "RFID UID: ...").
// Best practice: set OPEN_UID / CLOSE_UID in config.h instead of editing here.
#ifndef OPEN_UID
  #define OPEN_UID  {0x00, 0x00, 0x00, 0x00}   // card that unlocks the door
#endif
#ifndef CLOSE_UID
  #define CLOSE_UID {0x00, 0x00, 0x00, 0x00}   // card that locks the door
#endif
const byte openUID[]  = OPEN_UID;
const byte closeUID[] = CLOSE_UID;
// =====================================================================
class I2cLcd {
public:
  void begin(TwoWire *w, uint8_t a, bool altMap) { wire = w; addr = a; setMap(altMap); init(); }
  void setMap(bool alt) {
    if (!alt) { RS = 0x01; EN = 0x04; BL = 0x08; SHIFT = 4; }   // standard backpack
    else      { RS = 0x10; EN = 0x40; BL = 0x80; SHIFT = 0; }   // alternate backpack
  }
  void reinit() { init(); }

  void print(uint8_t row, String text) {
    if (!wire) return;
    if (text.length() > 16) text = text.substring(0, 16);
    while (text.length() < 16) text += ' ';

    unsigned long age = millis() - lastInit;
    if (!ok) {
      if (age < 2000UL) return;          // don't hammer a dead bus
      init();
      if (!ok) return;
    } else if (age > 60000UL) {
      init();                            // once a minute: recover from power glitches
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
  String cache[2];
  uint8_t RS = 0x01, EN = 0x04, BL = 0x08, SHIFT = 4;

  void wr(uint8_t d) {
    wire->beginTransmission(addr);
    wire->write((uint8_t)(d | BL));
    if (wire->endTransmission() != 0) ok = false;
  }
  void pulse(uint8_t d) {
    wr(d | EN);               delayMicroseconds(5);
    wr((uint8_t)(d & ~EN));   delayMicroseconds(100);
  }
  void write4(uint8_t nib, bool rs) { pulse(((nib & 0x0F) << SHIFT) | (rs ? RS : 0)); }
  void send(uint8_t v, bool rs) { write4(v >> 4, rs); write4(v & 0x0F, rs); }

  void init() {
    lastInit = millis();
    ok = true;
    cache[0] = cache[1] = "";
    delay(50);                       // LCD power-up time
    wr(0);
    delay(10);
    write4(0x03, false); delay(5);   // HD44780 reset-by-instruction sequence
    write4(0x03, false); delay(5);
    write4(0x03, false); delay(1);
    write4(0x02, false); delay(1);   // switch to 4-bit mode
    send(0x28, false);               // 4-bit, 2 lines, 5x8 font
    send(0x08, false);               // display off
    send(0x01, false); delay(3);     // clear
    send(0x06, false);               // entry mode: increment
    send(0x0C, false);               // display on, cursor off
  }
};

// =====================================================================
DHT dht(DHTPIN, DHTTYPE);
Adafruit_INA219 ina219;
Servo doorServo;
TwoWire Wire2 = TwoWire(1);
I2cLcd lcd1, lcd2;
MFRC522 rfid(SS_PIN, RST_PIN);
FirebaseData fbdo;
FirebaseData fbdoLog;
FirebaseData fbdoUtil;
FirebaseAuth auth;
FirebaseConfig config;

bool firebaseReady = false;
bool controlsInitDone = false;
bool inaOk = false;
bool lcdAltMap = LCD_ALT_MAP_DEFAULT;
unsigned long firebaseTimer = 0, utilTimer = 0, dhtTimer = 0, inaTimer = 0, lcdTimer = 0, dbgTimer = 0, wifiTry = 0;
unsigned long mq2StartTime = 0;

enum LockState { LOCKED, UNLOCKED_WAITING_FOR_OPEN, DOOR_OPENED };
LockState currentLockState = LOCKED;
unsigned long unlockTimer = 0;
String rfidStatusMsg;
unsigned long rfidStatusTimer = 0;

float t = NAN, h = NAN, voltage = 0, current = 0, power = 0;

// ---- Utility Hub data (read from Firebase) ----
bool   utilOk = false;
unsigned long utilStamp = 0;
float  uDist = -1, uFanTemp = -1;
int    uLdr = 0;
String uTime = "--:--:--";
bool   uPump = false, uFan = false, uLed1 = false, uLed2 = false;
bool   uPumpAuto = true, uFanAuto = false, uLightAuto = true;

volatile bool alarmsMuted = false;
volatile bool g_fireDetected = false;
volatile bool g_smokeDetected = false;
volatile bool g_motionDetected = false;
volatile bool g_mq2Ready = false;
volatile bool g_isRaining = false;
volatile unsigned long g_buzzerTestUntil = 0;

// ======================= HELPERS ====================================
bool jsonBool(FirebaseJsonData &r) {
  if (r.type == "boolean") return r.boolValue;
  return r.intValue != 0;
}

uint8_t findLcdAddr(TwoWire &w) {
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

bool uidMatches(const byte *target, size_t targetSize) {
  if (rfid.uid.size != targetSize) return false;
  for (size_t i = 0; i < targetSize; i++)
    if (rfid.uid.uidByte[i] != target[i]) return false;
  return true;
}

String uidToString() {
  String value;
  for (byte i = 0; i < rfid.uid.size; i++) {
    if (rfid.uid.uidByte[i] < 0x10) value += "0";
    value += String(rfid.uid.uidByte[i], HEX);
  }
  value.toUpperCase();
  return value;
}

void pushAccessLog(const String &who, bool granted) {
  if (!firebaseReady || !Firebase.ready()) return;
  FirebaseJson entry;
  entry.set("who", who);
  entry.set("granted", granted);
  entry.set("ts", (int)(millis() / 1000));
  if (!Firebase.RTDB.pushJSON(&fbdoLog, SECURITY_ACCESS_LOG_PATH, &entry))
    Serial.println("Access log error: " + fbdoLog.errorReason());
}

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Connecting to Wi-Fi");
  unsigned long started = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - started < 20000) {
    delay(300); Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED)
    Serial.println("\nWi-Fi connected: " + WiFi.localIP().toString());
  else
    Serial.println("\nWi-Fi failed; offline safety remains active (will retry).");
}

void initFirebase() {
  config.api_key = API_KEY;
  config.database_url = DATABASE_URL;
  auth.user.email = USER_EMAIL;
  auth.user.password = USER_PASS;
  config.token_status_callback = tokenStatusCallback;
  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);
  firebaseReady = true;
}

void unlockDoor(const String &message, const String &logName) {
  currentLockState = UNLOCKED_WAITING_FOR_OPEN;
  unlockTimer = millis();
  doorServo.write(90);
  rfidStatusMsg = message;
  rfidStatusTimer = millis();
  pushAccessLog(logName, true);
}

void lockDoor(const String &message, const String &logName) {
  currentLockState = LOCKED;
  doorServo.write(0);
  rfidStatusMsg = message;
  rfidStatusTimer = millis();
  pushAccessLog(logName, true);
}

// ======================= UTILITY HUB DATA ===========================
void readUtilityStatus() {
  if (!Firebase.RTDB.getJSON(&fbdoUtil, UTILITY_STATUS_PATH)) {
    Serial.println("Utility read error: " + fbdoUtil.errorReason());
    if (millis() - utilStamp > 15000) utilOk = false;
    return;
  }
  FirebaseJson &j = fbdoUtil.jsonObject();
  FirebaseJsonData r;
  if (j.get(r, "distance"))  uDist     = r.floatValue;
  if (j.get(r, "ldr"))       uLdr      = r.intValue;
  if (j.get(r, "time"))      uTime     = r.stringValue;
  if (j.get(r, "fanTemp"))   uFanTemp  = r.floatValue;
  if (j.get(r, "pumpState")) uPump     = jsonBool(r);
  if (j.get(r, "fanState"))  uFan      = jsonBool(r);
  if (j.get(r, "led1State")) uLed1     = jsonBool(r);
  if (j.get(r, "led2State")) uLed2     = jsonBool(r);
  if (j.get(r, "pumpMode"))  uPumpAuto = jsonBool(r);
  if (j.get(r, "fanMode"))   uFanAuto  = jsonBool(r);
  if (j.get(r, "lightMode")) uLightAuto = jsonBool(r);
  utilOk = true;
  utilStamp = millis();
}

int utilTankPercent() {
  if (uDist < 0) return -1;
  float p = (TANK_EMPTY_CM - uDist) * 100.0f / (TANK_EMPTY_CM - TANK_FULL_CM);
  if (p < 0) p = 0;
  if (p > 100) p = 100;
  return (int)(p + 0.5f);
}

// ======================= BUZZER DRIVER ==============================
void driveBuzzer(uint8_t pin, bool on) {
#if BUZZER_PASSIVE
  if (on) {
    for (int i = 0; i < 60; i++) {
      digitalWrite(pin, HIGH); delayMicroseconds(250);
      digitalWrite(pin, LOW);  delayMicroseconds(250);
    }
  } else {
    digitalWrite(pin, LOW);
  }
#else
  digitalWrite(pin, (on != BUZZER_ACTIVE_LOW) ? HIGH : LOW);
#endif
}

void beepFor(uint8_t pin, unsigned long ms) {
  unsigned long end = millis() + ms;
  while (millis() < end) { driveBuzzer(pin, true); vTaskDelay(1); }
  driveBuzzer(pin, false);
}

// ======================= ALARM TASK (core 0) ========================
void alarmTask(void *parameter) {
  pinMode(FLAME_PIN, INPUT);
  pinMode(MQ2_PIN, INPUT);
  pinMode(PIR_PIN, INPUT_PULLDOWN);
  pinMode(FLAME_BUZZER_PIN, OUTPUT);
  pinMode(FIRE_LED_PIN, OUTPUT);
  pinMode(MOTION_BUZZER_PIN, OUTPUT);
  pinMode(MOTION_LED_PIN, OUTPUT);
  driveBuzzer(FLAME_BUZZER_PIN, false);
  driveBuzzer(MOTION_BUZZER_PIN, false);
  digitalWrite(FIRE_LED_PIN, LOW);
  digitalWrite(MOTION_LED_PIN, LOW);

  beepFor(FLAME_BUZZER_PIN, 200);
  vTaskDelay(pdMS_TO_TICKS(100));
  beepFor(MOTION_BUZZER_PIN, 200);

  mq2StartTime = millis();
  unsigned long hazardTimer = 0, motionTimer = 0;
  bool hazardState = false, motionState = false;

  for (;;) {
    unsigned long now = millis();
    bool testing = now < g_buzzerTestUntil;

    if (!g_mq2Ready && now - mq2StartTime >= MQ2_WARMUP_MS) g_mq2Ready = true;

    bool fire   = FLAME_ACTIVE_LOW ? (digitalRead(FLAME_PIN) == LOW) : (digitalRead(FLAME_PIN) == HIGH);
    bool motion = digitalRead(PIR_PIN) == HIGH;
    int  mq2Raw = digitalRead(MQ2_PIN);
    bool smoke  = g_mq2Ready && (MQ2_ACTIVE_LOW ? mq2Raw == LOW : mq2Raw == HIGH);

    g_fireDetected = fire; g_smokeDetected = smoke; g_motionDetected = motion;

    bool hazard = fire || smoke;
    digitalWrite(FIRE_LED_PIN, hazard ? HIGH : LOW);
    digitalWrite(MOTION_LED_PIN, motion ? HIGH : LOW);

    bool hazardActive = (hazard && !alarmsMuted) || testing;
    if (!hazardActive) {
      hazardState = false;
    } else {
      unsigned long cadence = testing ? 250 : ((fire && smoke) ? 40 : (fire ? 80 : 250));
      if (now - hazardTimer >= cadence) { hazardTimer = now; hazardState = !hazardState; }
    }
    driveBuzzer(FLAME_BUZZER_PIN, hazardState);

    bool motionActive = (motion && !alarmsMuted) || testing;
    if (!motionActive) {
      motionState = false;
    } else if (now - motionTimer >= (motionState ? 60UL : 200UL)) {
      motionTimer = now; motionState = !motionState;
    }
    driveBuzzer(MOTION_BUZZER_PIN, motionState);

    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// ======================= REMOTE CONTROLS ============================
void readRemoteControls() {
  if (!Firebase.RTDB.getJSON(&fbdo, SECURITY_CONTROL_PATH)) {
    Serial.println("Controls read error: " + fbdo.errorReason());
    return;
  }
  FirebaseJson &j = fbdo.jsonObject();
  FirebaseJsonData r;
  bool doUnlock = false, doLock = false, doRestart = false;

  if (j.get(r, "muteAlarms")) {
    bool m = jsonBool(r);
    if (m != alarmsMuted) Serial.println(m ? "Alarms MUTED by dashboard" : "Alarms ACTIVE");
    alarmsMuted = m;
  }
  if (j.get(r, "unlock")  && jsonBool(r)) doUnlock  = true;
  if (j.get(r, "lock")    && jsonBool(r)) doLock    = true;
  if (j.get(r, "restart") && jsonBool(r)) doRestart = true;

  String base = SECURITY_CONTROL_PATH;
  if (doUnlock) {
    Serial.println("REMOTE UNLOCK COMMAND RECEIVED");
    unlockDoor("REMOTE UNLOCK", "Dashboard Unlock");
    Firebase.RTDB.setBool(&fbdo, base + "/unlock", false);
  }
  if (doLock) {
    Serial.println("REMOTE LOCK COMMAND RECEIVED");
    lockDoor("REMOTE LOCK", "Dashboard Lock");
    Firebase.RTDB.setBool(&fbdo, base + "/lock", false);
  }
  if (doRestart) {
    Firebase.RTDB.setBool(&fbdo, base + "/restart", false);
    delay(200);
    ESP.restart();
  }
}

void initControlsOnce() {
  if (controlsInitDone || !Firebase.ready()) return;
  FirebaseJson c;
  c.set("muteAlarms", false);
  c.set("unlock", false);
  c.set("lock", false);
  c.set("restart", false);
  if (Firebase.RTDB.updateNode(&fbdo, SECURITY_CONTROL_PATH, &c)) {
    controlsInitDone = true;
    alarmsMuted = false;
    Serial.println("Controls reset (alarms active)");
  } else {
    Serial.println("Controls init error: " + fbdo.errorReason());
  }
}

// ======================= SETUP ======================================
void setup() {
  Serial.begin(115200);
  delay(800);                       // let LCD power rails settle
  Serial.println("\n=== NexHome Security Hub ===");

  pinMode(RAIN_PIN, INPUT_PULLUP);
  ESP32PWM::allocateTimer(0);
  doorServo.setPeriodHertz(50);
  doorServo.attach(SERVO_PIN, 500, 2400);
  doorServo.write(0);
  dht.begin();

  // ---- I2C bus 1 : LCD1 + INA219 ----
  Wire.begin(21, 22, 100000);
  scanBus(Wire, "Wire (SDA21/SCL22)");
  uint8_t a1 = findLcdAddr(Wire);
  if (!a1) { Serial.println("LCD1 NOT FOUND - using 0x27"); a1 = 0x27; }
  Serial.printf("LCD1 address: 0x%02X\n", a1);
  lcd1.begin(&Wire, a1, lcdAltMap);
  lcd1.print(0, "ENV HUB ONLINE");
  lcd1.print(1, "Initialising...");
  inaOk = ina219.begin(&Wire);
  Serial.println(inaOk ? "INA219 ready" : "INA219 missing");

  // ---- I2C bus 2 : LCD2 (door hub) ----
  Wire2.begin(I2C2_SDA, I2C2_SCL, 100000);
  scanBus(Wire2, "Wire2 (SDA17/SCL15)");
  uint8_t a2 = findLcdAddr(Wire2);
  if (!a2) { Serial.println("LCD2 NOT FOUND - using 0x27"); a2 = 0x27; }
  Serial.printf("LCD2 address: 0x%02X\n", a2);
  lcd2.begin(&Wire2, a2, lcdAltMap);
  lcd2.print(0, "DOOR HUB ONLINE");
  lcd2.print(1, "Initialising...");

  // ---- RFID ----
  SPI.begin(18, 19, 23, SS_PIN);
  rfid.PCD_Init(); delay(100);
  byte version = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  Serial.printf("MFRC522 version: 0x%02X\n", version);
  if (version == 0x00 || version == 0xFF) Serial.println("RFID communication failed");

  connectWiFi();
  if (WiFi.status() == WL_CONNECTED) initFirebase();

  xTaskCreatePinnedToCore(alarmTask, "AlarmTask", 4096, nullptr, 2, nullptr, 0);

  Serial.println("Serial commands: u=unlock  l=lock  t=test buzzers  i=rescan I2C + re-init LCDs  m=switch LCD pin map");
}

// ======================= LOOP =======================================
void loop() {
  unsigned long now = millis();

  g_isRaining = RAIN_ACTIVE_LOW ? digitalRead(RAIN_PIN) == LOW : digitalRead(RAIN_PIN) == HIGH;

  if (now - dhtTimer >= 2000) {
    dhtTimer = now;
    t = dht.readTemperature();
    h = dht.readHumidity();
  }

  if (now - inaTimer >= 500) {
    inaTimer = now;
    if (inaOk) {
      voltage = ina219.getBusVoltage_V();
      current = ina219.getCurrent_mA();
      if (fabs(current) < 0.05) current = 0;
      power = voltage * current;
      if (fabs(power) < 0.05) power = 0;
    }
  }

  // ---- RFID ----
  if (rfid.PICC_IsNewCardPresent() && rfid.PICC_ReadCardSerial()) {
    String uid = uidToString();
    Serial.printf("RFID UID: %s | Length: %u\n", uid.c_str(), rfid.uid.size);
    if (uidMatches(openUID, sizeof(openUID))) unlockDoor("ACCESS GRANTED", "Card " + uid);
    else if (uidMatches(closeUID, sizeof(closeUID))) lockDoor("DOOR CLOSED", "Card " + uid + " (close)");
    else {
      rfidStatusMsg = "INVALID CARD"; rfidStatusTimer = millis();
      pushAccessLog("Unknown " + uid, false);
    }
    rfid.PICC_HaltA(); rfid.PCD_StopCrypto1();
  }

  // ---- door state machine ----
  if (currentLockState == UNLOCKED_WAITING_FOR_OPEN && now - unlockTimer > DOOR_OPEN_GRACE_MS) {
    currentLockState = DOOR_OPENED;
  } else if (currentLockState == DOOR_OPENED && now - unlockTimer > UNLOCK_TIMEOUT_MS) {
    currentLockState = LOCKED; doorServo.write(0);
    rfidStatusMsg = "AUTO-RELOCKED"; rfidStatusTimer = millis();
  }

  // ---- serial commands ----
  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'u' || c == 'U') unlockDoor("SERIAL UNLOCK", "Serial Unlock");
    if (c == 'l' || c == 'L') lockDoor("SERIAL LOCK", "Serial Lock");
    if (c == 't' || c == 'T') { g_buzzerTestUntil = millis() + 2000; Serial.println("Buzzer test: 2 s"); }
    if (c == 'i' || c == 'I') {
      scanBus(Wire, "Wire (SDA21/SCL22)");
      scanBus(Wire2, "Wire2 (SDA17/SCL15)");
      lcd1.reinit(); lcd2.reinit();
      Serial.println("LCDs re-initialised");
    }
    if (c == 'm' || c == 'M') {
      lcdAltMap = !lcdAltMap;
      lcd1.setMap(lcdAltMap); lcd2.setMap(lcdAltMap);
      lcd1.reinit(); lcd2.reinit();
      Serial.printf("LCD pin map switched to %s\n", lcdAltMap ? "ALTERNATE (B)" : "STANDARD (A)");
    }
  }

  bool fire = g_fireDetected, smoke = g_smokeDetected, motion = g_motionDetected;

  // ---- LCDs (refreshed 4x/second; only changed lines are written) ----
  if (now - lcdTimer >= 250) {
    lcdTimer = now;

    if (fire || smoke) {
      lcd1.print(0, "**HAZARD ALERT*");
      lcd1.print(1, fire && smoke ? "FIRE & GAS LEAK" : (fire ? "FLAME DETECTED" : "GAS/SMOKE LEAK"));
    } else if (!g_mq2Ready) {
      lcd1.print(0, "SAFETY: SECURED");
      lcd1.print(1, "MQ2 WARMING UP");
    } else {
      // 7 screens, 3 s each
      unsigned long frame = (now / 3000) % 7;
      if (frame == 0) {
        lcd1.print(0, "SAFETY: SECURED");
        lcd1.print(1, motion ? "MOTION: ACTIVE" : "MOTION: SECURED");
      } else if (frame == 1) {
        lcd1.print(0, isnan(t) ? String("TEMP: ERROR") : "Temp:" + String(t, 1) + (char)223 + "C");
        lcd1.print(1, isnan(h) ? String("HUMID: ERROR") : "Humid:" + String(h, 1) + "%");
      } else if (frame == 2) {
        lcd1.print(0, "V:" + String(voltage, 2) + " I:" + String(current, 1));
        lcd1.print(1, "P:" + String(power, 1) + "mW");
      } else if (!utilOk) {
        lcd1.print(0, "UTILITY HUB");
        lcd1.print(1, "NO DATA/OFFLINE");
      } else if (frame == 3) {
        int pct = utilTankPercent();
        lcd1.print(0, "Tank: " + (pct < 0 ? String("--") : String(pct) + "%"));
        lcd1.print(1, "Pump:" + String(uPump ? "ON " : "OFF") + " " + String(uPumpAuto ? "AUTO" : "MANUAL"));
      } else if (frame == 4) {
        lcd1.print(0, "Fan:" + String(uFan ? "ON " : "OFF") + " " + String(uFanAuto ? "AUTO" : "MANUAL"));
        String fanTempStr = "--";
        if (uFanTemp > 0) {
          fanTempStr = String(uFanTemp, 1);
          fanTempStr += (char)223;
          fanTempStr += "C";
        }
        lcd1.print(1, "Temp:" + fanTempStr);
      } else if (frame == 5) {
        lcd1.print(0, "Light:" + String((uLed1 || uLed2) ? "ON " : "OFF") + " " + String(uLightAuto ? "AUTO" : "MANUAL"));
        lcd1.print(1, "LDR:" + String(uLdr) + (uLdr > 1000 ? " DARK" : " BRIGHT"));
      } else {
        lcd1.print(0, "UTILITY TIME");
        lcd1.print(1, uTime);
      }
    }

    lcd2.print(0, g_isRaining ? "!! RAINING !!"
                              : (currentLockState == LOCKED ? "DOOR: LOCKED"
                                 : (currentLockState == DOOR_OPENED ? "DOOR: OPEN" : "DOOR: UNLOCKED")));
    if (rfidStatusMsg.length() && now - rfidStatusTimer < RFID_MESSAGE_MS) {
      lcd2.print(1, rfidStatusMsg);
    } else {
      rfidStatusMsg = "";
      lcd2.print(1, g_isRaining ? "STATUS: WET" : "RFID: READY...");
    }
  }

  // ---- retry Wi-Fi / Firebase if the first attempt failed ----
  if (!firebaseReady) {
    if (WiFi.status() == WL_CONNECTED) initFirebase();
    else if (now - wifiTry > 15000) { wifiTry = now; WiFi.disconnect(); WiFi.begin(WIFI_SSID, WIFI_PASS); }
  }

  // ---- Firebase ----
  if (firebaseReady && Firebase.ready()) {
    initControlsOnce();

    if (now - firebaseTimer >= FIREBASE_INTERVAL_MS) {
      firebaseTimer = now;
      FirebaseJson json;
      if (!isnan(t)) json.set("temp", t);
      if (!isnan(h)) json.set("hum", h);
      json.set("tempOk", !isnan(t));
      json.set("gas", smoke);
      json.set("gasReady", (bool)g_mq2Ready);
      json.set("flame", fire);
      json.set("motion", motion);
      json.set("door", currentLockState == LOCKED ? 1 : 0);
      json.set("doorLocked", currentLockState == LOCKED);
      json.set("doorState", currentLockState == LOCKED ? "LOCKED" : (currentLockState == DOOR_OPENED ? "OPEN" : "UNLOCKED"));
      json.set("rain", (bool)g_isRaining);
      json.set("volt", voltage);
      json.set("curr", current);
      json.set("power", power);
      json.set("muted", (bool)alarmsMuted);
      json.set("rssi", WiFi.RSSI());
      json.set("uptime", (int)(now / 1000));
      if (!Firebase.RTDB.updateNode(&fbdo, SECURITY_SENSOR_PATH, &json))
        Serial.println("Sensor upload error: " + fbdo.errorReason());

      readRemoteControls();
    }

    // Utility hub details for LCD1 (separate, slower timer)
    if (now - utilTimer >= UTILITY_INTERVAL_MS) {
      utilTimer = now;
      readUtilityStatus();
    }
  }

  // ---- 2-second debug line ----
  if (now - dbgTimer >= 2000) {
    dbgTimer = now;
    Serial.printf("fire=%d smoke=%d(mq2Ready=%d) motion=%d muted=%d rain=%d temp=%.1f door=%d fb=%d util=%d\n",
                  fire, smoke, (int)g_mq2Ready, motion, (int)alarmsMuted, (int)g_isRaining,
                  isnan(t) ? -1.0f : t, (int)currentLockState, (int)(firebaseReady && Firebase.ready()), (int)utilOk);
  }

  delay(5);
}