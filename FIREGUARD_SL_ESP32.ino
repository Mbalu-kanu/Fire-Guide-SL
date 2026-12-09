/*
  FIREGUARD-SL  ESP32 firmware v2 (heat based fire warning)
  Licence: MIT (see LICENSE)

  Parts: ESP32 DevKit, DHT11, active buzzer, green/yellow/red LEDs with 220 ohm resistors.
  Wiring (see docs/FIREGUARD_SL_Correct_Build.png):
    DHT11 DATA -> D4    Buzzer + -> D18
    Green LED  -> D23   Yellow LED -> D22   Red LED -> D21   (each through 220 ohm)
    All on the 3V3 side of the board, so the ESP32 can sit on the breadboard.

  SENSE    DHT11 reads temperature and humidity every 2 seconds.
  PROCESS  WARNING: temperature >= 38 C, or a rise of 4 C or more within 60 s.
           DANGER : temperature >= 45 C, or a rise of 8 C or more within 60 s.
           FAULT  : sensor stopped answering (3 failed reads in a row).
  ACT      LEDs + buzzer in the house. This works with NO WiFi at all.
  TRANSMIT JSON to MQTT topic  fireguard-sl/conrad643/readings  every 2 s.
           Retained "online"/"offline" on  .../status  (offline is sent by the broker
           automatically if the device loses power or WiFi: MQTT Last Will).
  CONTROL  The dashboard can send to  .../cmd :
             "test"    -> all LEDs + buzzer for 3 s (alarm self test)
             "silence" -> buzzer quiet for 2 minutes. LEDs stay on. Silence is cancelled
                          at once if WARNING becomes DANGER, and ends by itself.

  Libraries (Arduino IDE > Tools > Manage Libraries):
    "DHT sensor library" by Adafruit (accept "Adafruit Unified Sensor")
    "PubSubClient" by Nick O'Leary
  Board: "ESP32 Dev Module"
*/

// 1 = running in the Wokwi simulator (DHT22 part, Wokwi-GUEST WiFi, buzzer driven with tone)
// 0 = real hardware
#define SIMULATION 0

#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>

// ---------------- CHANGE THESE (real hardware only) ----------------
const char* WIFI_SSID_REAL     = "YOUR_WIFI_NAME";
const char* WIFI_PASSWORD_REAL = "YOUR_WIFI_PASSWORD";
// ESP32 only joins 2.4 GHz WiFi. A phone hotspot works well.
// --------------------------------------------------------------------

#if SIMULATION
  const char* WIFI_SSID = "Wokwi-GUEST";
  const char* WIFI_PASSWORD = "";
  #define DHT_TYPE DHT22
#else
  const char* WIFI_SSID = WIFI_SSID_REAL;
  const char* WIFI_PASSWORD = WIFI_PASSWORD_REAL;
  #define DHT_TYPE DHT11
#endif

// Thresholds (DHT11 reads up to 50 C only, so keep these below 50)
const float TEMP_WARNING = 38.0;
const float TEMP_DANGER  = 45.0;
const float RISE_WARNING = 4.0;
const float RISE_DANGER  = 8.0;

#define DHT_PIN     4
#define BUZZER_PIN  18
#define LED_GREEN   23
#define LED_YELLOW  22
#define LED_RED     21
#define BUZZER_ON   HIGH   // if your buzzer is silent on alarm and loud when safe, change to LOW

const char* MQTT_HOST    = "broker.hivemq.com";
const int   MQTT_PORT    = 1883;
const char* TOPIC_DATA   = "fireguard-sl/conrad643/readings";
const char* TOPIC_STATUS = "fireguard-sl/conrad643/status";
const char* TOPIC_CMD    = "fireguard-sl/conrad643/cmd";

const unsigned long READ_INTERVAL_MS = 2000;
const unsigned long SILENCE_MS       = 120000;
const unsigned long TEST_MS          = 3000;
const int HISTORY_SIZE = 30;   // 30 x 2 s = 60 s for the rise check

DHT dht(DHT_PIN, DHT_TYPE);
WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);

float history[HISTORY_SIZE];
int historyCount = 0, historyIndex = 0;
float lastTemp = NAN, lastHum = NAN, lastRise = 0;
int failedReads = 0;
String status = "STARTING", reason = "";
unsigned long lastRead = 0, lastWifiTry = 0, lastMqttTry = 0;
unsigned long silenceUntil = 0, testUntil = 0;
bool buzzerState = false;

bool silenced() { return silenceUntil && millis() < silenceUntil; }
bool testing()  { return testUntil && millis() < testUntil; }

// ---------- buzzer ----------
void buzzer(bool on) {
  if (on == buzzerState) return;
  buzzerState = on;
#if SIMULATION
  if (on) tone(BUZZER_PIN, 2200); else noTone(BUZZER_PIN);
#else
  digitalWrite(BUZZER_PIN, on ? BUZZER_ON : !BUZZER_ON);
#endif
}

// ---------- commands from the dashboard ----------
void onCommand(char* topic, byte* payload, unsigned int len) {
  String cmd;
  for (unsigned int i = 0; i < len; i++) cmd += (char)payload[i];
  cmd.trim();
  Serial.println("Command: " + cmd);
  if (cmd == "test")    testUntil = millis() + TEST_MS;
  if (cmd == "silence") silenceUntil = millis() + SILENCE_MS;
}

// ---------- WiFi / MQTT that never block the alarm ----------
void keepWifi() {
  if (WiFi.status() == WL_CONNECTED) return;
  if (millis() - lastWifiTry < 10000) return;
  lastWifiTry = millis();
  Serial.println("WiFi: trying to connect...");
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

void keepMqtt() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (mqtt.connected()) { mqtt.loop(); return; }
  if (millis() - lastMqttTry < 5000) return;
  lastMqttTry = millis();
  String id = "fireguard-esp32-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  Serial.print("MQTT: connecting... ");
  // Last Will: if we vanish, the broker publishes "offline" for us
  if (mqtt.connect(id.c_str(), NULL, NULL, TOPIC_STATUS, 1, true, "offline")) {
    Serial.println("OK");
    mqtt.publish(TOPIC_STATUS, "online", true);
    mqtt.subscribe(TOPIC_CMD);
  } else {
    Serial.println("failed, will retry");
  }
}

// ---------- decide ----------
void evaluate() {
  String before = status;
  if (failedReads >= 3) {
    status = "FAULT"; reason = "sensor not responding";
  } else if (!isnan(lastTemp)) {
    bool hotD = lastTemp >= TEMP_DANGER, riseD = lastRise >= RISE_DANGER;
    bool hotW = lastTemp >= TEMP_WARNING, riseW = lastRise >= RISE_WARNING;
    if (hotD || riseD)      { status = "DANGER";  reason = hotD ? "high temperature" : "temperature rising fast"; }
    else if (hotW || riseW) { status = "WARNING"; reason = hotW ? "high temperature" : "temperature rising fast"; }
    else                    { status = "SAFE";    reason = ""; }
  }
  // Safety: getting worse cancels a silence; going back to safe clears it
  if (status == "DANGER" && before != "DANGER") silenceUntil = 0;
  if (status == "SAFE") silenceUntil = 0;
}

// ---------- LEDs and buzzer ----------
void driveOutputs() {
  if (testing()) {
    digitalWrite(LED_GREEN, HIGH); digitalWrite(LED_YELLOW, HIGH); digitalWrite(LED_RED, HIGH);
    buzzer(true);
    return;
  }
  digitalWrite(LED_GREEN,  status == "SAFE");
  digitalWrite(LED_YELLOW, status == "WARNING" || status == "FAULT");
  digitalWrite(LED_RED,    status == "DANGER");

  bool beep = false;
  if (status == "DANGER")  beep = true;                       // continuous
  if (status == "WARNING") beep = (millis() % 1000) < 200;    // short beep every second
  if (silenced()) beep = false;
  buzzer(beep);
}

// ---------- sense ----------
void readSensor() {
  float h = dht.readHumidity();
  float t = dht.readTemperature();
  if (isnan(t) || isnan(h)) {
    failedReads++;
    Serial.println("DHT read failed. Check DATA on D4, VCC on 3V3, GND.");
    return;
  }
  failedReads = 0;
  lastTemp = t; lastHum = h;
  if (historyCount == HISTORY_SIZE) lastRise = t - history[historyIndex];
  else { lastRise = 0; historyCount++; }
  history[historyIndex] = t;
  historyIndex = (historyIndex + 1) % HISTORY_SIZE;
}

// ---------- transmit ----------
void publish() {
  char payload[260];
  const char* sil = silenced() ? "true" : "false";
  unsigned long up = millis() / 1000;
  if (isnan(lastTemp) || status == "FAULT") {
    snprintf(payload, sizeof(payload),
      "{\"temperature\":null,\"humidity\":null,\"rise\":null,\"status\":\"%s\",\"reason\":\"%s\",\"silenced\":%s,\"uptime\":%lu}",
      status.c_str(), reason.c_str(), sil, up);
  } else {
    snprintf(payload, sizeof(payload),
      "{\"temperature\":%.1f,\"humidity\":%.1f,\"rise\":%.1f,\"status\":\"%s\",\"reason\":\"%s\",\"silenced\":%s,\"uptime\":%lu}",
      lastTemp, lastHum, lastRise, status.c_str(), reason.c_str(), sil, up);
  }
  Serial.println(payload);
  if (mqtt.connected()) mqtt.publish(TOPIC_DATA, payload);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  pinMode(LED_GREEN, OUTPUT); pinMode(LED_YELLOW, OUTPUT); pinMode(LED_RED, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  buzzerState = true; buzzer(false);

  // Power on self test: all LEDs + short beep
  digitalWrite(LED_GREEN, HIGH); digitalWrite(LED_YELLOW, HIGH); digitalWrite(LED_RED, HIGH);
  buzzer(true); delay(300); buzzer(false); delay(700);

  dht.begin();
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  lastWifiTry = millis();
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onCommand);
  mqtt.setSocketTimeout(3);
  Serial.println("FIREGUARD-SL started");
}

void loop() {
  if (millis() - lastRead >= READ_INTERVAL_MS) {
    lastRead = millis();
    readSensor();
    evaluate();
    publish();
  }
  driveOutputs();
  keepWifi();
  keepMqtt();
}
