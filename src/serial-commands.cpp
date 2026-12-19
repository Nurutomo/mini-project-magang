#include <Arduino.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <esp_system.h>
#include "config.h"
#include "telemetry-module.h"
#include "wifi-manager.h"
#include "mqtt.h"
#include "serial-commands.h"

#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
namespace {
String serialCommand;
void (*meshCommandHandler)(String) = nullptr;
void (*otaCommandHandler)(String) = nullptr;

void printWifiHelp() {
  Serial.println("[help] wifi commands:");
  Serial.println("  wifi show                       show the active profile (password hidden)");
  Serial.println("  wifi scan                       queue a 2.4 GHz network scan");
  Serial.println("  wifi set <ssid> <password>      WPA2-PSK profile (empty password = open)");
  Serial.println("  wifi enterprise <ssid> <username> <password> [identity]");
  Serial.println("                                  WPA2-Enterprise PEAP/MSCHAPv2 profile");
  Serial.println("  wifi ca <single-line PEM>       set CA (escape newlines as \\n)");
  Serial.println("  wifi ca clear                   remove the CA from the active profile");
  Serial.println("  wifi save | wifi apply          persist to NVS | connect now");
  Serial.println("  wifi clear                      erase the saved profile");
}

void printMeshHelp() {
  Serial.println("[help] mesh commands:");
  Serial.println("  mesh show                       show channel and timing");
  Serial.println("  mesh set <channel 1..13> <sensor_interval_ms 500..86400000> <beacon_interval_ms 100..30000>");
  Serial.println("  mesh window <active_window_ms 200..86400000>");
  Serial.println("  sensor interval must exceed the active window; beacon <= half the window");
}

void printMqttHelp() {
  Serial.println("[help] mqtt commands:");
  Serial.println("  mqtt show                       show broker settings (password hidden)");
  Serial.println("  mqtt set <host> <port> [username password]");
  Serial.println("  mqtt transport tcp|websocket   choose MQTT transport");
  Serial.println("  mqtt tls on|off                 TLS for WebSocket (wss/ws)");
  Serial.println("  mqtt path <path>                WebSocket path, e.g. /mqtt");
  Serial.println("  mqtt topic <prefix>             topic prefix, e.g. unesa/ussc/sensor");
  Serial.println("  mqtt test                       publish one random sample tagged as this gateway");
  Serial.println("  mqtt save | mqtt clear          persist | erase saved settings");
}

void printOtaHelp() {
  Serial.println("[help] ota commands:");
  Serial.println("  ota check                       check for matching gateway firmware");
  Serial.println("  ota apply                       download and install matching firmware");
  Serial.println("  OTA needs Wi-Fi; manifest URL defaults to GitHub Pages; keep power stable.");
}

void printHelp() {
  Serial.println("[help] gateway commands (space-separated tokens):");
  Serial.println("  help [wifi|mesh|mqtt|ota]       show all commands or one group");
  Serial.println("  info                            show chip, MAC, build, and gateway info");
  printWifiHelp();
  printMeshHelp();
  printMqttHelp();
  printOtaHelp();
  Serial.println("[help] The firmware does not echo commands; your terminal may.");
}

bool isTokenField(const String &value, size_t maxLength) {
  if (value.isEmpty() || value.length() > maxLength) return false;
  for (size_t i = 0; i < value.length(); ++i) {
    const unsigned char c = static_cast<unsigned char>(value[i]);
    if (c <= 0x20 || c == 0x7F) return false; // No spaces, newlines, or control chars.
  }
  return true;
}

bool parseEnterpriseProfile(const String &fields, WifiProfile &profile) {
  String tokens[4];
  uint8_t count = 0;
  size_t pos = 0;
  while (pos < fields.length() && count < 4) {
    while (pos < fields.length() && isspace(static_cast<unsigned char>(fields[pos]))) ++pos;
    if (pos >= fields.length()) break;
    const size_t start = pos;
    while (pos < fields.length() && !isspace(static_cast<unsigned char>(fields[pos]))) ++pos;
    tokens[count++] = fields.substring(start, pos);
  }
  bool tooManyFields = false;
  while (pos < fields.length()) {
    if (!isspace(static_cast<unsigned char>(fields[pos]))) { tooManyFields = true; break; }
    ++pos;
  }
  if (count < 3 || tooManyFields) {
    Serial.println("[wifi] usage: wifi enterprise <ssid> <username> <password> [identity]");
    return false;
  }
  const String &ssid = tokens[0];
  const String &username = tokens[1];
  const String &password = tokens[2];
  const String &identity = count > 3 ? tokens[3] : username;
  if (!isTokenField(ssid, 32) || !isTokenField(username, 128) ||
      !isTokenField(password, 63) || !isTokenField(identity, 128)) {
    Serial.println("[wifi] invalid enterprise fields; each field must be one token (no spaces/newlines); SSID<=32, username/identity<=128, password 1..63");
    return false;
  }
  profile.ssid = ssid;
  profile.username = username;
  profile.password = password;
  profile.identity = identity;
  profile.enterprise = true;
  return true;
}
}

void setMeshCommandHandler(void (*handler)(String)) { meshCommandHandler = handler; }
void setOtaCommandHandler(void (*handler)(String)) { otaCommandHandler = handler; }

void pollSerialCommands() {
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      if (serialCommand.isEmpty()) continue;
      serialCommand.trim();
      WifiProfile profile = currentWifiProfile();
      if (serialCommand == "help") {
        printHelp();
      } else if (serialCommand == "info") {
        printDeviceInfo();
      } else if (serialCommand == "help wifi" || serialCommand == "wifi help" ||
                 serialCommand == "wifi") {
        printWifiHelp();
      } else if (serialCommand == "help mesh" || serialCommand == "mesh help") {
        printMeshHelp();
      } else if (serialCommand == "help mqtt" || serialCommand == "mqtt help") {
        printMqttHelp();
      } else if (serialCommand == "help ota" || serialCommand == "ota help" || serialCommand == "ota") {
        printOtaHelp();
      } else if (serialCommand.startsWith("mesh ")) {
        if (meshCommandHandler) meshCommandHandler(serialCommand);
      } else if (serialCommand.startsWith("ota ")) {
        if (otaCommandHandler) otaCommandHandler(serialCommand);
      } else if (serialCommand.startsWith("mqtt ")) {
        handleMqttCommand(serialCommand);
      } else if (serialCommand == "wifi show") {
        Serial.printf("[wifi] SSID=%s auth=%s password=%s ca=%s\n",
                      profile.ssid.c_str(), profile.enterprise ? "PEAP" : "PSK",
                      profile.password.isEmpty() ? "missing" : "set",
                      profile.caCert.isEmpty() ? "none" : "set");
      } else if (serialCommand == "wifi save") {
        if (wifiProfileIsEmpty()) {
          Serial.println("[wifi] set a profile first");
        } else {
          if (profile.enterprise && profile.identity.isEmpty()) profile.identity = profile.username;
          setWifiProfile(profile);
          saveWifiProfile();
          Serial.println("[wifi] profile saved in NVS");
          if (profile.password.isEmpty())
            Serial.println("[wifi] warning: password is empty; only open networks will connect");
        }
      } else if (serialCommand == "wifi clear") {
        clearSavedWifiProfile();
        Serial.println("[wifi] saved profile removed; reboot to use build defaults");
      } else if (serialCommand == "wifi ca clear") {
        profile.caCert = "";
        setWifiProfile(profile);
        Serial.println("[wifi] CA removed from active profile; use 'wifi save' to persist");
      } else if (serialCommand.startsWith("wifi ca ")) {
        String certificate = serialCommand.substring(8);
        certificate.replace("\\n", "\n");
        if (!certificate.startsWith("-----BEGIN CERTIFICATE-----") || !certificate.endsWith("-----END CERTIFICATE-----")) {
          Serial.println("[wifi] invalid PEM certificate");
        } else if (certificate.length() > 5000) {
          Serial.println("[wifi] CA certificate too long (max 5000 chars)");
        } else {
          profile.caCert = certificate;
          setWifiProfile(profile);
          Serial.println("[wifi] CA set; use 'wifi save' to persist");
        }
      } else if (serialCommand.startsWith("wifi enterprise ")) {
        if (parseEnterpriseProfile(serialCommand.substring(16), profile)) {
          setWifiProfile(profile);
          Serial.println("[wifi] enterprise profile set (password hidden); use 'wifi save' then 'wifi apply'");
        }
      } else if (serialCommand.startsWith("wifi set ")) {
        String fields = serialCommand.substring(9);
        fields.trim();
        const int split = fields.indexOf(' ');
        if (split <= 0 || split == static_cast<int>(fields.length()) - 1) {
          Serial.println("[wifi] usage: wifi set <ssid> <password>");
        } else {
          const String ssid = fields.substring(0, split);
          const String password = fields.substring(split + 1);
          if (ssid.length() > 32 || password.length() > 63 || ssid.indexOf(' ') >= 0) {
            Serial.println("[wifi] invalid PSK profile; SSID must be space-free (max 32); password max 63");
          } else {
            profile.ssid = ssid;
            profile.password = password;
            profile.username = "";
            profile.identity = "";
            profile.caCert = "";
            profile.enterprise = false;
            setWifiProfile(profile);
            Serial.println("[wifi] PSK profile set (password hidden); use 'wifi save' then 'wifi apply'");
          }
        }
      } else if (serialCommand == "wifi scan") {
        setWifiScanRequested();
        Serial.println("[wifi] scan queued");
      } else if (serialCommand == "wifi apply") {
        setWifiApplyRequested();
        Serial.println("[wifi] will reconnect with the new profile");
      } else {
        Serial.println("[serial] unknown command; use 'help'");
      }
      serialCommand = "";
    } else if (serialCommand.length() < 6000) {
      serialCommand += c;
    } else {
      serialCommand = "";
      Serial.println("[serial] command too long; discarded");
    }
  }
}
#endif

void printDeviceInfo() {
  uint8_t mac[6] = {};
  const bool macAvailable = esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK;
  const char *resetReason = "other";
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: resetReason = "poweron"; break;
    case ESP_RST_SW: resetReason = "software"; break;
    case ESP_RST_PANIC: resetReason = "panic"; break;
    case ESP_RST_INT_WDT: resetReason = "int_wdt"; break;
    case ESP_RST_TASK_WDT: resetReason = "task_wdt"; break;
    case ESP_RST_WDT: resetReason = "wdt"; break;
    case ESP_RST_DEEPSLEEP: resetReason = "deepsleep"; break;
    case ESP_RST_BROWNOUT: resetReason = "brownout"; break;
    case ESP_RST_EXT: resetReason = "external"; break;
    default: break;
  }
#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
  const char *role = "gateway";
#elif defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR && defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY
  const char *role = "sensor+relay";
#elif defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY
  const char *role = "relay";
#else
  const char *role = "sensor";
#endif
  Serial.printf("[info] firmware=%s build=%s %s sdk=%s\n", FW_VERSION, __DATE__, __TIME__, ESP.getSdkVersion());
  Serial.printf("[info] chip=%s rev=%u cores=%u cpu=%luMHz flash=%luKB role=%s\n",
                ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores(),
                static_cast<unsigned long>(ESP.getCpuFreqMHz()),
                static_cast<unsigned long>(ESP.getFlashChipSize() / 1024), role);
  if (macAvailable)
    Serial.printf("[info] mac=%02X:%02X:%02X:%02X:%02X:%02X device_id=%s\n",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], deviceId().c_str());
  else
    Serial.println("[info] mac=unavailable");
  Serial.printf("[info] heap_free=%lu heap_min=%lu uptime=%lus reset=%s\n",
                static_cast<unsigned long>(ESP.getFreeHeap()),
                static_cast<unsigned long>(ESP.getMinFreeHeap()),
                static_cast<unsigned long>(millis() / 1000UL), resetReason);
#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
  const bool wifiUp = WiFi.status() == WL_CONNECTED;
  Serial.printf("[info] wifi=%s", wifiUp ? "connected" : "disconnected");
  if (wifiUp)
    Serial.printf(" ssid=%s ip=%s rssi=%d channel=%ld", WiFi.SSID().c_str(),
                  WiFi.localIP().toString().c_str(), static_cast<int>(WiFi.RSSI()),
                  static_cast<long>(WiFi.channel()));
  Serial.println();
  Serial.printf("[info] mqtt=%s host=%s port=%u\n", mqttConnected() ? "connected" : "disconnected",
                mqttHostName().c_str(), mqttBrokerPort());
#endif
}
