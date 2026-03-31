# MediSync v3.0 — Complete Setup Guide

## Architecture Overview

```
[Patient's Browser] ←→ [Firebase RTDB] ←→ [ESP32 Device]
   (Netlify App)         (Google Cloud)    (Buzzer + OLED)
```

The app, Firebase, and ESP32 all talk through one central 
Firebase Realtime Database. This means:
- App works from ANY device, ANY network
- ESP32 works from ANY WiFi network  
- No IP addresses, no port forwarding needed

---

## STEP 1 — Create Firebase Project (FREE)

1. Go to https://console.firebase.google.com
2. Click "Create a project" → Name it "medisync"
3. Disable Google Analytics (not needed) → Click Create

### Enable Authentication
4. Left menu → Build → Authentication → Get Started
5. Enable "Email/Password" provider

### Enable Realtime Database
6. Left menu → Build → Realtime Database → Create Database
7. Choose "Start in test mode" → Select your region → Enable

### Get Your Config
8. Click the gear icon → Project Settings → General tab
9. Scroll to "Your apps" → Click </> (Web app)
10. Register app → Copy the firebaseConfig object
11. Paste it into index.html (replace the placeholder values)

### Set Database Rules
12. Realtime Database → Rules tab
13. Copy the contents of firebase-rules.json and paste → Publish

### Create ESP32 Service Account
14. Authentication → Users → Add user
15. Email: esp32@yourproject.com  Password: anything secure
16. Note this email/password for the ESP32 code

---

## STEP 2 — Deploy App to Netlify (FREE)

1. Create account at https://netlify.com
2. Drag the `index.html` file onto the Netlify dashboard
3. Your app is LIVE at https://random-name.netlify.app
4. Optional: Set custom domain

---

## STEP 3 — Configure ESP32 Code

Open `esp32_medisync/esp32_medisync.ino` and change:

```cpp
#define WIFI_SSID         "YourWiFiName"
#define WIFI_PASSWORD     "YourPassword"
#define FIREBASE_API_KEY  "from Firebase Project Settings"
#define FIREBASE_DATABASE_URL  "https://your-project-rtdb.firebaseio.com"
#define FIREBASE_USER_EMAIL    "esp32@yourproject.com"
#define FIREBASE_USER_PASSWORD "yourESP32password"
#define PATIENT_UID       "from Firebase Auth → Users table"
```

To find PATIENT_UID:
1. Open your app → Register/Login
2. Go to Firebase Console → Authentication → Users
3. Copy the UID column for your user

---

## STEP 4 — Upload to ESP32

Install libraries via Arduino Library Manager:
- Firebase ESP Client (by Mobizt)
- Adafruit SSD1306
- Adafruit GFX Library  
- ArduinoJson

Upload the .ino file. Open Serial Monitor (115200 baud).
You should see: "System Ready!"

---

## STEP 5 — Test Everything

1. Open your Netlify app URL on any phone/PC
2. Register with your email
3. Add a medicine with a time 2 minutes from now
4. Wait for the alarm — ESP32 should buzz!

---

## File Structure

```
medisync/
├── index.html              ← Deploy this to Netlify
├── firebase-rules.json     ← Paste rules into Firebase Console
└── esp32_medisync/
    └── esp32_medisync.ino  ← Upload this to ESP32
```

---

## How Commands Flow

```
1. App clock hits medicine time
2. App writes to Firebase:
   /users/{uid}/commands/buzzer = "1"
   /users/{uid}/commands/display = "{json}"

3. ESP32 is listening via Firebase stream
4. ESP32 reads the "1" → activates buzzer
5. ESP32 resets: commands/buzzer = "0"
6. ESP32 updates OLED display
```

This works across the entire internet.
No local network required between app and ESP32.
