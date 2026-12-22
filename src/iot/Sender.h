#pragma once

#include "../core/Transport.h"

/// Sends records to channels of IoT Sandbox Kit, and nothing else: no hello, no instructions. The
/// channel must let anyone send (the default), or give an API key with setKey().
class SandboxKitSender {
public:
  explicit SandboxKitSender(Client &client) : _http(client) {}

  /// "http://iot.sandbox-kit.com/v1/w/<ID>". False when it is not a URL.
  bool begin(const String &url) { return _http.setUrl(url); }
  /// An API key of the workspace.
  void setKey(const String &key) { _key = key; }

  /// Starts sending one record. False when the one before is still on its way (call loop()), or
  /// the server could not be reached.
  template <typename T> bool send(const char *channel, const char *field, T value) {
    return sendJson(channel, "{" + sandboxKitJson(field) + ":" + sandboxKitJson(value) + "}");
  }
  /// The same with JSON text of your own: {"temperature": 25.3, "humidity": 40}.
  bool sendJson(const char *channel, const String &record);

  /// Goes on with the answer, and returns at once. True while a record is on its way.
  bool loop();
  /// Of the last record: 200 when it was taken, another HTTP status, or 0 when no answer came.
  int status() const { return _status; }

private:
  SandboxKitHttp _http;
  String _key;
  int _status = 0;
  bool _busy = false;
  uint32_t _since = 0;
};
