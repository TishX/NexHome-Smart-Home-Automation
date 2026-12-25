// Copy this file to config.h (same folder) and fill in your real values.
// config.h is listed in .gitignore and must NEVER be committed.
#pragma once

#define WIFI_SSID     "YOUR_WIFI_NAME"
#define WIFI_PASS     "YOUR_WIFI_PASSWORD"

#define API_KEY       "YOUR_FIREBASE_WEB_API_KEY"
#define DATABASE_URL  "https://YOUR-PROJECT-default-rtdb.REGION.firebasedatabase.app/"

// Firebase Authentication user created for THIS device
#define USER_EMAIL    "security-device@example.com"
#define USER_PASS     "CHANGE_ME"

// RFID card UIDs (read them from the Serial Monitor: "RFID UID: ...")
#define OPEN_UID      {0x00, 0x00, 0x00, 0x00}   // card that unlocks the door
#define CLOSE_UID     {0x00, 0x00, 0x00, 0x00}   // card that locks the door
