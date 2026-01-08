#include <Wire.h>
#include <HardwareSerial.h>
#include <TinyGPSPlus.h>
#include <WiFi.h>
#include <Firebase_ESP_Client.h>

// ================= WIFI =================
#define WIFI_SSID "YOUR_WIFI_NAME"
#define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"

// ================= FIREBASE =================
#define API_KEY "YOUR_FIREBASE_API_KEY"
#define DATABASE_URL "https://your-project-default-rtdb.firebaseio.com/"
#define DEVICE_ID "DEV-ESP32-001"

FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig config;

// ================= UART =================
HardwareSerial sim800(1);
HardwareSerial gpsSerial(2);

// ================= PINS =================
#define SIM_TX 16
#define SIM_RX 17
#define GPS_TX 26
#define GPS_RX 27

// ================= PHONE =================
const char ALERT_PHONE[] = "+91XXXXXXXXXX";   // CHANGE NUMBER

// ================= GPS =================
TinyGPSPlus gps;

// ================= MPU6050 =================
#define MPU_ADDR 0x68
int16_t ax, ay, az;
float Ax, Ay, Az;
#define TILT_THRESHOLD 0.75

bool alertSent = false;
bool mpuOK = false;

// ================= SETUP =================
void setup() {
  Serial.begin(115200);

  // ---------- WiFi ----------
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Connecting WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\n✅ WiFi Connected");

  // ---------- Firebase ----------
  config.api_key = API_KEY;
  config.database_url = DATABASE_URL;
  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);
  Serial.println("✅ Firebase Connected");

  // ---------- MPU6050 ----------
  Wire.begin(21, 22);
  Wire.beginTransmission(MPU_ADDR);
  if (Wire.endTransmission() == 0) {
    mpuOK = true;
    Wire.beginTransmission(MPU_ADDR);
    Wire.write(0x6B);
    Wire.write(0x00);
    Wire.endTransmission();
    Serial.println("✅ MPU6050 Connected");
  } else {
    Serial.println("❌ MPU6050 NOT Connected");
  }

  // ---------- GPS ----------
  gpsSerial.begin(9600, SERIAL_8N1, GPS_TX, GPS_RX);

  // ---------- GSM ----------
  sim800.begin(9600, SERIAL_8N1, SIM_TX, SIM_RX);
  delay(30000); // network registration
  sim800.println("AT+CMGF=1");
  delay(500);
  sim800.println("AT+CSCS=\"GSM\"");
  delay(500);

  Serial.println("✅ SYSTEM READY (SAFE MODE)");
}

// ================= LOOP =================
void loop() {

  // ---------- GPS READ ----------
  while (gpsSerial.available()) {
    gps.encode(gpsSerial.read());
  }

  if (!gps.location.isValid() || gps.satellites.value() < 4) {
    Serial.println("❌ GPS NOT LOCKED");
    delay(2000);
    return;
  }

  float lat = gps.location.lat();
  float lon = gps.location.lng();
  float speed = gps.speed.kmph();

  // Block fake GPS values
  if (lat == 0.0 || lon == 0.0) return;

  // ---------- MPU CHECK ----------
  if (!mpuOK) {
    Serial.println("❌ MPU NOT AVAILABLE");
    delay(2000);
    return;
  }

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  Wire.endTransmission(false);
  Wire.requestFrom(MPU_ADDR, 6, true);

  if (Wire.available() != 6) {
    Serial.println("❌ MPU READ FAILED");
    return;
  }

  ax = (Wire.read() << 8) | Wire.read();
  ay = (Wire.read() << 8) | Wire.read();
  az = (Wire.read() << 8) | Wire.read();

  // Block garbage MPU values
  if (ax == 0 && ay == 0 && az == 0) return;

  Ax = ax / 16384.0;
  Ay = ay / 16384.0;
  Az = az / 16384.0;

  float tilt = sqrt(Ax * Ax + Ay * Ay);

  Serial.print("Tilt: ");
  Serial.println(tilt);

  // ---------- ALERT ----------
  if (tilt > TILT_THRESHOLD && !alertSent) {
    sendSMS(lat, lon, speed);
    pushToFirebase(lat, lon, speed);
    alertSent = true;
  }

  delay(500);
}

// ================= SEND SMS =================
void sendSMS(float lat, float lon, float speed) {

  sim800.print("AT+CMGS=\"");
  sim800.print(ALERT_PHONE);
  sim800.println("\"");
  delay(1000);

  sim800.println("🚨 ALERT: VEHICLE TILT DETECTED");
  sim800.print("Latitude: ");
  sim800.println(lat, 6);
  sim800.print("Longitude: ");
  sim800.println(lon, 6);
  sim800.print("Speed: ");
  sim800.print(speed);
  sim800.println(" km/h");

  sim800.print("Map: https://maps.google.com/?q=");
  sim800.print(lat, 6);
  sim800.print(",");
  sim800.println(lon, 6);

  sim800.write(26);   // CTRL+Z
  delay(5000);

  Serial.println("📩 SMS SENT");
}

// ================= FIREBASE PUSH =================
void pushToFirebase(float lat, float lon, float speed) {

  String path = "/alerts/" DEVICE_ID;

  Firebase.RTDB.setString(&fbdo, path + "/alert", "VEHICLE TILT DETECTED");
  Firebase.RTDB.setFloat(&fbdo, path + "/latitude", lat);
  Firebase.RTDB.setFloat(&fbdo, path + "/longitude", lon);
  Firebase.RTDB.setFloat(&fbdo, path + "/speed", speed);
  Firebase.RTDB.setString(
    &fbdo,
    path + "/map",
    "https://maps.google.com/?q=" + String(lat,6) + "," + String(lon,6)
  );
  Firebase.RTDB.setInt(&fbdo, path + "/timestamp", millis());

  Serial.println("📤 Data pushed to Firebase (SAFE)");
}