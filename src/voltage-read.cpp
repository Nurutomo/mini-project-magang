#include <Arduino.h>
#include <Wire.h>
#include <math.h>
#include "config.h"
#include "voltage-read.h"

uint16_t readAdcMillivolts(uint8_t pin) {
  analogRead(pin); // discard conversion after channel switch
  delay(4);
  uint32_t total = 0;
  uint8_t valid = 0;
  for (uint8_t i = 0; i < ADC_SAMPLES; ++i) {
    const uint32_t millivolts = analogReadMilliVolts(pin);
    if (millivolts > 0) {
      total += millivolts;
      ++valid;
    }
    delay(2);
  }
  if (valid == 0) {
    static uint32_t lastWarnMs = 0;
    if (millis() - lastWarnMs >= 5000) {
      lastWarnMs = millis();
      Serial.printf("[sensor] GPIO%u ADC read failed; check wiring. On classic ESP32 use ADC1 "
                    "GPIO32-39 because ADC2 (GPIO0/2/4/12-15/25-27) does not work with Wi-Fi.\n",
                    pin);
    }
    return 0;
  }
  return static_cast<uint16_t>(total / valid);
}

namespace {
constexpr uint8_t BH1750_ADDRESSES[] = {BH1750_I2C_ADDRESS, BH1750_I2C_ADDRESS == 0x23 ? 0x5C : 0x23};
uint8_t activeBh1750Address = 0;
bool bh1750ConversionPending = false;
uint32_t bh1750ReadyAt = 0;
}

bool startBh1750Measurement() {
  if (bh1750ConversionPending && static_cast<int32_t>(millis() - bh1750ReadyAt) < 0) return false;
  bh1750ConversionPending = false;
  for (const uint8_t address : BH1750_ADDRESSES) {
    Wire.beginTransmission(address);
    Wire.write(0x10); // continuous high-resolution mode, approx. 1 lx resolution
    if (Wire.endTransmission() != 0) continue;
    activeBh1750Address = address;
    bh1750ReadyAt = millis() + 180;
    bh1750ConversionPending = true;
    return true;
  }
  return false;
}

bool bh1750MeasurementReady() {
  return bh1750ConversionPending && static_cast<int32_t>(millis() - bh1750ReadyAt) >= 0;
}

bool readBh1750(float &lux) {
  if (!bh1750MeasurementReady()) return false;
  bh1750ConversionPending = false;
  if (Wire.requestFrom(static_cast<int>(activeBh1750Address), 2) != 2) return false;
  const uint16_t raw = (static_cast<uint16_t>(Wire.read()) << 8) | Wire.read();
  lux = raw / 1.2f;
  return isfinite(lux) && lux >= 0.0f && lux <= 200000.0f;
}

float readNtcCelsius(uint8_t pin, bool &valid) {
  const float mv = readAdcMillivolts(pin);
  const float vref = ADC_REFERENCE_MV;
  if (mv <= 1 || mv >= vref - 1 || NTC_BETA <= 0.0f) {
    valid = false;
    return NAN;
  }
  // 3V3 -> fixed resistor -> ADC -> NTC -> GND.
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
