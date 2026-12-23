# TishX Smart Home Automation (NexHome)

A two-device smart-home system built on **two ESP32 boards** that work as **one system** through
**Firebase Realtime Database**, plus a **web dashboard** to monitor and control everything from a browser.

| Device | Role |
|---|---|
| **Security Hub** (ESP32 #1) | RFID door lock, fire / gas / motion alarms, temperature & humidity, power monitoring, rain detection, two 16x2 LCDs |
| **Utility Hub** (ESP32 #2) | Water-tank pump (ultrasonic), temperature-controlled fan, automatic lights (LDR), real-time clock, 16x2 LCD |
| **Web Dashboard** | Live monitoring, remote door lock/unlock, alarm mute, auto/manual control of pump, fan and lights |

![System overview](images/system_overview.png)

## Features

### Security Hub
- RFID door access: one card unlocks, another locks; unknown cards are rejected and logged
- Servo door lock with auto-relock after 10 seconds
- Flame sensor and MQ-2 gas/smoke sensor with buzzer + LED alarms (different beep speeds for fire, gas, or both)
- PIR motion detection with its own buzzer and LED
- DHT22 temperature and humidity
- INA219 voltage / current / power monitoring
- Rain sensor
- Two 16x2 I2C LCDs: LCD1 rotates through safety, environment, power and Utility Hub screens; LCD2 shows door and RFID status
- Alarms keep working even if Wi-Fi or Firebase is down (the alarm task runs on its own CPU core)
- Remote commands: unlock, lock, mute alarms, restart

### Utility Hub
- **Pump Auto:** turns on when the tank is empty (>= 25 cm) and off when full (<= 5 cm); never runs when the tank is full, even in manual mode
- **Fan Auto:** turns on at 32 C and off at 30 C using the temperature published by the Security Hub
- **Light Auto:** two LEDs turn on automatically when the LDR reads dark
- DS3231 real-time clock, synced from NTP (Sri Lanka time, UTC+05:30)
- Each output can be switched between Auto and Manual from the dashboard
- Local automation continues without internet

### Web Dashboard
- Tabs: Overview, Sensors, Security, Power & Display, Automations, AI Assistant, Insights, Water Tank, Alert Engine
- Firebase email/password sign-in and a PIN lock screen
- Dark / light theme, live charts (Chart.js), alert history, access log
- Shows simulated data when Firebase is not connected, so the UI can be demoed offline

## Repository structure

```
TishX-Smart-Home-Automation/
├── README.md
├── LICENSE
├── .gitignore
├── firmware/
│   ├── security_hub/   security_hub.ino, config.example.h
│   └── utility_hub/    utility_hub.ino,  config.example.h
├── web_dashboard/      index.html
├── circuit_diagrams/   wiring diagrams for both hubs
├── images/             system overview + photos
└── docs/
    ├── components.md
    ├── pin_mapping.md
    ├── installation.md
    ├── working_principle.md
    └── firebase_structure.md
```

## How it works (short version)

```mermaid
flowchart LR
    subgraph HOME[Home]
        SEC["Security Hub<br/>ESP32 #1"]
        UTL["Utility Hub<br/>ESP32 #2"]
    end
    FB[("Firebase<br/>Realtime DB + Auth")]
    WEB["Web Dashboard<br/>(browser)"]

    SEC -- "sensors every 2 s" --> FB
    UTL -- "status every 2 s" --> FB
    FB -- "controls: lock, unlock, mute" --> SEC
    FB -- "controls: pump, fan, lights (stream)" --> UTL
    FB <--> WEB
    FB -- "temperature for Fan Auto" --> UTL
    FB -- "tank / fan / light info for LCD1" --> SEC
```

Both ESP32s sign in to Firebase with their own account and write to separate paths. The Utility Hub reads the
Security Hub's temperature for Fan Auto, and the Security Hub reads the Utility Hub's status to show it on LCD1.
Full details are in [docs/working_principle.md](docs/working_principle.md).

## Quick start

1. Read [docs/installation.md](docs/installation.md) and set up Firebase (Authentication + Realtime Database).
2. In each `firmware/*/` folder, copy `config.example.h` to `config.h` and fill in your Wi-Fi and Firebase details.
3. Wire both hubs using [docs/pin_mapping.md](docs/pin_mapping.md) and the diagrams in `circuit_diagrams/`.
4. Flash `security_hub.ino` and `utility_hub.ino` from the Arduino IDE.
5. Put your Firebase web config in `web_dashboard/index.html` (replace the `YOUR_...` values), then open it in a browser or host it (GitHub Pages / Firebase Hosting).

## Hardware

2x ESP32, MFRC522 RFID, SG90 servo, DHT22, INA219, MQ-2, flame sensor, PIR, rain sensor, 3x 16x2 I2C LCD,
HC-SR04, 2-channel relay, water pump, fan, LDR, DS3231 RTC, buzzers and LEDs.
See [docs/components.md](docs/components.md).

## Security notes

- **Never commit `config.h`.** It holds your Wi-Fi password, Firebase device passwords and RFID card UIDs.
- Set your Realtime Database rules so only signed-in users can read or write (see [docs/firebase_structure.md](docs/firebase_structure.md)).
- The Firebase web API key in `index.html` is not a secret by design, but restrict it in Google Cloud Console to your own domains.
- The dashboard PIN lock is a client-side convenience, not real security. The default PIN is `1234`: change it after first login. Real access control comes from Firebase Authentication and the database rules.
- Do not use the RFID UIDs from the example; read your own cards from the Serial Monitor.

## Known limitations

- Access-log timestamps are device uptime in seconds, not wall-clock time.
- Utility Hub values on the Security Hub LCD disappear ("NO DATA/OFFLINE") if the Utility Hub is offline for more than 15 seconds.
- Fan Auto needs a fresh temperature from the Security Hub's DHT22; without it the fan keeps its last state.

## License

MIT, see [LICENSE](LICENSE).
