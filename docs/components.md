# Components

## Security Hub (ESP32 #1)

| Component | Qty | Purpose |
|---|---|---|
| ESP32 DevKit | 1 | Main controller |
| MFRC522 RFID reader + 2 cards/tags | 1 | Door access |
| SG90 / MG90 servo | 1 | Door lock |
| DHT22 | 1 | Temperature and humidity |
| INA219 | 1 | Voltage / current / power monitor (I2C) |
| MQ-2 gas/smoke sensor (digital out) | 1 | Gas and smoke alarm |
| Flame sensor (digital out) | 1 | Fire alarm |
| PIR motion sensor (HC-SR501) | 1 | Motion detection |
| Rain sensor module (digital out) | 1 | Rain detection |
| 16x2 LCD with PCF8574 I2C backpack | 2 | LCD1 = safety/environment/utility info, LCD2 = door status |
| Active buzzer | 2 | Fire/gas alarm, motion alarm |
| LED + resistor | 2 | Fire/gas indicator, motion indicator |

## Utility Hub (ESP32 #2)

| Component | Qty | Purpose |
|---|---|---|
| ESP32 DevKit | 1 | Main controller |
| HC-SR04 ultrasonic sensor | 1 | Water tank level |
| Relay module (2-channel, active LOW) | 1 | Switches pump and fan |
| Water pump | 1 | Tank filling |
| Fan | 1 | Cooling |
| LDR + resistor (voltage divider) | 1 | Ambient light |
| LED + resistor | 2 | Automatic lights |
| DS3231 RTC | 1 | Real-time clock (I2C) |
| 16x2 LCD with PCF8574 I2C backpack | 1 | Local status display |

## Software / services

- Arduino IDE 2.x with ESP32 board package
- Firebase (Authentication + Realtime Database)
- Web dashboard: HTML, Tailwind CSS (CDN), Chart.js, Firebase JS SDK 10.12.2

## Libraries (Arduino)

| Library | Used by |
|---|---|
| Firebase ESP Client (Mobizt) | both |
| DHT sensor library + Adafruit Unified Sensor | Security Hub |
| Adafruit INA219 (+ Adafruit BusIO) | Security Hub |
| MFRC522 (miguelbalboa) | Security Hub |
| ESP32Servo | Security Hub |
| RTClib (Adafruit) | Utility Hub |
