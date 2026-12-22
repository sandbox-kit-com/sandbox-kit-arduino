#include "Platform.h"

#if defined(ARDUINO_ARCH_ESP32)
#include <esp_mac.h>
#include <esp_random.h>
#elif defined(ARDUINO_ARCH_CH32RV)
#include <CH32RV.h>
#endif

String sandboxKitPlatformId() {
  String id;
#if defined(ARDUINO_ARCH_ESP32) || defined(ARDUINO_ARCH_CH32RV)
  static const char hex[] = "0123456789abcdef";
#if defined(ARDUINO_ARCH_ESP32)
  uint8_t bytes[6];
  esp_efuse_mac_get_default(bytes);
#else
  const uint64_t unique = CH32RV.getUniqueId();
  uint8_t bytes[8];
  memcpy(bytes, &unique, sizeof(bytes));
#endif
  for (size_t i = 0; i < sizeof(bytes); i++) {
    if (i) id += ':';
    id += hex[bytes[i] >> 4];
    id += hex[bytes[i] & 15];
  }
#endif
  return id;
}

String sandboxKitPlatformModel() {
#if defined(ARDUINO_ARCH_ESP32)
  const String model = CONFIG_IDF_TARGET;  // esp32s3 -> esp32-s3
  return model.length() > 5 ? model.substring(0, 5) + "-" + model.substring(5) : model;
#elif defined(ARDUINO_ARCH_CH32RV)
  String model = CH32RV.getChipModel();
  model.toLowerCase();
  return model;
#else
  return String();
#endif
}

uint32_t sandboxKitPlatformRandom() {
#if defined(ARDUINO_ARCH_ESP32)
  return esp_random();
#elif defined(ARDUINO_ARCH_CH32RV)
  return ch32rv_random();
#else
  return ((uint32_t)random(0x10000) << 16 | (uint32_t)random(0x10000)) ^ (uint32_t)micros();
#endif
}
