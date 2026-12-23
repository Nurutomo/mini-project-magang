#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <string.h>
#include "config.h"
#include "telemetry.h"
#include "telemetry-module.h"
#include "mqtt.h"

#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
#include <WebSocketsClient.h>
#include <MQTTPubSubClient.h>

namespace {
WiFiClient wifiClient;
PubSubClient tcpMqttClient(wifiClient);
WebSocketsClient webSocket;
MQTTPubSub::PubSubClient<384> wsMqttClient;
Preferences mqttPreferences;
String mqttHost = MQTT_HOST;
uint16_t mqttPort = MQTT_PORT;
String mqttTopicPrefix = MQTT_TOPIC_PREFIX;
String mqttUser = MQTT_USER;
String mqttPassword = MQTT_PASSWORD;
String mqttPath = MQTT_WS_PATH;
bool mqttWebSocket = MQTT_USE_WEBSOCKET;
bool mqttTls = MQTT_WS_TLS;

bool activeMqttConnected() {
  return mqttWebSocket ? wsMqttClient.isConnected() : tcpMqttClient.connected();
}
void activeMqttDisconnect() {
  tcpMqttClient.disconnect();
  wsMqttClient.disconnect();
  webSocket.disconnect();
}
bool activeMqttPublish(const String &topic, const uint8_t *payload, size_t len, bool retained) {
  if (mqttWebSocket)
    return wsMqttClient.publish(topic, const_cast<uint8_t *>(payload), len, retained, 0);
  return tcpMqttClient.publish(topic.c_str(), payload, len, retained);
}
}

void loadMqttConfig() {
  mqttPreferences.begin(MQTT_CONFIG_NAMESPACE, true);
  mqttHost = mqttPreferences.getString(MQTT_CONFIG_HOST_KEY, MQTT_HOST);
  mqttPort = mqttPreferences.getUShort(MQTT_CONFIG_PORT_KEY, MQTT_PORT);
  mqttTopicPrefix = mqttPreferences.getString(MQTT_CONFIG_TOPIC_KEY, MQTT_TOPIC_PREFIX);
  mqttUser = mqttPreferences.getString(MQTT_CONFIG_USER_KEY, MQTT_USER);
  mqttPassword = mqttPreferences.getString(MQTT_CONFIG_PASSWORD_KEY, MQTT_PASSWORD);
  mqttWebSocket = mqttPreferences.getBool(MQTT_CONFIG_WS_KEY, MQTT_USE_WEBSOCKET);
  mqttTls = mqttPreferences.getBool(MQTT_CONFIG_TLS_KEY, MQTT_WS_TLS);
  mqttPath = mqttPreferences.getString(MQTT_CONFIG_PATH_KEY, MQTT_WS_PATH);
  mqttPreferences.end();
}

String mqttHostName() { return mqttHost; }
uint16_t mqttBrokerPort() { return mqttPort; }
bool mqttConnected() { return activeMqttConnected(); }
void initMqtt() {
  tcpMqttClient.setServer(mqttHost.c_str(), mqttPort);
  tcpMqttClient.setBufferSize(384);
  tcpMqttClient.setSocketTimeout(5);
  wsMqttClient.begin(webSocket);
  wsMqttClient.setOptions(30, true, 5000);
}
void disconnectMqtt() { activeMqttDisconnect(); }
void serviceMqtt() {
  if (mqttWebSocket) {
    if (wsMqttClient.isConnected()) wsMqttClient.update();
  } else tcpMqttClient.loop();
}

void reconnectMqtt() {
  if (activeMqttConnected() || mqttHost.isEmpty() || WiFi.status() != WL_CONNECTED) return;
  static uint32_t lastAttempt = 0;
  if (millis() - lastAttempt < 5000) return;
  lastAttempt = millis();
  String clientId = String(MQTT_CLIENT_ID);
  if (clientId.isEmpty()) clientId = String("ussc-gateway-") + WiFi.macAddress();
  clientId.replace(":", "");
  const String statusTopic = mqttTopicPrefix + "/gateway/status";
  bool ok = false;
  if (mqttWebSocket) {
    webSocket.disconnect();
    if (mqttTls) webSocket.beginSSL(mqttHost.c_str(), mqttPort, mqttPath.c_str(), nullptr, "mqtt");
    else webSocket.begin(mqttHost.c_str(), mqttPort, mqttPath.c_str(), "mqtt");
    webSocket.setReconnectInterval(5000);
    wsMqttClient.setWill(statusTopic, "offline", true, 1);
    ok = wsMqttClient.connect(clientId, mqttUser, mqttPassword);
    if (ok) ok = wsMqttClient.publish(statusTopic, String("online"), true, 1);
  } else {
    tcpMqttClient.setServer(mqttHost.c_str(), mqttPort);
    ok = !mqttUser.isEmpty()
        ? tcpMqttClient.connect(clientId.c_str(), mqttUser.c_str(), mqttPassword.c_str(), statusTopic.c_str(), 1, true, "offline")
        : tcpMqttClient.connect(clientId.c_str(), statusTopic.c_str(), 1, true, "offline");
    if (ok) tcpMqttClient.publish(statusTopic.c_str(), "online", true);
  }
  if (ok) Serial.printf("[gateway] MQTT %s connected\n", mqttWebSocket ? "WebSocket" : "TCP");
  else Serial.printf("[gateway] MQTT connect failed state=%d\n", mqttWebSocket ? wsMqttClient.getLastError() : tcpMqttClient.state());
}

void publishPacket(const TelemetryPacket &packet, int8_t rssi) {
  JsonDocument doc;
  if (packet.flags & FLAG_LUX_VALID) doc["lx"] = packet.luxCenti / 100.0f;
  if (packet.flags & FLAG_NTC_VALID) doc["tc"] = packet.batteryTempCentiC / 100.0f;
  if (packet.flags & FLAG_BATTERY_VALID) doc["bv"] = packet.batteryMilliVolts / 1000.0f;
  if (packet.flags & FLAG_PANEL_NTC_VALID) doc["ptc"] = packet.panelTempCentiC / 100.0f;
  if (packet.flags & FLAG_SOLAR_VOLTAGE_VALID) doc["pv"] = packet.solarMilliVolts / 1000.0f;
  doc["s"] = packet.sequence;
  doc["h"] = packet.hop;
  doc["r"] = rssi;
  doc["node"] = packet.nodeId;  // Originating sensor; topic identifies the last transmitter.
  char payload[224];
  const size_t len = serializeJson(doc, payload, sizeof(payload));
  const String topic = mqttTopicPrefix + "/" + String(packet.from).substring(5) + "/state";
  if (activeMqttConnected()) {
    const bool ok = activeMqttPublish(topic, reinterpret_cast<const uint8_t *>(payload), len, false);
    Serial.printf("[gateway] %s topic=%s payload=%s\n", ok ? "published" : "publish failed", topic.c_str(), payload);
  } else Serial.printf("[gateway] MQTT offline, dropped node=%s seq=%lu\n", packet.nodeId, static_cast<unsigned long>(packet.sequence));
}

void publishTestPacket() {
  TelemetryPacket packet = makeEmptyTelemetry();
  const String id = deviceId();
  strlcpy(packet.nodeId, id.c_str(), sizeof(packet.nodeId));
  strlcpy(packet.from, id.c_str(), sizeof(packet.from));
  static uint32_t testSequence = 0;
  packet.sequence = ++testSequence;
  packet.uptimeMs = millis();
  packet.hop = 0;
  packet.ttl = ESPNOW_TTL;
  packet.flags = FLAG_LUX_VALID | FLAG_NTC_VALID | FLAG_BATTERY_VALID | FLAG_PANEL_NTC_VALID | FLAG_SOLAR_VOLTAGE_VALID;
  packet.luxCenti = random(0, 120000);
  packet.batteryTempCentiC = static_cast<int16_t>(random(2000, 4500));
  packet.batteryMilliVolts = static_cast<uint16_t>(random(3500, 4200));
  packet.panelTempCentiC = static_cast<int16_t>(random(2500, 6000));
  packet.solarMilliVolts = static_cast<uint16_t>(random(4200, 5200));
  publishPacket(packet, static_cast<int8_t>(random(-80, -40)));
}

void handleMqttCommand(const String &command) {
  if (command == "mqtt test") {
    publishTestPacket();
    return;
  }
  if (command == "mqtt show") {
    Serial.printf("[mqtt] host=%s port=%u transport=%s tls=%s path=%s topic=%s username=%s password=[hidden]\n",
                  mqttHost.c_str(), mqttPort, mqttWebSocket ? "websocket" : "tcp", mqttTls ? "on" : "off",
                  mqttPath.c_str(), mqttTopicPrefix.c_str(), mqttUser.isEmpty() ? "(none)" : "(set)");
    return;
  }
  if (command == "mqtt save") {
    mqttPreferences.begin(MQTT_CONFIG_NAMESPACE, false);
    mqttPreferences.putString(MQTT_CONFIG_HOST_KEY, mqttHost);
    mqttPreferences.putUShort(MQTT_CONFIG_PORT_KEY, mqttPort);
    mqttPreferences.putString(MQTT_CONFIG_TOPIC_KEY, mqttTopicPrefix);
    mqttPreferences.putString(MQTT_CONFIG_USER_KEY, mqttUser);
    mqttPreferences.putString(MQTT_CONFIG_PASSWORD_KEY, mqttPassword);
    mqttPreferences.putBool(MQTT_CONFIG_WS_KEY, mqttWebSocket);
    mqttPreferences.putBool(MQTT_CONFIG_TLS_KEY, mqttTls);
    mqttPreferences.putString(MQTT_CONFIG_PATH_KEY, mqttPath);
    mqttPreferences.end();
    Serial.println("[mqtt] broker settings saved in NVS");
    return;
  }
  if (command == "mqtt clear") {
    mqttPreferences.begin(MQTT_CONFIG_NAMESPACE, false);
    mqttPreferences.clear();
    mqttPreferences.end();
    Serial.println("[mqtt] saved settings removed; reboot to use build defaults");
    return;
  }
  if (command == "mqtt transport tcp" || command == "mqtt transport websocket") {
    mqttWebSocket = command.endsWith("websocket");
    activeMqttDisconnect();
    Serial.printf("[mqtt] transport=%s; use 'mqtt save' to persist\n", mqttWebSocket ? "websocket" : "tcp");
    return;
  }
  if (command == "mqtt tls on" || command == "mqtt tls off") {
    mqttTls = command.endsWith("on");
    activeMqttDisconnect();
    Serial.printf("[mqtt] websocket TLS %s; use 'mqtt save' to persist\n", mqttTls ? "enabled" : "disabled");
    return;
  }
  if (command.startsWith("mqtt path ")) {
    const String path = command.substring(10);
    bool valid = path.startsWith("/") && path.length() <= 128;
    for (size_t i = 0; i < path.length(); ++i)
      if (static_cast<unsigned char>(path[i]) <= 0x20 || path[i] == '\\') valid = false;
    if (!valid) { Serial.println("[mqtt] path must start with / and contain 1..128 printable non-space characters"); return; }
    mqttPath = path;
    activeMqttDisconnect();
    Serial.println("[mqtt] path updated; use 'mqtt save' to persist");
    return;
  }
  if (command.startsWith("mqtt topic ")) {
    String prefix = command.substring(11);
    prefix.trim();
    bool validPrefix = !prefix.isEmpty() && prefix.length() <= 200 &&
        prefix[0] != '/' && prefix[prefix.length() - 1] != '/';
    bool segmentHasCharacter = false;
    for (size_t i = 0; i < prefix.length(); ++i) {
      const char c = prefix[i];
      const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '/';
      if (!allowed) validPrefix = false;
      if (c == '/') {
        if (!segmentHasCharacter) validPrefix = false;
        segmentHasCharacter = false;
      } else segmentHasCharacter = true;
    }
    if (!validPrefix || !segmentHasCharacter) {
      Serial.println("[mqtt] invalid topic prefix; use 1..200 chars of letters, digits, '.', '_' or '-' separated by '/', with no empty segments");
      return;
    }
    mqttTopicPrefix = prefix;
    Serial.println("[mqtt] topic prefix updated; use 'mqtt save' to persist");
    return;
  }
  if (command.startsWith("mqtt set ")) {
    String fields = command.substring(9);
    fields.trim();
    String values[4];
    uint8_t count = 0;
    while (fields.length() && count < 4) {
      const int split = fields.indexOf(' ');
      values[count++] = split < 0 ? fields : fields.substring(0, split);
      if (split < 0) fields = "";
      else { fields = fields.substring(split + 1); fields.trim(); }
    }
    bool validHost = values[0].length() <= 253;
    for (size_t i = 0; i < values[0].length(); ++i) {
      const char c = values[0][i];
      if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '-')) validHost = false;
    }
    if (count < 2 || count == 3 || !fields.isEmpty() || !validHost || values[0].isEmpty() ||
        values[0][0] == '.' || values[0][0] == '-' || values[0][values[0].length() - 1] == '.' ||
        values[0][values[0].length() - 1] == '-' || (count >= 3 && values[2].length() > 128) ||
        (count >= 4 && (values[2].isEmpty() || values[2].length() > 128 || values[3].length() > 128))) {
      Serial.println("[mqtt] usage: mqtt set <host> <port> [username password] (DNS/IPv4 host, tokens without spaces)");
      return;
    }
    char *end = nullptr;
    const long port = strtol(values[1].c_str(), &end, 10);
    if (!end || *end || port < 1 || port > 65535) {
      Serial.println("[mqtt] port must be 1..65535");
      return;
    }
    mqttHost = values[0];
    mqttPort = static_cast<uint16_t>(port);
    mqttUser = count >= 3 ? values[2] : "";
    mqttPassword = count >= 4 ? values[3] : "";
    activeMqttDisconnect();
    Serial.println("[mqtt] settings updated (password hidden); use 'mqtt save' to persist");
  }
}
#endif
