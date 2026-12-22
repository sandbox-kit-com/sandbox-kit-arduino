#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <deque>
#include <functional>
#include <utility>
#include <vector>

#include "../core/Transport.h"

/// Keeps the device token across restarts, per workspace.
class SandboxKitTokenStore {
public:
  virtual ~SandboxKitTokenStore() {}
  virtual String load(const String &workspace) = 0;
  /// An empty token: forget it. False when it could not be saved: the device then does not
  /// confirm the token, and is given it again.
  virtual bool save(const String &workspace, const String &token) = 0;
};

struct SandboxKitError {
  int status;      ///< The HTTP status; 0 when no answer came.
  String code;     ///< The error code of the answer, for example "unknown_token"; "network", "timeout".
  String message;
};

/// A device of IoT Sandbox Kit. It says hello, then syncs again and again: everything you queued
/// goes up, everything waiting for the device comes down, and the server says when to come back.
/// Call loop() often; it returns quickly, also while it waits for instructions.
class SandboxKitDevice {
public:
  enum Phase : uint8_t { STOPPED, IDLE, HELLO, SYNC, WAITING };

  /// Over a network client: WiFiClient for http://, WiFiClientSecure for https://.
  explicit SandboxKitDevice(Client &client);
  /// Over a transport of your own.
  explicit SandboxKitDevice(SandboxKitTransport &transport);
  ~SandboxKitDevice();

  // ---- Before begin() ----

  /// A value that tells this device apart, the same after a restart. On ESP32 the MAC address
  /// is used unless you set one.
  void setHardwareId(const String &id) { _hardwareId = id; }
  /// The model, for example "esp32-s3" (known on ESP32). Firmware is delivered per model.
  void setHardware(const String &hardware) { _hardware = hardware; }
  void setFirmwareVersion(const String &version) { _firmwareVersion = version; }
  /// When the device was registered on the screen.
  void setDeviceToken(const String &token);
  /// For provisioning: the device gets its own device token in its first hello.
  void setProvisioningToken(const String &token) { _provisioningToken = token; }
  /// Where the device token is kept (ESP32: in Preferences unless you set one).
  void setTokenStore(SandboxKitTokenStore &store) { _store = &store; }
  /// Wait for instructions while someone operates the device (default true).
  void setWait(bool wait) { _wait = wait; }
  /// Uploads closer together than this go up in one request (default 1000).
  void setBatchMs(uint32_t ms) { _batchMs = ms; }
  /// Records kept while there is no connection; the oldest are dropped first (default 100).
  void setMaxRecords(size_t count) { _maxRecords = count; }

  // ---- Running ----

  /// "https://iot.sandbox-kit.com/v1/w/<ID>". False when the URL or the hardware ID is missing.
  bool begin(const String &url);
  void loop();
  /// Stops, and cuts short a request on its way. What was queued stays queued.
  void stop();
  /// Runs until everything queued has gone up (for a device that sleeps next). False when it did
  /// not within the time.
  bool flush(uint32_t timeoutMs = 30000);

  // ---- Sending up ----

  template <typename T> void send(const char *channel, const char *field, T value) {
    JsonDocument record;
    record[field] = value;
    send(channel, record.as<JsonObjectConst>());
  }
  /// Several fields in one record. Give "time" when it was measured earlier.
  void send(const char *channel, JsonObjectConst record);
  void send(const char *channel, const JsonDocument &record) { send(channel, record.as<JsonObjectConst>()); }

  /// Reports the current state. It is merged; null removes a key.
  template <typename T> void report(const char *key, T value) {
    _reported[key] = value;
    _hasReported = true;
  }
  void report(JsonObjectConst state);

  void event(const char *type, JsonObjectConst data = JsonObjectConst(), const char *level = "info");
  void log(const String &message, const char *level = "info");
  /// What the device is, when it changed ("rssi", "free_heap"...).
  template <typename T> void info(const char *key, T value) {
    _info[key] = value;
    _hasInfo = true;
  }
  /// The result of a command that has no handler of onCommand(name, ...).
  void result(const String &id, bool done = true, JsonObjectConst result = JsonObjectConst());
  /// "downloading", "installing", "done" or "failed".
  void firmwareStatus(const char *status, const char *version, const char *message = nullptr);
  /// Asks the server to answer at once for a while (just after a button press, for example).
  void active() { _active = true; }

  // ---- What comes down ----

  /// Fills in the result; returns whether it worked (done or failed).
  using CommandHandler = std::function<bool(JsonObjectConst args, JsonObject result)>;
  void onCommand(const char *name, CommandHandler handler) { _handlers.emplace_back(String(name), std::move(handler)); }
  /// Commands without a handler of their own. Return the result later with result().
  void onCommand(std::function<void(const String &id, const String &name, JsonObjectConst args)> f) { _onCommand = std::move(f); }
  void onDesired(std::function<void(JsonObjectConst value)> f) { _onDesired = std::move(f); }
  void onConfig(std::function<void(JsonObjectConst value)> f) { _onConfig = std::move(f); }
  void onFirmware(std::function<void(JsonObjectConst firmware)> f) { _onFirmware = std::move(f); }
  void onHello(std::function<void(const String &name)> f) { _onHello = std::move(f); }
  void onDeviceToken(std::function<void(const String &token)> f) { _onDeviceToken = std::move(f); }
  /// The device goes on by itself after an error, unless the workspace is gone.
  void onError(std::function<void(const SandboxKitError &error)> f) { _onError = std::move(f); }
  /// Uploads that will never be sent: too many kept ("too_many"), or refused by the server.
  void onDropped(std::function<void(size_t count, const String &reason)> f) { _onDropped = std::move(f); }

  // ---- How it is ----

  bool running() const { return _running; }
  Phase phase() const { return _phase; }
  const String &name() const { return _name; }                      ///< Given by the server.
  const String &authentication() const { return _authentication; }  ///< "none", "token" or "key".
  /// The server's time now (epoch milliseconds); 0 before the first answer.
  int64_t epochMs();

  /// For the tests.
  void setClock(uint32_t (*now)()) { _millis = now; }
  void setRandom(uint32_t (*next)()) { _random = next; }

private:
  struct Record { String channel; int64_t at; String json; bool timed; };

  int64_t now();
  bool hasUploads() const;
  int64_t uploadAt() const;
  bool inFlight() const { return _phase >= HELLO; }
  void turn();
  void sayHello();
  void sync(bool wait);
  void takeBatch();
  void answered();
  void helloAnswered(JsonObjectConst j);
  void take(JsonObjectConst j, bool waited);
  void command(JsonObjectConst c);
  void failed(int status, const String &code, const String &message, long retryAfter);
  String have() const;
  String nextKey();
  int64_t jitter(int64_t ms);
  int64_t backoff();
  void append(String &body, const char *name, std::vector<String> &lines);

  SandboxKitHttp *_http = nullptr;
  SandboxKitTransport *_transport;
  SandboxKitTokenStore *_store = nullptr;
  String _hardwareId, _hardware, _firmwareVersion, _provisioningToken, _workspace;
  bool _wait = true;
  uint32_t _batchMs = 1000;
  size_t _maxRecords = 100;

  bool _running = false;
  Phase _phase = STOPPED;
  String _name, _authentication, _deviceToken, _temporary;
  int64_t _temporaryEndsAt = 0, _offset = 0, _startedAt = 0, _nextAt = 0, _notBefore = 0, _lastUploadAt = INT64_MIN / 2;
  bool _hasOffset = false;
  int64_t _haveDesired = -1, _haveConfig = -1, _haveCommands = -1;
  uint8_t _failures = 0, _refusals = 0;

  std::deque<Record> _records;
  JsonDocument _reported, _info;
  bool _hasReported = false, _hasInfo = false, _active = false;
  std::vector<String> _logs, _events, _results, _firmware;
  /// Taken from the queue and sent, not answered yet. Goes again with the same key until it is.
  bool _hasBatch = false;
  String _batch, _batchKey, _helloKey, _keyBase;
  size_t _batchCount = 0;
  uint32_t _keys = 0;

  std::vector<std::pair<String, CommandHandler>> _handlers;
  std::function<void(const String &, const String &, JsonObjectConst)> _onCommand;
  std::function<void(JsonObjectConst)> _onDesired, _onConfig, _onFirmware;
  std::function<void(const String &)> _onHello, _onDeviceToken;
  std::function<void(const SandboxKitError &)> _onError;
  std::function<void(size_t, const String &)> _onDropped;

  uint32_t (*_millis)() = nullptr;
  uint32_t (*_random)() = nullptr;
  uint32_t _lastMillis = 0;
  int64_t _wrapped = 0;
};
