#pragma once

#include "../platform/Signer.h"
#include "Device.h"

/// The device signs its hello with a private key that never leaves the board. The server has only
/// the public half: what leaks there lets nobody pretend to be the device. The first hello tells the
/// server the public key; once somebody attaches authentication on the screen (or the device has a
/// provisioning token), only this key says hello as this device.
class SandboxKitKey : private SandboxKitDevice::Proof {
public:
  explicit SandboxKitKey(SandboxKitDevice &device) : _device(device), _signer(sandboxKitPlatformSigner()) {}
  /// With a signer of your own, for example a secure element.
  SandboxKitKey(SandboxKitDevice &device, SandboxKitSigner &signer) : _device(device), _signer(&signer) {}
  SandboxKitKey(const SandboxKitKey &) = delete;
  SandboxKitKey &operator=(const SandboxKitKey &) = delete;

  /// Before device.begin(). Makes the key at the first start. False when this board cannot:
  /// error() says why.
  bool begin();
  const char *error() const { return _error; }
  /// The public key as PEM, to register it on the screen by hand.
  String publicKey() { return _signer ? _signer->publicKey() : String(); }
  String fingerprint() { return _signer ? _signer->fingerprint() : String(); }

private:
  bool prove(String &body, String &key) override;
  bool refused(const String &code, const String &message) override;
  bool taken() override;
  bool clock();

  SandboxKitDevice &_device;
  SandboxKitSigner *_signer;
  const char *_error = nullptr;
  bool _unknown = false;     ///< The server does not know the key: this hello tells it.
  bool _replayed = false;
  bool _introduced = false;  ///< The hello on its way did.
};
