#include <cassert>
#include "channel-scan.h"

int main() {
  ChannelScanState state{};
  for (int i = 1; i < 10; ++i) assert(!recordMissedWindow(state, 10));
  assert(recordMissedWindow(state, 10));
  assert(state.missedWindowsOnChannel == 0);

  uint8_t next = 0;
  state.scanning = true;
  assert(advanceChannelScan(state, 6, 13, next) && next == 7);
  for (uint8_t channel = 7; channel < 13; ++channel) {
    state.scanning = true;
    assert(advanceChannelScan(state, channel, 13, next) && next == (channel == 12 ? 13 : channel + 1));
  }
  state.scanning = true;
  assert(advanceChannelScan(state, 13, 13, next) && next == 1);
  for (uint8_t channel = 1; channel < 5; ++channel) {
    state.scanning = true;
    assert(advanceChannelScan(state, channel, 13, next) && next == channel + 1);
  }
  state.scanning = true;
  assert(!advanceChannelScan(state, 5, 13, next));
  assert(state.exhausted);
  assert(channelScanSleepMs(30000) == 150000);

  recordBeaconFound(state);
  assert(state.missedWindowsOnChannel == 0);
  assert(state.visitedChannels == 0);
  assert(!state.scanning && !state.exhausted);
}
