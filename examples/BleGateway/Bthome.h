#pragma once

// Reads what a BTHome thermometer says (https://bthome.io/format/, version 2, not encrypted).

#include <Arduino.h>

struct Reading {
  int number = -1;  ///< Of the message; -1: not said.
  int battery = -1;
  float temperature = NAN, humidity = NAN;
};

/// `data`: the service data of 0xFCD2. False when there is nothing to read in it.
inline bool readBthome(const uint8_t *data, size_t length, Reading &out) {
  if (length < 1 || data[0] >> 5 != 2 || data[0] & 1) return false;  // another version, or encrypted
  bool any = false;
  for (size_t i = 1; i < length;) {
    const uint8_t what = data[i++];
    const uint8_t *v = data + i;
    // How long each is. The first one not known here ends the reading: the ones after it cannot be found.
    const size_t size = what == 0x02 || what == 0x03 || what == 0x45 ? 2 : what <= 0x01 || what == 0x2E || what == 0x3A ? 1 : 0;
    if (size == 0 || i + size > length) break;
    i += size;
    switch (what) {
      case 0x00: out.number = v[0]; continue;
      case 0x01: out.battery = v[0]; break;
      case 0x02: out.temperature = (int16_t)(v[0] | v[1] << 8) / 100.0f; break;
      case 0x03: out.humidity = (v[0] | v[1] << 8) / 100.0f; break;
      case 0x2E: out.humidity = v[0]; break;
      case 0x45: out.temperature = (int16_t)(v[0] | v[1] << 8) / 10.0f; break;
      default: continue;  // a button
    }
    any = true;
  }
  return any;
}
