# Pin Mapping

Taken directly from the firmware. Double-check against your own wiring before powering up.

## Security Hub (ESP32 #1)

| Function | GPIO | Notes |
|---|---|---|
| Servo signal | 16 | Power the servo from 5 V, common GND |
| Flame sensor (DO) | 34 | Input-only pin, active LOW |
| MQ-2 (DO) | 33 | Active LOW, 30 s warm-up |
| Fire/gas buzzer | 2 | Active buzzer |
| Fire/gas LED | 27 | |
| DHT22 data | 4 | |
| PIR output | 26 | |
| Motion buzzer | 14 | |
| Motion LED | 5 | |
| RFID SDA (SS) | 13 | |
| RFID SCK | 18 | VSPI |
| RFID MISO | 19 | VSPI |
| RFID MOSI | 23 | VSPI |
| RFID RST | 25 | |
| Rain sensor (DO) | 32 | Internal pull-up, active LOW |
| I2C bus 1 SDA / SCL | 21 / 22 | LCD1 + INA219 |
| I2C bus 2 SDA / SCL | 17 / 15 | LCD2 (door status) |

## Utility Hub (ESP32 #2)

| Function | GPIO | Notes |
|---|---|---|
| Ultrasonic TRIG | 5 | |
| Ultrasonic ECHO | 18 | HC-SR04 echo is 5 V: use a voltage divider (e.g. 1 k / 2 k) |
| Pump relay IN | 4 | Active LOW |
| Fan relay IN | 16 | Active LOW |
| LED 1 | 25 | Series resistor required |
| LED 2 | 26 | Series resistor required |
| LDR (analog) | 34 | Voltage divider; "dark" when reading > 1000 |
| I2C SDA / SCL | 21 / 22 | LCD + DS3231 |

## I2C addresses (auto-detected)

LCD backpacks are found automatically (0x27, 0x3F and others). DS3231 = 0x68, INA219 = 0x40.

## Polarity switches in the code

| Switch | Default | Change it if... |
|---|---|---|
| `FAN_RELAY_ACTIVE_LOW`, `PUMP_RELAY_ACTIVE_LOW` | true | fan/pump is ON when it should be OFF |
| `FLAME_ACTIVE_LOW`, `MQ2_ACTIVE_LOW`, `RAIN_ACTIVE_LOW` | true | your sensor module outputs HIGH on detection |
| `BUZZER_ACTIVE_LOW`, `BUZZER_PASSIVE` | false | buzzer behaves backwards / is passive |
| `LCD_PIN_MAP` (Utility) / `m` serial command (Security) | standard | LCD shows blocks or garbage |
