#pragma once

// Resume the radio after every completed scan, including a failed scan.
template <typename Stop, typename Scan, typename Resume>
bool runWifiScanWithRadio(Stop stop, Scan scan, Resume resume) {
  if (!stop()) return false;
  scan();
  resume();
  return true;
}
