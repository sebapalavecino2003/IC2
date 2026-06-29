#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <DHT.h>

#define DHTPIN      4
#define DHTTYPE     DHT11
#define MQ2_PIN     34
#define FLAME_PIN   27
#define BUZZER_PIN  26

#define N 5
#define SLEEP_SECONDS 30

DHT dht(DHTPIN, DHTTYPE);

float buffer1[N];
float buffer2[N];
float buffer3[N];
int indice = 0;

float temperature = 0;
float humidity = 0;
int gasValue = 0;
int flame = HIGH;

const char* WIFI_SSID = "Karen";
const char* WIFI_PASS = "53271646";
const char* MQTT_BROKER = "192.168.0.195";
const int MQTT_PORT = 1883;
const char* MQTT_USER = "nodealert_esp32";
const char* MQTT_PASSWORD = "test_password";
const char* DEVICE_ID = "nodealert-03";
const float TEMP_UMBRAL = 50.0;
const int GAS_UMBRAL = 2000;

WiFiClient espClient;
PubSubClient client(espClient);

const String TOPIC_TELEMETRY = "nodealert/" + String(DEVICE_ID) + "/telemetry";
const String TOPIC_EVENTS    = "nodealert/" + String(DEVICE_ID) + "/events";

void logInfo(String msg) {
  Serial.print("[INFO] "); Serial.println(msg);
}

float calcularMedia(float* buffer) {
  float suma = 0;
  for (int i = 0; i < N; i++) suma += buffer[i];
  return suma / N;
}

void connectWiFi() {
  logInfo("Conectando a WiFi...");
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
    if (++attempts > 60) { ESP.restart(); }
  }
  Serial.println();
  logInfo("WiFi conectado. IP: " + WiFi.localIP().toString());
}

void reconnectMQTT() {
  while (!client.connected()) {
    logInfo("Conectando MQTT...");
    if (client.connect(DEVICE_ID, MQTT_USER, MQTT_PASSWORD)) {
      logInfo("MQTT conectado");
    } else {
      logError("Fallo MQTT: " + String(client.state()));
      delay(5000);
    }
  }
}

void logError(String msg) {
  Serial.print("[ERROR] "); Serial.println(msg);
}

void publishEvent(String eventType, String severity, String message) {
  StaticJsonDocument<256> doc;
  doc["device_id"] = DEVICE_ID;
  doc["event_type"] = eventType;
  doc["severity"] = severity;
  doc["message"] = message;
  char buffer[256];
  serializeJson(doc, buffer);
  client.publish(TOPIC_EVENTS.c_str(), buffer, true);
}

void publishTelemetry() {
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  if (!isnan(t) && !isnan(h)) { temperature = t; humidity = h; }
  gasValue = analogRead(MQ2_PIN);
  flame = digitalRead(FLAME_PIN);

  buffer1[indice] = temperature;
  buffer2[indice] = humidity;
  buffer3[indice] = gasValue;
  indice = (indice + 1) % N;

  float tempFilt = calcularMedia(buffer1);
  float humFilt  = calcularMedia(buffer2);
  float gasFilt  = calcularMedia(buffer3);

  bool alarmFlame = (flame == LOW);
  bool alarmGas   = (gasFilt >= GAS_UMBRAL);
  bool alarmTemp  = (tempFilt >= TEMP_UMBRAL);

  StaticJsonDocument<512> doc;
  doc["device_id"]   = DEVICE_ID;
  doc["temperature"] = tempFilt;
  doc["humidity"]    = humFilt;
  doc["gas_ppm"]     = gasFilt;
  doc["flame"]       = flame;
  doc["alarm_temp"]  = alarmTemp;
  doc["alarm_gas"]   = alarmGas;
  doc["alarm_flame"] = alarmFlame;

  char jsonBuffer[512];
  serializeJson(doc, jsonBuffer);
  client.publish(TOPIC_TELEMETRY.c_str(), jsonBuffer, true);

  if (alarmFlame) publishEvent("flame_detected", "critical", "Llama detectada");
  if (alarmGas)   publishEvent("gas_detected", "high", "Nivel elevado de gas");
  if (alarmTemp)  publishEvent("temperature_high", "medium", "Temperatura elevada");

  if (alarmTemp || alarmGas || alarmFlame) {
    tone(BUZZER_PIN, 2500);
    delay(500);
    noTone(BUZZER_PIN);
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("NodeAlert ESP32 iniciando...");

  pinMode(FLAME_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  dht.begin();

  for (int i = 0; i < N; i++) {
    buffer1[i] = dht.readTemperature();
    buffer2[i] = dht.readHumidity();
    buffer3[i] = analogRead(MQ2_PIN);
    delay(50);
  }

  connectWiFi();
  client.setServer(MQTT_BROKER, MQTT_PORT);
  reconnectMQTT();

  publishTelemetry();

  logInfo("Deep sleep " + String(SLEEP_SECONDS) + "s");
  client.disconnect();
  WiFi.disconnect(true);
  esp_sleep_enable_timer_wakeup(SLEEP_SECONDS * 1000000ULL);
  esp_deep_sleep_start();
}

void loop() {}
