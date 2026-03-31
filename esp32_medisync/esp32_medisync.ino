/*
 ██████████████████████████████████████████████████████
 ██  MediSync ESP32 — Firebase Edition               ██
 ██  Smart Medicine Reminder System                  ██
 ██  Version 3.0                                     ██
 ██████████████████████████████████████████████████████

 HOW THIS WORKS:
 ─────────────────────────────────────────────────────
 1. ESP32 connects to WiFi
 2. ESP32 connects to YOUR Firebase Realtime Database
 3. It listens to path:  /users/{USER_UID}/commands/
 4. When the web app fires an alarm, it writes:
      /commands/buzzer = "1"
      /commands/display = "{json}"
 5. ESP32 sees the change → activates buzzer/display
 6. Works from ANYWHERE in the world, not just local WiFi

 REQUIRED LIBRARIES (install via Arduino Library Manager):
 ─────────────────────────────────────────────────────
 • Firebase ESP Client  (by Mobizt)
 • Adafruit SSD1306
 • Adafruit GFX Library
 • ArduinoJson

 BOARD SETTINGS:
 ─────────────────────────────────────────────────────
 Board: ESP32 Dev Module
 Upload Speed: 921600
 Flash Size: 4MB

 PIN CONNECTIONS:
 ─────────────────────────────────────────────────────
 OLED SDA  → GPIO 21
 OLED SCL  → GPIO 22
 OLED VCC  → 3.3V
 OLED GND  → GND
 Buzzer +  → GPIO 5
 Buzzer -  → GND
*/

// ─────────────────────────────────────────────────────
// INCLUDES
// ─────────────────────────────────────────────────────
#include <WiFi.h>
#include <Firebase_ESP_Client.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ArduinoJson.h>
#include <time.h>

// Provide token generation helpers
#include "addons/TokenHelper.h"
#include "addons/RTDBHelper.h"

// ─────────────────────────────────────────────────────
// ⚙️  CONFIGURATION — CHANGE ALL VALUES BELOW
// ─────────────────────────────────────────────────────

// 1. Your WiFi credentials
#define WIFI_SSID        "Rishi's M34"
#define WIFI_PASSWORD    "Rishi@2006"

// 2. Your Firebase project details
//    Get from: Firebase Console → Project Settings → General
#define FIREBASE_API_KEY        "AIzaSyDwBL4cTKbFEVBqSWTNeGN47iW5sJRuTcM"
#define FIREBASE_DATABASE_URL   "https://mediapp-a9e39-default-rtdb.firebaseio.com"

// 3. Firebase Auth — create a dedicated service email in
//    Firebase Console → Authentication → Add user
#define FIREBASE_USER_EMAIL     "esp32@yourdomain.com"
#define FIREBASE_USER_PASSWORD  "Esp32Med@123"

// 4. The USER UID of the patient this device belongs to
//    Find in Firebase Console → Authentication → Users table
#define PATIENT_UID             "JP8wgWcxAtS48k7hkzh9NIhGiSH3"

// ─────────────────────────────────────────────────────
// PIN DEFINITIONS
// ─────────────────────────────────────────────────────
#define BUZZER_PIN    5      // GPIO 5  → Buzzer +
#define SDA_PIN       21     // GPIO 21 → OLED SDA
#define SCL_PIN       22     // GPIO 22 → OLED SCL
#define SCREEN_WIDTH  128
#define SCREEN_HEIGHT 64
#define OLED_I2C_ADDR 0x3C   // Try 0x3D if display doesn't work

// ─────────────────────────────────────────────────────
// OBJECTS
// ─────────────────────────────────────────────────────
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
FirebaseData     fbdo;
FirebaseData     fbdoStream;
FirebaseAuth     auth;
FirebaseConfig   config;

// ─────────────────────────────────────────────────────
// STATE
// ─────────────────────────────────────────────────────
bool   firebaseReady    = false;
bool   streamStarted    = false;
unsigned long lastHeartbeat = 0;
unsigned long lastClockUpdate = 0;
String currentMedName   = "";
String currentMedTime   = "";
String currentMedDose   = "";

// ─────────────────────────────────────────────────────
// FIREBASE PATH HELPERS
// ─────────────────────────────────────────────────────
String basePath() {
  return "/users/" + String(PATIENT_UID) + "/";
}
String commandPath(String cmd) {
  return basePath() + "commands/" + cmd;
}
String devicePath(String key) {
  return basePath() + "device/" + key;
}

// ─────────────────────────────────────────────────────
// DISPLAY HELPERS
// ─────────────────────────────────────────────────────
void displayClear() {
  display.clearDisplay();
}

void displayShow() {
  display.display();
}

// Draw a full 4-line screen
void displayFull(String line1, String line2, String line3, String line4, bool bigTitle = false) {
  display.clearDisplay();

  if (bigTitle && line1.length() > 0) {
    display.setTextSize(2);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.println(line1);
    display.setTextSize(1);
    display.setCursor(0, 20);
  } else {
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.println(line1);
    display.setCursor(0, 16);
  }

  display.println(line2);
  display.setCursor(0, 34);
  display.println(line3);
  display.setCursor(0, 50);
  display.println(line4);
  display.display();
}

// Draw startup animation
void displayStartup() {
  display.clearDisplay();
  // Draw pill icon manually
  display.drawRoundRect(52, 10, 24, 14, 7, SSD1306_WHITE);
  display.fillRect(64, 10, 12, 14, SSD1306_WHITE);
  display.setTextSize(2);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(18, 30);
  display.print("MediSync");
  display.setTextSize(1);
  display.setCursor(30, 52);
  display.print("Starting up...");
  display.display();
}

// Show scrolling text with header bar
void displayAlarm(String medName, String dose, String time) {
  display.clearDisplay();
  // Black header bar
  display.fillRect(0, 0, 128, 14, SSD1306_WHITE);
  display.setTextColor(SSD1306_BLACK);
  display.setTextSize(1);
  display.setCursor(35, 3);
  display.print("!! ALARM !!");
  // Content
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 18);
  display.println(medName.substring(0, 21));
  display.setCursor(0, 30);
  display.println(dose.substring(0, 21));
  display.setTextSize(2);
  display.setCursor(20, 42);
  display.print(time);
  display.display();
}

// Show clock on display
void displayClock() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) return;
  char buf[9];
  strftime(buf, sizeof(buf), "%H:%M:%S", &timeinfo);
  char dateBuf[12];
  strftime(dateBuf, sizeof(dateBuf), "%d/%m/%Y", &timeinfo);

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.print("MediSync  ");
  display.print(dateBuf);
  // Large clock
  display.setTextSize(2);
  display.setCursor(14, 16);
  display.print(buf);
  display.setTextSize(1);
  // Next med info
  if (currentMedName.length() > 0) {
    display.setCursor(0, 42);
    display.print("Next: ");
    display.print(currentMedName.substring(0, 12));
    display.setCursor(0, 54);
    display.print("Time: ");
    display.print(currentMedTime);
  } else {
    display.setCursor(0, 48);
    display.print("All medicines taken!");
  }
  display.display();
}

// Show WiFi connection progress
void displayWifiConnecting(int attempt, int max) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Connecting WiFi...");
  display.setCursor(0, 16);
  display.println(String(WIFI_SSID).substring(0, 20));
  // Progress bar
  int barWidth = map(attempt, 0, max, 0, 118);
  display.drawRect(5, 35, 118, 12, SSD1306_WHITE);
  display.fillRect(5, 35, barWidth, 12, SSD1306_WHITE);
  display.setCursor(0, 52);
  display.print("Attempt ");
  display.print(attempt);
  display.print("/");
  display.print(max);
  display.display();
}

// ─────────────────────────────────────────────────────
// BUZZER PATTERNS
// ─────────────────────────────────────────────────────
void buzzBeep(int durationMs) {
  digitalWrite(BUZZER_PIN, HIGH);
  delay(durationMs);
  digitalWrite(BUZZER_PIN, LOW);
}

void buzzMedicineAlarm() {
  // Short-Short-Long pattern × 3
  for (int rep = 0; rep < 3; rep++) {
    buzzBeep(150); delay(100);
    buzzBeep(150); delay(100);
    buzzBeep(700); delay(400);
  }
}

void buzzStartup() {
  // Ascending startup tone
  buzzBeep(80); delay(60);
  buzzBeep(80); delay(60);
  buzzBeep(200);
}

void buzzTaken() {
  // Positive confirmation
  buzzBeep(100); delay(60);
  buzzBeep(300);
}

void buzzSOS() {
  // S: 3 short
  for (int i = 0; i < 3; i++) { buzzBeep(150); delay(100); }
  delay(200);
  // O: 3 long
  for (int i = 0; i < 3; i++) { buzzBeep(400); delay(150); }
  delay(200);
  // S: 3 short
  for (int i = 0; i < 3; i++) { buzzBeep(150); delay(100); }
}

// ─────────────────────────────────────────────────────
// FIREBASE STREAM CALLBACK
// Called whenever Firebase data changes under /commands/
// ─────────────────────────────────────────────────────
void streamCallback(FirebaseStream data) {
  String path = data.dataPath();
  Serial.println("[STREAM] Change at: " + path);

  // ── BUZZER COMMAND ────────────────────────────────
  if (path == "/buzzer" || path.endsWith("/commands/buzzer")) {
    String val = data.stringData();
    Serial.println("[BUZZER] Command = " + val);

    if (val == "1") {
      Serial.println("[BUZZER] ACTIVATING");
      displayAlarm(currentMedName, currentMedDose, currentMedTime);
      buzzMedicineAlarm();

      // Reset buzzer command back to 0
      Firebase.RTDB.setString(&fbdo, commandPath("buzzer"), "0");
      Serial.println("[BUZZER] Reset to 0");
    }
  }

  // ── DISPLAY COMMAND ───────────────────────────────
  if (path == "/display" || path.endsWith("/commands/display")) {
    String jsonStr = data.stringData();
    if (jsonStr.length() < 3) return;
    Serial.println("[DISPLAY] Update: " + jsonStr);

    StaticJsonDocument<256> doc;
    DeserializationError err = deserializeJson(doc, jsonStr);
    if (err) {
      Serial.println("[DISPLAY] JSON parse error: " + String(err.c_str()));
      return;
    }

    String l1 = doc["l1"] | doc["line1"] | "MediSync";
    String l2 = doc["l2"] | doc["line2"] | "";
    String l3 = doc["l3"] | doc["line3"] | "";
    String l4 = doc["l4"] | doc["line4"] | "";

    // Cache for clock screen
    if (l1 != "MediSync" && l1 != "Taken!" && l1 != "ALARM!") {
      currentMedName = l2;
      currentMedDose = l3;
      currentMedTime = l4;
    }

    if (l1 == "ALARM!") {
      displayAlarm(l2, l3, l4);
    } else {
      displayFull(l1, l2, l3, l4, true);
    }

    // Reset display command
    Firebase.RTDB.setString(&fbdo, commandPath("display"), "");
  }

  // ── TAKEN COMMAND ─────────────────────────────────
  if (path == "/taken" || path.endsWith("/commands/taken")) {
    String val = data.stringData();
    if (val == "1") {
      buzzTaken();
      displayFull("Taken!", "Medicine logged", "Well done :)", "", false);
      delay(3000);
      displayClock();
      Firebase.RTDB.setString(&fbdo, commandPath("taken"), "0");
    }
  }
}

// Stream timeout callback
void streamTimeoutCallback(bool timeout) {
  if (timeout) {
    Serial.println("[STREAM] Timeout — restarting...");
    streamStarted = false;
  }
}

// ─────────────────────────────────────────────────────
// START FIREBASE STREAM
// ─────────────────────────────────────────────────────
void startStream() {
  String streamPath = basePath() + "commands";
  if (!Firebase.RTDB.beginStream(&fbdoStream, streamPath)) {
    Serial.println("[STREAM] Begin failed: " + fbdoStream.errorReason());
    return;
  }
  Firebase.RTDB.setStreamCallback(&fbdoStream, streamCallback, streamTimeoutCallback);
  streamStarted = true;
  Serial.println("[STREAM] Listening at: " + streamPath);
}

// ─────────────────────────────────────────────────────
// SEND HEARTBEAT TO FIREBASE
// Lets the web app know the ESP32 is alive
// ─────────────────────────────────────────────────────
void sendHeartbeat() {
  if (!firebaseReady) return;
  unsigned long now = millis();
  if (now - lastHeartbeat > 20000) {  // Every 20 seconds
    lastHeartbeat = now;
    Firebase.RTDB.setInt(&fbdo, devicePath("lastSeen"), (int)(time(nullptr) * 1000));
    Firebase.RTDB.setString(&fbdo, devicePath("status"), "online");
    Firebase.RTDB.setString(&fbdo, devicePath("ip"), WiFi.localIP().toString());
    Serial.println("[HB] Heartbeat sent");
  }
}

// ─────────────────────────────────────────────────────
// SETUP
// ─────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  Serial.println("\n\n══════════════════════════════");
  Serial.println("  MediSync ESP32 v3.0 Starting");
  Serial.println("══════════════════════════════");

  // ── PINS ─────────────────────────────────────────
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  // ── OLED INIT ─────────────────────────────────────
  Wire.begin(SDA_PIN, SCL_PIN);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR)) {
    Serial.println("✗ OLED not found! Check wiring.");
    // Don't stop — run without display
  } else {
    Serial.println("✓ OLED initialized");
  }

  displayStartup();
  delay(1500);

  // ── WIFI ──────────────────────────────────────────
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Connecting to WiFi");

  int wifiAttempts = 0;
  const int maxAttempts = 30;

  while (WiFi.status() != WL_CONNECTED && wifiAttempts < maxAttempts) {
    delay(500);
    Serial.print(".");
    wifiAttempts++;
    displayWifiConnecting(wifiAttempts, maxAttempts);
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n✓ WiFi Connected!");
    Serial.println("  IP: " + WiFi.localIP().toString());
    Serial.println("  Signal: " + String(WiFi.RSSI()) + " dBm");

    displayFull("WiFi OK!", WiFi.localIP().toString(), "Connecting Firebase", "...", false);
    buzzStartup();

    // ── NTP TIME ──────────────────────────────────────
    configTime(19800, 0, "pool.ntp.org", "time.nist.gov");  // IST +5:30
    Serial.println("✓ NTP time sync started");

  } else {
    Serial.println("\n✗ WiFi FAILED! Check SSID/Password.");
    displayFull("WiFi FAIL!", "Check:", WIFI_SSID, "Rebooting in 5s");
    delay(5000);
    ESP.restart();
  }

  // ── FIREBASE CONFIG ───────────────────────────────
  config.api_key = FIREBASE_API_KEY;
  config.database_url = FIREBASE_DATABASE_URL;

  auth.user.email = FIREBASE_USER_EMAIL;
  auth.user.password = FIREBASE_USER_PASSWORD;

  config.token_status_callback = tokenStatusCallback;
  config.max_token_generation_retry = 5;

  Firebase.begin(&config, &auth);
  Firebase.reconnectNetwork(true);

  fbdo.setResponseSize(4096);
  fbdoStream.setResponseSize(4096);

  Serial.println("Firebase initializing...");

  // Wait for token
  unsigned long tokenWait = millis();
  while (auth.token.uid.length() == 0 && millis() - tokenWait < 10000) {
    delay(200);
    Serial.print(".");
  }

  if (Firebase.ready()) {
    firebaseReady = true;
    Serial.println("\n✓ Firebase Connected!");

    // Send initial status
    Firebase.RTDB.setString(&fbdo, devicePath("status"), "online");
    Firebase.RTDB.setString(&fbdo, devicePath("ip"), WiFi.localIP().toString());
    Firebase.RTDB.setInt(&fbdo, devicePath("lastSeen"), (int)(time(nullptr) * 1000));

    // Start listening for commands
    startStream();

    displayFull("Connected!", "Firebase: OK", "Ready for meds", ":)", false);
    buzzTaken();  // Happy confirmation beep

    Serial.println("══════════════════════════════");
    Serial.println("  System Ready!");
    Serial.println("  Listening for commands at:");
    Serial.println("  " + basePath() + "commands");
    Serial.println("══════════════════════════════");

  } else {
    Serial.println("\n✗ Firebase failed! Check API key and credentials.");
    displayFull("Firebase FAIL", "Check API key", "& credentials", "See Serial log");
  }

  delay(2000);
}

// ─────────────────────────────────────────────────────
// MAIN LOOP
// ─────────────────────────────────────────────────────
void loop() {

  // Restart stream if it stopped
  if (firebaseReady && !streamStarted) {
    Serial.println("[LOOP] Restarting stream...");
    startStream();
  }

  // Reconnect WiFi if dropped
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[WIFI] Disconnected — reconnecting...");
    displayFull("WiFi Lost", "Reconnecting...", "", "");
    WiFi.reconnect();
    delay(3000);
  }

  // Send heartbeat
  sendHeartbeat();

  // Update clock on display every 30 seconds
  unsigned long now = millis();
  if (now - lastClockUpdate > 30000) {
    lastClockUpdate = now;
    displayClock();
  }

  delay(100);  // Small delay to prevent watchdog timeout
}
