#include <Arduino.h>
#include <esp_mac.h>
#include <string.h>
#include "config.h"
#include "telemetry.h"
#include "telemetry-module.h"
#include "voltage-read.h"

namespace {
RTC_DATA_ATTR uint32_t sequenceNumber = 0;
TelemetryPacket pendingPacket{};
enum class CollectionStep : uint8_t { Idle, LuxWait, BatteryNtc, PanelNtc, BatteryVoltage, SolarVoltage };
CollectionStep collectionStep = CollectionStep::Idle;
uint32_t nextAdcSampleAt = 0;
uint8_t currentAdcPin = 0;
uint8_t adcSampleIndex = 0;
uint32_t adcSampleTotal = 0;
uint8_t adcSampleCount = 0;

void beginAdcSample(uint8_t pin) {
  currentAdcPin = pin;
  adcSampleIndex = 0;
  adcSampleTotal = 0;
  adcSampleCount = 0;
  nextAdcSampleAt = millis();
}

bool serviceAdcSample(uint16_t &result) {
  if (static_cast<int32_t>(millis() - nextAdcSampleAt) < 0) return false;
  if (adcSampleIndex == 0) {
    analogRead(currentAdcPin);
    adcSampleIndex = 1;
    nextAdcSampleAt = millis() + 4;
    return false;
  }
  const uint16_t mv = analogReadMilliVolts(currentAdcPin);
  if (mv > 0) { adcSampleTotal += mv; ++adcSampleCount; }
  if (adcSampleIndex++ < ADC_SAMPLES) {
    nextAdcSampleAt = millis() + 2;
    return false;
  }
  result = adcSampleCount ? static_cast<uint16_t>(adcSampleTotal / adcSampleCount) : 0;
  return true;
}

float ntcCelsiusFromMillivolts(uint16_t mv, bool &valid) {
  const float vref = ADC_REFERENCE_MV;
  if (mv <= 1 || mv >= vref - 1 || NTC_BETA <= 0.0f) {
    valid = false;
    return NAN;
  }
  const float resistance = NTC_SERIES_OHM * mv / (vref - mv);
  const float nominalK = NTC_NOMINAL_TEMP_C + 273.15f;
  const float invT = (1.0f / nominalK) + logf(resistance / NTC_NOMINAL_OHM) / NTC_BETA;
  if (!isfinite(invT) || invT <= 0.0f) {
    valid = false;
    return NAN;
  }
  const float celsius = (1.0f / invT) - 273.15f;
  valid = isfinite(celsius) && celsius > -40.0f && celsius < 150.0f;
  return valid ? celsius : NAN;
}

bool ntcCentiCelsius(uint16_t mv, int16_t &centi) {
  bool valid = false;
  const float temperature = ntcCelsiusFromMillivolts(mv, valid);
  if (!valid) return false;
  centi = static_cast<int16_t>(constrain(temperature * 100.0f, -32768.0f, 32767.0f));
  return true;
}

bool voltageMilliVolts(uint16_t adcMv, float ratio, float maxV, uint16_t &milliVolts) {
  const float volts = adcMv * ratio / 1000.0f;
  if (adcMv == 0 || adcMv >= VOLTAGE_ADC_SAFE_MAX_MV || !isfinite(volts) ||
      volts <= 0.1f || volts > maxV) return false;
  milliVolts = static_cast<uint16_t>(constrain(volts * 1000.0f, 0.0f, 65535.0f));
  return true;
}
}

String deviceId() {
  uint8_t mac[6] = {};
  if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) return String("node-unknown");
  char id[20];
  snprintf(id, sizeof(id), "node-%02X%02X%02X%02X%02X%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(id);
}

bool beginTelemetryCollection() {
  if (collectionStep != CollectionStep::Idle) return false;
  pendingPacket = makeEmptyTelemetry();
  const String id = deviceId();
  strlcpy(pendingPacket.nodeId, id.c_str(), sizeof(pendingPacket.nodeId));
  strlcpy(pendingPacket.from, id.c_str(), sizeof(pendingPacket.from));
  pendingPacket.sequence = ++sequenceNumber;
  pendingPacket.uptimeMs = millis();
  pendingPacket.hop = 0;
  pendingPacket.ttl = ESPNOW_TTL;
  if (startBh1750Measurement()) {
    collectionStep = CollectionStep::LuxWait;
  } else {
    beginAdcSample(NTC_ADC_PIN);
    collectionStep = CollectionStep::BatteryNtc;
  }
  return true;
}

bool serviceTelemetryCollection() {
  uint16_t mv = 0;
  switch (collectionStep) {
    case CollectionStep::Idle: return false;
    case CollectionStep::LuxWait: {
      if (!bh1750MeasurementReady()) return false;
      float lux = NAN;
      if (readBh1750(lux)) {
        pendingPacket.flags |= FLAG_LUX_VALID;
        pendingPacket.luxCenti = static_cast<uint32_t>(constrain(lux * 100.0f, 0.0f, 42949672.0f));
      }
      sealTelemetryPacket(pendingPacket);
      beginAdcSample(NTC_ADC_PIN);
      collectionStep = CollectionStep::BatteryNtc;
      return false;
    }
    case CollectionStep::BatteryNtc: {
      if (!serviceAdcSample(mv)) return false;
      int16_t centi = 0;
      if (ntcCentiCelsius(mv, centi)) {
        pendingPacket.flags |= FLAG_NTC_VALID;
        pendingPacket.batteryTempCentiC = centi;
      }
      beginAdcSample(PANEL_NTC_ADC_PIN);
      collectionStep = CollectionStep::PanelNtc;
      return false;
    }
    case CollectionStep::PanelNtc: {
      if (!serviceAdcSample(mv)) return false;
      int16_t centi = 0;
      if (ntcCentiCelsius(mv, centi)) {
        pendingPacket.flags |= FLAG_PANEL_NTC_VALID;
        pendingPacket.panelTempCentiC = centi;
      }
#if FEATURE_BATTERY_SENSE
      beginAdcSample(BATTERY_ADC_PIN);
      collectionStep = CollectionStep::BatteryVoltage;
#else
      collectionStep = CollectionStep::Idle;
      sealTelemetryPacket(pendingPacket);
#endif
      return collectionStep == CollectionStep::Idle;
    }
#if FEATURE_BATTERY_SENSE
    case CollectionStep::BatteryVoltage: {
      if (!serviceAdcSample(mv)) return false;
      uint16_t milliVolts = 0;
      if (voltageMilliVolts(mv, BATTERY_DIVIDER_RATIO, BATTERY_MAX_VOLTAGE, milliVolts)) {
        pendingPacket.flags |= FLAG_BATTERY_VALID;
        pendingPacket.batteryMilliVolts = milliVolts;
      }
      beginAdcSample(SOLAR_VOLTAGE_ADC_PIN);
      collectionStep = CollectionStep::SolarVoltage;
      return false;
    }
    case CollectionStep::SolarVoltage: {
      if (!serviceAdcSample(mv)) return false;
      uint16_t milliVolts = 0;
      if (voltageMilliVolts(mv, SOLAR_DIVIDER_RATIO, SOLAR_MAX_VOLTAGE, milliVolts)) {
        pendingPacket.flags |= FLAG_SOLAR_VOLTAGE_VALID;
        pendingPacket.solarMilliVolts = milliVolts;
      }
      collectionStep = CollectionStep::Idle;
      sealTelemetryPacket(pendingPacket);
      return true;
    }
#endif
  }
  collectionStep = CollectionStep::Idle;
  return true;
}

TelemetryPacket takeTelemetryCollection() {
  const TelemetryPacket result = pendingPacket;
  pendingPacket = makeEmptyTelemetry();
  return result;
}
