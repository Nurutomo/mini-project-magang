#include <Arduino.h>
#include <esp_mac.h>
#include <string.h>
#include "config.h"
#include "telemetry.h"
#include "telemetry-module.h"
#include "voltage-read.h"

namespace {
RTC_DATA_ATTR uint32_t sequenceNumber = 0;
}

String deviceId() {
  uint8_t mac[6] = {};
  // Reads the eFuse MAC; unlike WiFi.macAddress() this works before WiFi.mode().
  if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) return String("node-unknown");
  // Use all 48 eFuse MAC bits; the previous 24-bit suffix could collide.
  char id[20];
  snprintf(id, sizeof(id), "node-%02X%02X%02X%02X%02X%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(id);
}

TelemetryPacket collectTelemetry() {
  TelemetryPacket packet = makeEmptyTelemetry();
  const String id = deviceId();
  strlcpy(packet.nodeId, id.c_str(), sizeof(packet.nodeId));
  strlcpy(packet.from, id.c_str(), sizeof(packet.from));
  packet.sequence = ++sequenceNumber;
  packet.uptimeMs = millis();
  packet.hop = 0;
  packet.ttl = ESPNOW_TTL;

  float lux = NAN;
  if (readBh1750(lux)) {
    packet.flags |= FLAG_LUX_VALID;
    packet.luxCenti = static_cast<uint32_t>(constrain(lux * 100.0f, 0.0f, 42949672.0f));
  }

  bool batteryNtcValid = false;
  const float batteryTempC = readNtcCelsius(NTC_ADC_PIN, batteryNtcValid);
  if (batteryNtcValid) {
    packet.flags |= FLAG_NTC_VALID;
    packet.batteryTempCentiC = static_cast<int16_t>(constrain(batteryTempC * 100.0f, -32768.0f, 32767.0f));
  }

  bool panelNtcValid = false;
  const float panelTempC = readNtcCelsius(PANEL_NTC_ADC_PIN, panelNtcValid);
  if (panelNtcValid) {
    packet.flags |= FLAG_PANEL_NTC_VALID;
    packet.panelTempCentiC = static_cast<int16_t>(constrain(panelTempC * 100.0f, -32768.0f, 32767.0f));
  }

#if FEATURE_BATTERY_SENSE
  // Equal 10k/10k dividers are only accepted while the ADC node stays below
  // the conservative limit; high Voc readings are reported invalid, never clamped.
  const uint16_t batteryAdcMv = readAdcMillivolts(BATTERY_ADC_PIN);
  const float batteryV = batteryAdcMv * BATTERY_DIVIDER_RATIO / 1000.0f;
  if (batteryAdcMv > 0 && batteryAdcMv < VOLTAGE_ADC_SAFE_MAX_MV &&
      isfinite(batteryV) && batteryV > 0.1f && batteryV <= BATTERY_MAX_VOLTAGE) {
    packet.flags |= FLAG_BATTERY_VALID;
    packet.batteryMilliVolts = static_cast<uint16_t>(constrain(batteryV * 1000.0f, 0.0f, 65535.0f));
  }

  const uint16_t solarAdcMv = readAdcMillivolts(SOLAR_VOLTAGE_ADC_PIN);
  const float solarV = solarAdcMv * SOLAR_DIVIDER_RATIO / 1000.0f;
  if (solarAdcMv > 0 && solarAdcMv < VOLTAGE_ADC_SAFE_MAX_MV &&
      isfinite(solarV) && solarV > 0.1f && solarV <= SOLAR_MAX_VOLTAGE) {
    packet.flags |= FLAG_SOLAR_VOLTAGE_VALID;
    packet.solarMilliVolts = static_cast<uint16_t>(constrain(solarV * 1000.0f, 0.0f, 65535.0f));
  }
#endif
  return packet;
}
