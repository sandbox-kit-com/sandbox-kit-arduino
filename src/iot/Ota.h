#pragma once

#include "../platform/Updater.h"
#include "Device.h"

/// Remote firmware updates for a device. device.loop() does the work: when firmware is deployed to
/// this device, it is checked, downloaded over the same connection, written beside the running one,
/// and started on trial. When the new firmware reaches the server it is kept, and "done" is
/// reported; when it does not, the board goes back to the one before, which reports "failed" and why.
class SandboxKitOta : private SandboxKitDevice::Addon, private SandboxKitSink {
public:
  /// `publicKey`: of the workspace, on the Deployments screen. Only firmware signed with its key is taken.
  SandboxKitOta(SandboxKitDevice &device, const char *publicKey);
  /// With an updater of your own.
  SandboxKitOta(SandboxKitDevice &device, const char *publicKey, SandboxKitUpdater &updater);
  SandboxKitOta(const SandboxKitOta &) = delete;
  SandboxKitOta &operator=(const SandboxKitOta &) = delete;

  /// After device.setFirmwareVersion() and before device.begin(). False when this board cannot be
  /// updated, or there is no version.
  bool begin();

  /// May the update start now? False: ask again at the next sync (the battery is low, someone is
  /// using it...).
  void onStart(bool (*f)(const String &version)) { _onStart = f; }
  /// While it is downloaded: how many bytes of how many.
  void onProgress(void (*f)(size_t done, size_t total)) { _onProgress = f; }
  /// Just before the restart into the new firmware: leave everything in a safe state.
  void onRestart(void (*f)()) { _onRestart = f; }

  /// The firmware running now is new, and has not reached the server yet.
  bool onTrial() const { return _trial; }
  /// An update is on its way, or this is new firmware on trial: a device that sleeps stays awake
  /// and calls device.loop() until this is false.
  bool busy() const { return _state != IDLE || _trial; }

private:
  enum State : uint8_t { IDLE, ASKED, LOADING, INSTALLED };
  struct News : SandboxKitDevice::Handler {
    explicit News(SandboxKitOta &ota) : Handler(SandboxKitDevice::FIRMWARE_NEWS), ota(ota) {}
    void tell(SandboxKitDevice &, SandboxKitJson json, const String &, int64_t, const String &) override { ota.offered(json); }
    SandboxKitOta &ota;
  };

  bool loop() override;
  void answered(bool sync) override;
  void stop() override;
  bool take(const uint8_t *data, size_t length) override;

  void offered(SandboxKitJson firmware);
  void load();
  void loaded();
  void refuse(const char *why);
  void later(const char *why);
  void write(char state);

  SandboxKitDevice &_device;
  String _key;
  SandboxKitUpdater *_updater;
  bool (*_onStart)(const String &) = nullptr;
  void (*_onProgress)(size_t, size_t) = nullptr;
  void (*_onRestart)() = nullptr;

  State _state = IDLE;
  bool _trial = false;
  char _told = 0;  ///< The state to write once the report of it has gone up.
  uint8_t _tries = 0;
  int64_t _since = 0, _notBefore = 0;
  size_t _size = 0, _done = 0;
  const char *_wrong = nullptr;
  String _version, _sha256, _deployment;
  String _refused;  ///< The deployment that did not work here. Deployed again, it is tried again.
};
