# Installation Guide

## 1. Firebase setup

1. Create a project at <https://console.firebase.google.com>.
2. **Authentication -> Sign-in method:** enable **Email/Password**.
3. **Authentication -> Users:** add three users
   - one for the Security Hub (e.g. `security-device@example.com`)
   - one for the Utility Hub (e.g. `utility-device@example.com`)
   - one for yourself to log in to the dashboard
4. **Realtime Database:** create a database and copy its URL.
5. **Rules:** only signed-in users may read/write:
   ```json
   { "rules": { ".read": "auth != null", ".write": "auth != null" } }
   ```
6. **Project settings -> General -> Your apps:** register a web app and copy the config (used by the dashboard).
   The **Web API key** is also needed by the ESP32 firmware.

## 2. Arduino IDE

1. Install the **ESP32 board package** (Boards Manager -> "esp32" by Espressif).
2. Install the libraries listed in [components.md](components.md) (Library Manager).
3. Board: **ESP32 Dev Module**, upload speed 115200 or 921600.

## 3. Configure each hub

For **both** `firmware/security_hub/` and `firmware/utility_hub/`:

1. Copy `config.example.h` to `config.h`.
2. Fill in Wi-Fi name/password, `API_KEY`, `DATABASE_URL` and the device email/password you created.
3. Security Hub only: set `OPEN_UID` and `CLOSE_UID` (see step 5).

Both `.ino` files automatically include `config.h` when it exists (`#if __has_include("config.h")`) and fall back to
placeholder values otherwise, so you never need to put real credentials inside the `.ino` files.

The `.ino` file name must match its folder name (`security_hub/security_hub.ino`, `utility_hub/utility_hub.ino`).

## 4. Wire and flash

1. Wire each hub using [pin_mapping.md](pin_mapping.md) and the diagrams in `../circuit_diagrams/`.
2. Open each `.ino`, choose the right COM port, upload.
3. Open the Serial Monitor at **115200 baud** and check for `Wi-Fi connected` and Firebase messages.
   The Security Hub should be started first or at the same time, since the Utility Hub's Fan Auto relies on its temperature.

## 5. Register your RFID cards

Hold a card to the reader and read the Serial Monitor line `RFID UID: 2E866F05`. Put the bytes into `OPEN_UID` /
`CLOSE_UID` in `config.h` and re-flash.

## 6. Serial commands (Security Hub)

| Key | Action |
|---|---|
| `u` / `l` | unlock / lock door |
| `t` | test buzzers for 2 s |
| `i` | rescan I2C and re-initialise LCDs |
| `m` | switch LCD pin map (fixes blank/garbled LCD) |

## 7. Web dashboard

1. Open `web_dashboard/index.html` and replace the `YOUR_...` values in the `firebaseConfig` block
   (search for `const firebaseConfig`) with your own project's web config. Until you do, the dashboard runs in demo mode.
2. Open the file in a browser, or host it:
   - **GitHub Pages:** Settings -> Pages -> deploy from `main`, folder `/web_dashboard` (or move it to `/docs`).
   - **Firebase Hosting:** `firebase init hosting`, then `firebase deploy`.
3. In Firebase **Authentication -> Settings -> Authorized domains**, add the domain you host it on.
4. Log in with the dashboard user you created. Default PIN is `1234`: change it.

## Troubleshooting

| Problem | Fix |
|---|---|
| LCD blank or shows blocks | Adjust contrast pot; press `i` then `m` in the Serial Monitor; check I2C scan output |
| `Firebase not ready` | Wrong device email/password, API key or database URL; Email/Password sign-in not enabled |
| Fan/pump inverted | Flip `FAN_RELAY_ACTIVE_LOW` / `PUMP_RELAY_ACTIVE_LOW` |
| `RFID communication failed` | Check SPI wiring and 3.3 V supply (not 5 V) |
| Dashboard stuck on simulated data | Not logged in, wrong `firebaseConfig`, or domain not authorized |
| Fan Auto does nothing | Security Hub offline or DHT22 failing (temperature must be between 1 and 80 C) |
