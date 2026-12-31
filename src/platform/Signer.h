#pragma once

#include <Arduino.h>

/// The private key of the board: made on the board, kept there, never handed out. One per kind of
/// board (Signer.cpp).
class SandboxKitSigner {
public:
  virtual ~SandboxKitSigner() {}
  /// Loads the key, or makes one at the first start and keeps it. nullptr when it went well, or
  /// what is wrong.
  virtual const char *begin() = 0;
  /// The public half, as PEM.
  virtual String publicKey() = 0;
  /// SHA-256 of the public key (DER), in hex.
  virtual String fingerprint() = 0;
  virtual String sha256(const String &text) = 0;  ///< In hex.
  /// ECDSA P-256 with SHA-256, DER, as base64; empty when it failed.
  virtual String sign(const String &message) = 0;
  /// Keeps a short text about the key across restarts (SandboxKitCertificate). Without a place for
  /// it, the board asks for a certificate at each start.
  virtual bool keep(const String &) { return true; }
  virtual String kept() { return String(); }
};

/// The one of this board; nullptr when the library knows no way.
SandboxKitSigner *sandboxKitPlatformSigner();
