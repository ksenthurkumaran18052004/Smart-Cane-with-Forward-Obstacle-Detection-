// ================== Includes ==================
#include <Wire.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>

// ================== Pins ==================
#define TRIG_PIN       5
#define ECHO_PIN       18
#define BUZZER_PIN     19
#define WATER_SENSOR   34   // analog in (ADC1)

// ================== Wi-Fi & MQTT ==================
const char* WIFI_SSID = "HCN21LH44TV22 0463";
const char* WIFI_PWD  = "9k926P{4";

// Set this to your *laptop/PC IP* running Mosquitto if Node-RED/Mosquitto are on laptop.
// Example: "192.168.1.23"
const char* MQTT_HOST = "192.168.137.1";
const int   MQTT_PORT = 1883;      // Mosquitto default
const char* MQTT_USER = "";        // optional
const char* MQTT_PASS = "";        // optional

// Topics (adjust if you like)
const char* TOPIC_EVENT   = "home/falldetector/esp32_01/event";
const char* TOPIC_STATUS  = "home/falldetector/esp32_01/status";
const char* TOPIC_DEVICE  = "home/falldetector/esp32_01/device";
const char* TOPIC_LWT     = "home/falldetector/esp32_01/lwt";   // Last Will

WiFiClient espClient;
PubSubClient mqtt(espClient);

// ================== Ultrasonic ==================
long  duration;
float distance_cm;

// ================== Accelerometer ==================
Adafruit_MPU6050 mpu;

// ================== Thresholds ==================
const float DISTANCE_THRESHOLD_CM     = 5.0f;   // cm

// Fall detection (sequence-based: free-fall -> impact)
const float LOW_G_THRESHOLD           = 5.0f;   // m/s^2  ~ near free-fall (0–3)
const float HIGH_G_THRESHOLD          = 18.0f;  // m/s^2  impact spike
const float IMPACT_ONLY_G_THRESHOLD   = 25.0f;  // m/s^2  very hard impact (no free-fall)
const uint32_t FALL_SEQ_WINDOW_MS     = 1500;   // allowed between free-fall and impact
const uint32_t FALL_LATCH_MS          = 10000;  // keep fallDetected true this long

// Water sensor
const int   WATER_ADC_THRESHOLD       = 500;    // 0–4095 (ESP32 ADC)

// Buzzer debounce
const uint32_t BUZZ_DEBOUNCE_MS       = 100;

uint32_t lastBuzzToggle = 0;

// ================== Fall state ==================
bool inFreeFall = false;
uint32_t freeFallStartMs = 0;

bool fallDetected = false;
uint32_t fallLatchedUntilMs = 0;

// Edge detection for MQTT publishing
bool lastFallState = false;
uint32_t lastStatusMs = 0;

// ================== Helpers: Wi-Fi/MQTT ==================
void wifiConnect() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PWD);
  Serial.print("WiFi: connecting");
  uint8_t dots = 0;
  while (WiFi.status() != WL_CONNECTED) {
    delay(500); Serial.print(".");
    if (++dots % 40 == 0) Serial.println(); 
  }
  Serial.print("\nWiFi OK. IP: "); Serial.println(WiFi.localIP());
}

void mqttConnect() {
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  // Configure Last Will
  while (!mqtt.connected()) {
    String cid = "esp32-falldet-" + String((uint32_t)ESP.getEfuseMac(), HEX);
    Serial.print("MQTT: connecting...");
    if (mqtt.connect(
          cid.c_str(),
          MQTT_USER, MQTT_PASS,
          TOPIC_LWT,   // will topic
          1,           // will QoS
          true,        // will retained
          "offline"    // will payload
        )) {
      Serial.println("connected");
      mqtt.publish(TOPIC_LWT, "online", true);   // retained "online"
      // Announce device info once
      String dev = String("{\"model\":\"esp32\",\"ip\":\"") + WiFi.localIP().toString() + "\"}";
      mqtt.publish(TOPIC_DEVICE, dev.c_str(), true);
    } else {
      Serial.print("failed rc="); Serial.print(mqtt.state()); Serial.println(" retry in 2s");
      delay(2000);
    }
  }
}

void mqttEnsure() {
  if (WiFi.status() != WL_CONNECTED) wifiConnect();
  if (!mqtt.connected()) mqttConnect();
  mqtt.loop();
}

void publishEvent(bool fall, float totalAccel, float dist_cm, int waterADC) {
  char buf[180];
  snprintf(buf, sizeof(buf),
           "{\"device\":\"esp32_01\",\"fall\":%s,\"accel\":%.1f,\"dist\":%.1f,\"water\":%d,\"ms\":%lu}",
           fall ? "true" : "false", totalAccel, dist_cm, waterADC, (unsigned long)millis());
  mqtt.publish(TOPIC_EVENT, buf, false); // non-retained event
}

void publishStatus() {
  char buf[128];
  snprintf(buf, sizeof(buf), "{\"ip\":\"%s\",\"ms\":%lu}",
           WiFi.localIP().toString().c_str(), (unsigned long)millis());
  mqtt.publish(TOPIC_STATUS, buf, false);
}

// ================== Setup ==================
void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("System starting...");

  // Pins
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(WATER_SENSOR, INPUT);

  // I2C + MPU
  Wire.begin(21, 22);
  if (!mpu.begin()) {
    Serial.println("ERROR: MPU6050 not found. Check 3V3,GND,SDA=21,SCL=22.");
  } else {
    Serial.println("MPU6050 found!");
    mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
    mpu.setGyroRange(MPU6050_RANGE_500_DEG);
    mpu.setFilterBandwidth(MPU6050_BAND_5_HZ);
  }

  // Wi-Fi + MQTT
  wifiConnect();
  mqttConnect();
}

// ================== Loop ==================
void loop() {
  bool buzz = false;
  uint32_t now = millis();

  // --- MQTT keepalive early (important if loop gets busy)
  mqttEnsure();

  // ---- Ultrasonic ----
  digitalWrite(TRIG_PIN, LOW);  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH); delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  duration = pulseIn(ECHO_PIN, HIGH, 50000); // 50 ms timeout
  if (duration > 0) {
    distance_cm = duration * 0.034f / 2.0f;
    if (distance_cm <= DISTANCE_THRESHOLD_CM) buzz = true;
    Serial.print("Distance: "); Serial.print(distance_cm); Serial.println(" cm");
  } else {
    Serial.println("Distance: timeout");
  }

  // ---- Accelerometer (magnitude) ----
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);

  float totalAccel = sqrtf(
    a.acceleration.x * a.acceleration.x +
    a.acceleration.y * a.acceleration.y +
    a.acceleration.z * a.acceleration.z
  );
  Serial.print("Accel Magnitude: "); Serial.print(totalAccel); Serial.println(" m/s^2");

  // ---------- Fall detection state machine ----------
  // 1) Detect entry into free-fall
  if (!inFreeFall && totalAccel < LOW_G_THRESHOLD) {
    inFreeFall = true;
    freeFallStartMs = now;
    Serial.println("Free-fall started");
  }

  // 2) If in free-fall, look for impact within window
  if (inFreeFall) {
    if (totalAccel > HIGH_G_THRESHOLD) {
      // Confirmed fall: free-fall followed by impact
      fallDetected = true;
      fallLatchedUntilMs = now + FALL_LATCH_MS;
      inFreeFall = false; // reset sequence
      Serial.println("FALL CONFIRMED: free-fall -> impact");
    } else if (now - freeFallStartMs > FALL_SEQ_WINDOW_MS) {
      inFreeFall = false;
      // Serial.println("Free-fall timeout (no impact)");
    }
  }

  // 3) Strong impact only (no free-fall measured)
  if (totalAccel > IMPACT_ONLY_G_THRESHOLD && !fallDetected) {
    fallDetected = true;
    fallLatchedUntilMs = now + FALL_LATCH_MS;
    // Serial.println("FALL CONFIRMED: strong impact only");
  }

  // 4) Auto-clear latched fall after hold time
  if (fallDetected && now > fallLatchedUntilMs) {
    fallDetected = false;
    Serial.println("Fall latch cleared");
  }

  // ---- Water sensor ----
  int waterADC = analogRead(WATER_SENSOR);  // 0..4095
  if (waterADC > WATER_ADC_THRESHOLD) {
    Serial.println("ALERT: Water detected!");
    buzz = true;
  }
  Serial.print("Water ADC: "); Serial.println(waterADC);

  // ---- Buzzer control (simple debounce) ----
  // Buzz if any alert OR while fall is latched
  bool buzzerShouldOn = buzz || fallDetected;
  if (now - lastBuzzToggle >= BUZZ_DEBOUNCE_MS) {
    if (buzzerShouldOn) tone(BUZZER_PIN, 1000);
    else                noTone(BUZZER_PIN);
    lastBuzzToggle = now;
  }

  // ---- Consistent status line ----
  Serial.print("FallDetected: ");
  Serial.println(fallDetected ? "true" : "false");

  // ---- MQTT publishing (edge + heartbeat) ----
  // Publish when fall state changes
  if (fallDetected != lastFallState) {
    publishEvent(fallDetected, totalAccel, distance_cm, waterADC);
    lastFallState = fallDetected;
  }
  // Periodic heartbeat every 30s
  if (millis() - lastStatusMs > 30000) {
    publishStatus();
    lastStatusMs = millis();
  }

  delay(300);
}
