#pragma once

#include <Arduino.h>

/// Replaces the firmware of the board, in a way that can be undone: the new firmware is written
/// beside the running one, started on trial, and only then kept. One per kind of board (Updater.cpp).
class SandboxKitUpdater {
public:
  enum Boot : uint8_t {
    NORMAL,
    TRIAL,      ///< This is new firmware, not kept yet: at the next restart the one before comes back.
    WENT_BACK,  ///< The new firmware was not kept. This is the one before.
  };

  virtual ~SandboxKitUpdater() {}

  /// Is `signature` (base64, Ed25519) made by the owner of `key` (base64) for `sha256` (hex)?
  virtual bool genuine(const String &signature, const String &sha256, const String &key) = 0;

  /// Each gives nullptr when it went well, or what is wrong.
  virtual const char *begin(size_t size) = 0;
  virtual const char *write(const uint8_t *data, size_t length) = 0;
  /// All has been written: is it what was announced, and can this board run it?
  virtual const char *end(const String &sha256) = 0;
  /// The next start is with the new firmware, on trial.
  virtual const char *activate() = 0;
  virtual void abort() = 0;

  virtual Boot boot() = 0;
  /// The new firmware is good.
  virtual bool keep() = 0;
  /// Goes back to the firmware before, and restarts.
  virtual void goBack(const String &why) = 0;
  virtual String why() = 0;  ///< What goBack() was given; empty when the board restarted without it.
  virtual void restart() = 0;

  /// A few words kept across restarts and across firmware.
  virtual String note() = 0;
  virtual bool setNote(const String &note) = 0;
};

/// The one of this board; nullptr when the library knows no way.
SandboxKitUpdater *sandboxKitPlatformUpdater();
/// New firmware on trial has this long. Nothing happens for firmware that is kept.
void sandboxKitPlatformTrial(uint32_t ms);
