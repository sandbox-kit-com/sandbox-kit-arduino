#pragma once

// Remote firmware updates (OTA) for a SandboxKitDevice. Include it in the sketch, in one file:
// a sketch without it keeps none of this.

#include "SandboxKitIoT.h"
#include "iot/Ota.h"

/// How long new firmware may take to reach the server, from its start. Longer, and the board goes
/// back to the firmware before. Define it before the #include to change it.
#ifndef SANDBOX_KIT_TRIAL_MS
#define SANDBOX_KIT_TRIAL_MS 180000
#endif

#if defined(ARDUINO_ARCH_ESP32)
/// Asked by the ESP32 core before setup(): true leaves it to us to decide whether new firmware is
/// good (the core would take it as good at once). The time starts here, so that firmware that never
/// comes out of setup() goes back too.
extern "C" __attribute__((used)) inline bool verifyRollbackLater() {
  sandboxKitPlatformTrial(SANDBOX_KIT_TRIAL_MS);
  return true;
}
#endif

#if defined(ARDUINO_ARCH_CH32RV)
#if !defined(CH32RV_UPDATE_LOADER)
#warning "SandboxKitOta: turn on Tools > Remote Update (update=on). Without it this board is not updated."
#endif
/// The same question from ArduinoCore-CH32RV, asked just before setup().
bool updateConfirmLater() {
  sandboxKitPlatformTrial(SANDBOX_KIT_TRIAL_MS);
  return true;
}
#endif
