#pragma once

#include <ArduinoJson.h>
#include <utility>

#include "../platform/Platform.h"
#include "../core/Transport.h"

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
  SandboxKitDevice(const SandboxKitDevice &) = delete;
  SandboxKitDevice &operator=(const SandboxKitDevice &) = delete;

  // ---- Before begin() ----

  /// A value that tells this device apart, the same after a restart. Known on ESP32 and CH32V
  /// (the MAC address, the unique ID of the chip).
  void setHardwareId(const String &id) { _hardwareId = id; }
  /// The model, for example "esp32-s3" (known on ESP32 and CH32V). Firmware is delivered per model.
  void setHardware(const String &hardware) { _hardware = hardware; }
  void setFirmwareVersion(const String &version) { _firmwareVersion = version; }
  /// When the device was registered on the screen.
  void setDeviceToken(const String &token);
  /// For provisioning: the device gets its own device token in its first hello.
  void setProvisioningToken(const String &token) { _provisioningToken = token; }
  /// A place of your own for the device token. ESP32 and CH32V have one already.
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
    add(RECORDS, channel, "{" + member(field, value) + "}");
  }
  /// Several fields in one record. Give "time" when it was measured earlier.
  void send(const char *channel, JsonObjectConst record) {
    if (record.size() > 0) add(RECORDS, channel, text(record), !record["time"].isNull());
  }
  void send(const char *channel, const JsonDocument &record) { send(channel, record.as<JsonObjectConst>()); }

  /// Reports the current state. It is merged; null removes a key.
  template <typename T> void report(const char *key, T value) { add(REPORTED, key, member(key, value)); }
  void report(JsonObjectConst state) {
    for (JsonPairConst p : state) add(REPORTED, p.key().c_str(), sandboxKitJson(p.key().c_str()) + ":" + text(p.value()));
  }

  void event(const char *type, const char *level = "info") { add(EVENTS, "", "{" + member("type", type) + "," + member("level", level) + "}"); }
  void event(const char *type, JsonObjectConst data, const char *level = "info") {
    add(EVENTS, "", "{" + member("type", type) + "," + member("level", level) + ",\"data\":" + text(data) + "}");
  }
  void log(const String &message, const char *level = "info") { add(LOGS, "", "{" + member("level", level) + "," + member("message", message) + "}"); }
  /// What the device is, when it changed ("rssi", "free_heap"...).
  template <typename T> void info(const char *key, T value) { add(INFO, key, member(key, value)); }
  /// The result of a command that has no handler of onCommand(name, ...).
  void result(const String &id, bool done = true) { resultJson(id, done, String()); }
  void result(const String &id, bool done, JsonObjectConst result) { resultJson(id, done, result.isNull() ? String() : text(result)); }
  /// "downloading", "installing", "done" or "failed".
  void firmwareStatus(const char *status, const char *version, const char *message = "") {
    add(FIRMWARE, "", "{" + member("status", status) + "," + member("version", version) + "," + member("message", message) + "}");
  }
  /// Asks the server to answer at once for a while (just after a button press, for example).
  void active() { add(ACTIVE, "active", "true"); }

  // ---- What comes down. Each costs memory only in a sketch that uses it. ----

  /// f(JsonObjectConst value)
  template <typename F> void onDesired(F f) { on(new ObjectHandler<F>(DESIRED, std::move(f))); }
  template <typename F> void onConfig(F f) { on(new ObjectHandler<F>(CONFIG, std::move(f))); }
  template <typename F> void onFirmware(F f) { on(new ObjectHandler<F>(FIRMWARE_NEWS, std::move(f))); }
  /// bool f(JsonObjectConst args, JsonObject result): fills in the result; returns whether it
  /// worked (done or failed).
  template <typename F> void onCommand(const char *name, F f) { on(new CommandHandler<F>(name, std::move(f))); }
  /// f(const String &id, const String &name, JsonObjectConst args): commands without a handler of
  /// their own. Return the result later with result().
  template <typename F> void onCommand(F f) { on(new AnyCommandHandler<F>(std::move(f))); }
  /// f(const String &name)
  template <typename F> void onHello(F f) { on(new TextHandler<F>(SAID_HELLO, std::move(f))); }
  /// f(const String &token)
  template <typename F> void onDeviceToken(F f) { on(new TextHandler<F>(TOKEN, std::move(f))); }
  /// f(const SandboxKitError &error). The device goes on by itself, unless the workspace is gone.
  template <typename F> void onError(F f) { on(new ErrorHandler<F>(std::move(f))); }
  /// f(size_t count, const String &reason): uploads that will never be sent: too many kept
  /// ("too_many"), or refused by the server.
  template <typename F> void onDropped(F f) { on(new DroppedHandler<F>(std::move(f))); }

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
  friend class SandboxKitOta;
  friend class SandboxKitFiles;
  friend class SandboxKitKey;
  friend class SandboxKitCertificate;
  friend class SandboxKitChild;
  friend class SandboxKitGateway;
  /// Something that works between the syncs, over the same connection (SandboxKitOta).
  struct Addon {
    virtual ~Addon() {}
    /// Called whenever no request is on its way. True: it has the connection; the device waits.
    virtual bool loop() = 0;
    /// The server answered a hello, or a sync.
    virtual void answered(bool sync) = 0;
    virtual void stop() = 0;
    bool hurry = false;  ///< Needs the answer of the next sync at once: do not wait for instructions.
  };

  /// Shows in hello who the device is, with something other than a token (SandboxKitKey).
  struct Proof {
    virtual ~Proof() {}
    /// Adds the proof to a hello. False when it cannot now: the device tries again later.
    virtual bool prove(String &body, String &key) = 0;
    /// The hello was refused (401). True: say hello again at once.
    virtual bool refused(const String &code, const String &message) = 0;
    /// The hello was taken. True: say hello again at once.
    virtual bool taken() = 0;
    /// The answer has been handled, and the connection is free.
    virtual void ready() = 0;
  };

  /// What the device carries for others, with every sync (SandboxKitGateway).
  struct Carrier {
    virtual ~Carrier() {}
    virtual bool waiting() const = 0;
    virtual size_t fill(String &body, bool uploads) = 0;
    virtual void answered(SandboxKitJson children) = 0;
  };

  // ---- Handlers: a list of what the sketch registered ----

  enum News : uint8_t { DESIRED, CONFIG, FIRMWARE_NEWS, COMMANDS, SAID_HELLO, TOKEN, ERROR, DROPPED };
  struct Handler {
    explicit Handler(News what) : news(what) {}
    virtual ~Handler() {}
    /// `json`: what came down. `text`: a name, a token, an error code, a reason. `number`: a
    /// count, a status, or the newest command the device had.
    virtual void tell(SandboxKitDevice &device, SandboxKitJson json, const String &text, int64_t number, const String &more) = 0;
    /// Takes one command; false when it is not for this handler.
    virtual bool command(SandboxKitDevice &, SandboxKitJson) { return false; }
    Handler *next = nullptr;
    News news;
  };
  template <typename F> struct ObjectHandler : Handler {
    ObjectHandler(News news, F f) : Handler(news), f(std::move(f)) {}
    void tell(SandboxKitDevice &, SandboxKitJson json, const String &, int64_t, const String &) override {
      JsonDocument d;
      deserializeJson(d, json.at, json.length);
      f(d.as<JsonObjectConst>());
    }
    F f;
  };
  template <typename F> struct TextHandler : Handler {
    TextHandler(News news, F f) : Handler(news), f(std::move(f)) {}
    void tell(SandboxKitDevice &, SandboxKitJson, const String &text, int64_t, const String &) override { f(text); }
    F f;
  };
  template <typename F> struct ErrorHandler : Handler {
    explicit ErrorHandler(F f) : Handler(ERROR), f(std::move(f)) {}
    void tell(SandboxKitDevice &, SandboxKitJson, const String &text, int64_t number, const String &more) override { f(SandboxKitError{(int)number, text, more}); }
    F f;
  };
  template <typename F> struct DroppedHandler : Handler {
    explicit DroppedHandler(F f) : Handler(DROPPED), f(std::move(f)) {}
    void tell(SandboxKitDevice &, SandboxKitJson, const String &text, int64_t number, const String &) override { f((size_t)number, text); }
    F f;
  };
  /// The first of these in the list gives out all the commands.
  struct Commands : Handler {
    Commands() : Handler(COMMANDS) {}
    void tell(SandboxKitDevice &device, SandboxKitJson json, const String &, int64_t number, const String &) override { device.giveOut(this, json, number); }
  };
  template <typename F> struct CommandHandler : Commands {
    CommandHandler(const char *name, F f) : name(name), f(std::move(f)) {}
    bool command(SandboxKitDevice &device, SandboxKitJson c) override {
      if (c["name"].text() != name) return false;
      JsonDocument args, out;
      const SandboxKitJson a = c["args"];
      if (a) deserializeJson(args, a.at, a.length);
      const bool done = f(args.as<JsonObjectConst>(), out.to<JsonObject>());
      if (!c["needs_result"].is("false")) device.result(c["id"].text(), done, out.as<JsonObjectConst>());
      return true;
    }
    String name;
    F f;
  };
  template <typename F> struct AnyCommandHandler : Commands {
    explicit AnyCommandHandler(F f) : f(std::move(f)) {}
    bool command(SandboxKitDevice &, SandboxKitJson c) override {
      JsonDocument args;
      const SandboxKitJson a = c["args"];
      if (a) deserializeJson(args, a.at, a.length);
      f(c["id"].text(), c["name"].text(), args.as<JsonObjectConst>());
      return true;
    }
    F f;
  };

  void on(Handler *handler);
  bool tell(News news, SandboxKitJson json, const String &text = String(), int64_t number = 0, const String &more = String());
  void giveOut(Handler *first, SandboxKitJson commands, int64_t had);

  // ---- What waits to go up: one list for every kind ----

  enum Section : uint8_t { RECORDS, REPORTED, INFO, LOGS, EVENTS, RESULTS, FIRMWARE, ACTIVE, SECTIONS };
  struct Item {
    Item *next;
    Section section;
    bool timed;  ///< The record has a time of its own.
    bool now;    ///< Goes into the request being made.
    int64_t at;
    String key;  ///< The channel of a record, the key of a reported or info value.
    String json;
  };

  template <typename T> static String member(const char *key, T value) { return sandboxKitJson(key) + ":" + sandboxKitJson(value); }
  static String member(const char *key, const String &value) { return sandboxKitJson(key) + ":" + sandboxKitJson(value); }
  static String text(JsonVariantConst v) { String s; serializeJson(v, s); return s; }
  void add(Section section, const char *key, const String &json, bool timed = false);
  void resultJson(const String &id, bool done, const String &json);

  int64_t now();
  bool hasUploads() const { return _hasBatch || _items || (_carrier && _carrier->waiting()); }
  int64_t uploadAt() const;
  bool inFlight() const { return _phase >= HELLO; }
  void turn();
  void sayHello();
  void sync(bool wait);
  void takeBatch();
  void answered();
  void helloAnswered(SandboxKitJson j);
  void take(SandboxKitJson j, bool waited);
  void failed(int status, const String &code, const String &message, long retryAfter);
  String have() const;
  String nextKey();
  static int64_t epochOf(const String &iso);
  int64_t jitter(int64_t ms);
  int64_t backoff();

  SandboxKitHttp *_http = nullptr;
  SandboxKitTransport *_transport;
  SandboxKitTokenStore *_store = nullptr;
  Handler *_handlers = nullptr;
  Addon *_addon = nullptr;
  Proof *_proof = nullptr;
  Carrier *_carrier = nullptr;
  Item *_items = nullptr;
  size_t _records = 0;
  String _hardwareId, _hardware, _firmwareVersion, _provisioningToken, _workspace;
  uint32_t _batchMs = 1000;
  size_t _maxRecords = 100;

  bool _wait = true, _running = false, _hasOffset = false;
  Phase _phase = STOPPED;
  uint8_t _failures = 0, _refusals = 0;
  String _name, _authentication, _deviceToken, _temporary;
  int64_t _temporaryEndsAt = 0, _offset = 0, _startedAt = 0, _nextAt = 0, _notBefore = 0, _lastUploadAt = INT64_MIN / 2;
  int64_t _haveDesired = -1, _haveConfig = -1, _haveCommands = -1;

  /// Taken from the list and sent, not answered yet. Goes again with the same key until it is.
  bool _hasBatch = false;
  String _batch, _batchKey, _helloKey, _keyBase;
  size_t _batchCount = 0;
  uint32_t _keys = 0;

  uint32_t (*_millis)() = nullptr;
  uint32_t (*_random)() = nullptr;
  uint32_t _lastMillis = 0;
  int64_t _wrapped = 0;
};
