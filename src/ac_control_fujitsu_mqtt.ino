#include <ESP8266WiFi.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <ir_Fujitsu.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>
#include "secrets.h"

// ======= CONFIGURATION =======
#define LED_PIN     2       // On-board LED for status indication
#define IR_LED      0       // IR LED pin
#define MODEL       ARRAH2E // Fujitsu AC model

// ======= GLOBAL OBJECTS =======
IRFujitsuAC ac(IR_LED, MODEL, true);
WiFiClient espClient;
PubSubClient client(espClient);

// ======= STATE VARIABLES =======
unsigned long lastSend = 0;
unsigned long lastLedToggle = 0;
bool ledState = false;
bool sendNow = false;

// AC state structure
struct {
  uint8_t temperature = 24;
  uint8_t operation = 1; // 0=auto, 1=cool, 3=heat
  uint8_t fan = 0;       // 0=auto, 1=min, 2=med, 3=max
  bool swing = false;
  bool power = false;
} acState;

// ======= FUNCTIONS =======

void blinkLed(uint8_t times = 2, uint16_t duration = 50) {
  for (uint8_t i = 0; i < times; i++) {
    digitalWrite(LED_PIN, HIGH);
    delay(duration);
    digitalWrite(LED_PIN, LOW);
    delay(duration);
  }
}

void sendAcCommand() {
  if (acState.power) {
    ac.setTemp(acState.temperature);

    switch (acState.operation) {
      case 0: ac.setMode(kFujitsuAcModeAuto); break;
      case 1: ac.setMode(kFujitsuAcModeCool); break;
      case 3: ac.setMode(kFujitsuAcModeHeat); break;
      default: ac.setMode(kFujitsuAcModeCool); break;
    }

    ac.setSwing(acState.swing);

    switch (acState.fan) {
      case 0: ac.setFanSpeed(kFujitsuAcFanAuto); break;
      case 1: ac.setFanSpeed(kFujitsuAcFanLow); break;
      case 2: ac.setFanSpeed(kFujitsuAcFanMed); break;
      case 3: ac.setFanSpeed(kFujitsuAcFanHigh); break;
    }

    ac.setCmd(kFujitsuAcCmdTurnOn);
    blinkLed(2);
  } else {
    ac.setCmd(kFujitsuAcCmdTurnOff);
    blinkLed(1);
  }

  ac.send();
}

// MQTT status publishing
void publishAcState() {
  StaticJsonDocument<128> doc;
  doc["power"] = acState.power;
  doc["temp"]  = acState.temperature;
  doc["mode"]  = acState.power ? acState.operation : 255;
  doc["fan"]   = acState.fan;

  char buffer[128];
  serializeJson(doc, buffer);
  client.publish("ac/state", buffer);
  Serial.printf("[MQTT SENT] ac/state → %s\n", buffer);

  String msg = "Status=ON; IP=" + WiFi.localIP().toString();
  client.publish("ac/broadcast", msg.c_str());
  Serial.printf("[MQTT SENT] ac/broadcast → %s\n", msg.c_str());
}

// ======= MQTT CALLBACK =======
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String msg;
  for (unsigned int i = 0; i < length; i++) msg += (char)payload[i];
  Serial.printf("[MQTT RECEIVED] %s: %s\n", topic, msg.c_str());

  String topicStr = String(topic);

  if (topicStr == "ac/power") {
    acState.power = (msg == "on");

  } else if (topicStr == "ac/temp") {
    acState.temperature = msg.toInt();

  } else if (topicStr == "ac/mode") {
    if (msg == "off") {
      acState.power = false;
    } else {
      if (msg == "auto") acState.operation = 0;
      else if (msg == "cool") acState.operation = 1;
      else if (msg == "heat") acState.operation = 3;
      acState.power = true;
    }

  } else if (topicStr == "ac/fan") {
    if (msg == "auto") acState.fan = 0;
    else if (msg == "min") acState.fan = 1;
    else if (msg == "med") acState.fan = 2;
    else if (msg == "max") acState.fan = 3;

  } else if (topicStr == "ac/swing") {
    acState.swing = (msg == "on");
  }

  sendAcCommand();
  sendNow = true;
}

// ======= HOME ASSISTANT DISCOVERY =======
void publishDiscovery() {
  StaticJsonDocument<1024> doc;

  doc["name"] = "AC Fujitsu";
  doc["uniq_id"] = "ac_fujitsu_01";

  doc["temp_cmd_t"] = "ac/temp";
  doc["temp_stat_t"] = "ac/state";
  doc["temp_stat_tpl"] = "{{ value_json.temp }}";

  doc["curr_temp_t"] = "ac/state";
  doc["curr_temp_tpl"] = "{{ value_json.temp }}";

  doc["mode_cmd_t"] = "ac/mode";
  doc["mode_stat_t"] = "ac/state";
  doc["mode_stat_tpl"] = "{% set map = {0:'auto',1:'cool',3:'heat'} %}{{ map[value_json.mode] if value_json.mode in map else 'off' }}";

  doc["pow_cmd_t"] = "ac/power";
  doc["pow_stat_t"] = "ac/state";
  doc["pow_stat_tpl"] = "{{ 'on' if value_json.power else 'off' }}";

  doc["fan_mode_cmd_t"] = "ac/fan";
  doc["fan_mode_stat_t"] = "ac/state";
  doc["fan_mode_stat_tpl"] = "{% set map = ['auto','min','med','max'] %}{{ map[value_json.fan] if value_json.fan in range(4) else 'auto' }}";

  JsonArray modes = doc.createNestedArray("modes");
  modes.add("off"); modes.add("auto"); modes.add("cool"); modes.add("heat");

  JsonArray fan_modes = doc.createNestedArray("fan_modes");
  fan_modes.add("auto"); fan_modes.add("min"); fan_modes.add("med"); fan_modes.add("max");

  doc["min_temp"] = 18;
  doc["max_temp"] = 30;
  doc["temp_step"] = 1;
  doc["ret"] = false;

  uint8_t buffer[1024];
  size_t len = serializeJson(doc, buffer);
  client.publish("homeassistant/climate/ac_fujitsu/config", buffer, len, true);
}

// ======= MQTT CONNECTION HANDLER =======
void reconnectMQTT() {
  while (!client.connected()) {
    Serial.print("[MQTT] Connecting to broker... ");
    String clientId = "ESP01-AC-" + String(random(0xffff), HEX);
    bool success = mqttUser[0] == '\0' ?
      client.connect(clientId.c_str()) :
      client.connect(clientId.c_str(), mqttUser, mqttPass);

    if (success) {
      Serial.println("Connected!");
      client.subscribe("ac/power");
      client.subscribe("ac/temp");
      client.subscribe("ac/mode");
      client.subscribe("ac/fan");
      client.subscribe("ac/swing");
      publishDiscovery();
      sendNow = true;
    } else {
      Serial.printf("Failed (%d), retrying in 3s...\n", client.state());
      delay(3000);
    }
  }
}

// ======= LED STATUS INDICATOR =======
void updateLedStatus() {
  unsigned long now = millis();
  unsigned long interval = WiFi.status() != WL_CONNECTED ? 1000 : 500;

  if (WiFi.status() != WL_CONNECTED || !client.connected()) {
    if (now - lastLedToggle >= interval) {
      ledState = !ledState;
      digitalWrite(LED_PIN, ledState ? LOW : HIGH);
      lastLedToggle = now;
    }
  } else {
    digitalWrite(LED_PIN, LOW); // Stable connection
  }
}

// ======= SETUP =======
void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\n[WiFi] Connected. IP: " + WiFi.localIP().toString());

  ac.begin();
  ac.setModel(MODEL);

  client.setServer(mqttServer, 1883);
  client.setCallback(mqttCallback);
}

// ======= LOOP =======
void loop() {
  updateLedStatus();

  if (WiFi.status() == WL_CONNECTED) {
    if (!client.connected()) reconnectMQTT();
    client.loop();

    if (sendNow || millis() - lastSend > 10000) {
      lastSend = millis();
      sendNow = false;
      publishAcState();
    }
  }
}
