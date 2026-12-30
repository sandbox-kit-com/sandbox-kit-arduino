#pragma once

#include <Arduino.h>
#include <Client.h>

#include "Json.h"

/// Sends one HTTP request at a time without holding up loop(). Replaced in the tests.
class SandboxKitTransport {
public:
  enum State : uint8_t { IDLE, BUSY, DONE, FAILED };

  virtual ~SandboxKitTransport() {}
  /// Starts a POST of JSON. False when the server could not be reached. More headers may follow the
  /// key, each after a line break.
  virtual bool post(const String &path, const String &body, const String &token, const String &key) = 0;
  /// Goes on with what has arrived so far, and returns at once.
  virtual State poll() = 0;
  /// Gives up the request on its way.
  virtual void cut() = 0;

  int status = 0;        ///< Of the answer, when DONE.
  String answer;         ///< The answer's body, when DONE.
  long retryAfter = -1;  ///< Retry-After in seconds, or -1.
};

/// Takes a long answer piece by piece, as it arrives.
class SandboxKitSink {
public:
  virtual ~SandboxKitSink() {}
  /// False gives up the request.
  virtual bool take(const uint8_t *data, size_t length) = 0;
};

/// HTTP/1.1 over any Arduino Client. Connecting (and the TLS handshake) blocks, as the Client
/// does; waiting for the answer and reading it does not.
class SandboxKitHttp : public SandboxKitTransport {
public:
  explicit SandboxKitHttp(Client &client) : _client(client) {}

  /// "https://host[:port]/base". False when it is not a URL.
  bool setUrl(const String &url);
  bool post(const String &path, const String &body, const String &token, const String &key) override;
  /// Starts a GET. The body of a 200 goes to the sink, a few KB at each poll(); other answers are
  /// kept in `answer`.
  bool get(const String &path, const String &token, SandboxKitSink &sink);
  State poll() override;
  void cut() override;

  size_t maxAnswer = SANDBOX_KIT_MAX_ANSWER;  ///< Longer answers fail instead of using up the memory.

private:
  friend class SandboxKitFiles;
  friend class SandboxKitKey;
  enum Part : uint8_t { STATUS, HEADERS, BODY, CHUNK_SIZE, CHUNK, CHUNK_END, TRAILER };

  bool send(const char *method, const String &path, const String &body, const String &token, const String &key);
  bool transmit();
  bool line();
  State finish();
  State fail();

  Client &_client;
  SandboxKitSink *_sink = nullptr;
  String _host, _base, _request, _line;
  uint16_t _port = 80;
  State _state = IDLE;
  Part _part = STATUS;
  long _left = -1;  ///< Bytes of the body (or chunk) to come; -1: until the connection closes.
  uint32_t _usedAt = 0, _keepMs = 0;  ///< When the last answer ended; how long the connection is good after it.
  bool _chunked = false, _keep = false, _reused = false;
};
