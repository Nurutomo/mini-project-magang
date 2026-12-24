#include <cassert>
#include "mesh-schedule.h"

int main() {
  assert(nextSensorSlotAt(1000, 5000) == 6000);
  assert(nextSensorSlotAt(0xFFFFFFF0u, 32) == 16u);
}
