#include <cassert>
#include <cstdint>
#include <cstring>
#include "packet-checksum.h"

int main() {
  const uint8_t payload[] = {0x01, 0x02, 0x03, 0x04};
  assert(crc32(payload, sizeof(payload)) == 0xB63CFBCDu);
  assert(crc32(payload, sizeof(payload)) == crc32(payload, sizeof(payload)));

  uint8_t changed[sizeof(payload)];
  memcpy(changed, payload, sizeof(payload));
  changed[2] ^= 0x01;
  assert(crc32(payload, sizeof(payload)) != crc32(changed, sizeof(changed)));
  assert(crc32(nullptr, 0) == 0);
}
