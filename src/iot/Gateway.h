#pragma once

#include "Device.h"

/// One device behind a gateway, such as a BLE sensor. It has send(), report(), event(), log(),
/// onDesired(), onConfig() and onCommand() like any device, but no connection of its own.
class SandboxKitChild : public SandboxKitDevice {
public:
  /// The child is there, with nothing to send. Instructions for it come for a minute after it was heard.
  void heard() {
    _heardAt = now();
    _news = true;
  }

private:
  friend class SandboxKitGateway;
  struct Nowhere : SandboxKitTransport {
    bool post(const String &, const String &, const String &, const String &) override { return false; }
    State poll() override { return FAILED; }
    void cut() override {}
  };
  static Nowhere &nowhere();
  SandboxKitChild() : SandboxKitDevice(nowhere()) {}
  // The gateway does these.
  using SandboxKitDevice::begin;
  using SandboxKitDevice::flush;
  using SandboxKitDevice::loop;
  using SandboxKitDevice::stop;

  int64_t _heardAt = 0;
  bool _news = true;  ///< Heard since it was named to the server.
  SandboxKitChild *_after = nullptr;
};

/// Carries children over the syncs of a device, whose profile has to be a gateway (its communication,
/// on the screen). Each child is a device of its own on the server, and online for as long as you
/// hear it: one that says nothing for a minute is not named any more (each time
/// it is heard, it is named at least once).
class SandboxKitGateway : private SandboxKitDevice::Carrier {
public:
  explicit SandboxKitGateway(SandboxKitDevice &device) : _device(device) { device._carrier = this; }
  ~SandboxKitGateway();
  SandboxKitGateway(const SandboxKitGateway &) = delete;
  SandboxKitGateway &operator=(const SandboxKitGateway &) = delete;

  /// Records each child keeps while there is no connection (default 20). For the children made after this.
  void setMaxRecords(size_t count) { _maxRecords = count; }
  /// The child with this hardware ID, for example the address of its radio: made the first time,
  /// always the same one after. Call it from the task that calls device.loop().
  SandboxKitChild &child(const String &hardwareId, const char *hardware = "");
  size_t count() const;

private:
  bool waiting() const override;
  size_t fill(String &body, bool uploads) override;
  void answered(SandboxKitJson children) override;

  SandboxKitDevice &_device;
  SandboxKitChild *_children = nullptr;
  size_t _maxRecords = 20;
};
