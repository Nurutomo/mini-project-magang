#pragma once
#include <Arduino.h>
#include "config.h"

uint16_t readAdcMillivolts(uint8_t pin);
bool readBh1750(float &lux);
float readNtcCelsius(uint8_t pin, bool &valid);
inline float readNtcCelsius(bool &valid) { return readNtcCelsius(NTC_ADC_PIN, valid); }
