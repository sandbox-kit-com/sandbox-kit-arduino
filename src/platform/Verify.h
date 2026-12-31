#pragma once

#include <Arduino.h>

// What is needed to take only genuine firmware, for boards whose core brings no library for it.
// In files of their own: a sketch without updates does not link them.

/// Is `signature` (base64, Ed25519) made by the owner of `key` (base64) for `sha256` (hex)? The
/// message is the 32 bytes of the hash, as the server signs it. Takes 0.3 s or so on a small board.
bool sandboxKitVerify(const String &signature, const String &sha256, const String &key);

/// SHA-256 of data that comes in pieces.
class SandboxKitSha256 {
public:
  void begin();
  void write(const uint8_t *data, size_t length);
  String end();  ///< In hex.

private:
  void block();
  uint32_t _h[8];
  uint64_t _length;
  uint8_t _block[64];
};
