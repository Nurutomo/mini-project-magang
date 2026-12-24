#pragma once
#include <stdint.h>

struct ChannelScanState {
  uint16_t visitedChannels = 0;
  uint8_t missedWindowsOnChannel = 0;
  bool scanning = false;
  bool exhausted = false;
};

inline bool recordMissedWindow(ChannelScanState &state, uint8_t retryLimit) {
  if (state.missedWindowsOnChannel < retryLimit) ++state.missedWindowsOnChannel;
  if (state.missedWindowsOnChannel < retryLimit) return false;
  state.scanning = true;
  state.missedWindowsOnChannel = 0;
  return true;
}

inline bool advanceChannelScan(ChannelScanState &state, uint8_t currentChannel,
                               uint8_t channelCount, uint8_t &nextChannel) {
  if (!state.scanning || currentChannel == 0 || currentChannel > channelCount) return false;
  state.visitedChannels |= static_cast<uint16_t>(1u << (currentChannel - 1));
  for (uint8_t offset = 1; offset <= channelCount; ++offset) {
    const uint8_t candidate = static_cast<uint8_t>((currentChannel - 1 + offset) % channelCount + 1);
    const uint16_t bit = static_cast<uint16_t>(1u << (candidate - 1));
    if (!(state.visitedChannels & bit)) {
      nextChannel = candidate;
      state.missedWindowsOnChannel = 0;
      state.scanning = false;
      return true;
    }
  }
  state.scanning = false;
  state.exhausted = true;
  return false;
}

inline uint32_t channelScanSleepMs(uint32_t intervalMs) {
  return intervalMs * 5UL;
}

inline void recordBeaconFound(ChannelScanState &state) {
  state.visitedChannels = 0;
  state.missedWindowsOnChannel = 0;
  state.scanning = false;
  state.exhausted = false;
}
