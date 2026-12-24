#include <cassert>
#include "beacon-coalescer.h"

struct Beacon { uint32_t sequence; };

int main() {
  assert(isNewerBeaconSequence(11, 10));
  assert(!isNewerBeaconSequence(10, 10));
  assert(!isNewerBeaconSequence(9, 10));
  assert(isNewerBeaconSequence(0, 0xFFFFFFFFu));

  Beacon pending{10};
  bool hasPending = true;
  assert(coalesceNewestBeacon(pending, hasPending, Beacon{12}));
  assert(pending.sequence == 12);
  assert(!coalesceNewestBeacon(pending, hasPending, Beacon{11}));
  assert(pending.sequence == 12);
}
