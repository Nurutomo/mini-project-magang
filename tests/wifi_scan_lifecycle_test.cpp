#include <cassert>
#include <string>
#include "wifi-scan-lifecycle.h"

int main() {
  std::string events;
  bool scanned = runWifiScanWithRadio(
      [&] { events += 'S'; return true; },
      [&] { events += 'W'; },
      [&] { events += 'R'; });
  assert(scanned && events == "SWR");

  events.clear();
  scanned = runWifiScanWithRadio(
      [&] { events += 'S'; return false; },
      [&] { events += 'W'; },
      [&] { events += 'R'; });
  assert(!scanned && events == "S");

  events.clear();
  int scanResult = 0;
  scanned = runWifiScanWithRadio(
      [&] { events += 'S'; return true; },
      [&] { events += 'W'; scanResult = -1; },
      [&] { events += 'R'; });
  assert(scanned && scanResult == -1 && events == "SWR");
}
