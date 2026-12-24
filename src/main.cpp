#include <Arduino.h>
#include "config.h"
#include "telemetry.h"
#include "runtime.h"
#include "voltage-read.h"
#include "telemetry-module.h"
#include "display.h"
#include "mqtt.h"
#include "wifi-manager.h"
#include "wifi-scan-lifecycle.h"
#include "serial-commands.h"
#include "data-transceive.h"
#if defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR
#include "mesh-schedule.h"
#include "beacon-coalescer.h"
#include "channel-scan.h"
#endif

#include <WiFi.h>
#include <Preferences.h>
#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Update.h>
#endif
#include <Wire.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_sleep.h>
#include <esp_mac.h>
#include <math.h>
#include <stddef.h>
#include <string.h>
#include <ArduinoJson.h>
#if CONFIG_IDF_TARGET_ESP32C3
#include <driver/usb_serial_jtag.h>
#endif
#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
#include <time.h>
#include <sys/time.h>
#include <esp_rtc_time.h>
#include <esp_sntp.h>
#endif

namespace {
constexpr uint8_t BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
constexpr uint32_t SENSOR_SETTLE_MS = 4;

uint8_t runtimeMeshChannel = ESPNOW_CHANNEL;
uint32_t runtimeSensorIntervalMs = SAMPLE_INTERVAL_S * 1000UL;
uint32_t runtimeBeaconIntervalMs = SYNC_BEACON_INTERVAL_MS;
uint32_t runtimeActiveWindowMs = NODE_ACTIVE_WINDOW_MS;

bool serialConsoleConnected() {
#if defined(ARDUINO_USB_MODE) && ARDUINO_USB_MODE && CONFIG_IDF_TARGET_ESP32C3
  return usb_serial_jtag_is_connected();
#else
  return true; // UART-connected boards have no reliable host-presence signal.
#endif
}

// One send callback is shared by sensor samples and relay forwards. The owner
// is set before each send so a relay callback cannot mark a sensor send done.
enum class MeshSendOwner : uint8_t { None, Sensor, Relay };
volatile MeshSendOwner meshSendOwner = MeshSendOwner::None;
volatile bool sampleSendDone = false;
volatile esp_now_send_status_t sampleSendStatus = ESP_NOW_SEND_FAIL;
volatile bool relaySendDone = false;
volatile esp_now_send_status_t relaySendStatus = ESP_NOW_SEND_FAIL;

void onMeshSend(const esp_now_send_info_t *, esp_now_send_status_t status) {
  const MeshSendOwner owner = meshSendOwner;
  meshSendOwner = MeshSendOwner::None;
  if (owner == MeshSendOwner::Sensor) {
    sampleSendStatus = status;
    sampleSendDone = true;
  } else if (owner == MeshSendOwner::Relay) {
    relaySendStatus = status;
    relaySendDone = true;
  }
  if (status == ESP_NOW_SEND_SUCCESS) blinkStatusLed(1);
}

#if defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR
void pollNodeSerial();
void applyPendingSyncBeacon();
void onNodeReceive(const esp_now_recv_info_t *, const uint8_t *, int);
void serviceNodeMesh();
void serviceSampleBatch();
void queueUnsentSample(const TelemetryPacket &packet);
void startSampleBatch(const TelemetryPacket &reading);
#endif
#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
bool sendSyncBeacon(bool windowOpen);
void onGatewayReceive(const esp_now_recv_info_t *, const uint8_t *, int);
extern uint8_t gatewayRadioChannel;
#endif

RTC_DATA_ATTR uint8_t rtcMeshChannel = ESPNOW_CHANNEL;
RTC_DATA_ATTR uint32_t rtcSensorIntervalMs = SAMPLE_INTERVAL_S * 1000UL;
RTC_DATA_ATTR uint32_t rtcBeaconIntervalMs = SYNC_BEACON_INTERVAL_MS;
RTC_DATA_ATTR uint32_t rtcActiveWindowMs = NODE_ACTIVE_WINDOW_MS;
RTC_DATA_ATTR uint32_t lastSyncSleepMs = 0;
RTC_DATA_ATTR uint16_t missedSyncCount = 0;
RTC_DATA_ATTR bool rtcNodeSynced = false;

struct __attribute__((packed)) MeshConfigRecord {
  uint8_t version;
  uint8_t channel;
  uint32_t sensorIntervalMs;
  uint32_t beaconIntervalMs;
  uint32_t activeWindowMs;
  uint32_t checksum;
};
constexpr uint8_t MESH_CONFIG_RECORD_VERSION = 1;

uint32_t meshConfigChecksum(const MeshConfigRecord &record) {
  const auto *bytes = reinterpret_cast<const uint8_t *>(&record);
  uint32_t hash = 2166136261UL;
  for (size_t i = 0; i < offsetof(MeshConfigRecord, checksum); ++i) {
    hash = (hash ^ bytes[i]) * 16777619UL;
  }
  return hash;
}

void loadMeshConfig() {
  Preferences meshPreferences;
  if (meshPreferences.begin("mesh", true)) {
    MeshConfigRecord record{};
    const bool hasAtomicRecord = meshPreferences.getBytesLength("config_v1") == sizeof(record) &&
        meshPreferences.getBytes("config_v1", &record, sizeof(record)) == sizeof(record) &&
        record.version == MESH_CONFIG_RECORD_VERSION &&
        record.checksum == meshConfigChecksum(record);
    if (hasAtomicRecord) {
      runtimeMeshChannel = record.channel;
      runtimeSensorIntervalMs = record.sensorIntervalMs;
      runtimeBeaconIntervalMs = record.beaconIntervalMs;
      runtimeActiveWindowMs = record.activeWindowMs;
    } else if (!meshPreferences.isKey("config_v1") && meshPreferences.isKey("channel")) {
      runtimeMeshChannel = meshPreferences.getUChar("channel", runtimeMeshChannel);
      runtimeSensorIntervalMs = meshPreferences.getUInt("sensor_ms", runtimeSensorIntervalMs);
      runtimeBeaconIntervalMs = meshPreferences.getUInt("beacon_ms", runtimeBeaconIntervalMs);
      runtimeActiveWindowMs = meshPreferences.getUInt("active_ms", runtimeActiveWindowMs);
    }
    meshPreferences.end();
  }
  if (runtimeMeshChannel < 1 || runtimeMeshChannel > 13) runtimeMeshChannel = ESPNOW_CHANNEL;
  if (runtimeSensorIntervalMs < 500 || runtimeSensorIntervalMs > 86400000UL)
    runtimeSensorIntervalMs = SAMPLE_INTERVAL_S * 1000UL;
  if (runtimeActiveWindowMs < 100 || runtimeActiveWindowMs > 86400000UL)
    runtimeActiveWindowMs = NODE_ACTIVE_WINDOW_MS;
  if (runtimeSensorIntervalMs <= runtimeActiveWindowMs)
    runtimeActiveWindowMs = runtimeSensorIntervalMs > 200
        ? runtimeSensorIntervalMs - 1 : 200;
  if (runtimeBeaconIntervalMs < 100 || runtimeBeaconIntervalMs > 30000 ||
      runtimeBeaconIntervalMs > runtimeActiveWindowMs / 2) {
    runtimeBeaconIntervalMs = SYNC_BEACON_INTERVAL_MS;
    if (runtimeBeaconIntervalMs > runtimeActiveWindowMs / 2)
      runtimeBeaconIntervalMs = runtimeActiveWindowMs / 2;
    if (runtimeBeaconIntervalMs < 100) runtimeBeaconIntervalMs = 100;
  }
  rtcMeshChannel = runtimeMeshChannel;
  rtcSensorIntervalMs = runtimeSensorIntervalMs;
  rtcBeaconIntervalMs = runtimeBeaconIntervalMs;
  rtcActiveWindowMs = runtimeActiveWindowMs;
}

bool saveMeshConfig() {
  Preferences meshPreferences;
  if (!meshPreferences.begin("mesh", false)) return false;
  MeshConfigRecord record{};
  record.version = MESH_CONFIG_RECORD_VERSION;
  record.channel = runtimeMeshChannel;
  record.sensorIntervalMs = runtimeSensorIntervalMs;
  record.beaconIntervalMs = runtimeBeaconIntervalMs;
  record.activeWindowMs = runtimeActiveWindowMs;
  record.checksum = meshConfigChecksum(record);
  const size_t bytesWritten = meshPreferences.putBytes("config_v1", &record, sizeof(record));
  const bool saved = bytesWritten == sizeof(record);
  meshPreferences.end();
  if (!saved) return false;
  rtcMeshChannel = runtimeMeshChannel;
  rtcSensorIntervalMs = runtimeSensorIntervalMs;
  rtcBeaconIntervalMs = runtimeBeaconIntervalMs;
  rtcActiveWindowMs = runtimeActiveWindowMs;
  return true;
}

#if defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR
portMUX_TYPE syncBeaconMux = portMUX_INITIALIZER_UNLOCKED;
SyncBeacon pendingSyncBeacon{};
volatile bool hasPendingSyncBeacon = false;
bool nodeSynced = false;
bool nodeWindowOpen = false;
bool nodeSentThisWindow = false;
bool nodeConsoleEnabled = false;
bool nodeRadioReady = false;
uint8_t nodeRadioChannel = 0;
RTC_DATA_ATTR uint8_t channelScanCandidate = 1;
uint32_t lastChannelScanMs = 0;
RTC_DATA_ATTR ChannelScanState channelScanState{};
uint32_t nodeNextSlotAt = 0;
uint32_t nodeTransmitAt = 0;
uint32_t nodeWakeStartedMs = 0;
uint32_t nodeFallbackTransmitAt = 0;
uint32_t nodeWindowStartedAt = 0;
uint32_t nodeWindowEndsAt = 0;
uint32_t nodeInitialJitterMs = 0;
RTC_DATA_ATTR TelemetryPacket unsentSamples[UNSENT_SAMPLE_CAPACITY]{};
RTC_DATA_ATTR uint8_t unsentSampleCount = 0;
struct AckReceipt { uint32_t sequence; };
AckReceipt receivedAcks[UNSENT_SAMPLE_CAPACITY * 2]{};
volatile uint8_t receivedAckHead = 0, receivedAckTail = 0;
portMUX_TYPE receivedAckMux = portMUX_INITIALIZER_UNLOCKED;
TelemetryPacket sampleBatch[UNSENT_SAMPLE_CAPACITY + 1]{};
bool sampleBatchAcked[UNSENT_SAMPLE_CAPACITY + 1]{};
uint8_t sampleBatchCount = 0;
uint8_t sampleBatchIndex = 0;
bool sampleBatchActive = false;
bool sampleTxPending = false;
bool sampleBatchWaitingAcks = false;
bool sensorCollectionPending = false;
uint32_t sampleTxStartedAt = 0;
uint32_t sampleBatchDeadline = 0;
uint32_t sampleBatchNextSendAt = 0;
RTC_DATA_ATTR uint32_t rtcFallbackRemainingMs = 0;
uint32_t relayNextFrameAt = 0;
RTC_DATA_ATTR bool channelSwitchPending = false;
RTC_DATA_ATTR uint8_t channelSwitchTarget = 0;
uint32_t channelSwitchAt = 0;
RTC_DATA_ATTR uint32_t channelSwitchLastBeaconSequence = 0;
RTC_DATA_ATTR bool channelSwitchHasBeaconSequence = false;
RTC_DATA_ATTR uint32_t lastSyncBeaconSequence = 0;
uint32_t lastSyncBeaconAt = 0;
bool syncBeaconSeenSinceWake = false;
String nodeSerialCommand;
#endif

#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
uint32_t gatewayNextBeaconAt = 0;
uint32_t gatewayNextSensorSlotAt = 0;
uint32_t gatewayNextWindowAt = 0;
uint32_t gatewayWindowOpenedAt = 0;
uint32_t gatewayBeaconSequence = 0;
bool gatewayWindowActive = false;
bool gatewayChannelChangePending = false;
uint8_t gatewayPendingChannel = ESPNOW_CHANNEL;
uint32_t gatewayChannelSwitchAt = 0;
constexpr uint32_t GATEWAY_CHANNEL_ANNOUNCE_MS = 15000;
#endif

#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
String serialCommand;
bool wifiApplyRequested = false;
bool wifiScanRequested = false;
uint32_t wifiTimeSyncStartedMs = 0;
constexpr int64_t TIME_VALID_EPOCH = RTC_TIME_VALID;
constexpr unsigned long RTC_TIME_SAVE_INTERVAL_MS = 3600000UL;
RTC_DATA_ATTR int64_t rtcBackupUnixTime = 0;
RTC_DATA_ATTR uint64_t rtcBackupTimerUs = 0;
RTC_DATA_ATTR bool rtcBackupValid = false;
bool saveMeshConfig();
void handleOtaCommand(String command);

String gatewayFirmwareEnv() {
#if CONFIG_IDF_TARGET_ESP32C3
  return "gateway-esp32c3";
#else
  return "gateway-esp32classic";
#endif
}

const char *wifiAuthDisplayName(wifi_auth_mode_t auth) {
  switch (auth) {
    case WIFI_AUTH_OPEN: return "Open";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA-PSK";
    case WIFI_AUTH_WPA2_PSK: return "WPA2-PSK";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2-PSK";
    case WIFI_AUTH_ENTERPRISE: return "WPA2-Enterprise";
    case WIFI_AUTH_WPA3_PSK: return "WPA3-PSK";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3-PSK";
    case WIFI_AUTH_WAPI_PSK: return "WAPI-PSK";
    case WIFI_AUTH_OWE: return "OWE";
    case WIFI_AUTH_WPA3_ENT_192: return "WPA3-Enterprise 192";
    case WIFI_AUTH_WPA3_EXT_PSK: return "WPA3-PSK";
    case WIFI_AUTH_WPA3_EXT_PSK_MIXED_MODE: return "WPA3-PSK";
    case WIFI_AUTH_DPP: return "DPP";
    case WIFI_AUTH_WPA3_ENTERPRISE: return "WPA3-Enterprise";
    case WIFI_AUTH_WPA2_WPA3_ENTERPRISE: return "WPA2/WPA3-Enterprise";
    case WIFI_AUTH_WPA_ENTERPRISE: return "WPA-Enterprise";
    default: return "Unknown";
  }
}

String gatewayFirmwareBaseUrl() {
  String manifestUrl = OTA_MANIFEST_URL;
  if (manifestUrl.isEmpty()) return "";
  const int slash = manifestUrl.lastIndexOf('/');
  if (slash < 0) return "";
  return manifestUrl.substring(0, slash + 1);
}

void handleOtaCommand(String command) {
  command.trim();
  const bool apply = command == "ota apply";
  if (!apply && command != "ota check") {
    Serial.println("[ota] usage: ota check | ota apply");
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[ota] Wi-Fi is required");
    return;
  }
  const String baseUrl = gatewayFirmwareBaseUrl();
  if (baseUrl.isEmpty()) {
    Serial.println("[ota] OTA_MANIFEST_URL is not configured");
    return;
  }
  NetworkClientSecure secureClient;
  if (strlen(OTA_ROOT_CA)) secureClient.setCACert(OTA_ROOT_CA);
  else secureClient.useBuiltinCACertBundle();
  HTTPClient http;
  http.setTimeout(15000);
  const String manifestUrl = baseUrl + "manifest.json";
  if (!http.begin(secureClient, manifestUrl)) {
    Serial.println("[ota] cannot start manifest request");
    return;
  }
  const int status = http.GET();
  if (status != HTTP_CODE_OK) {
    Serial.printf("[ota] manifest request failed: HTTP %d\n", status);
    http.end();
    return;
  }
  JsonDocument manifest;
  const DeserializationError jsonError = deserializeJson(manifest, http.getStream());
  http.end();
  const String expectedChip = gatewayFirmwareEnv().endsWith("esp32c3") ? "ESP32-C3" : "ESP32";
  const String chip = manifest["builds"][0]["chipFamily"] | "";
  const String imagePath = manifest["builds"][0]["parts"][2]["path"] | "";
  const int offset = manifest["builds"][0]["parts"][2]["offset"] | -1;
  if (jsonError || chip != expectedChip || imagePath != "firmware.bin" || offset != 65536) {
    Serial.println("[ota] invalid or mismatched gateway manifest; no update applied");
    return;
  }
  Serial.printf("[ota] %s firmware %s; current %s\n", gatewayFirmwareEnv().c_str(),
                (const char *)(manifest["version"] | "unknown"), FW_VERSION);
  if (!apply) return;
  const String imageUrl = baseUrl + imagePath;
  if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
    Serial.printf("[ota] cannot begin update (%u)\n", Update.getError());
    return;
  }
  HTTPClient image;
  image.setTimeout(30000);
  if (!image.begin(secureClient, imageUrl)) {
    Update.abort();
    Serial.println("[ota] cannot start firmware request");
    return;
  }
  const int imageStatus = image.GET();
  if (imageStatus != HTTP_CODE_OK) {
    image.end();
    Update.abort();
    Serial.printf("[ota] firmware request failed: HTTP %d\n", imageStatus);
    return;
  }
  const int expectedLength = image.getSize();
  if (expectedLength <= 0) {
    image.end();
    Update.abort();
    Serial.println("[ota] invalid firmware length");
    return;
  }
  const size_t written = Update.writeStream(image.getStream());
  image.end();
  if (written != static_cast<size_t>(expectedLength) || !Update.end(true)) {
    Serial.printf("[ota] firmware write failed (%u of %d bytes)\n",
                  static_cast<unsigned>(written), expectedLength);
    Update.abort();
    return;
  }
  Serial.println("[ota] update complete; restarting gateway");
  delay(500);
  ESP.restart();
}

void handleMeshCommand(String command) {
  command.trim();
  const uint8_t previousChannel = runtimeMeshChannel;
  const uint32_t previousSensorIntervalMs = runtimeSensorIntervalMs;
  const uint32_t previousBeaconIntervalMs = runtimeBeaconIntervalMs;
  const uint32_t previousActiveWindowMs = runtimeActiveWindowMs;
  if (command == "mesh show") {
    const uint8_t displayedChannel = WiFi.status() == WL_CONNECTED
        ? static_cast<uint8_t>(WiFi.channel()) : runtimeMeshChannel;
    Serial.printf("[mesh] channel=%u sensor_interval_ms=%lu beacon_interval_ms=%lu active_window_ms=%lu\n",
                  displayedChannel, static_cast<unsigned long>(runtimeSensorIntervalMs),
                  static_cast<unsigned long>(runtimeBeaconIntervalMs),
                  static_cast<unsigned long>(runtimeActiveWindowMs));
    return;
  }
  if (command.startsWith("mesh window ")) {
    String value = command.substring(12); value.trim();
    char *end = nullptr;
    const unsigned long windowMs = strtoul(value.c_str(), &end, 10);
    if (value.isEmpty() || !end || *end || windowMs < 200 || windowMs > 86400000UL) {
      Serial.println("[mesh] usage: mesh window <active_window_ms 200..86400000>");
      return;
    }
    if (windowMs >= runtimeSensorIntervalMs) {
      Serial.printf("[mesh] active window must be shorter than the sensor interval (%lu ms)\n",
                    static_cast<unsigned long>(runtimeSensorIntervalMs));
      return;
    }
    const uint32_t maxBeaconMs = static_cast<uint32_t>(windowMs / 2);
    const uint32_t newBeaconMs = runtimeBeaconIntervalMs > maxBeaconMs
        ? (maxBeaconMs < 100 ? 100 : maxBeaconMs) : runtimeBeaconIntervalMs;
    runtimeActiveWindowMs = static_cast<uint32_t>(windowMs);
    runtimeBeaconIntervalMs = newBeaconMs;
    if (!saveMeshConfig()) {
      runtimeActiveWindowMs = previousActiveWindowMs;
      runtimeBeaconIntervalMs = previousBeaconIntervalMs;
      rtcActiveWindowMs = previousActiveWindowMs;
      rtcBeaconIntervalMs = previousBeaconIntervalMs;
      Serial.println("[mesh] NVS save failed; previous configuration retained");
    } else {
      const uint32_t now = millis();
      gatewayWindowActive = false;
      gatewayNextWindowAt = now + runtimeSensorIntervalMs;
      gatewayNextSensorSlotAt = gatewayNextWindowAt;
      gatewayNextBeaconAt = now;
      Serial.printf("[mesh] active window=%lu ms beacon=%lu ms saved in NVS\n",
                    static_cast<unsigned long>(runtimeActiveWindowMs),
                    static_cast<unsigned long>(runtimeBeaconIntervalMs));
    }
    return;
  }
  if (!command.startsWith("mesh set ")) return;
  String fields = command.substring(9); fields.trim();
  String values[3]; uint8_t count = 0;
  while (fields.length() && count < 3) {
    const int split = fields.indexOf(' ');
    values[count++] = split < 0 ? fields : fields.substring(0, split);
    if (split < 0) fields = ""; else { fields = fields.substring(split + 1); fields.trim(); }
  }
  char *end = nullptr;
  const long channel = count > 0 ? strtol(values[0].c_str(), &end, 10) : 0;
  bool valid = count == 3 && fields.isEmpty() && end && !*end && channel >= 1 && channel <= 13;
  const long sensorMs = count > 1 ? strtol(values[1].c_str(), &end, 10) : 0;
  valid = valid && end && !*end && sensorMs >= 500 && sensorMs <= 86400000L &&
          sensorMs > runtimeActiveWindowMs;
  const long beaconMs = count > 2 ? strtol(values[2].c_str(), &end, 10) : 0;
  valid = valid && end && !*end && beaconMs >= 100 && beaconMs <= 30000 &&
          beaconMs <= runtimeActiveWindowMs / 2;
  if (!valid) {
    Serial.println("[mesh] usage: mesh set <channel 1..13> <sensor_interval_ms 500..86400000> <beacon_interval_ms 100..30000>; sensor interval must exceed active window and beacon <= half window");
    return;
  }
  if (WiFi.status() == WL_CONNECTED && channel != WiFi.channel()) {
    Serial.printf("[mesh] channel %ld conflicts with Wi-Fi AP channel %ld; AP channel is authoritative\n",
                  channel, static_cast<long>(WiFi.channel()));
    return;
  }
  if (channel != previousChannel) {
    gatewayChannelChangePending = true;
    gatewayPendingChannel = static_cast<uint8_t>(channel);
    gatewayChannelSwitchAt = millis() + GATEWAY_CHANNEL_ANNOUNCE_MS;
  } else if (channel == previousChannel) {
    gatewayChannelChangePending = false;
    gatewayPendingChannel = previousChannel;
    gatewayChannelSwitchAt = 0;
  }
  runtimeMeshChannel = static_cast<uint8_t>(channel);
  runtimeSensorIntervalMs = static_cast<uint32_t>(sensorMs);
  runtimeBeaconIntervalMs = static_cast<uint32_t>(beaconMs);
  if (!saveMeshConfig()) {
    gatewayChannelChangePending = false;
    gatewayPendingChannel = previousChannel;
    gatewayChannelSwitchAt = 0;
    runtimeMeshChannel = previousChannel;
    runtimeSensorIntervalMs = previousSensorIntervalMs;
    runtimeBeaconIntervalMs = previousBeaconIntervalMs;
    runtimeActiveWindowMs = previousActiveWindowMs;
    rtcMeshChannel = previousChannel;
    rtcSensorIntervalMs = previousSensorIntervalMs;
    rtcBeaconIntervalMs = previousBeaconIntervalMs;
    rtcActiveWindowMs = previousActiveWindowMs;
    Serial.println("[mesh] NVS save failed; previous configuration retained");
  } else {
    const uint32_t now = millis();
    if (gatewayWindowActive) {
      gatewayNextWindowAt = gatewayWindowOpenedAt + runtimeSensorIntervalMs;
      if (static_cast<int32_t>(now - gatewayNextWindowAt) >= 0)
        gatewayNextWindowAt = now + runtimeSensorIntervalMs;
    } else gatewayNextWindowAt = now + runtimeSensorIntervalMs;
    gatewayNextSensorSlotAt = gatewayWindowActive ? gatewayWindowOpenedAt : gatewayNextWindowAt;
    gatewayNextBeaconAt = now;
    if (gatewayChannelChangePending)
      Serial.printf("[mesh] saved; announcing channel %u on old channel for %lu ms before switch\n",
                    gatewayPendingChannel,
                    static_cast<unsigned long>(GATEWAY_CHANNEL_ANNOUNCE_MS));
    else
      Serial.println("[mesh] saved in NVS; new intervals take effect after current window");
  }
}

bool currentTimeValid() { return time(nullptr) >= TIME_VALID_EPOCH; }

void restoreRtcTime() {
  if (!rtcBackupValid || rtcBackupUnixTime < TIME_VALID_EPOCH) return;
  const uint64_t nowUs = esp_rtc_get_time_us();
  if (nowUs <= rtcBackupTimerUs) return;
  const uint64_t elapsedMs = (nowUs - rtcBackupTimerUs) / 1000ULL;
  if (elapsedMs > 30ULL * 24ULL * 60ULL * 60ULL * 1000ULL) return;
  timeval tv{};
  tv.tv_sec = static_cast<time_t>(rtcBackupUnixTime + static_cast<int64_t>(elapsedMs / 1000ULL));
  tv.tv_usec = static_cast<suseconds_t>((elapsedMs % 1000ULL) * 1000ULL);
  if (settimeofday(&tv, nullptr) != 0) {
    Serial.println("[time] failed to restore RTC estimate"); return;
  }
  Serial.println("[time] restored approximate RTC time; NTP will correct it");
}

void markNtpSyncStarted() {
  wifiTimeSyncStartedMs = millis();
}

void saveRtcTime() {
  const time_t now = time(nullptr);
  if (now < TIME_VALID_EPOCH) return;
  rtcBackupUnixTime = now;
  rtcBackupTimerUs = esp_rtc_get_time_us();
  rtcBackupValid = true;
}

void pollTimeSync() {
  static bool ntpConfirmed = false;
  static bool timeoutReported = false;
  static uint32_t lastRtcSaveMs = 0;
  if (WiFi.status() != WL_CONNECTED) { timeoutReported = false; return; }

  if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
    if (!ntpConfirmed) {
      ntpConfirmed = true;
      saveRtcTime();
      lastRtcSaveMs = millis();
      struct tm now{};
      if (getLocalTime(&now, 0)) {
        char formatted[24]; strftime(formatted, sizeof(formatted), "%Y-%m-%d %H:%M:%S UTC", &now);
        Serial.printf("[time] NTP synchronized; system time=%s\n", formatted);
      }
    } else if (millis() - lastRtcSaveMs >= RTC_TIME_SAVE_INTERVAL_MS) {
      saveRtcTime();
      lastRtcSaveMs = millis();
    }
  } else if (millis() - wifiTimeSyncStartedMs >= TIME_SYNC_TIMEOUT_MS && !timeoutReported) {
    timeoutReported = true;
    Serial.printf("[time] NTP not confirmed; %s\n",
                  currentTimeValid() ? "using approximate RTC time" : "timestamps unavailable");
  }
}
#endif

#if defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR
#if defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY && ESPNOW_ENABLE_RELAY
void onRelayReceive(const esp_now_recv_info_t *, const uint8_t *data, int len);
void onRelayBeacon(const uint8_t *data);
void onRelayAck(const AckPacket *ack);
void serviceRelayQueues();
bool relayHasPendingWork();
#endif

uint32_t ackDeadline();

void clearReceivedAcks() {
  portENTER_CRITICAL(&receivedAckMux);
  receivedAckTail = receivedAckHead;
  portEXIT_CRITICAL(&receivedAckMux);
}

bool takeSampleAck(uint32_t sequence) {
  bool found = false;
  portENTER_CRITICAL(&receivedAckMux);
  for (uint8_t i = receivedAckTail; i != receivedAckHead;
       i = static_cast<uint8_t>((i + 1) % (UNSENT_SAMPLE_CAPACITY * 2))) {
    if (receivedAcks[i].sequence == sequence) {
      receivedAcks[i].sequence = 0;
      found = true;
    }
  }
  while (receivedAckTail != receivedAckHead && receivedAcks[receivedAckTail].sequence == 0)
    receivedAckTail = static_cast<uint8_t>((receivedAckTail + 1) % (UNSENT_SAMPLE_CAPACITY * 2));
  portEXIT_CRITICAL(&receivedAckMux);
  return found;
}

void onNodeReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (isValidAckPacket(data, static_cast<size_t>(len))) {
    const auto *ack = reinterpret_cast<const AckPacket *>(data);
    if (strncmp(ack->target, deviceId().c_str(), NODE_ID_MAX_LEN) == 0) {
      portENTER_CRITICAL(&receivedAckMux);
      const uint8_t next = static_cast<uint8_t>((receivedAckHead + 1) % (UNSENT_SAMPLE_CAPACITY * 2));
      if (next == receivedAckTail) receivedAckTail = static_cast<uint8_t>((receivedAckTail + 1) % (UNSENT_SAMPLE_CAPACITY * 2));
      receivedAcks[receivedAckHead].sequence = ack->sequence;
      receivedAckHead = next;
      portEXIT_CRITICAL(&receivedAckMux);
      blinkStatusLed(1);
    }
#if defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY && ESPNOW_ENABLE_RELAY
    onRelayAck(ack);
#endif
    return;
  }
  if (isValidSyncBeacon(data, static_cast<size_t>(len))) {
    const auto *beacon = reinterpret_cast<const SyncBeacon *>(data);
    portENTER_CRITICAL(&syncBeaconMux);
    coalesceNewestBeacon(pendingSyncBeacon, hasPendingSyncBeacon, *beacon);
    portEXIT_CRITICAL(&syncBeaconMux);
    blinkStatusLed(1);
#if defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY && ESPNOW_ENABLE_RELAY
    onRelayBeacon(data);
#endif
    return;
  }
#if defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY && ESPNOW_ENABLE_RELAY
  if (isValidTelemetryPacket(data, static_cast<size_t>(len))) onRelayReceive(info, data, len);
#endif
}

void applyPendingSyncBeacon() {
  SyncBeacon beacon{};
  bool pending = false;
  portENTER_CRITICAL(&syncBeaconMux);
  if (hasPendingSyncBeacon) { beacon = pendingSyncBeacon; hasPendingSyncBeacon = false; pending = true; }
  portEXIT_CRITICAL(&syncBeaconMux);
  if (!pending) return;
  const uint32_t now = millis();
  if (lastSyncBeaconSequence != 0 &&
      !isNewerBeaconSequence(beacon.sequence, lastSyncBeaconSequence)) {
    // A gateway reboot restarts its sequence at 1. Accept it once the beacon
    // stream has been quiet for a few intervals, but still drop fast duplicates.
    const bool quiet = lastSyncBeaconAt == 0 ||
        static_cast<uint32_t>(now - lastSyncBeaconAt) >= runtimeBeaconIntervalMs * 3UL;
    if (beacon.sequence == lastSyncBeaconSequence || !quiet) return;
  }
  lastSyncBeaconSequence = beacon.sequence;
  lastSyncBeaconAt = now;
  syncBeaconSeenSinceWake = true;
  recordBeaconFound(channelScanState);
  if (beacon.channel != nodeRadioChannel) {
    if (esp_wifi_set_channel(beacon.channel, WIFI_SECOND_CHAN_NONE) != ESP_OK) return;
    if (esp_now_is_peer_exist(BROADCAST_MAC)) esp_now_del_peer(BROADCAST_MAC);
    esp_now_peer_info_t peer{};
    memcpy(peer.peer_addr, BROADCAST_MAC, sizeof(BROADCAST_MAC));
    peer.channel = beacon.channel;
    peer.encrypt = false;
    if (esp_now_add_peer(&peer) != ESP_OK) return;
    nodeRadioChannel = beacon.channel;
  }
  if (beacon.next_channel != beacon.channel && beacon.channel_switch_delay_ms > 0) {
    const uint32_t switchAt = millis() + beacon.channel_switch_delay_ms;
    const uint32_t remainingToWindow = beacon.window_open ? beacon.window_remaining_ms
        : beacon.remaining_sleep_ms;
    const bool sequenceChanged = !channelSwitchHasBeaconSequence ||
        static_cast<int32_t>(beacon.sequence - channelSwitchLastBeaconSequence) > 0;
    if (sequenceChanged && !beacon.window_open && remainingToWindow >
        beacon.channel_switch_delay_ms + beacon.active_window_ms + 500UL) {
      channelSwitchLastBeaconSequence = beacon.sequence;
      channelSwitchHasBeaconSequence = true;
      channelSwitchTarget = beacon.next_channel;
      channelSwitchPending = true;
      channelSwitchAt = switchAt;
    }
  } else if (beacon.next_channel == beacon.channel) {
    channelSwitchPending = false;
    channelSwitchHasBeaconSequence = false;
  }
  const bool newSensorSchedule = !nodeSynced ||
      beacon.sensor_interval_ms != runtimeSensorIntervalMs ||
      beacon.active_window_ms != runtimeActiveWindowMs;
  runtimeMeshChannel = beacon.channel;
  runtimeSensorIntervalMs = beacon.sensor_interval_ms;
  runtimeBeaconIntervalMs = beacon.beacon_interval_ms;
  runtimeActiveWindowMs = beacon.active_window_ms;
  const bool wasWindowOpen = nodeWindowOpen;
  nodeWindowOpen = beacon.window_open != 0;
  if (nodeWindowOpen && !wasWindowOpen) {
    nodeSentThisWindow = false;
    nodeWindowStartedAt = now;
    missedSyncCount = 0;
    nodeWindowEndsAt = now + beacon.window_remaining_ms;
    nodeTransmitAt = now + nodeInitialJitterMs + static_cast<uint32_t>(random(5, 25));
  } else if (nodeWindowOpen) {
    const uint32_t advertisedEnd = now + beacon.window_remaining_ms;
    if (static_cast<int32_t>(advertisedEnd - nodeWindowEndsAt) < 0)
      nodeWindowEndsAt = advertisedEnd;
  }
  nodeNextSlotAt = nodeWindowOpen ? nodeWindowEndsAt : now + beacon.remaining_sleep_ms;
  if (!nodeWindowOpen) {
    const uint32_t jitter = newSensorSchedule
        ? nodeInitialJitterMs + static_cast<uint32_t>(random(5, 25)) : 0;
    nodeTransmitAt = nodeNextSlotAt + jitter;
  }
  nodeSynced = true;
  rtcNodeSynced = true;
  nodeWakeStartedMs = now;
  channelScanCandidate = beacon.channel;
  rtcMeshChannel = beacon.channel;
  rtcSensorIntervalMs = beacon.sensor_interval_ms;
  rtcBeaconIntervalMs = beacon.beacon_interval_ms;
  rtcActiveWindowMs = beacon.active_window_ms;
  if (missedSyncCount > 0) --missedSyncCount;
  lastSyncSleepMs = beacon.remaining_sleep_ms;
  nodeWindowOpen = beacon.window_open != 0;
  if (!nodeWindowOpen) nodeSentThisWindow = false;
  else if (beacon.window_remaining_ms == beacon.active_window_ms) nodeSentThisWindow = false;
  if (nodeConsoleEnabled) Serial.printf("[mesh] sync seq=%lu channel=%u window=%s next=%lums\n",
      static_cast<unsigned long>(beacon.sequence), beacon.channel,
      nodeWindowOpen ? "open" : "closed", static_cast<unsigned long>(beacon.remaining_sleep_ms));
}

bool beginSensorCollection() {
  if (sensorCollectionPending || !beginTelemetryCollection()) return false;
  sensorCollectionPending = true;
  return true;
}

void serviceSensorCollection(uint32_t now) {
  if (!sensorCollectionPending) {
    if (nodeSynced && nodeWindowOpen && !nodeSentThisWindow && !sampleBatchActive &&
        !sampleTxPending && static_cast<int32_t>(now - nodeTransmitAt) >= 0 &&
        static_cast<int32_t>(now - nodeWindowEndsAt) < 0) {
      if (beginSensorCollection()) nodeSentThisWindow = true;
    } else if (!nodeSynced && nodeRadioReady && !channelScanState.scanning &&
               !channelScanState.exhausted && !sampleBatchActive && !sampleTxPending &&
               static_cast<int32_t>(now - nodeFallbackTransmitAt) >= 0) {
      if (beginSensorCollection()) {
        nodeFallbackTransmitAt = now + runtimeSensorIntervalMs;
        rtcFallbackRemainingMs = runtimeSensorIntervalMs;
      }
    }
    return;
  }
  if (!serviceTelemetryCollection()) return;
  const TelemetryPacket reading = takeTelemetryCollection();
  sensorCollectionPending = false;
  if (nodeSynced && nodeWindowOpen) nodeSentThisWindow = true;
  if (nodeRadioReady &&
      (!nodeSynced || !nodeWindowOpen || static_cast<int32_t>(nodeWindowEndsAt - millis()) > 100)) {
    startSampleBatch(reading);
  } else {
    queueUnsentSample(reading);
  }
}

void serviceNodeMesh() {
  if (nodeConsoleEnabled && !serialConsoleConnected()) nodeConsoleEnabled = false;
  else if (!nodeConsoleEnabled && serialConsoleConnected()) {
    nodeConsoleEnabled = true;
    Serial.begin(115200);
    Serial.printf("[node] console active; channel=%u interval=%lus\n",
        runtimeMeshChannel, static_cast<unsigned long>(runtimeSensorIntervalMs / 1000UL));
  }
  if (nodeConsoleEnabled) pollNodeSerial();
  applyPendingSyncBeacon();

  const uint32_t now = millis();
  if (channelSwitchPending && nodeWindowOpen) {
    const uint32_t remainingToSwitch = channelSwitchAt - now;
    const uint32_t remainingToWindow = nodeWindowEndsAt - now;
    if (static_cast<int32_t>(remainingToSwitch) <= 0 ||
        remainingToSwitch <= remainingToWindow + 500UL) {
      channelSwitchPending = false;
      channelSwitchHasBeaconSequence = false;
    }
  }
  if (channelSwitchPending && static_cast<int32_t>(now - channelSwitchAt) >= 0) {
    if (nodeRadioReady) {
      esp_now_deinit();
      nodeRadioReady = false;
    }
    nodeRadioChannel = channelSwitchTarget;
    channelScanCandidate = nodeRadioChannel;
    nodeSynced = false;
    nodeWindowOpen = false;
    nodeSentThisWindow = false;
    channelScanState.scanning = false;
    nodeWakeStartedMs = now;
    channelSwitchPending = false;
    if (initMeshRadio(nodeRadioChannel)) {
      nodeRadioReady = true;
      esp_now_register_send_cb(onMeshSend);
      esp_now_register_recv_cb(onNodeReceive);
    }
    if (nodeConsoleEnabled)
      Serial.printf("[mesh] switched to announced channel %u\n", nodeRadioChannel);
  }

  serviceSampleBatch();
  serviceSensorCollection(now);
  if (nodeSynced && nodeWindowOpen && static_cast<int32_t>(now - nodeWindowEndsAt) >= 0) {
    nodeWindowOpen = false;
    syncBeaconSeenSinceWake = false;
    nodeWakeStartedMs = now;
  }
  if (nodeSynced && !nodeWindowOpen &&
      (!syncBeaconSeenSinceWake ||
       (lastSyncBeaconAt != 0 &&
        static_cast<uint32_t>(now - lastSyncBeaconAt) >= runtimeBeaconIntervalMs * 4UL))) {
    nodeSynced = false;
    rtcNodeSynced = false;
    nodeFallbackTransmitAt = now;
    rtcFallbackRemainingMs = 0;
    if (missedSyncCount < UINT16_MAX) ++missedSyncCount;
  }
  if (!nodeSynced && nodeRadioReady && !channelScanState.exhausted &&
      !sensorCollectionPending && !sampleBatchActive && !sampleTxPending &&
      static_cast<uint32_t>(now - nodeWakeStartedMs) >= runtimeActiveWindowMs) {
    nodeWakeStartedMs = now;
    if (recordMissedWindow(channelScanState, 10)) {
      channelScanState.scanning = true;
      uint8_t nextChannel = 0;
      if (advanceChannelScan(channelScanState, nodeRadioChannel, 13, nextChannel)) {
        channelScanState.scanning = false;
        nodeRadioChannel = nextChannel;
        channelScanCandidate = nextChannel;
        esp_now_deinit();
        nodeRadioReady = initMeshRadio(nodeRadioChannel);
        if (nodeRadioReady) {
          esp_now_register_send_cb(onMeshSend);
          esp_now_register_recv_cb(onNodeReceive);
        }
        syncBeaconSeenSinceWake = false;
        nodeFallbackTransmitAt = now;
        if (nodeConsoleEnabled) Serial.printf("[mesh] ten missed windows; scanning channel=%u\n", nextChannel);
        return;
      }
      nodeFallbackTransmitAt = now;
      channelScanState.exhausted = true;
      nodeWakeStartedMs = now - (runtimeActiveWindowMs + 1500UL);
    }
  }

#if NODE_DEEP_SLEEP
  const uint32_t awakeLimit = runtimeActiveWindowMs + 1500UL;
  if (nodeConsoleEnabled) return;
  if (nodeSynced && !nodeWindowOpen && !channelSwitchPending &&
      !sensorCollectionPending && !sampleBatchActive && !sampleTxPending &&
      static_cast<int32_t>(nodeNextSlotAt - now) > 0) {
    const uint32_t sleepMs = nodeNextSlotAt - now;
    lastSyncSleepMs = sleepMs;
#if defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY && ESPNOW_ENABLE_RELAY
    // Leave a little radio airtime after the last frame before scheduled sleep.
    if (relayHasPendingWork()) return;
    if (static_cast<int32_t>(relayNextFrameAt - now) > 0) return;
#endif
    if (nodeRadioReady) { esp_now_deinit(); nodeRadioReady = false; }
    WiFi.mode(WIFI_OFF);
    if (nodeConsoleEnabled) Serial.flush();
    esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(sleepMs) * 1000ULL);
    esp_deep_sleep_start();
  }
  if (!nodeSynced && now - nodeWakeStartedMs >= awakeLimit &&
      !sensorCollectionPending && !sampleBatchActive && !sampleTxPending &&
      (channelScanState.exhausted ||
       (channelScanState.scanning && !relayHasPendingWork()) ||
       (!channelScanState.scanning && !channelScanState.exhausted &&
        (unsentSampleCount == 0 || static_cast<int32_t>(now - nodeFallbackTransmitAt) < 0)))) {
    if (nodeConsoleEnabled) return;
#if defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY && ESPNOW_ENABLE_RELAY
    if (relayHasPendingWork()) return;
    if (static_cast<int32_t>(relayNextFrameAt - now) > 0) return;
#endif
    if (nodeRadioReady) { esp_now_deinit(); nodeRadioReady = false; }
    WiFi.mode(WIFI_OFF);
    channelScanCandidate = static_cast<uint8_t>((nodeRadioChannel % 13) + 1);
    uint32_t sleepMs = runtimeBeaconIntervalMs;
    if (channelScanState.exhausted) sleepMs = channelScanSleepMs(runtimeSensorIntervalMs);
    uint32_t remainingFallback = 0;
    if (static_cast<int32_t>(nodeFallbackTransmitAt - now) > 0)
      remainingFallback = nodeFallbackTransmitAt - now;
    if (!channelScanState.scanning && remainingFallback > 0 && remainingFallback < sleepMs) sleepMs = remainingFallback;
    rtcFallbackRemainingMs = (channelScanState.scanning || channelScanState.exhausted) ? 0 :
        (remainingFallback > sleepMs ? remainingFallback - sleepMs : 0);
    esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(sleepMs) * 1000ULL);
    esp_deep_sleep_start();
  }
#endif
}

void pollNodeSerial() {
  if (!serialConsoleConnected()) { nodeConsoleEnabled = false; return; }
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      nodeSerialCommand.trim();
      if (nodeSerialCommand.startsWith("mesh set ")) {
        String args = nodeSerialCommand.substring(9);
        const int first = args.indexOf(' '), second = args.indexOf(' ', first + 1);
        if (first > 0 && second > first) {
          const String channelText = args.substring(0, first);
          const String intervalText = args.substring(first + 1, second);
          const String beaconText = args.substring(second + 1);
          char *end = nullptr;
          const long channel = strtol(channelText.c_str(), &end, 10);
          const bool channelValid = end && !*end;
          const long interval = strtol(intervalText.c_str(), &end, 10);
          const bool intervalValid = end && !*end;
          const long beacon = strtol(beaconText.c_str(), &end, 10);
          const bool beaconValid = end && !*end;
          if (channelValid && intervalValid && beaconValid && channel >= 1 && channel <= 13 &&
              interval >= 500 && interval <= 86400000L && interval > runtimeActiveWindowMs &&
              beacon >= 100 && beacon <= 30000 && beacon <= runtimeActiveWindowMs / 2) {
            const uint8_t previousNodeChannel = runtimeMeshChannel;
            if (channel != previousNodeChannel) Serial.println("[mesh-info] configured channel; gateway announcement takes precedence when received");
            runtimeMeshChannel = static_cast<uint8_t>(channel);
            runtimeSensorIntervalMs = static_cast<uint32_t>(interval);
            runtimeBeaconIntervalMs = static_cast<uint32_t>(beacon);
            if (saveMeshConfig()) Serial.println("[mesh] saved; reboot to apply local configuration");
            else {
              runtimeMeshChannel = previousNodeChannel;
              rtcMeshChannel = previousNodeChannel;
              Serial.println("[mesh] failed to save configuration");
            }
          } else Serial.println("[mesh] values out of range; sensor interval (ms) must exceed active window and beacon must be <= half window");
        } else Serial.println("[mesh] usage: mesh set <channel> <sensor_interval_ms 500..86400000> <beacon_interval_ms 100..30000>");
      } else if (nodeSerialCommand.startsWith("mesh window ")) {
        String value = nodeSerialCommand.substring(12); value.trim();
        char *end = nullptr;
        const unsigned long windowMs = strtoul(value.c_str(), &end, 10);
        if (value.isEmpty() || !end || *end || windowMs < 200 || windowMs > 86400000UL) {
          Serial.println("[mesh] usage: mesh window <active_window_ms 200..86400000>");
        } else if (windowMs >= runtimeSensorIntervalMs) {
          Serial.printf("[mesh] active window must be shorter than the sensor interval (%lu ms)\n",
                        static_cast<unsigned long>(runtimeSensorIntervalMs));
        } else {
          const uint32_t previousActiveWindowMs = runtimeActiveWindowMs;
          const uint32_t previousBeaconIntervalMs = runtimeBeaconIntervalMs;
          const uint32_t maxBeaconMs = static_cast<uint32_t>(windowMs / 2);
          runtimeActiveWindowMs = static_cast<uint32_t>(windowMs);
          runtimeBeaconIntervalMs = runtimeBeaconIntervalMs > maxBeaconMs
              ? (maxBeaconMs < 100 ? 100 : maxBeaconMs) : runtimeBeaconIntervalMs;
          if (saveMeshConfig()) {
            Serial.printf("[mesh] active window=%lu ms beacon=%lu ms saved; reboot to apply local configuration\n",
                          static_cast<unsigned long>(runtimeActiveWindowMs),
                          static_cast<unsigned long>(runtimeBeaconIntervalMs));
          } else {
            runtimeActiveWindowMs = previousActiveWindowMs;
            runtimeBeaconIntervalMs = previousBeaconIntervalMs;
            rtcActiveWindowMs = previousActiveWindowMs;
            rtcBeaconIntervalMs = previousBeaconIntervalMs;
            Serial.println("[mesh] failed to save configuration");
          }
        }
      } else if (nodeSerialCommand == "mesh show") {
        Serial.printf("[mesh] channel=%u sensor_interval_ms=%lu beacon_interval_ms=%lu active_window_ms=%lu missed_sync=%u\n",
                      runtimeMeshChannel, static_cast<unsigned long>(runtimeSensorIntervalMs),
                      static_cast<unsigned long>(runtimeBeaconIntervalMs),
                      static_cast<unsigned long>(runtimeActiveWindowMs), missedSyncCount);
      } else if (nodeSerialCommand == "info") {
        printDeviceInfo();
      }
      nodeSerialCommand = "";
    } else if (nodeSerialCommand.length() < 96) nodeSerialCommand += c;
    else nodeSerialCommand = "";
  }
}

void logSensorPacket(const TelemetryPacket &packet) {
  if (!nodeConsoleEnabled) return;
  Serial.printf("[sensor] id=%s seq=%lu attempt=%u lux=", packet.nodeId,
                static_cast<unsigned long>(packet.sequence), packet.attempt);
  if (packet.flags & FLAG_LUX_VALID) Serial.printf("%.2f lx", packet.luxCenti / 100.0f);
  else Serial.print("invalid");
  Serial.print(" batteryTemp=");
  if (packet.flags & FLAG_NTC_VALID) Serial.printf("%.2f C", packet.batteryTempCentiC / 100.0f);
  else Serial.print("invalid");
  Serial.print(" panelTemp=");
  if (packet.flags & FLAG_PANEL_NTC_VALID) Serial.printf("%.2f C", packet.panelTempCentiC / 100.0f);
  else Serial.print("invalid");
  Serial.println();
}

bool beginSampleTransmit(const TelemetryPacket &packet) {
  if (!nodeRadioReady || sampleTxPending || meshSendOwner != MeshSendOwner::None) return false;
  TelemetryPacket sealedPacket = packet;
  sealTelemetryPacket(sealedPacket);
  sampleSendDone = false;
  sampleSendStatus = ESP_NOW_SEND_FAIL;
  meshSendOwner = MeshSendOwner::Sensor;
  const esp_err_t result = esp_now_send(BROADCAST_MAC,
      reinterpret_cast<const uint8_t *>(&sealedPacket), sizeof(sealedPacket));
  if (result != ESP_OK) {
    meshSendOwner = MeshSendOwner::None;
    if (nodeConsoleEnabled) Serial.printf("[sensor] ESP-NOW enqueue error=%d\n", static_cast<int>(result));
    return false;
  }
  sampleTxPending = true;
  sampleTxStartedAt = millis();
  logSensorPacket(packet);
  return true;
}

void serviceSampleTransmit() {
  if (!sampleTxPending) return;
  if (!sampleSendDone && millis() - sampleTxStartedAt < SENSOR_TX_TIMEOUT_MS) return;
  const bool sent = sampleSendDone && sampleSendStatus == ESP_NOW_SEND_SUCCESS;
  sampleTxPending = false;
  meshSendOwner = MeshSendOwner::None;
  if (sent && sampleBatchActive) sealTelemetryPacket(sampleBatch[sampleBatchIndex]);
  if (!sent && nodeConsoleEnabled) Serial.println("[sensor] ESP-NOW callback failed or timed out");
  if (sampleBatchActive) {
    if (!sent) {
      sampleBatchNextSendAt = millis() + 250UL;
      return;
    }
    ++sampleBatchIndex;
    sampleBatchNextSendAt = millis() + BULK_SEND_GAP_MS;
  }
}

void startSampleBatch(const TelemetryPacket &reading) {
  if (sampleBatchActive) return;
  clearReceivedAcks();
  sampleBatchCount = 0;
  for (uint8_t i = 0; i < unsentSampleCount && sampleBatchCount < UNSENT_SAMPLE_CAPACITY; ++i)
    sampleBatch[sampleBatchCount++] = unsentSamples[i];
  unsentSampleCount = 0;
  sampleBatch[sampleBatchCount++] = reading;
  memset(sampleBatchAcked, 0, sizeof(sampleBatchAcked));
  sampleBatchIndex = 0;
  sampleBatchActive = true;
  sampleBatchWaitingAcks = false;
  sampleBatchDeadline = ackDeadline();
  sampleBatchNextSendAt = millis();
}

void finishSampleBatch() {
  for (uint8_t i = 0; i < sampleBatchCount; ++i)
    if (!sampleBatchAcked[i]) queueUnsentSample(sampleBatch[i]);
  if (unsentSampleCount && nodeConsoleEnabled)
    Serial.printf("[sensor] %u sample(s) unacknowledged; queued for retry\n", unsentSampleCount);
  sampleBatchActive = false;
  sampleBatchWaitingAcks = false;
  sampleBatchCount = 0;
  sampleBatchIndex = 0;
}

void serviceSampleBatch() {
  serviceSampleTransmit();
  if (!sampleBatchActive) return;

  bool allAcked = true;
  for (uint8_t i = 0; i < sampleBatchCount; ++i) {
    if (!sampleBatchAcked[i] && takeSampleAck(sampleBatch[i].sequence)) sampleBatchAcked[i] = true;
    if (!sampleBatchAcked[i]) allAcked = false;
  }
  if (sampleBatchIndex >= sampleBatchCount) sampleBatchWaitingAcks = true;
  if (sampleBatchWaitingAcks &&
      (allAcked || static_cast<int32_t>(millis() - sampleBatchDeadline) >= 0)) {
    finishSampleBatch();
    return;
  }

  if (sampleBatchWaitingAcks || sampleTxPending ||
      static_cast<int32_t>(millis() - sampleBatchNextSendAt) < 0) return;
  if (nodeSynced && nodeWindowOpen && static_cast<int32_t>(nodeWindowEndsAt - millis()) <= 50) {
    sampleBatchIndex = sampleBatchCount;
    sampleBatchWaitingAcks = true;
    return;
  }

  TelemetryPacket &packet = sampleBatch[sampleBatchIndex];
  ++packet.attempt;
  if (!beginSampleTransmit(packet)) sampleBatchNextSendAt = millis() + 250UL;
}

void queueUnsentSample(const TelemetryPacket &packet) {
  for (uint8_t i = 0; i < unsentSampleCount; ++i)
    if (unsentSamples[i].sequence == packet.sequence) return;
  if (unsentSampleCount == UNSENT_SAMPLE_CAPACITY) {
    memmove(unsentSamples, unsentSamples + 1, sizeof(unsentSamples[0]) * (unsentSampleCount - 1));
    --unsentSampleCount;
    if (nodeConsoleEnabled) Serial.println("[sensor] oldest unacked sample dropped: RTC queue full");
  }
  unsentSamples[unsentSampleCount++] = packet;
}

uint32_t ackDeadline() {
  const uint32_t now = millis();
  if (nodeSynced && nodeWindowOpen) {
    const int32_t remaining = static_cast<int32_t>(nodeWindowEndsAt - now);
    if (remaining > 100) return nodeWindowEndsAt - 50;
  }
  return now + ACK_WAIT_MS;
}

#endif

#if defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY
struct RelayItem { TelemetryPacket packet; };
RelayItem relayQueue[GATEWAY_QUEUE_SIZE];
volatile uint8_t relayHead = 0, relayTail = 0;
portMUX_TYPE relayMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t relayQueueDropped = 0;
struct SeenPacket { char nodeId[NODE_ID_MAX_LEN]; uint32_t sequence; uint8_t attempt; uint32_t checksum; };
SeenPacket relaySeen[RELAY_DEDUP_SIZE]{};
uint16_t relaySeenCursor = 0;

uint8_t relayRadioChannel = ESPNOW_CHANNEL;
bool relayRadioReady = false;
enum class RelayFrameKind : uint8_t { None, Beacon, Ack, Telemetry };
struct PendingRelayFrame {
  uint8_t bytes[sizeof(TelemetryPacket)]{};
  size_t length = 0;
  RelayFrameKind kind = RelayFrameKind::None;
  uint8_t attempts = 0;
  uint8_t copiesLeft = 1;
  bool waiting = false;
  bool anySent = false;
  bool queuedBeacon = false;
  uint32_t startedAt = 0;
  uint32_t retryAt = 0;
};
PendingRelayFrame pendingRelayFrame{};
volatile bool relayChannelSwitchPending = false;
volatile uint8_t relayChannelSwitchTarget = 0;
volatile uint32_t relayChannelSwitchAt = 0;
volatile uint32_t relayChannelSwitchLastBeaconSequence = 0;
volatile bool relayChannelSwitchHasBeaconSequence = false;

struct RelayBeaconItem { SyncBeacon beacon; };
RelayBeaconItem pendingRelayBeacon{};
volatile bool hasPendingRelayBeacon = false;
uint32_t lastQueuedRelayBeaconSequence = 0;
portMUX_TYPE relayBeaconMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t relayBeaconCoalesced = 0;

struct RelayAckItem { AckPacket ack; };
RelayAckItem relayAckQueue[RELAY_DEDUP_SIZE];
volatile uint8_t relayAckHead = 0, relayAckTail = 0;
portMUX_TYPE relayAckMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t relayAckDropped = 0;
struct SeenAck { char target[NODE_ID_MAX_LEN]; uint32_t sequence; uint8_t attempt; uint32_t checksum; };
SeenAck relayAckSeen[RELAY_DEDUP_SIZE]{};
uint16_t relayAckSeenCursor = 0;

bool wasAckForwarded(const AckPacket &ack) {
  for (const auto &seen : relayAckSeen) {
    if (seen.target[0] && strncmp(seen.target, ack.target, NODE_ID_MAX_LEN) == 0 &&
        seen.sequence == ack.sequence && seen.attempt == ack.attempt &&
        seen.checksum == ack.checksum) return true;
  }
  return false;
}

void markAckForwarded(const AckPacket &ack) {
  auto &slot = relayAckSeen[relayAckSeenCursor++ % RELAY_DEDUP_SIZE];
  strlcpy(slot.target, ack.target, sizeof(slot.target));
  slot.sequence = ack.sequence;
  slot.attempt = ack.attempt;
  slot.checksum = ack.checksum;
}


void onRelayAck(const AckPacket *ack) {
  if (!ack || ack->ttl == 0) return;
  RelayAckItem item{};
  item.ack = *ack;
  portENTER_CRITICAL(&relayAckMux);
  const uint8_t next = static_cast<uint8_t>((relayAckHead + 1) % RELAY_DEDUP_SIZE);
  if (next == relayAckTail) {
    ++relayAckDropped;
    portEXIT_CRITICAL(&relayAckMux);
    return;
  }
  relayAckQueue[relayAckHead] = item;
  relayAckHead = next;
  portEXIT_CRITICAL(&relayAckMux);
}

SeenPacket beaconSeen[RELAY_DEDUP_SIZE]{};
uint16_t beaconSeenCursor = 0;

bool wasBeaconRelayed(const SyncBeacon &beacon) {
  for (const auto &seen : beaconSeen) {
    if (seen.nodeId[0] && strncmp(seen.nodeId, beacon.fromId, NODE_ID_MAX_LEN) == 0 &&
        seen.sequence == beacon.sequence && seen.checksum == beacon.checksum) return true;
  }
  return false;
}

void markBeaconRelayed(const SyncBeacon &beacon) {
  auto &slot = beaconSeen[beaconSeenCursor++ % RELAY_DEDUP_SIZE];
  strlcpy(slot.nodeId, beacon.fromId, sizeof(slot.nodeId));
  slot.sequence = beacon.sequence;
  slot.checksum = beacon.checksum;
}

void onRelayBeacon(const uint8_t *data) {
  const auto *beacon = reinterpret_cast<const SyncBeacon *>(data);
  if (beacon->ttl == 0 || (beacon->flags & FLAG_BEACON_RELAYED) != 0) return;
  portENTER_CRITICAL(&relayBeaconMux);
  if (coalesceNewestBeacon(pendingRelayBeacon.beacon, hasPendingRelayBeacon, *beacon)) {
    if (lastQueuedRelayBeaconSequence != 0) ++relayBeaconCoalesced;
    lastQueuedRelayBeaconSequence = beacon->sequence;
  }
  portEXIT_CRITICAL(&relayBeaconMux);
#if !(defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR)
  // Schedule channel switch from beacon — relay ikut channel switch tanpa restart
  // Mirip gateway/node: hanya tetapkan target, switch dilakukan oleh fungsi rutin
  portENTER_CRITICAL(&relayMux);
  if (beacon->channel != relayRadioChannel) {
    if (!relayChannelSwitchPending) {
      relayChannelSwitchTarget = beacon->next_channel;
      const int32_t switchDelay = beacon->channel_switch_delay_ms;
      if (switchDelay > 0) {
        relayChannelSwitchLastBeaconSequence = beacon->sequence;
        relayChannelSwitchHasBeaconSequence = true;
        relayChannelSwitchPending = true;
        relayChannelSwitchAt = millis() + static_cast<uint32_t>(switchDelay);
      } else {
        // Switch immediately: set target and let the rutin apply it
        relayChannelSwitchTarget = beacon->channel;
        relayChannelSwitchPending = true;
        relayChannelSwitchAt = millis();  // 0 delay → apply immediately on next check
      }
    }
  }
  portEXIT_CRITICAL(&relayMux);
#endif
}

#if !(defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR)
void applyRelayChannelSwitch() {
  bool doSwitch = false;
  uint8_t targetChannel = 0;
  portENTER_CRITICAL(&relayMux);
  if (relayChannelSwitchPending && static_cast<int32_t>(millis() - relayChannelSwitchAt) >= 0) {
    targetChannel = relayChannelSwitchTarget;
    relayChannelSwitchPending = false;
    relayChannelSwitchHasBeaconSequence = false;
    if (targetChannel >= 1 && targetChannel <= 13 && targetChannel != relayRadioChannel) {
      relayRadioChannel = targetChannel;
      doSwitch = true;
    }
  }
  portEXIT_CRITICAL(&relayMux);

  if (doSwitch) {
    if (relayRadioReady) {
      esp_now_deinit();
      relayRadioReady = false;
    }
    if (initMeshRadio(relayRadioChannel)) {
      relayRadioReady = true;
      esp_now_register_send_cb(onMeshSend);
      esp_now_register_recv_cb(onRelayReceive);
      Serial.printf("[relay] switched to announced channel %u\n", relayRadioChannel);
    } else {
      Serial.println("[relay] channel switch failed; ESP-NOW is unavailable");
    }
  }
}
#endif

bool hasRelayed(const TelemetryPacket &packet) {
  for (const auto &seen : relaySeen) {
    if (seen.nodeId[0] && strncmp(seen.nodeId, packet.nodeId, NODE_ID_MAX_LEN) == 0 &&
        seen.sequence == packet.sequence && seen.attempt == packet.attempt &&
        seen.checksum == packet.checksum) return true;
  }
  return false;
}

void markRelayed(const TelemetryPacket &packet) {
  auto &slot = relaySeen[relaySeenCursor++ % RELAY_DEDUP_SIZE];
  strlcpy(slot.nodeId, packet.nodeId, sizeof(slot.nodeId));
  slot.sequence = packet.sequence;
  slot.attempt = packet.attempt;
  slot.checksum = packet.checksum;
}

bool relayRadioAvailable() {
#if defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR
  return nodeRadioReady;
#else
  return relayRadioReady;
#endif
}

void finishRelayFrame(bool sent) {
  PendingRelayFrame &frame = pendingRelayFrame;
  switch (frame.kind) {
    case RelayFrameKind::Telemetry: {
      TelemetryPacket packet{};
      memcpy(&packet, frame.bytes, sizeof(packet));
      if (sent) markRelayed(packet);
      Serial.printf("[relay] %s node=%s seq=%lu hop=%u ttl=%u copies=%u retries=%u\n",
                    sent ? "forwarded" : "send error", packet.nodeId,
                    static_cast<unsigned long>(packet.sequence), packet.hop, packet.ttl,
                    static_cast<unsigned>(RELAY_FORWARD_REPEATS),
                    static_cast<unsigned>(RELAY_SEND_ATTEMPTS));
      break;
    }
    case RelayFrameKind::Beacon: {
      SyncBeacon beacon{};
      memcpy(&beacon, frame.bytes, sizeof(beacon));
      if (sent) markBeaconRelayed(beacon);
      static uint32_t lastBeaconLogMs = 0;
      if (!sent || millis() - lastBeaconLogMs >= 5000) {
        lastBeaconLogMs = millis();
        Serial.printf("[relay] %s beacon from=%s seq=%lu ttl=%u coalesced=%lu\n",
                      sent ? "forwarded" : "send error", beacon.fromId,
                      static_cast<unsigned long>(beacon.sequence), beacon.ttl,
                      static_cast<unsigned long>(relayBeaconCoalesced));
      }
      break;
    }
    case RelayFrameKind::Ack: {
      AckPacket ack{};
      memcpy(&ack, frame.bytes, sizeof(ack));
      if (sent) markAckForwarded(ack);
      break;
    }
    case RelayFrameKind::None:
      break;
  }
  frame.kind = RelayFrameKind::None;
  frame.length = 0;
  frame.attempts = 0;
  frame.copiesLeft = 1;
  frame.waiting = false;
  frame.anySent = false;
  frame.queuedBeacon = false;
}

bool queueRelayFrame(const void *data, size_t length, RelayFrameKind kind) {
  if (pendingRelayFrame.kind != RelayFrameKind::None || length > sizeof(pendingRelayFrame.bytes)) return false;
  memcpy(pendingRelayFrame.bytes, data, length);
  pendingRelayFrame.length = length;
  pendingRelayFrame.kind = kind;
  pendingRelayFrame.attempts = 0;
  pendingRelayFrame.anySent = false;
  pendingRelayFrame.copiesLeft = kind == RelayFrameKind::Telemetry ? RELAY_FORWARD_REPEATS : 1;
  pendingRelayFrame.waiting = false;
  pendingRelayFrame.anySent = false;
  pendingRelayFrame.queuedBeacon = kind == RelayFrameKind::Beacon;
  const uint32_t now = millis();
  pendingRelayFrame.retryAt = now + random(10, RELAY_JITTER_MS + 1);
  return true;
}

void finishRelayAttempt(bool sent) {
  PendingRelayFrame &frame = pendingRelayFrame;
  const uint32_t now = millis();
  if (sent) {
    frame.anySent = true;
    frame.attempts = 0;
    if (--frame.copiesLeft == 0) {
      finishRelayFrame(true);
      return;
    }
    frame.retryAt = now + RELAY_FORWARD_GAP_MS;
    return;
  }
  if (frame.attempts < RELAY_SEND_ATTEMPTS) {
    frame.retryAt = now + RELAY_RETRY_BACKOFF_MS * frame.attempts;
    return;
  }
  if (frame.copiesLeft > 1) {
    --frame.copiesLeft;
    frame.attempts = 0;
    frame.retryAt = now + RELAY_FORWARD_GAP_MS;
    return;
  }
  finishRelayFrame(frame.anySent);
}

void serviceRelaySend() {
  PendingRelayFrame &frame = pendingRelayFrame;
  if (frame.kind == RelayFrameKind::None) return;
  const uint32_t now = millis();
  if (frame.waiting) {
    if (!relaySendDone && millis() - frame.startedAt < RELAY_SEND_TIMEOUT_MS) return;
    const bool sent = relaySendDone && relaySendStatus == ESP_NOW_SEND_SUCCESS;
    frame.waiting = false;
    if (meshSendOwner == MeshSendOwner::Relay) meshSendOwner = MeshSendOwner::None;
    finishRelayAttempt(sent);
    return;
  }
  if (static_cast<int32_t>(now - frame.retryAt) < 0) return;
  if (meshSendOwner != MeshSendOwner::None || !relayRadioAvailable()) return;
  relaySendDone = false;
  relaySendStatus = ESP_NOW_SEND_FAIL;
  meshSendOwner = MeshSendOwner::Relay;
  const esp_err_t result = esp_now_send(BROADCAST_MAC, frame.bytes, frame.length);
  frame.startedAt = now;
  ++frame.attempts;
  if (result != ESP_OK) {
    meshSendOwner = MeshSendOwner::None;
    finishRelayAttempt(false);
    return;
  }
  frame.waiting = true;
}

void onRelayReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (isValidAckPacket(data, static_cast<size_t>(len))) {
    onRelayAck(reinterpret_cast<const AckPacket *>(data));
    return;
  }
  if (isValidSyncBeacon(data, static_cast<size_t>(len))) {
    onRelayBeacon(data);
    return;
  }
  if (!isValidTelemetryPacket(data, static_cast<size_t>(len))) return;
  blinkStatusLed(1);
  RelayItem item{};
  memcpy(&item.packet, data, sizeof(TelemetryPacket));
  if (info && info->src_addr) {
    const String relayId = deviceId();
    strlcpy(item.packet.from, relayId.c_str(), sizeof(item.packet.from));
  }
  portENTER_CRITICAL(&relayMux);
  const uint8_t next = static_cast<uint8_t>((relayHead + 1) % GATEWAY_QUEUE_SIZE);
  if (next == relayTail) {
    ++relayQueueDropped;
    portEXIT_CRITICAL(&relayMux);
    return;
  }
  relayQueue[relayHead] = item;
  relayHead = next;
  portEXIT_CRITICAL(&relayMux);
}

void serviceRelayQueues() {
#if !(defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR)
  applyRelayChannelSwitch();
#endif
  const bool hadPendingRelay = pendingRelayFrame.kind != RelayFrameKind::None;
  serviceRelaySend();
  if (hadPendingRelay && pendingRelayFrame.kind == RelayFrameKind::None)
    relayNextFrameAt = millis() + RELAY_FRAME_GAP_MS;
  if (pendingRelayFrame.kind != RelayFrameKind::None || !relayRadioAvailable() ||
      static_cast<int32_t>(millis() - relayNextFrameAt) < 0) return;

  RelayAckItem ackItem{};
  bool foundAck = false;
  portENTER_CRITICAL(&relayAckMux);
  if (relayAckTail != relayAckHead) {
    ackItem = relayAckQueue[relayAckTail];
    relayAckTail = static_cast<uint8_t>((relayAckTail + 1) % RELAY_DEDUP_SIZE);
    foundAck = true;
  }
  portEXIT_CRITICAL(&relayAckMux);
  if (foundAck) {
    AckPacket ack = ackItem.ack;
    if (ack.ttl && strncmp(ack.fromId, deviceId().c_str(), NODE_ID_MAX_LEN) != 0 &&
        !wasAckForwarded(ack)) {
      --ack.ttl;
      ack.flags |= FLAG_ACK_RELAYED;
      sealAckPacket(ack);
      if (queueRelayFrame(&ack, sizeof(ack), RelayFrameKind::Ack)) return;
    }
  }

  RelayBeaconItem beaconItem{};
  bool foundBeacon = false;
  portENTER_CRITICAL(&relayBeaconMux);
  if (hasPendingRelayBeacon) {
    beaconItem = pendingRelayBeacon;
    hasPendingRelayBeacon = false;
    foundBeacon = true;
  }
  portEXIT_CRITICAL(&relayBeaconMux);
  if (foundBeacon) {
    SyncBeacon beacon = beaconItem.beacon;
    if (beacon.ttl && strncmp(beacon.fromId, deviceId().c_str(), NODE_ID_MAX_LEN) != 0 &&
        !wasBeaconRelayed(beacon)) {
      --beacon.ttl;
      beacon.flags |= FLAG_BEACON_RELAYED;
      sealSyncBeacon(beacon);
      if (queueRelayFrame(&beacon, sizeof(beacon), RelayFrameKind::Beacon)) return;
    }
  }

  RelayItem item{};
  bool foundPacket = false;
  portENTER_CRITICAL(&relayMux);
  if (relayTail != relayHead) {
    item = relayQueue[relayTail];
    relayTail = static_cast<uint8_t>((relayTail + 1) % GATEWAY_QUEUE_SIZE);
    foundPacket = true;
  }
  portEXIT_CRITICAL(&relayMux);
  if (!foundPacket) return;
  TelemetryPacket packet = item.packet;
  if (!packet.ttl || packet.hop >= ESPNOW_TTL ||
      strncmp(packet.nodeId, deviceId().c_str(), NODE_ID_MAX_LEN) == 0 || hasRelayed(packet)) return;
  blinkStatusLed(1);
  --packet.ttl;
  ++packet.hop;
  packet.flags |= FLAG_RELAYED;
  const String relayId = deviceId();
  strlcpy(packet.from, relayId.c_str(), sizeof(packet.from));
  sealTelemetryPacket(packet);
  queueRelayFrame(&packet, sizeof(packet), RelayFrameKind::Telemetry);
}

bool relayHasQueuedWork() {
  bool queued = false;
  portENTER_CRITICAL(&relayMux);
  queued = relayTail != relayHead;
  portEXIT_CRITICAL(&relayMux);
  portENTER_CRITICAL(&relayAckMux);
  queued = queued || relayAckTail != relayAckHead;
  portEXIT_CRITICAL(&relayAckMux);
  portENTER_CRITICAL(&relayBeaconMux);
  queued = queued || hasPendingRelayBeacon;
  portEXIT_CRITICAL(&relayBeaconMux);
  return queued;
}

bool relayHasPendingWork() {
  return pendingRelayFrame.kind != RelayFrameKind::None || relayHasQueuedWork();
}
#endif

#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
bool gatewayWifiWasConnected = false;
bool gatewayRadioReady = false;
bool gatewayRadioWarned = false;
uint32_t gatewayRadioRetryAt = 0;
constexpr uint32_t GATEWAY_RADIO_RETRY_MS = 5000;
uint8_t gatewayRadioChannel = ESPNOW_CHANNEL;
uint32_t lastWifiReconnectAttempt = 0;
constexpr uint32_t WIFI_RECONNECT_MIN_MS = 5000;
constexpr uint32_t WIFI_RECONNECT_MAX_MS = 60000;
uint32_t wifiReconnectDelayMs = WIFI_RECONNECT_MIN_MS;
struct QueueItem { TelemetryPacket packet; int8_t rssi; };
QueueItem queueItems[GATEWAY_QUEUE_SIZE];
using NodeDisplayInfo = GatewayDisplayNode;
NodeDisplayInfo gatewayNodes[GATEWAY_DEDUP_SIZE]{};
uint8_t gatewayNodeCursor = 0;
volatile uint8_t queueHead = 0, queueTail = 0;
portMUX_TYPE queueMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t queueDropped = 0, invalidPackets = 0, gatewayRxCount = 0;
char gatewayLastNode[NODE_ID_MAX_LEN] = "-";
float gatewayLastLux = NAN;
bool gatewayLastLuxValid = false;
struct SeenPacket { char nodeId[NODE_ID_MAX_LEN]; uint32_t sequence; uint32_t checksum; };
SeenPacket seenPackets[GATEWAY_DEDUP_SIZE]{};
uint16_t seenCursor = 0;

// ESP-NOW state is shared by every send path; keep one flag so no send runs
// on a deinitialized radio (e.g. after a failed scan-restore or channel switch).
bool startGatewayRadio(uint8_t channel) {
  // A half-finished init would make esp_now_init() return "already initialized";
  // clear it first so the periodic retry can really recover the radio.
  if (!initMeshRadio(channel)) {
    esp_now_deinit();
    if (!initMeshRadio(channel)) {
      gatewayRadioReady = false;
      return false;
    }
  }
  esp_now_register_recv_cb(onGatewayReceive);
  if (gatewayRadioWarned) Serial.println("[gateway] ESP-NOW recovered");
  gatewayRadioWarned = false;
  gatewayRadioReady = true;
  return true;
}

void stopGatewayRadio() {
  gatewayRadioReady = false;
  esp_now_deinit();
}

GatewayDisplaySnapshot gatewayDisplaySnapshot() {
  return {gatewayNodes, GATEWAY_DEDUP_SIZE, runtimeSensorIntervalMs, gatewayRadioChannel,
          gatewayRxCount, queueDropped, WiFi.status() == WL_CONNECTED, mqttConnected()};
}

void logGatewayPacket(const TelemetryPacket &packet, int8_t rssi, const char *status) {
  Serial.printf("[gateway] %s node=%s seq=%lu from=%s rssi=%d dBm hop=%u ttl=%u",
                status, packet.nodeId, static_cast<unsigned long>(packet.sequence), packet.from,
                static_cast<int>(rssi), packet.hop, packet.ttl);
  if (packet.flags & FLAG_LUX_VALID)
    Serial.printf(" lux=%.2f lx", packet.luxCenti / 100.0f);
  if (packet.flags & FLAG_NTC_VALID)
    Serial.printf(" battery_temp=%.2f C", packet.batteryTempCentiC / 100.0f);
  if (packet.flags & FLAG_PANEL_NTC_VALID)
    Serial.printf(" panel_temp=%.2f C", packet.panelTempCentiC / 100.0f);
  if (packet.flags & FLAG_BATTERY_VALID)
    Serial.printf(" battery=%.3f V", packet.batteryMilliVolts / 1000.0f);
  if (packet.flags & FLAG_SOLAR_VOLTAGE_VALID)
    Serial.printf(" panel_voltage=%.2f V", packet.solarMilliVolts / 1000.0f);
  Serial.println();
}

void onGatewayReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (!data || len <= 0) {
    ++invalidPackets;
    Serial.println("[gateway] dropped invalid frame: no payload");
    return;
  }
  // Relayed gateway beacons and ACKs arrive here too; they are not telemetry.
  if (isValidSyncBeacon(data, static_cast<size_t>(len)) ||
      isValidAckPacket(data, static_cast<size_t>(len))) return;
  if (!info || !info->src_addr) {
    ++invalidPackets;
    Serial.println("[gateway] dropped invalid frame: no source address");
    return;
  }
  if (!isValidTelemetryPacket(data, static_cast<size_t>(len))) {
    ++invalidPackets;
    Serial.printf("[gateway] dropped invalid frame len=%d magic=0x%02X version=%u\n",
                  len, data[0], len > 1 ? static_cast<unsigned>(data[1]) : 0u);
    return;
  }
  blinkStatusLed(1);
  ++gatewayRxCount;
  QueueItem item{};
  memcpy(&item.packet, data, sizeof(TelemetryPacket));
  item.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : -127;
  portENTER_CRITICAL(&queueMux);
  const uint8_t next = static_cast<uint8_t>((queueHead + 1) % GATEWAY_QUEUE_SIZE);
  if (next == queueTail) {
    ++queueDropped;
    portEXIT_CRITICAL(&queueMux);
    // Log the contents here: this packet never reaches processGatewayPacket().
    logGatewayPacket(item.packet, item.rssi, "dropped queue-full");
    return;
  }
  queueItems[queueHead] = item;
  queueHead = next;
  portEXIT_CRITICAL(&queueMux);
}

bool duplicatePacket(const TelemetryPacket &packet) {
  for (const auto &seen : seenPackets) {
    if (seen.nodeId[0] && strncmp(seen.nodeId, packet.nodeId, NODE_ID_MAX_LEN) == 0 &&
        seen.sequence == packet.sequence && seen.checksum == packet.checksum) return true;
  }
  auto &slot = seenPackets[seenCursor++ % GATEWAY_DEDUP_SIZE];
  strlcpy(slot.nodeId, packet.nodeId, sizeof(slot.nodeId));
  slot.sequence = packet.sequence;
  slot.checksum = packet.checksum;
  return false;
}

bool sendSyncBeacon(bool windowOpen) {
  if (!gatewayRadioReady) return false;
  SyncBeacon beacon{};
  beacon.magic = SYNC_BEACON_MAGIC;
  beacon.version = SYNC_BEACON_VERSION;
  beacon.channel = gatewayRadioChannel;
  beacon.window_open = windowOpen ? 1 : 0;
  beacon.next_channel = gatewayChannelChangePending ? gatewayPendingChannel : gatewayRadioChannel;
  const int32_t switchDelay = gatewayChannelChangePending
      ? static_cast<int32_t>(gatewayChannelSwitchAt - millis()) : 0;
  beacon.channel_switch_delay_ms = switchDelay > 0 ? static_cast<uint32_t>(switchDelay) : 0;
  beacon.sequence = ++gatewayBeaconSequence;
  const uint32_t now = millis();
  const int32_t untilWindow = static_cast<int32_t>(gatewayNextWindowAt - now);
  beacon.remaining_sleep_ms = untilWindow > 0 ? static_cast<uint32_t>(untilWindow) : 0;
  beacon.sensor_interval_ms = runtimeSensorIntervalMs;
  beacon.beacon_interval_ms = runtimeBeaconIntervalMs;
  beacon.active_window_ms = runtimeActiveWindowMs;
  const int32_t windowRemaining = static_cast<int32_t>(gatewayWindowOpenedAt + runtimeActiveWindowMs - now);
  beacon.window_remaining_ms = windowOpen && windowRemaining > 0
      ? static_cast<uint32_t>(windowRemaining) : 0;
  const String gatewayId = deviceId();
  strlcpy(beacon.fromId, gatewayId.c_str(), sizeof(beacon.fromId));
  beacon.ttl = ESPNOW_TTL;
  sealSyncBeacon(beacon);
  const esp_err_t result = esp_now_send(BROADCAST_MAC,
      reinterpret_cast<const uint8_t *>(&beacon), sizeof(beacon));
  if (result == ESP_OK) blinkStatusLed(1);
  return result == ESP_OK;
}

void sendAck(const TelemetryPacket &packet) {
  if (!gatewayRadioReady) return;
  AckPacket ack{};
  ack.magic = ACK_MAGIC;
  ack.version = ACK_VERSION;
  strlcpy(ack.target, packet.nodeId, sizeof(ack.target));
  ack.sequence = packet.sequence;
  ack.attempt = packet.attempt;
  const String gatewayId = deviceId();
  strlcpy(ack.fromId, gatewayId.c_str(), sizeof(ack.fromId));
  ack.ttl = ESPNOW_TTL;
  sealAckPacket(ack);
  esp_now_send(BROADCAST_MAC, reinterpret_cast<const uint8_t *>(&ack), sizeof(ack));
}

void processGatewayPacket(const TelemetryPacket &packet, int8_t rssi) {
  if (duplicatePacket(packet)) {
    logGatewayPacket(packet, rssi, "dropped duplicate");
    sendAck(packet);  // Re-ACK: the original ACK may have been lost.
    return;
  }
  logGatewayPacket(packet, rssi, "received");
  sendAck(packet);
  NodeDisplayInfo *nodeInfo = nullptr;
  for (auto &node : gatewayNodes) {
    if (node.seen && strncmp(node.packet.nodeId, packet.nodeId, NODE_ID_MAX_LEN) == 0) { nodeInfo = &node; break; }
  }
  if (!nodeInfo) {
    nodeInfo = &gatewayNodes[gatewayNodeCursor++ % GATEWAY_DEDUP_SIZE];
    *nodeInfo = NodeDisplayInfo{};
  }
  nodeInfo->packet = packet;
  nodeInfo->rssi = rssi;
  nodeInfo->lastSeenMs = millis();
  nodeInfo->seen = true;
  snprintf(gatewayLastNode, sizeof(gatewayLastNode), "%s", packet.nodeId);
  gatewayLastLuxValid = (packet.flags & FLAG_LUX_VALID) != 0;
  gatewayLastLux = gatewayLastLuxValid ? packet.luxCenti / 100.0f : NAN;
  publishPacket(packet, rssi);
}

void drainGatewayQueue() {
  while (true) {
    QueueItem item{};
    bool found = false;
    portENTER_CRITICAL(&queueMux);
    if (queueTail != queueHead) {
      item = queueItems[queueTail];
      queueTail = static_cast<uint8_t>((queueTail + 1) % GATEWAY_QUEUE_SIZE);
      found = true;
    }
    portEXIT_CRITICAL(&queueMux);
    if (!found) break;
    processGatewayPacket(item.packet, item.rssi);
  }
}
#endif
} // namespace

void setup() {
  initStatusLed();
#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
  Serial.begin(115200);
#if defined(ARDUINO_USB_MODE) && ARDUINO_USB_MODE
  delay(30);
#endif
#endif
  randomSeed(esp_random());
  Serial.printf("\n[boot] Solar sensor mesh prototype v%s\n", FW_VERSION);
  Serial.printf("[boot] chip=%s rev=%u cpu=%luMHz flash=%luMB\n", ESP.getChipModel(),
                ESP.getChipRevision(), static_cast<unsigned long>(getCpuFrequencyMhz()),
                static_cast<unsigned long>(ESP.getFlashChipSize() / (1024UL * 1024UL)));
#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
  Serial.println("[boot] role=gateway");
  Serial.println("[serial] enter 'wifi help' to configure Wi-Fi");
#elif defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY
  Serial.println("[boot] role=sensor-relay");
#else
  Serial.println("[boot] role=sensor-node");
#endif

#if (defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR) || (defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY)
  analogReadResolution(12);
#endif
#if defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR
  loadMeshConfig();
  nodeConsoleEnabled = serialConsoleConnected();
  if (nodeConsoleEnabled) {
    Serial.begin(115200);
#if defined(ARDUINO_USB_MODE) && ARDUINO_USB_MODE
    delay(30);
#endif
  }
  nodeWakeStartedMs = millis();
  const esp_sleep_wakeup_cause_t wakeCause = esp_sleep_get_wakeup_cause();
  if (wakeCause != ESP_SLEEP_WAKEUP_TIMER) {
    nodeSynced = false;
    rtcNodeSynced = false;
    missedSyncCount = 0;
    channelScanCandidate = runtimeMeshChannel;
  } else {
    nodeSynced = rtcNodeSynced;
    runtimeMeshChannel = rtcMeshChannel;
    runtimeSensorIntervalMs = rtcSensorIntervalMs;
    runtimeBeaconIntervalMs = rtcBeaconIntervalMs;
    runtimeActiveWindowMs = rtcActiveWindowMs;
  }
  const String nodeIdForJitter = deviceId();
  nodeInitialJitterMs = nodeIdForJitter.length() ? static_cast<uint8_t>(nodeIdForJitter[nodeIdForJitter.length() - 1]) % 500U : 0;
  nodeRadioChannel = (wakeCause == ESP_SLEEP_WAKEUP_TIMER && missedSyncCount > 0 &&
                      channelScanCandidate >= 1 && channelScanCandidate <= 13)
      ? channelScanCandidate : runtimeMeshChannel;
  if (nodeConsoleEnabled) {
    Serial.printf("[sensor] id=%s starting channel=%u interval=%lus\n",
                  deviceId().c_str(), runtimeMeshChannel, static_cast<unsigned long>(runtimeSensorIntervalMs / 1000UL));
  }
  analogSetPinAttenuation(NTC_ADC_PIN, ADC_11db);
  analogSetPinAttenuation(PANEL_NTC_ADC_PIN, ADC_11db);
#if FEATURE_BATTERY_SENSE
  analogSetPinAttenuation(BATTERY_ADC_PIN, ADC_11db);
  analogSetPinAttenuation(SOLAR_VOLTAGE_ADC_PIN, ADC_11db);
#endif
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  if (nodeConsoleEnabled) {
    Serial.printf("[sensor] id=%s BH1750=0x%02X channel=%u interval=%lus\n",
                  deviceId().c_str(), BH1750_I2C_ADDRESS, runtimeMeshChannel,
                  static_cast<unsigned long>(runtimeSensorIntervalMs / 1000UL));
    Serial.printf("[sensor] ADC ntc=GPIO%u panel_ntc=GPIO%u", NTC_ADC_PIN, PANEL_NTC_ADC_PIN);
#if FEATURE_BATTERY_SENSE
    Serial.printf(" battery=GPIO%u solar_voltage=GPIO%u (verify Voc against ADC safety limit)", BATTERY_ADC_PIN, SOLAR_VOLTAGE_ADC_PIN);
#endif
    Serial.printf(" samples=%u\n", ADC_SAMPLES);
  }
  nodeSynced = wakeCause == ESP_SLEEP_WAKEUP_TIMER && rtcNodeSynced;
  nodeWindowOpen = nodeSynced;
  nodeSentThisWindow = false;
  nodeWakeStartedMs = millis();
  syncBeaconSeenSinceWake = false;
  nodeFallbackTransmitAt = nodeWakeStartedMs +
      (wakeCause == ESP_SLEEP_WAKEUP_TIMER ? rtcFallbackRemainingMs : 0);
  if (wakeCause == ESP_SLEEP_WAKEUP_TIMER && channelScanState.exhausted) {
    channelScanState.visitedChannels = 0;
    channelScanState.missedWindowsOnChannel = 0;
    channelScanState.scanning = true;
    channelScanState.exhausted = false;
  } else if (missedSyncCount >= 10 && !channelScanState.scanning && !channelScanState.exhausted) {
    channelScanState.scanning = true;
    channelScanState.exhausted = false;
    missedSyncCount = 0;
  }
  if (channelScanState.scanning) {
    uint8_t nextChannel = 0;
    if (advanceChannelScan(channelScanState, nodeRadioChannel, 13, nextChannel)) {
      nodeRadioChannel = nextChannel;
      channelScanCandidate = nextChannel;
    }
  }
  if (wakeCause != ESP_SLEEP_WAKEUP_TIMER) rtcFallbackRemainingMs = 0;
  if (nodeSynced) {
    nodeWindowStartedAt = nodeWakeStartedMs;
    nodeWindowEndsAt = nodeWakeStartedMs + runtimeActiveWindowMs;
    nodeNextSlotAt = nodeWindowEndsAt;
    nodeTransmitAt = nodeWakeStartedMs + nodeInitialJitterMs + static_cast<uint32_t>(random(5, 25));
  }
  if (initMeshRadio(nodeRadioChannel)) {
    nodeRadioReady = true;
    esp_now_register_send_cb(onMeshSend);
    esp_now_register_recv_cb(onNodeReceive);
    if (nodeConsoleEnabled) Serial.printf("[sensor] listening for SYNC_BEACON on channel=%u\n", runtimeMeshChannel);
  } else if (nodeConsoleEnabled) Serial.println("[sensor] ESP-NOW initialization failed");
#endif

#if defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY && !(defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR)
  randomSeed(esp_random());
  relayRadioChannel = ESPNOW_CHANNEL;
  if (initMeshRadio(relayRadioChannel)) {
    relayRadioReady = true;
    esp_now_register_send_cb(onMeshSend);
    esp_now_register_recv_cb(onRelayReceive);
    Serial.printf("[relay] listening channel=%u max_hops=%u repeats=%u\n",
                  relayRadioChannel, ESPNOW_TTL, static_cast<unsigned>(RELAY_FORWARD_REPEATS));
  } else Serial.println("[relay] ESP-NOW initialization failed");
#endif

#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
  loadMeshConfig();
  setMeshCommandHandler(handleMeshCommand);
  setOtaCommandHandler(handleOtaCommand);
  loadWifiConfig();
  loadMqttConfig();
  initMqtt();
  restoreRtcTime();
#if FEATURE_OLED
  initGatewayDisplay();
#endif
  WiFi.mode(WIFI_STA);
  // Broadcast ESP-NOW beacons on the configured mesh channel before Wi-Fi
  // associates.  Nodes that are awake in this window will learn the timing
  // and channel from the gateway without having to wait for the full Wi-Fi
  // connect / NTP cycle (which can take up to 30 s + NTP sync).
  {
    const uint8_t preWifiChannel = runtimeMeshChannel;
    gatewayRadioChannel = preWifiChannel;
    if (startGatewayRadio(preWifiChannel)) {
      Serial.printf("[gateway] pre-WiFi ESP-NOW beacons on channel=%u\n", preWifiChannel);
      const uint32_t preBeaconEnd = millis() + 2000UL;  // 2 s window
      gatewayNextWindowAt     = millis() + runtimeSensorIntervalMs;
      gatewayNextSensorSlotAt = gatewayNextWindowAt;
      gatewayWindowOpenedAt   = 0;
      gatewayWindowActive     = false;
      gatewayNextBeaconAt     = millis();
      while (static_cast<int32_t>(preBeaconEnd - millis()) > 0) {
        if (static_cast<int32_t>(millis() - gatewayNextBeaconAt) >= 0) {
          sendSyncBeacon(false);
          gatewayNextBeaconAt += runtimeBeaconIntervalMs;
          if (static_cast<int32_t>(millis() - gatewayNextBeaconAt) >= 0)
            gatewayNextBeaconAt = millis() + runtimeBeaconIntervalMs;
        }
        delay(5);
      }
      stopGatewayRadio();
      gatewayRadioChannel = 0;  // Will be set properly after Wi-Fi/channel resolution below.
      Serial.println("[gateway] pre-WiFi beacon window done");
    }
  }
  if (wifiProfileIsEmpty()) {
    Serial.println("[wifi] no profile configured; use 'wifi set ...' then 'wifi save' and 'wifi apply'");
  } else if (beginWifi()) {
    Serial.printf("[wifi] connecting in background; ESP-NOW starts on channel %u\n", runtimeMeshChannel);
  }
  updateWifiConnection();
  if (WiFi.status() == WL_CONNECTED) {
    gatewayWifiWasConnected = true;
    gatewayRadioChannel = static_cast<uint8_t>(WiFi.channel());
    Serial.printf("[gateway] Wi-Fi IP=%s channel=%u (configure all nodes to match)\n",
                  WiFi.localIP().toString().c_str(), gatewayRadioChannel);
    configTime(0, 0, NTP_SERVER_1, NTP_SERVER_2);
    markNtpSyncStarted();
    Serial.printf("[time] NTP sync started; valid=%s\n", currentTimeValid() ? "yes" : "no");
  } else {
    lastWifiReconnectAttempt = millis();
    gatewayRadioChannel = ESPNOW_CHANNEL;
    Serial.printf("[gateway] Wi-Fi connecting in background; ESP-NOW channel=%u; MQTT starts after association\n",
                  gatewayRadioChannel);
  }
  gatewayRadioChannel = WiFi.status() == WL_CONNECTED
      ? static_cast<uint8_t>(WiFi.channel()) : runtimeMeshChannel;
  if (startGatewayRadio(gatewayRadioChannel)) {
    gatewayNextWindowAt = millis() + runtimeSensorIntervalMs;
    gatewayNextSensorSlotAt = gatewayNextWindowAt;
    gatewayWindowOpenedAt = 0;
    gatewayWindowActive = false;
    gatewayNextBeaconAt = millis();
    Serial.printf("[gateway] ESP-NOW listening channel=%u sensor interval=%lus beacon=%lums MQTT=%s:%u\n",
                  gatewayRadioChannel, static_cast<unsigned long>(runtimeSensorIntervalMs / 1000UL),
                  static_cast<unsigned long>(runtimeBeaconIntervalMs), mqttHostName().c_str(), mqttBrokerPort());
  } else {
    gatewayRadioRetryAt = millis() + GATEWAY_RADIO_RETRY_MS;
    Serial.println("[gateway] ESP-NOW initialization failed; will retry");
  }
  updateGatewayDisplay(gatewayDisplaySnapshot(), true);
#endif
}

void loop() {
  serviceStatusLed();
#if defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR
  serviceNodeMesh();
#endif
#if defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY && ESPNOW_ENABLE_RELAY
  // Relaying must not depend on a gateway sync beacon: an unsynchronized relay
  // still forwards queued telemetry/beacons while its radio is awake.
  serviceRelayQueues();
#endif
#if (defined(DEVICE_ROLE_SENSOR) && DEVICE_ROLE_SENSOR) || (defined(DEVICE_ROLE_RELAY) && DEVICE_ROLE_RELAY)
  delay(1);
#endif
#if defined(DEVICE_ROLE_GATEWAY) && DEVICE_ROLE_GATEWAY
  pollSerialCommands();
  if (wifiScanRequestPending()) {
    clearWifiScanRequest();
    Serial.println("WIFI_SCAN_BEGIN");
    const bool scanned = runWifiScanWithRadio(
      [&]() {
        gatewayRadioReady = false;
        const esp_err_t result = esp_now_deinit();
        if (result == ESP_OK || result == ESP_ERR_ESPNOW_NOT_INIT) {
          Serial.println("[wifi] ESP-NOW paused for scan");
          return true;
        }
        Serial.printf("[wifi] scan failed: ESP-NOW could not stop (%d)\n", static_cast<int>(result));
        gatewayRadioRetryAt = millis() + GATEWAY_RADIO_RETRY_MS;
        return false;
      },
      [&]() {
        Serial.println("[wifi] scanning 2.4 GHz networks...");
        const int16_t count = WiFi.scanNetworks(false, true);
        if (count < 0) {
          Serial.printf("[wifi] scan failed (%d)\n", count);
        } else {
          Serial.printf("[wifi] scan found %d network(s)\n", count);
          for (int16_t i = 0; i < count; ++i) {
            const wifi_auth_mode_t authMode = WiFi.encryptionType(i);
            const char *authName = wifiAuthDisplayName(authMode);
            JsonDocument scanResult;
            scanResult["ssid"] = WiFi.SSID(i);
            scanResult["rssi"] = WiFi.RSSI(i);
            scanResult["channel"] = WiFi.channel(i);
            scanResult["auth"] = authName;
            scanResult["secure"] = authMode != WIFI_AUTH_OPEN;
            Serial.print("WIFI_SCAN_JSON:");
            serializeJson(scanResult, Serial);
            Serial.println();
            Serial.printf("[wifi] network ssid=\"%s\" rssi=%ld dBm auth=%s channel=%ld\n",
                          WiFi.SSID(i).c_str(), static_cast<long>(WiFi.RSSI(i)),
                          authName, static_cast<long>(WiFi.channel(i)));
          }
        }
        WiFi.scanDelete();
      },
      [&]() {
        const uint8_t activeChannel = WiFi.status() == WL_CONNECTED
            ? static_cast<uint8_t>(WiFi.channel()) : gatewayRadioChannel;
        if (activeChannel >= 1 && activeChannel <= 13 && startGatewayRadio(activeChannel)) {
          gatewayRadioChannel = activeChannel;
          gatewayNextBeaconAt = millis();
          Serial.printf("[wifi] ESP-NOW restored on channel %u after scan\n", activeChannel);
        } else {
          Serial.println("[wifi] ERROR: ESP-NOW could not be restored after scan; retry scheduled");
          gatewayRadioRetryAt = millis() + GATEWAY_RADIO_RETRY_MS;
        }
      });
    if (!scanned) Serial.println("[wifi] scan aborted; ESP-NOW recovery scheduled");
    Serial.println("WIFI_SCAN_DONE");
  }
  const uint32_t meshNow = millis();
  if (gatewayWindowActive && static_cast<int32_t>(meshNow - (gatewayWindowOpenedAt + runtimeActiveWindowMs)) >= 0) {
    gatewayWindowActive = false;
    if (static_cast<int32_t>(meshNow - gatewayNextWindowAt) >= 0)
      gatewayNextWindowAt = meshNow + runtimeSensorIntervalMs;
    // Dashboard timing is driven from these real window events, not a fake cycle.
    Serial.printf("[gateway] window close next=%lums\n",
                  static_cast<unsigned long>(gatewayNextWindowAt - meshNow));
  }
  if (!gatewayWindowActive && static_cast<int32_t>(meshNow - gatewayNextWindowAt) >= 0) {
    gatewayWindowActive = true;
    gatewayWindowOpenedAt = meshNow;
    gatewayNextWindowAt += runtimeSensorIntervalMs;
    if (static_cast<int32_t>(meshNow - gatewayNextWindowAt) >= 0)
      gatewayNextWindowAt = meshNow + runtimeSensorIntervalMs;
    gatewayNextSensorSlotAt = gatewayWindowOpenedAt;
    Serial.printf("[gateway] window open ms=%lu\n",
                  static_cast<unsigned long>(runtimeActiveWindowMs));
  }
  if (!gatewayRadioReady && static_cast<int32_t>(meshNow - gatewayRadioRetryAt) >= 0) {
    const uint8_t activeChannel = WiFi.status() == WL_CONNECTED
        ? static_cast<uint8_t>(WiFi.channel()) : gatewayRadioChannel;
    if (activeChannel >= 1 && activeChannel <= 13 && startGatewayRadio(activeChannel)) {
      gatewayRadioChannel = activeChannel;
      gatewayNextBeaconAt = millis();
    } else {
      gatewayRadioRetryAt = millis() + GATEWAY_RADIO_RETRY_MS;
      if (!gatewayRadioWarned) {
        gatewayRadioWarned = true;
        Serial.println("[gateway] ESP-NOW unavailable; beacon/ACK suppressed, retrying every 5s");
      }
    }
  }
  if (static_cast<int32_t>(meshNow - gatewayNextBeaconAt) >= 0) {
    const bool transitionBeacon = gatewayChannelChangePending;
    if (sendSyncBeacon(gatewayWindowActive) && transitionBeacon &&
        static_cast<int32_t>(millis() - gatewayChannelSwitchAt) >= 0) {
      delay(20);  // Let the final old-channel beacon leave the radio before deinit.
      if (WiFi.status() == WL_CONNECTED && WiFi.channel() != gatewayPendingChannel) {
        gatewayChannelChangePending = false;
        gatewayPendingChannel = gatewayRadioChannel;
        gatewayChannelSwitchAt = 0;
        Serial.printf("[gateway] AP is still on channel %u; ESP-NOW migration cancelled\n",
                      static_cast<unsigned>(WiFi.channel()));
      } else {
        stopGatewayRadio();
        gatewayRadioChannel = gatewayPendingChannel;
        runtimeMeshChannel = gatewayPendingChannel;
        if (startGatewayRadio(gatewayRadioChannel)) {
          gatewayNextWindowAt = millis() + runtimeSensorIntervalMs;
          gatewayNextSensorSlotAt = gatewayNextWindowAt;
          gatewayWindowOpenedAt = 0;
          gatewayWindowActive = false;
          gatewayChannelChangePending = false;
          gatewayNextBeaconAt = millis();
          Serial.printf("[gateway] switched ESP-NOW to channel %u\n", gatewayRadioChannel);
        } else {
          gatewayChannelChangePending = false;
          Serial.println("[gateway] channel switch failed; ESP-NOW is unavailable");
          gatewayRadioRetryAt = millis() + GATEWAY_RADIO_RETRY_MS;
        }
      }
    }
    gatewayNextBeaconAt += runtimeBeaconIntervalMs;
    if (static_cast<int32_t>(meshNow - gatewayNextBeaconAt) >= 0)
      gatewayNextBeaconAt = meshNow + runtimeBeaconIntervalMs;
  }
  if (takeWifiApplyRequest()) {
    disconnectMqtt();
    gatewayWifiWasConnected = false;
    wifiReconnectDelayMs = WIFI_RECONNECT_MIN_MS;
    lastWifiReconnectAttempt = millis();
    if (beginWifi()) Serial.printf("[wifi] connecting SSID=%s; retry window=%lu ms\n", wifiSsid().c_str(), static_cast<unsigned long>(WIFI_RECONNECT_MIN_MS));
  }
  updateWifiConnection();
  if (wifiConnectionState() == WifiConnectionState::Connected) {
    wifiReconnectDelayMs = WIFI_RECONNECT_MIN_MS;
    if (!gatewayWifiWasConnected) {
      gatewayWifiWasConnected = true;
      const uint8_t newChannel = static_cast<uint8_t>(WiFi.channel());
      if (newChannel != gatewayRadioChannel) {
        Serial.printf("[gateway] AP channel changed %u -> %u; restarting ESP-NOW on the new AP channel\n", gatewayRadioChannel, newChannel);
        stopGatewayRadio();
        gatewayRadioChannel = newChannel;
        if (startGatewayRadio(gatewayRadioChannel)) {
          gatewayNextWindowAt = millis() + runtimeSensorIntervalMs;
          gatewayWindowActive = false;
          gatewayWindowOpenedAt = 0;
          gatewayNextBeaconAt = millis();
        } else {
          Serial.println("[gateway] ESP-NOW restart failed after AP channel change");
          gatewayRadioRetryAt = millis() + GATEWAY_RADIO_RETRY_MS;
        }
      }
      configTime(0, 0, NTP_SERVER_1, NTP_SERVER_2);
      markNtpSyncStarted();
      Serial.println("[time] NTP sync restarted after Wi-Fi reconnect");
    }
    reconnectMqtt();
  } else {
    gatewayWifiWasConnected = false;
    // Only re-issue a connection once the attempt timed out or failed;
    // restarting a healthy in-flight attempt only delays association.
    const bool retryAllowed = wifiConnectionState() == WifiConnectionState::Failed ||
        wifiConnectionState() == WifiConnectionState::Idle;
    if (!wifiProfileIsEmpty() && retryAllowed &&
        millis() - lastWifiReconnectAttempt >= wifiReconnectDelayMs) {
      lastWifiReconnectAttempt = millis();
      Serial.printf("[wifi] reconnecting; next retry backoff=%lu ms\n",
                    static_cast<unsigned long>(wifiReconnectDelayMs));
      beginWifi();
      wifiReconnectDelayMs = min(wifiReconnectDelayMs * 2UL, WIFI_RECONNECT_MAX_MS);
    }
  }
  pollTimeSync();
  serviceMqtt();
  drainGatewayQueue();
#if FEATURE_OLED
  updateGatewayDisplay(gatewayDisplaySnapshot());
#endif
  static uint32_t lastStats = 0;
  if (millis() - lastStats >= 30000) {
    lastStats = millis();
    Serial.printf("[gateway] invalid=%lu queue_dropped=%lu mqtt=%s\n",
                  static_cast<unsigned long>(invalidPackets), static_cast<unsigned long>(queueDropped),
                  mqttConnected() ? "up" : "down");
  }
  delay(5);
#endif
}
