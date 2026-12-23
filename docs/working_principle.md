# Working Principle

## Architecture

Two independent ESP32 programs form one system. They never talk to each other directly: all data goes through
Firebase Realtime Database, which also connects the web dashboard.

```mermaid
flowchart TB
    subgraph SEC[Security Hub - ESP32 #1]
        direction TB
        S1["Core 0: alarm task<br/>flame, gas, PIR, buzzers, LEDs"]
        S2["Core 1: loop<br/>RFID, door state machine, DHT22, INA219, rain, LCDs, Firebase"]
    end
    subgraph UTL[Utility Hub - ESP32 #2]
        direction TB
        U1["Loop: ultrasonic, LDR, RTC,<br/>local automation, LCD"]
        U2["Firebase stream:<br/>instant control commands"]
    end
    FB[("Firebase RTDB")]
    WEB["Web Dashboard"]

    S2 -- "/devices/securityHub/sensors" --> FB
    FB -- "/devices/securityHub/controls" --> S2
    U1 -- "/devices/utilityHub/status" --> FB
    FB -- "/devices/utilityHub/controls" --> U2
    FB -- "securityHub/sensors/temp" --> U1
    FB -- "utilityHub/status" --> S2
    WEB <--> FB
```

## Security Hub

**Alarm task (core 0).** Runs every 20 ms, independent of Wi-Fi and Firebase.
- Flame sensor -> fire; MQ-2 (after a 30 s warm-up) -> gas/smoke; PIR -> motion.
- The fire/gas LED lights whenever fire or gas is detected; the buzzer beeps at 80 ms cadence for fire, 250 ms for gas and 40 ms for both.
- The motion LED/buzzer follow the PIR. A dashboard "mute" silences buzzers but not LEDs.

**Door state machine.**

```mermaid
stateDiagram-v2
    [*] --> LOCKED
    LOCKED --> UNLOCKED : open card / dashboard unlock / serial u
    UNLOCKED --> DOOR_OPEN : after 2 s grace
    DOOR_OPEN --> LOCKED : after 10 s (auto-relock)
    UNLOCKED --> LOCKED : close card / dashboard lock
    DOOR_OPEN --> LOCKED : close card / dashboard lock
```

Every card scan, accepted or rejected, is pushed to `/devices/securityHub/accessLog`.

**LCDs.** LCD1 shows a hazard message immediately if fire/gas is detected; otherwise it rotates every 3 s through
7 screens: safety/motion, temperature/humidity, power, tank level + pump, fan, lights + LDR, utility clock.
LCD2 shows door state, rain warning and RFID messages. Only changed lines are written, and the LCD is
re-initialised after an I2C error or once per minute.

**Cloud sync (every 2 s).** Uploads sensor data, then reads the controls node (`muteAlarms`, `unlock`, `lock`, `restart`).
One-shot commands are reset to `false` after being executed. Every 3 s it also reads the Utility Hub's status for LCD1.

## Utility Hub

**Automation (every 2 s, works offline).**
- **Pump:** ultrasonic distance >= 25 cm (empty) -> ON; <= 5 cm (full) -> OFF. A safety override forces the pump OFF when the tank is full, even in manual mode. If there is no echo, the pump is not assumed full.
- **Lights:** LDR > 1000 (dark) -> both LEDs ON.
- **Fan:** ON at >= 32 C, OFF at <= 30 C (hysteresis), using the temperature published by the Security Hub. Temperatures older than 30 s are ignored.

**Controls (instant).** A Firebase stream on `/devices/utilityHub/controls` applies commands the moment they change.
Auto flags (`pumpAuto`, `fanAuto`, `lightAuto`) are processed before manual commands so a single update works. A manual command is ignored while its Auto mode is on; the last manual request is remembered and applied when Auto is switched off.

**Time.** The DS3231 is set from NTP (UTC+05:30) when Wi-Fi is available and keeps time afterwards.

## Web dashboard

- Signs in with Firebase Auth, listens to `/devices/securityHub/sensors` and `/devices/utilityHub/status`, and merges them into one live view.
- Writes commands to the two `controls` nodes.
- Runs alert rules (fire, gas, motion, rain, high temperature, power), stores history in the browser's local storage, and draws live charts.
- Falls back to simulated data when Firebase is not connected.

## Failure behaviour

| Failure | Result |
|---|---|
| Wi-Fi / Firebase down | Alarms, RFID door control and Utility automation keep working locally; reconnection retried automatically |
| Utility Hub offline | Security Hub LCD1 shows "NO DATA/OFFLINE" after 15 s; Fan Auto holds its last state |
| Security Hub offline | Utility Hub ignores stale temperature; fan holds its last state |
| Ultrasonic no echo | Distance marked invalid; pump not forced on or assumed full |
