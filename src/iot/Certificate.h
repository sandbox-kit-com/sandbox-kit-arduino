#pragma once

#include "Key.h"

/// The device shows a certificate of its key: what an authority says about the key, good for a
/// limited time. Once authenticated, it sends a request (CSR), the authority of the workspace signs
/// it for a year, and from the next hello on the device shows the certificate. It gets the next one
/// after two thirds of the time. When the certificate is refused or has ended, the device says hello
/// with its key as before, and gets another.
class SandboxKitCertificate : private SandboxKitKey::Paper {
public:
  explicit SandboxKitCertificate(SandboxKitKey &key) : _key(key) {}
  SandboxKitCertificate(const SandboxKitCertificate &) = delete;
  SandboxKitCertificate &operator=(const SandboxKitCertificate &) = delete;

  /// After key.begin(), before device.begin(). False when there is no key.
  bool begin();
  /// SHA-256 of the certificate (DER), in hex; empty without one.
  String fingerprint() const { return _fingerprint; }
  /// When it ends (epoch milliseconds); 0 without one.
  int64_t expires() const { return _to; }

private:
  String shown(int64_t now) override;
  void dropped() override;
  void ready() override;
  String request();
  bool failed(int status, const char *code, const String &message);

  SandboxKitKey &_key;
  String _fingerprint;
  int64_t _from = 0, _to = 0;
};
