#pragma once
#include <stdint.h>

inline uint32_t nextSensorSlotAt(uint32_t nowMs, uint32_t remainingSleepMs) {
  return nowMs + remainingSleepMs;
}
