# Firebase Realtime Database Structure

```
devices/
├── securityHub/
│   ├── sensors/      written by Security Hub every 2 s
│   ├── controls/     written by dashboard, read by Security Hub
│   └── accessLog/    pushed by Security Hub on every RFID / remote door event
└── utilityHub/
    ├── status/       written by Utility Hub every 2 s
    └── controls/     written by dashboard, streamed by Utility Hub
```

## `/devices/securityHub/sensors`

| Key | Type | Description |
|---|---|---|
| `temp`, `hum` | float | DHT22 temperature (C) and humidity (%) (omitted if the read failed) |
| `tempOk` | bool | DHT22 read succeeded |
| `gas` | bool | Gas/smoke detected |
| `gasReady` | bool | MQ-2 warm-up (30 s) finished |
| `flame` | bool | Flame detected |
| `motion` | bool | PIR motion |
| `door` | int | 1 = locked, 0 = unlocked |
| `doorLocked` | bool | Door locked |
| `doorState` | string | `LOCKED`, `UNLOCKED` or `OPEN` |
| `rain` | bool | Rain detected |
| `volt`, `curr`, `power` | float | INA219: V, mA, mW |
| `muted` | bool | Alarms muted |
| `rssi` | int | Wi-Fi signal (dBm) |
| `uptime` | int | Seconds since boot |

## `/devices/securityHub/controls`

| Key | Type | Description |
|---|---|---|
| `muteAlarms` | bool | Silence buzzers (persistent until set false; reset to false at boot) |
| `unlock` | bool | One-shot: set true to unlock; device resets it to false |
| `lock` | bool | One-shot: lock the door |
| `restart` | bool | One-shot: reboot the ESP32 |

## `/devices/securityHub/accessLog/<pushId>`

| Key | Type | Description |
|---|---|---|
| `who` | string | e.g. `Card 2E866F05`, `Dashboard Unlock`, `Unknown 1A2B3C4D` |
| `granted` | bool | Access granted |
| `ts` | int | Device uptime in seconds |

## `/devices/utilityHub/status`

| Key | Type | Description |
|---|---|---|
| `distance` | float | Ultrasonic distance in cm (-1 = no echo) |
| `ldr` | int | Raw ADC value (0-4095); > 1000 = dark |
| `time` | string | RTC time `HH:MM:SS` |
| `pumpState`, `fanState`, `led1State`, `led2State` | bool | Actual output states |
| `pumpMode`, `fanMode`, `lightMode` | bool | `true` = Auto, `false` = Manual |
| `fanTemp` | float | Temperature used for Fan Auto (-1 = none) |
| `rssi`, `uptime` | int | Wi-Fi signal, seconds since boot |

## `/devices/utilityHub/controls`

| Key | Type | Description |
|---|---|---|
| `pumpAuto`, `fanAuto`, `lightAuto` | bool | `true` = Auto, `false` = Manual |
| `pump`, `fan`, `led1`, `led2` | bool | Manual request (applies only when that output's Auto is off) |

## Recommended rules

```json
{
  "rules": {
    ".read": "auth != null",
    ".write": "auth != null"
  }
}
```

For tighter security, restrict who can write `controls` (e.g. only your dashboard account's UID) using
`auth.uid` conditions, and keep device accounts limited to their own nodes.
