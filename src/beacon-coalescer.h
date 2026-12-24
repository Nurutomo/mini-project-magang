#pragma once
#include <stdint.h>

inline bool isNewerBeaconSequence(uint32_t candidate, uint32_t current) {
  return static_cast<int32_t>(candidate - current) > 0;
}

template <typename Beacon, typename PendingFlag>
bool coalesceNewestBeacon(Beacon &pending, PendingFlag &hasPending, const Beacon &candidate) {
  if (hasPending && !isNewerBeaconSequence(candidate.sequence, pending.sequence)) return false;
  pending = candidate;
  hasPending = true;
  return true;
}
