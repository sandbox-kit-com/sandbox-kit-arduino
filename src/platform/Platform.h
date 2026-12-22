#pragma once

#include <Arduino.h>

/// What differs from board to board, in one place. The rest of the library and the sketch do not
/// see it. To support another board, add it to Platform.cpp and TokenStore.cpp.
///
/// | | ESP32 | CH32V (ArduinoCore-CH32RV) | others |
/// |---|---|---|---|
/// | the hardware ID | MAC address | unique ID of the chip | the sketch sets one |
/// | the model | esp32, esp32-s3... | ch32v307vct6... | the sketch may set one |
/// | chance | esp_random() | ch32rv_random() | random() and the time |
/// | the device token | Preferences (NVS) | the end of the flash, two copies in turn | the sketch gives a store |

/// Keeps the device token across restarts, per workspace.
class SandboxKitTokenStore {
public:
  virtual ~SandboxKitTokenStore() {}
  virtual String load(const String &workspace) = 0;
  /// An empty token: forget it. False when it could not be saved: the device then does not
  /// confirm the token, and is given it again.
  virtual bool save(const String &workspace, const String &token) = 0;
};

/// A value that tells this board from others, the same after a restart; empty when unknown.
String sandboxKitPlatformId();
/// The model firmware is built for, for example "esp32-s3"; empty when unknown.
String sandboxKitPlatformModel();
uint32_t sandboxKitPlatformRandom();
/// Where this board keeps the device token; nullptr when the library knows no place.
SandboxKitTokenStore *sandboxKitPlatformStore();
